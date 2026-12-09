//---------------------------------------------------------------------------
// kzgpu: 2D メッシュの実行部
//
// 吉里吉里Z common/visual/gpu/GpuMesh2D.cpp (tTJSNI_GpuCanvas::DrawMesh2D) から
// Canvas への依存を DrawTarget に置き換えたもの。描画の中身 (合成モード・ステンシル・
// 色フィルタ・切り抜き) は同じ。シェーダーは組み込みの mesh2d / mesh2d_mask。
//---------------------------------------------------------------------------
#include "GpuMesh2D.h"
#include "GpuHost.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

namespace TVPGpu {

namespace {

struct Mesh2DTexture {
	std::unique_ptr<Texture> Tex;
};

//! 列ごと (col-major) の 4x4 の積 r = a * b
void MulMat4( float r[16], const float a[16], const float b[16] )
{
	for( int c = 0; c < 4; c++ )
		for( int i = 0; i < 4; i++ ) {
			float v = 0;
			for( int k = 0; k < 4; k++ ) v += a[k * 4 + i] * b[c * 4 + k];
			r[c * 4 + i] = v;
		}
}

BlendState MakeMesh2DBlend( uint32_t mode )
{
	BlendState b;
	b.enable = true;
	auto set = [&b]( BlendOp cop, BlendFactor sc, BlendFactor dc, BlendOp aop, BlendFactor sa, BlendFactor da ) {
		b.colorOp = cop; b.srcColor = sc; b.dstColor = dc;
		b.alphaOp = aop; b.srcAlpha = sa; b.dstAlpha = da;
	};
	switch( mode ) {
	case KZGPU_MESH2D_BLEND_OPAQUE:
		b.enable = false; break;
	case KZGPU_MESH2D_BLEND_ADD_ALPHA:
		set( BlendOp::Add, BlendFactor::SrcAlpha, BlendFactor::One, BlendOp::Add, BlendFactor::SrcAlpha, BlendFactor::One ); break;
	case KZGPU_MESH2D_BLEND_ADD:
		set( BlendOp::Add, BlendFactor::One, BlendFactor::One, BlendOp::Add, BlendFactor::One, BlendFactor::One ); break;
	case KZGPU_MESH2D_BLEND_SUBTRACT:
		set( BlendOp::ReverseSubtract, BlendFactor::SrcAlpha, BlendFactor::One, BlendOp::Add, BlendFactor::Zero, BlendFactor::One ); break;
	case KZGPU_MESH2D_BLEND_MULTIPLY:
		set( BlendOp::Add, BlendFactor::DstColor, BlendFactor::OneMinusSrcAlpha, BlendOp::Add, BlendFactor::Zero, BlendFactor::One ); break;
	case KZGPU_MESH2D_BLEND_SCREEN:
		set( BlendOp::Add, BlendFactor::One, BlendFactor::OneMinusSrcColor, BlendOp::Add, BlendFactor::One, BlendFactor::OneMinusSrcAlpha ); break;
	case KZGPU_MESH2D_BLEND_EMBED:
		set( BlendOp::Add, BlendFactor::OneMinusDstAlpha, BlendFactor::DstAlpha, BlendOp::Add, BlendFactor::Zero, BlendFactor::One ); break;
	case KZGPU_MESH2D_BLEND_PREMULTIPLIED:
		set( BlendOp::Add, BlendFactor::One, BlendFactor::OneMinusSrcAlpha, BlendOp::Add, BlendFactor::One, BlendFactor::OneMinusSrcAlpha ); break;
	case KZGPU_MESH2D_BLEND_ALPHA:
	default:
		set( BlendOp::Add, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha, BlendOp::Add, BlendFactor::One, BlendFactor::OneMinusSrcAlpha ); break;
	}
	return b;
}

bool IsMaskShape( uint32_t stencil )
{
	return stencil == KZGPU_MESH2D_STENCIL_WRITE || stencil == KZGPU_MESH2D_STENCIL_INCREMENT
		|| stencil == KZGPU_MESH2D_STENCIL_DECREMENT;
}

} // namespace

//---------------------------------------------------------------------------
void DrawTarget::SetAffine( const float m[6] )
{
	const float v[16] = {
		m[0], m[1], 0, 0,
		m[2], m[3], 0, 0,
		0, 0, 1, 0,
		m[4], m[5], 0, 1 };
	memcpy( matrix, v, sizeof(v) );
}

//---------------------------------------------------------------------------
Mesh2DRenderer::Mesh2DRenderer( Device* dev ) : Dev( dev ) {}
Mesh2DRenderer::~Mesh2DRenderer() {}

bool Mesh2DRenderer::EnsureResources()
{
	if( !Dev ) return false;
	if( !Shaders[0] || !Shaders[1] ) {
		std::string err;
		Shaders[0] = ShaderProgram::FromBuiltin( Dev, "mesh2d", &err );
		if( Shaders[0] ) Shaders[1] = ShaderProgram::FromBuiltin( Dev, "mesh2d_mask", &err );
		if( !Shaders[0] || !Shaders[1] ) {
			LogF( LogLevel::Error, "Mesh2DRenderer: cannot create builtin shader: {}", err );
			Shaders[0].reset(); Shaders[1].reset();
			return false;
		}
	}
	if( !White ) {
		TextureDesc d;
		d.width = d.height = 1;
		d.format = TextureFormat::BGRA8;
		White = Dev->CreateTexture( d );
		const uint32_t white = 0xffffffffu;
		Dev->UploadTexture( White.get(), 0, 0, 0, 1, 1, &white, 4 );
	}
	return true;
}

//---------------------------------------------------------------------------
void* Mesh2DRenderer::CreateTexture( uint32_t width, uint32_t height, uint32_t flags )
{
	if( !Dev || !width || !height ) return nullptr;
	TextureDesc d;
	d.width = width; d.height = height;
	d.format = ( flags & KZGPU_MESH2D_TEXTURE_RGBA ) ? TextureFormat::RGBA8 : TextureFormat::BGRA8;
	if( flags & KZGPU_MESH2D_TEXTURE_MIPMAPS ) {
		uint32_t levels = 1;
		for( uint32_t s = width > height ? width : height; s > 1; s >>= 1 ) levels++;
		d.mipLevels = levels;
	}
	std::unique_ptr<Mesh2DTexture> t( new Mesh2DTexture() );
	t->Tex = Dev->CreateTexture( d );
	if( !t->Tex ) return nullptr;
	std::vector<uint32_t> zero( (size_t)width * height, 0 );
	Dev->UploadTexture( t->Tex.get(), 0, 0, 0, width, height, zero.data(), width * 4 );
	if( d.mipLevels > 1 ) Dev->GenerateMipmaps( t->Tex.get() );
	return t.release();
}

bool Mesh2DRenderer::UpdateTexture( void* texture, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
	const void* pixels, int32_t pitch, uint32_t pixelFormat )
{
	Mesh2DTexture* t = (Mesh2DTexture*)texture;
	if( !Dev || !t || !t->Tex || !pixels || !width || !height ) return false;
	if( (uint64_t)x + width > t->Tex->Width() || (uint64_t)y + height > t->Tex->Height() ) return false;
	const bool texRGBA = t->Tex->Format() == TextureFormat::RGBA8;
	const bool srcRGBA = pixelFormat == KZGPU_MESH2D_PIXEL_RGBA;
	if( texRGBA == srcRGBA ) {
		Dev->UploadTexture( t->Tex.get(), 0, x, y, width, height, pixels, (uint32_t)pitch );
	} else {
		// R と B を入れ替える
		std::vector<uint8_t> buf( (size_t)width * height * 4 );
		for( uint32_t row = 0; row < height; row++ ) {
			const uint8_t* s = (const uint8_t*)pixels + (ptrdiff_t)row * pitch;
			uint8_t* d = buf.data() + (size_t)row * width * 4;
			for( uint32_t i = 0; i < width; i++, s += 4, d += 4 ) {
				d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3];
			}
		}
		Dev->UploadTexture( t->Tex.get(), 0, x, y, width, height, buf.data(), width * 4 );
	}
	if( t->Tex->GetDesc().mipLevels > 1 ) Dev->GenerateMipmaps( t->Tex.get() );
	return true;
}

