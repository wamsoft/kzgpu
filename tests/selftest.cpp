//---------------------------------------------------------------------------
// kzgpu の単体の確かめ: 窓を開かずにデバイスを作り、組み込みの fill シェーダーで
// オフスクリーンへ描いて読み戻し、画素を見る。
//   kzgpu_selftest [driver]     例: kzgpu_selftest vulkan / kzgpu_selftest direct3d12
// 終了コード 0 = 合格
//---------------------------------------------------------------------------
#include "GpuDevice.h"
#include "GpuHost.h"
#include "GpuShaderLibrary.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <cstdio>
#include <cstring>
#include <exception>
#include <vector>

using namespace TVPGpu;

static int Failures = 0;
static void Check( bool ok, const char* what )
{
	std::printf( "%s: %s\n", ok ? "ok  " : "FAIL", what );
	if( !ok ) Failures++;
}

static bool WriteUniform( const ShaderReflection& refl, std::vector<uint8_t> block[2], const char* name, const float* v, uint32_t n )
{
	bool found = false;
	for( const auto& u : refl.uniforms ) {
		if( u.name != name ) continue;
		std::vector<uint8_t>& b = block[(int)u.stage];
		if( u.type == UniformType::Mat4 ) {
			// std140 の mat4 は列ごとに matrixStride 間隔
			for( int c = 0; c < 4; c++ ) std::memcpy( b.data() + u.offset + c * u.matrixStride, v + c * 4, 16 );
		} else {
			std::memcpy( b.data() + u.offset, v, n * 4 );
		}
		found = true;
	}
	return found;
}

