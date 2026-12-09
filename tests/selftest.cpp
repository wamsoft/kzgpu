//---------------------------------------------------------------------------
// kzgpu の単体の確かめ: 窓を開かずにデバイスを作り、組み込みの fill シェーダーで
// オフスクリーンへ描いて読み戻し、画素を見る。
//   kzgpu_selftest [driver]     例: kzgpu_selftest vulkan / kzgpu_selftest direct3d12
// 終了コード 0 = 合格
//---------------------------------------------------------------------------
#include "GpuDevice.h"
#include "GpuHost.h"
#include "GpuShaderLibrary.h"
#include "GpuMesh2D.h"
#include "GpuHostApi.h"

extern "C" int kzgpu_test_plugin_draw( const kzgpu_host_api* api, float x0, float y0, float x1, float y1 );

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <cstdio>
#include <array>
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

//---------------------------------------------------------------------------
// Mesh2DRenderer: テクスチャ付き四角形 + ステンシルのマスク
//---------------------------------------------------------------------------
static void TestMesh2D( Device* dev )
{
	const uint32_t W = 64, H = 64;
	TextureDesc td;
	td.width = W; td.height = H; td.format = TextureFormat::RGBA8; td.renderTarget = true;
	auto rt = dev->CreateTexture( td );
	TextureDesc sd;
	sd.width = W; sd.height = H; sd.format = TextureFormat::D32F_S8; sd.renderTarget = true;
	auto ds = dev->CreateTexture( sd );

	Mesh2DRenderer m2d( dev );
	// 2x1 のテクスチャ: 左 = 赤、右 = 半透明の白
	void* tex = m2d.CreateTexture( 2, 1, KZGPU_MESH2D_TEXTURE_RGBA );
	Check( tex != nullptr, "Mesh2D CreateTexture" );
	const uint8_t pix[8] = { 255, 0, 0, 255,  255, 255, 255, 128 };
	Check( m2d.UpdateTexture( tex, 0, 0, 2, 1, pix, 8, KZGPU_MESH2D_PIXEL_RGBA ), "Mesh2D UpdateTexture" );

	// 四角形 (0,0)-(64,32) にテクスチャ (u は 0〜1。端の 1/4 はテクセルの中心より外なので混ざらない)、(0,32)-(64,64) は白で塗る (マスクの確かめ用)
	const float pos[] = { 0,0, 64,0, 0,32, 64,32,   0,32, 64,32, 0,64, 64,64,   0,32, 32,32, 0,64, 32,64 };
	const float uv[]  = { 0,0.5f, 1,0.5f, 0,0.5f, 1,0.5f,  0,0, 1,0, 0,1, 1,1,  0,0, 1,0, 0,1, 1,1 };
	const uint32_t green = 0xff00ff00u;   // メモリ上 R,G,B,A = 0,255,0,255
	const uint32_t col[] = { 0xffffffffu,0xffffffffu,0xffffffffu,0xffffffffu, green,green,green,green, 0xffffffffu,0xffffffffu,0xffffffffu,0xffffffffu };
	const uint32_t idx[] = { 0,1,2, 2,1,3,  4,5,6, 6,5,7,  8,9,10, 10,9,11 };

	kzgpu_mesh2d_item items[4] = {};
	for( auto& it : items ) { it.colorScale = 1.0f; it.type = KZGPU_MESH2D_ITEM_DRAW; }
	// 0: 上半分にテクスチャ (通常合成)
	items[0].texture = tex; items[0].firstIndex = 0; items[0].indexCount = 6;
	// 1: ステンシルを 0 で塗る
	items[1].type = KZGPU_MESH2D_ITEM_CLEAR_STENCIL; items[1].stencilRef = 0;
	// 2: 下半分の左側 (32 幅) を形として書く (ref 1)
	items[2].stencil = KZGPU_MESH2D_STENCIL_WRITE; items[2].stencilRef = 1; items[2].firstIndex = 12; items[2].indexCount = 6;
	// 3: 下半分全体を緑で、ステンシル 1 のところだけ
	items[3].stencil = KZGPU_MESH2D_STENCIL_TEST; items[3].stencilRef = 1; items[3].firstIndex = 6; items[3].indexCount = 6;

	kzgpu_mesh2d_batch b = {};
	b.size = sizeof(b); b.itemSize = sizeof(kzgpu_mesh2d_item);
	b.matrix[0] = 1; b.matrix[3] = 1;
	b.opacity = 1.0f;
	b.positions = pos; b.texCoords = uv; b.colors = col; b.vertexCount = 12;
	b.indices = idx; b.indexCount = 18;
	b.items = items; b.itemCount = 4;

	DrawTarget tg;
	tg.target = rt.get(); tg.width = W; tg.height = H; tg.depthStencil = ds.get();

	dev->BeginPass( rt.get(), nullptr );
	const float black[4] = { 0, 0, 0, 1 };
	dev->ClearColor( black );
	dev->SetViewport( { 0, 0, (int32_t)W, (int32_t)H } );
	Check( m2d.Draw( tg, b ), "Mesh2D Draw" );
	char buf[160];
	std::snprintf( buf, sizeof(buf), "Mesh2D drew 3 items (got %u)", m2d.LastDrawn() );
	Check( m2d.LastDrawn() == 3, buf );
	dev->EndPass();

	std::vector<uint8_t> px( W * H * 4 );
	bool read = dev->ReadPixels( rt.get(), 0, 0, W, H, px.data(), W * 4 );
	dev->Submit();
	Check( read, "Mesh2D ReadPixels" );
	if( !read ) { m2d.ReleaseTexture( tex ); return; }
	auto p = [&]( uint32_t x, uint32_t y ) { const uint8_t* q = &px[( y * W + x ) * 4]; return std::array<int,4>{ q[0], q[1], q[2], q[3] }; };
	auto near = []( int a, int b ) { return a >= b - 3 && a <= b + 3; };
	auto a = p( 4, 16 ), bb = p( 60, 16 ), c = p( 16, 48 ), d = p( 48, 48 );
	std::snprintf( buf, sizeof(buf), "Mesh2D texture left = red (%d,%d,%d,%d)", a[0], a[1], a[2], a[3] );
	Check( a[0] == 255 && a[1] == 0 && a[2] == 0, buf );
	std::snprintf( buf, sizeof(buf), "Mesh2D texture right = 50%% white over black (%d,%d,%d,%d)", bb[0], bb[1], bb[2], bb[3] );
	Check( near( bb[0], 128 ) && near( bb[1], 128 ) && near( bb[2], 128 ), buf );
	std::snprintf( buf, sizeof(buf), "Mesh2D stencil inside = green (%d,%d,%d,%d)", c[0], c[1], c[2], c[3] );
	Check( c[0] == 0 && c[1] == 255 && c[2] == 0, buf );
	std::snprintf( buf, sizeof(buf), "Mesh2D stencil outside = black (%d,%d,%d,%d)", d[0], d[1], d[2], d[3] );
	Check( d[0] == 0 && d[1] == 0 && d[2] == 0, buf );
	m2d.ReleaseTexture( tex );
}