void Mesh2DRenderer::ReleaseTexture( void* texture )
{
	delete (Mesh2DTexture*)texture;
}

Texture* Mesh2DRenderer::TextureOf( void* texture )
{
	return texture ? ( (Mesh2DTexture*)texture )->Tex.get() : nullptr;
}

//---------------------------------------------------------------------------
bool Mesh2DRenderer::Draw( const DrawTarget& tg, const kzgpu_mesh2d_batch& b )
{
	Drawn = 0;
	if( !tg.target || !b.itemCount || !b.items ) return false;
	if( b.size < sizeof(kzgpu_mesh2d_batch) ) return false;
	if( b.itemSize < offsetof( kzgpu_mesh2d_item, clip ) + sizeof(float) * 4 ) return false;
	if( b.vertexCount && ( !b.positions || !b.texCoords ) ) return false;
	if( !EnsureResources() ) return false;

	auto itemAt = [&b]( uint32_t i ) {
		return (const kzgpu_mesh2d_item*)( (const uint8_t*)b.items + (size_t)i * b.itemSize );
	};
	const int32_t tw = (int32_t)tg.width, th = (int32_t)tg.height;

	// ステンシルを使うなら描画先にステンシルを付けたパスへ切り替える
	bool useStencil = false;
	for( uint32_t i = 0; i < b.itemCount; i++ ) {
		const kzgpu_mesh2d_item* it = itemAt( i );
		if( it->type == KZGPU_MESH2D_ITEM_CLEAR_STENCIL || it->stencil != KZGPU_MESH2D_STENCIL_NONE ) { useStencil = true; break; }
	}
	if( useStencil && !tg.depthStencil ) {
		LogF( LogLevel::Warn, "Mesh2DRenderer: batch uses stencil but the target has no depth-stencil; stencil items are skipped" );
		useStencil = false;
	}
	const bool haveStencil = useStencil;
	if( useStencil ) {
		Dev->BeginPass( tg.target, tg.depthStencil );
		Dev->SetViewport( { 0, 0, tw, th } );
	}

	// 頂点・インデックスを一時バッファへ
	Buffer* posBuf = nullptr; Buffer* uvBuf = nullptr; Buffer* colBuf = nullptr; Buffer* idxBuf = nullptr;
	uint32_t posOff = 0, uvOff = 0, colOff = 0, idxOff = 0;
	if( b.vertexCount ) {
		Dev->AllocTransient( false, b.positions, b.vertexCount * 8, &posBuf, &posOff );
		Dev->AllocTransient( false, b.texCoords, b.vertexCount * 8, &uvBuf, &uvOff );
		if( b.colors ) {
			Dev->AllocTransient( false, b.colors, b.vertexCount * 4, &colBuf, &colOff );
		} else {
			std::vector<uint32_t> white( b.vertexCount, 0xffffffffu );
			Dev->AllocTransient( false, white.data(), b.vertexCount * 4, &colBuf, &colOff );
		}
	}
	if( b.indexCount && b.indices )
		Dev->AllocTransient( true, b.indices, b.indexCount * 4, &idxBuf, &idxOff );

	// 行列: ホストの行列 * メッシュの行列
	const float bm[16] = {
		b.matrix[0], b.matrix[1], 0, 0,
		b.matrix[2], b.matrix[3], 0, 0,
		0, 0, 1, 0,
		b.matrix[4], b.matrix[5], 0, 1 };
	float model[16];
	MulMat4( model, tg.matrix, bm );
	const float size[2] = { (float)tg.width, (float)tg.height };
	const float threshold = b.maskThreshold > 0 ? b.maskThreshold : 64.0f / 255.0f;

	// ホストの矩形クリップ (描画先の座標)
	int32_t cl = 0, ct = 0, cr = (int32_t)tg.target->Width(), cb = (int32_t)tg.target->Height();
	if( tg.clip ) {
		cl = std::max( cl, tg.clipRect.x ); ct = std::max( ct, tg.clipRect.y );
		cr = std::min( cr, tg.clipRect.x + tg.clipRect.w ); cb = std::min( cb, tg.clipRect.y + tg.clipRect.h );
	}

	for( uint32_t i = 0; i < b.itemCount; i++ ) {
		const kzgpu_mesh2d_item& it = *itemAt( i );
		if( it.type == KZGPU_MESH2D_ITEM_CLEAR_STENCIL ) {
			if( !haveStencil ) continue;
			Dev->SetScissor( nullptr );   // ステンシルの塗りつぶしは scissor 無しのときだけ効く
			Dev->ClearStencil( (uint8_t)it.stencilRef );
			continue;
		}
		if( it.type != KZGPU_MESH2D_ITEM_DRAW || !it.indexCount || !idxBuf || !posBuf ) continue;
		if( (uint64_t)it.firstIndex + it.indexCount > b.indexCount ) continue;
		if( it.stencil != KZGPU_MESH2D_STENCIL_NONE && !haveStencil ) continue;

		// 切り抜き (メッシュの座標の矩形を描画先へ移した外接矩形と、ホストの矩形クリップの重なり)
		int32_t sl = cl, st = ct, sr = cr, sb = cb;
		if( it.flags & KZGPU_MESH2D_FLAG_CLIP ) {
			const float xs[2] = { it.clip[0], it.clip[2] }, ys[2] = { it.clip[1], it.clip[3] };
			float l = 1e30f, t = 1e30f, r = -1e30f, bt = -1e30f;
			for( int yi = 0; yi < 2; yi++ )
				for( int xi = 0; xi < 2; xi++ ) {
					const float x = model[0] * xs[xi] + model[4] * ys[yi] + model[12];
					const float y = model[1] * xs[xi] + model[5] * ys[yi] + model[13];
					l = std::min( l, x ); t = std::min( t, y ); r = std::max( r, x ); bt = std::max( bt, y );
				}
			sl = std::max( sl, (int32_t)std::floor( l ) ); st = std::max( st, (int32_t)std::floor( t ) );
			sr = std::min( sr, (int32_t)std::ceil( r ) ); sb = std::min( sb, (int32_t)std::ceil( bt ) );
		}
		if( sr <= sl || sb <= st ) continue;
		const Rect sc = { sl, st, sr - sl, sb - st };
		Dev->SetScissor( &sc );

		const bool mask = IsMaskShape( it.stencil );
		ShaderProgram* shader = Shaders[mask ? 1 : 0].get();
		shader->SetUniformFloats( "a_modelMat4", model, 16 );
		shader->SetUniformFloats( "a_size", size, 2 );
		if( mask ) {
			const bool muladd = ( it.flags & KZGPU_MESH2D_FLAG_ALPHA_MULADD ) != 0;
			const float ma[4] = { it.alphaMul, it.alphaAdd, muladd ? 1.0f : 0.0f, 0.0f };
			shader->SetUniformFloats( "a_alphaMulAdd", ma, 4 );
			shader->SetUniformFloats( "a_threshold", &threshold, 1 );
		} else {
			shader->SetUniformFloats( "a_opacity", &b.opacity, 1 );
			shader->SetUniformFloats( "a_filterColor", it.filterColor, 4 );
			const float modes[4] = { (float)it.filter, (float)it.post, it.colorScale, 0.0f };
			shader->SetUniformFloats( "a_modes", modes, 4 );
			const float screen[4] = { it.screenColor[0], it.screenColor[1], it.screenColor[2], 0.0f };
			shader->SetUniformFloats( "a_screenColor", screen, 4 );
		}

		DrawCall dc;
		shader->Apply( dc );
		const ShaderReflection& r = shader->Reflection();
		dc.textureCount = std::min<uint32_t>( r.samplerCount[1], MaxTextures );
		for( uint32_t s = 0; s < dc.textureCount; s++ ) dc.textures[s] = White.get();
		dc.state.cull = CullMode::None;
		if( mask ) {
			dc.state.blend = BlendState();
			dc.state.blend.writeMask = 0;
		} else {
			dc.state.blend = MakeMesh2DBlend( it.blend );
		}
		switch( it.stencil ) {
		case KZGPU_MESH2D_STENCIL_WRITE:
			dc.state.stencil.enable = true;
			dc.state.stencil.compare = CompareOp::Always;
			dc.state.stencil.pass = StencilOp::Replace;
			break;
		case KZGPU_MESH2D_STENCIL_INCREMENT:
			dc.state.stencil.enable = true;
			dc.state.stencil.compare = CompareOp::Equal;
			dc.state.stencil.pass = StencilOp::IncrementClamp;
			break;
		case KZGPU_MESH2D_STENCIL_DECREMENT:
			dc.state.stencil.enable = true;
			dc.state.stencil.compare = CompareOp::Equal;
			dc.state.stencil.pass = StencilOp::DecrementClamp;
			break;
		case KZGPU_MESH2D_STENCIL_TEST:
			dc.state.stencil.enable = true;
			dc.state.stencil.compare = CompareOp::Equal;
			dc.state.stencil.pass = StencilOp::Keep;
			dc.state.stencil.writeMask = 0;
			break;
		default:
			// マスクを使わない描画: ホストのステンシルクリップ中ならその判定のまま
			if( tg.stencilClipActive ) {
				dc.state.stencil.enable = true;
				dc.state.stencil.compare = CompareOp::Equal;
				dc.state.stencil.writeMask = 0;
				dc.stencilReference = tg.stencilClipRef;
			}
			break;
		}
		if( it.stencil != KZGPU_MESH2D_STENCIL_NONE ) dc.stencilReference = (uint8_t)it.stencilRef;

		if( it.texture ) {
			const ShaderReflection::Sampler* s = r.FindSampler( "s_tex0" );
			const Mesh2DTexture* t = (const Mesh2DTexture*)it.texture;
			if( s && s->stage == ShaderStage::Fragment && s->slot < dc.textureCount && t->Tex ) {
				dc.textures[s->slot] = t->Tex.get();
				SamplerDesc sd;
				if( t->Tex->GetDesc().mipLevels > 1 ) { sd.mipmaps = true; sd.mipFilter = Filter::Linear; }
				dc.samplers[s->slot] = sd;
			}
		}
		const ShaderReflection::Attribute* aPos = r.FindAttribute( "a_pos" );
		const ShaderReflection::Attribute* aUV = r.FindAttribute( "a_texCoord" );
		const ShaderReflection::Attribute* aCol = r.FindAttribute( "a_color" );
		uint32_t slots = 0;
		if( aPos ) { dc.state.attributes.push_back( { aPos->location, VertexFormat::Float2, 0, slots } ); dc.vertexBuffers[slots] = posBuf; dc.vertexOffsets[slots] = posOff; dc.state.strides[slots] = 8; slots++; }
		if( aUV ) { dc.state.attributes.push_back( { aUV->location, VertexFormat::Float2, 0, slots } ); dc.vertexBuffers[slots] = uvBuf; dc.vertexOffsets[slots] = uvOff; dc.state.strides[slots] = 8; slots++; }
		if( aCol ) { dc.state.attributes.push_back( { aCol->location, VertexFormat::UByte4Norm, 0, slots } ); dc.vertexBuffers[slots] = colBuf; dc.vertexOffsets[slots] = colOff; dc.state.strides[slots] = 4; slots++; }
		dc.state.vertexBufferCount = slots;
		dc.state.primitive = ( it.flags & KZGPU_MESH2D_FLAG_TRIANGLE_STRIP ) ? PrimitiveType::TriangleStrip : PrimitiveType::TriangleList;
		dc.indexBuffer = idxBuf;
		dc.indexType = IndexType::U32;
		dc.indexOffset = idxOff;
		dc.first = it.firstIndex;
		dc.count = it.indexCount;
		dc.vertexOffset = it.baseVertex;
		Dev->Draw( dc );
		Drawn++;
	}

	// 元の描画先の状態へ戻す
	if( useStencil ) {
		if( tg.restorePass ) tg.restorePass();
		else {
			Dev->BeginPass( tg.target, tg.stencilClipActive ? tg.depthStencil : nullptr );
			Dev->SetViewport( { 0, 0, tw, th } );
		}
	}
	if( tg.clip ) Dev->SetScissor( &tg.clipRect );
	else Dev->SetScissor( nullptr );
	return true;
}

} // namespace TVPGpu