static void TestFill( Device* dev, TextureFormat fmt, const char* label )
{
	const uint32_t W = 64, H = 64;
	TextureDesc td;
	td.width = W; td.height = H; td.format = fmt; td.renderTarget = true;
	auto rt = dev->CreateTexture( td );

	// 組み込みの fill を引く
	const char* vs = ShaderLibrary::BuiltinSource( "fill", ShaderStage::Vertex );
	const char* fs = ShaderLibrary::BuiltinSource( "fill", ShaderStage::Fragment );
	ProgramBinary bin;
	bool found = vs && fs && ShaderLibrary::Instance().Find( ShaderProgramKey( vs, fs ), bin );
	Check( found, "builtin fill program found in pack" );
	if( !found ) return;
	std::string err;
	auto prog = dev->CreateProgram( bin, &err );
	Check( prog != nullptr, "CreateProgram(fill)" );
	if( !prog ) { std::printf( "  %s\n", err.c_str() ); return; }
	const ShaderReflection& refl = prog->Reflection();

	// 左半分を赤 (不透明)、右半分はクリア色 (青) のまま
	struct V { float x, y; uint8_t r, g, b, a; };
	const V verts[4] = {
		{ 0, 0, 255, 0, 0, 255 }, { 32, 0, 255, 0, 0, 255 },
		{ 0, 64, 255, 0, 0, 255 }, { 32, 64, 255, 0, 0, 255 },
	};
	std::vector<uint8_t> block[2];
	block[0].assign( refl.blockSize[0], 0 );
	block[1].assign( refl.blockSize[1], 0 );
	const float ident[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
	const float size[2] = { (float)W, (float)H };
	Check( WriteUniform( refl, block, "a_modelMat4", ident, 16 ), "uniform a_modelMat4" );
	Check( WriteUniform( refl, block, "a_size", size, 2 ), "uniform a_size" );

	const auto* aPos = refl.FindAttribute( "a_pos" );
	const auto* aCol = refl.FindAttribute( "a_color" );
	Check( aPos && aCol, "attributes a_pos / a_color" );
	if( !aPos || !aCol ) return;

	DrawCall dc;
	dc.state.program = prog.get();
	dc.state.attributes.push_back( { aPos->location, VertexFormat::Float2, 0, 0 } );
	dc.state.attributes.push_back( { aCol->location, VertexFormat::UByte4Norm, 8, 0 } );
	dc.state.strides[0] = sizeof( V );
	dc.state.vertexBufferCount = 1;
	dc.state.primitive = PrimitiveType::TriangleStrip;
	dev->AllocTransient( false, verts, sizeof( verts ), &dc.vertexBuffers[0], &dc.vertexOffsets[0] );
	for( int s = 0; s < 2; s++ ) { dc.uniforms[s] = block[s].empty() ? nullptr : block[s].data(); dc.uniformSize[s] = (uint32_t)block[s].size(); }
	dc.count = 4;

	dev->BeginPass( rt.get(), nullptr );
	const float blue[4] = { 0, 0, 1, 1 };
	dev->ClearColor( blue );
	dev->SetViewport( { 0, 0, (int32_t)W, (int32_t)H } );
	dev->Draw( dc );
	dev->EndPass();

	std::vector<uint8_t> px( W * H * 4 );
	bool read = dev->ReadPixels( rt.get(), 0, 0, W, H, px.data(), W * 4 );
	Check( read, "ReadPixels" );
	dev->Submit();
	if( !read ) return;

	// 並び: BGRA8 は B,G,R,A、RGBA8 は R,G,B,A
	auto at = [&]( uint32_t x, uint32_t y, int ch ) { return px[( y * W + x ) * 4 + ch]; };
	const int R = fmt == TextureFormat::BGRA8 ? 2 : 0, B = fmt == TextureFormat::BGRA8 ? 0 : 2;
	char buf[160];
	std::snprintf( buf, sizeof(buf), "%s: left pixel is red (r=%d g=%d b=%d a=%d)", label,
		at( 8, 32, R ), at( 8, 32, 1 ), at( 8, 32, B ), at( 8, 32, 3 ) );
	Check( at( 8, 32, R ) == 255 && at( 8, 32, 1 ) == 0 && at( 8, 32, B ) == 0 && at( 8, 32, 3 ) == 255, buf );
	std::snprintf( buf, sizeof(buf), "%s: right pixel is clear blue (r=%d g=%d b=%d a=%d)", label,
		at( 56, 32, R ), at( 56, 32, 1 ), at( 56, 32, B ), at( 56, 32, 3 ) );
	Check( at( 56, 32, R ) == 0 && at( 56, 32, 1 ) == 0 && at( 56, 32, B ) == 255 && at( 56, 32, 3 ) == 255, buf );
}

int main( int argc, char** argv )
{
	if( !SDL_Init( SDL_INIT_VIDEO ) ) { std::printf( "SDL_Init failed: %s\n", SDL_GetError() ); return 2; }

	HostHooks hooks;
	hooks.log = []( LogLevel level, const std::string& m ) { std::printf( "[log %d] %s\n", (int)level, m.c_str() ); };
	SetHostHooks( hooks );
	DeviceCreateParams params;
	if( argc > 1 ) params.driver = argv[1];
	SetDeviceCreateParams( params );

	try {
		Device* dev = Device::Get();
		Check( dev != nullptr, "Device::Get" );
		Check( dev->SupportsRenderTarget( TextureFormat::RGBA8 ), "RGBA8 render target supported" );
		TestFill( dev, TextureFormat::BGRA8, "BGRA8" );
		TestFill( dev, TextureFormat::RGBA8, "RGBA8" );

		// Fatal がフック無しで std::runtime_error になること
		bool thrown = false;
		try { Fatal( "test" ); } catch( const std::runtime_error& ) { thrown = true; }
		Check( thrown, "Fatal throws std::runtime_error by default" );
		Check( Format( "{} {:016x} {}", 12, (uint64_t)0xabcULL, "s" ) == "12 0000000000000abc s", "Format" );

		Device::Shutdown();
	} catch( const std::exception& e ) {
		std::printf( "exception: %s\n", e.what() );
		Failures++;
	}
	SDL_Quit();
	std::printf( Failures ? "FAILED (%d)\n" : "PASSED\n", Failures );
	return Failures ? 1 : 0;
}