//---------------------------------------------------------------------------
// 関数表 (kzgpu_host_api): C で書いた描画部がホストの描画先へ描く
//---------------------------------------------------------------------------
static void TestHostApi( Device* dev )
{
	const uint32_t W = 32, H = 32;
	TextureDesc td;
	td.width = W; td.height = H; td.format = TextureFormat::RGBA8; td.renderTarget = true;
	auto rt = dev->CreateTexture( td );
	const kzgpu_host_api* api = GetHostApi();
	Check( api && api->size == sizeof(kzgpu_host_api) && api->version == KZGPU_HOST_API_VERSION, "HostApi table" );

	// 描画中でなければ描けない
	kzgpu_texture_info info = {};
	info.size = sizeof(info);
	Check( api->getCurrentTarget( &info ) == 0, "HostApi no target outside drawing" );

	dev->BeginPass( rt.get(), nullptr );
	const float black[4] = { 0, 0, 0, 1 };
	dev->ClearColor( black );
	dev->SetViewport( { 0, 0, (int32_t)W, (int32_t)H } );
	DrawTarget tg;
	tg.target = rt.get(); tg.width = W; tg.height = H;
	tg.clip = true; tg.clipRect = { 0, 0, 24, (int32_t)H };   // 右の 8 px は切る
	int before = 0;
	SetCurrentTarget( tg, [&before] { before++; } );
	Check( api->getCurrentTarget( &info ) == 1 && info.width == W && (info.flags & KZGPU_TEXTURE_RENDER_TARGET), "HostApi getCurrentTarget" );
	// 左半分 (0..16) は黄の画素、右半分 (16..32) は透明の画素
	Check( kzgpu_test_plugin_draw( api, 0, 0, 32, 32 ) != 0, "HostApi plugin (C) draw" );
	char buf[160];
	std::snprintf( buf, sizeof(buf), "HostApi beforeDraw called (%d)", before );
	Check( before >= 2, buf );
	ClearCurrentTarget();
	// 描画先をその都度問い合わせる形 (吉里吉里Z の Canvas)。同じ内容をもう一度描くので結果は変わらない
	bool providing = true;
	int pbefore = 0;
	SetCurrentTargetProvider( [&]( DrawTarget& t ) { if( !providing ) return false; t = tg; return true; }, [&pbefore] { pbefore++; } );
	Check( api->getCurrentTarget( &info ) == 1 && info.width == W, "HostApi provider getCurrentTarget" );
	Check( kzgpu_test_plugin_draw( api, 0, 0, 32, 32 ) != 0 && pbefore >= 1, "HostApi provider draw" );
	providing = false;
	Check( api->getCurrentTarget( &info ) == 0, "HostApi provider outside drawing" );
	SetCurrentTargetProvider( nullptr );
	dev->EndPass();

	std::vector<uint8_t> px( W * H * 4 );
	bool read = dev->ReadPixels( rt.get(), 0, 0, W, H, px.data(), W * 4 );
	dev->Submit();
	Check( read, "HostApi ReadPixels" );
	if( !read ) return;
	const uint8_t* l = &px[( 16 * W + 4 ) * 4];
	const uint8_t* r = &px[( 16 * W + 28 ) * 4];
	std::snprintf( buf, sizeof(buf), "HostApi left = yellow (%d,%d,%d)", l[0], l[1], l[2] );
	Check( l[0] == 255 && l[1] == 255 && l[2] == 0, buf );
	std::snprintf( buf, sizeof(buf), "HostApi right = black (%d,%d,%d)", r[0], r[1], r[2] );
	Check( r[0] == 0 && r[1] == 0 && r[2] == 0, buf );
	ResetHostApi();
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
		TestMesh2D( dev );
		TestHostApi( dev );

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
