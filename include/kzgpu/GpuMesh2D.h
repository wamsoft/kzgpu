//---------------------------------------------------------------------------
// kzgpu: 2D メッシュの実行部
//
// kzgpu_mesh2d_batch (純 C の構造体) を、ホストが示す描画先 (DrawTarget) へ描く。
// 吉里吉里Z の tTJSNI_GpuCanvas::DrawMesh2D から Canvas への依存を外したもの。
//
// 呼び方:
//   - Draw は描画先 (DrawTarget::target) のパスが開いている状態で呼ぶ
//     (ホストが Device::BeginPass( target, ステンシルクリップ中ならそのステンシル ) 済み)。
//   - ステンシルを使う batch では、実行部が DrawTarget::depthStencil 付きのパスへ切り替え、
//     終わったら DrawTarget::restorePass (無ければ同じ描画先のパス) へ戻す。
//---------------------------------------------------------------------------
#ifndef KZGPU_GpuMesh2DH
#define KZGPU_GpuMesh2DH

#include "GpuDevice.h"
#include "GpuShaderProgram.h"
#include "kzgpu_mesh2d.h"
#include <functional>
#include <memory>

namespace TVPGpu {

struct DrawTarget {
	Texture* target = nullptr;            //!< 描画先
	uint32_t width = 0, height = 0;       //!< 論理の大きさ (正射影の基準)
	float matrix[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };   //!< ホスト側の行列 (列ごと)。メッシュの行列はこの右に掛ける
	bool clip = false;                    //!< 矩形クリップ
	Rect clipRect = { 0, 0, 0, 0 };       //!< 描画先の座標
	Texture* depthStencil = nullptr;      //!< ステンシル (D32F_S8)。無ければステンシルを使う項目は描かない
	bool stencilClipActive = false;       //!< ホストのステンシルクリップ中 (マスクを使わない描画も stencilClipRef と同じところだけ)
	uint8_t stencilClipRef = 1;
	std::function<void()> restorePass;    //!< ステンシル用のパスから戻すとき (無ければ target のパスを開き直す)

	//! 2D アフィン (x' = m0*x + m2*y + m4, y' = m1*x + m3*y + m5) を matrix に入れる
	void SetAffine( const float m[6] );
};

class Mesh2DRenderer {
public:
	explicit Mesh2DRenderer( Device* dev );
	~Mesh2DRenderer();

	//! テクスチャ (KZGPU_MESH2D_TEXTURE_*)。透明な黒で初期化する。失敗は nullptr
	void* CreateTexture( uint32_t width, uint32_t height, uint32_t flags );
	//! 部分更新 (KZGPU_MESH2D_PIXEL_*)
	bool UpdateTexture( void* texture, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
		const void* pixels, int32_t pitch, uint32_t pixelFormat );
	void ReleaseTexture( void* texture );
	//! テクスチャの実体 (ホストが他の描画に使うとき)
	static Texture* TextureOf( void* texture );

	//! batch を描く。描画先が無い・batch が壊れているときは false
	bool Draw( const DrawTarget& target, const kzgpu_mesh2d_batch& batch );

	//! 直近の Draw で描いた項目の数
	uint32_t LastDrawn() const { return Drawn; }

private:
	Device* Dev;
	std::unique_ptr<ShaderProgram> Shaders[2];   // 0 = mesh2d, 1 = mesh2d_mask
	std::unique_ptr<Texture> White;
	uint32_t Drawn = 0;
	bool EnsureResources();
};

} // namespace TVPGpu

#endif
