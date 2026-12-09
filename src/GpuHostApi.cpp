//---------------------------------------------------------------------------
// 外部描画部へ渡す関数表 (kzgpu_host_api) の実装
//---------------------------------------------------------------------------
#include "GpuHostApi.h"
#include "GpuDevice.h"
#include "GpuHost.h"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>

namespace TVPGpu {
namespace {

struct HostApiState {
	Mesh2DRenderer* hostMesh = nullptr;
	std::unique_ptr<Mesh2DRenderer> ownMesh;
	bool hasTarget = false;
	DrawTarget target;
	std::function<void()> beforeDraw;
};
HostApiState& State() { static HostApiState s; return s; }

Device* DeviceNoThrow()
{
	try {
		return Device::Get();
	} catch( ... ) {
		return nullptr;
	}
}

Mesh2DRenderer* Mesh()
{
	HostApiState& s = State();
	if( s.hostMesh ) return s.hostMesh;
	if( !s.ownMesh ) {
		Device* dev = DeviceNoThrow();
		if( !dev ) return nullptr;
		s.ownMesh = std::make_unique<Mesh2DRenderer>( dev );
	}
	return s.ownMesh.get();
}

void BeforeDraw()
{
	HostApiState& s = State();
	if( s.beforeDraw ) s.beforeDraw();
}

// 呼ぶ側の構造体の大きさまでだけ書く
void FillInfo( kzgpu_texture_info* info, Texture* tex, uint32_t w, uint32_t h )
{
	kzgpu_texture_info out = {};
	out.size = sizeof(out);
	out.texture = tex->NativeHandle();
	out.format = tex->NativeFormat();
	out.width = w;
	out.height = h;
	out.memoryWidth = tex->Width();
	out.memoryHeight = tex->Height();
	out.flags = tex->GetDesc().renderTarget ? KZGPU_TEXTURE_RENDER_TARGET : 0;
	const uint32_t callerSize = info->size;
	memcpy( info, &out, std::min<uint32_t>( callerSize, (uint32_t)sizeof(out) ) );
	info->size = callerSize;
}

//-----------------------------------------------------------------------
// 表の関数
//-----------------------------------------------------------------------
void* ApiGetDevice()
{
	Device* dev = DeviceNoThrow();
	return dev ? dev->NativeHandle() : nullptr;
}

uint32_t ApiGetShaderFormats()
{
	Device* dev = DeviceNoThrow();
	if( !dev ) return 0;
	// SDL_GPUShaderFormat: PRIVATE = 1<<0, SPIRV = 1<<1, DXIL = 1<<3, MSL = 1<<4
	uint32_t f = 0;
	if( dev->SupportsShaderFormat( ShaderFormat::Private ) ) f |= 1u << 0;
	if( dev->SupportsShaderFormat( ShaderFormat::Spirv ) ) f |= 1u << 1;
	if( dev->SupportsShaderFormat( ShaderFormat::Dxil ) ) f |= 1u << 3;
	if( dev->SupportsShaderFormat( ShaderFormat::Msl ) ) f |= 1u << 4;
	return f;
}

int ApiGetCurrentTarget( kzgpu_texture_info* info )
{
	// size の次の項目 (texture) まで入らない大きさは受け付けない
	if( !info || info->size < offsetof( kzgpu_texture_info, format ) ) return 0;
	HostApiState& s = State();
	if( !s.hasTarget || !s.target.target ) return 0;
	FillInfo( info, s.target.target, s.target.width, s.target.height );
	return 1;
}

void* ApiBeginExternal()
{
	Device* dev = Device::GetIfCreated();
	if( !dev ) return nullptr;
	BeforeDraw();
	try {
		return dev->BeginExternal();
	} catch( const std::exception& e ) {
		Log( LogLevel::Error, e.what() );
		return nullptr;
	}
}

void ApiEndExternal()
{
	if( Device* dev = Device::GetIfCreated() ) dev->EndExternal();
}

void* ApiCreateMesh2DTexture( uint32_t width, uint32_t height, uint32_t flags )
{
	Mesh2DRenderer* m = Mesh();
	return m ? m->CreateTexture( width, height, flags ) : nullptr;
}

int ApiUpdateMesh2DTexture( void* texture, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
	const void* pixels, int32_t pitch, uint32_t pixelFormat )
{
	Mesh2DRenderer* m = Mesh();
	if( !m ) return 0;
	// ホストが積んでいる描画が書き換え前の中身で描かれるように
	BeforeDraw();
	return m->UpdateTexture( texture, x, y, width, height, pixels, pitch, pixelFormat ) ? 1 : 0;
}

void ApiReleaseMesh2DTexture( void* texture )
{
	Mesh2DRenderer* m = Mesh();
	if( !m || !texture ) return;
	BeforeDraw();
	m->ReleaseTexture( texture );
}

int ApiDrawMesh2D( const kzgpu_mesh2d_batch* batch )
{
	HostApiState& s = State();
	Mesh2DRenderer* m = Mesh();
	if( !batch || !m || !s.hasTarget ) return 0;
	BeforeDraw();
	try {
		return m->Draw( s.target, *batch ) ? 1 : 0;
	} catch( const std::exception& e ) {
		Log( LogLevel::Error, e.what() );
		return 0;
	}
}

void ApiLog( int level, const char* message )
{
	if( !message ) return;
	LogLevel l = LogLevel::Info;
	switch( level ) {
	case KZGPU_LOG_DEBUG: l = LogLevel::Debug; break;
	case KZGPU_LOG_WARN:  l = LogLevel::Warn; break;
	case KZGPU_LOG_ERROR: l = LogLevel::Error; break;
	default: break;
	}
	Log( l, message );
}

const kzgpu_host_api TheApi = {
	sizeof(kzgpu_host_api),
	KZGPU_HOST_API_VERSION,
	ApiGetDevice,
	ApiGetShaderFormats,
	ApiGetCurrentTarget,
	ApiBeginExternal,
	ApiEndExternal,
	ApiCreateMesh2DTexture,
	ApiUpdateMesh2DTexture,
	ApiReleaseMesh2DTexture,
	ApiDrawMesh2D,
	ApiLog,
};

} // namespace

const kzgpu_host_api* GetHostApi() { return &TheApi; }

void SetHostMesh2D( Mesh2DRenderer* mesh ) { State().hostMesh = mesh; }

void SetCurrentTarget( const DrawTarget& target, std::function<void()> beforeDraw )
{
	HostApiState& s = State();
	s.target = target;
	s.beforeDraw = std::move( beforeDraw );
	s.hasTarget = true;
}

void ClearCurrentTarget()
{
	HostApiState& s = State();
	s.hasTarget = false;
	s.target = DrawTarget();
	s.beforeDraw = nullptr;
}

void ResetHostApi()
{
	ClearCurrentTarget();
	HostApiState& s = State();
	s.hostMesh = nullptr;
	s.ownMesh.reset();
}

} // namespace TVPGpu
