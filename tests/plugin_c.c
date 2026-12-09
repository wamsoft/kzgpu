/*---------------------------------------------------------------------------
 * 外部描画部 (プラグイン) の見本: kzgpu_host_api.h だけを見て C で書く
 *
 * ホストの描画先へ、2x1 のテクスチャ (左 = 黄、右 = 透明) を貼った四角形を描く。
 * C++ の型に触れないこと・C でコンパイルできることの確かめを兼ねる。
 *-------------------------------------------------------------------------*/
#include "kzgpu_host_api.h"
#include <stddef.h>
#include <string.h>

/* 成功なら 0 以外。x0..x1 に描く (描画先の座標) */
int kzgpu_test_plugin_draw(const kzgpu_host_api *api, float x0, float y0, float x1, float y1)
{
	kzgpu_texture_info info;
	void *tex;
	static const unsigned char pix[8] = { 255, 255, 0, 255,   0, 0, 0, 0 };
	float pos[8], uv[8];
	static const uint32_t idx[6] = { 0, 1, 2, 2, 1, 3 };
	kzgpu_mesh2d_item item;
	kzgpu_mesh2d_batch b;
	int ok;

	if (!api || api->size < sizeof(kzgpu_host_api) || api->version < 1) return 0;
	if (!api->getDevice()) return 0;
	if (!api->getShaderFormats()) return 0;

	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	if (!api->getCurrentTarget(&info) || !info.texture || !info.width) return 0;

	tex = api->createMesh2DTexture(2, 1, KZGPU_MESH2D_TEXTURE_RGBA);
	if (!tex) return 0;
	if (!api->updateMesh2DTexture(tex, 0, 0, 2, 1, pix, 8, KZGPU_MESH2D_PIXEL_RGBA)) {
		api->releaseMesh2DTexture(tex);
		return 0;
	}

	pos[0] = x0; pos[1] = y0; pos[2] = x1; pos[3] = y0; pos[4] = x0; pos[5] = y1; pos[6] = x1; pos[7] = y1;
	uv[0] = 0; uv[1] = 0.5f; uv[2] = 1; uv[3] = 0.5f; uv[4] = 0; uv[5] = 0.5f; uv[6] = 1; uv[7] = 0.5f;

	memset(&item, 0, sizeof(item));
	item.type = KZGPU_MESH2D_ITEM_DRAW;
	item.texture = tex;
	item.blend = KZGPU_MESH2D_BLEND_PREMULTIPLIED;
	item.colorScale = 1.0f;
	item.indexCount = 6;

	memset(&b, 0, sizeof(b));
	b.size = sizeof(b);
	b.itemSize = sizeof(item);
	b.matrix[0] = 1; b.matrix[3] = 1;
	b.opacity = 1.0f;
	b.positions = pos; b.texCoords = uv; b.colors = NULL; b.vertexCount = 4;
	b.indices = idx; b.indexCount = 6;
	b.items = &item; b.itemCount = 1;

	ok = api->drawMesh2D(&b);

	/* コマンドバッファの貸し借り (ここでは何も積まずに返す) */
	if (ok) ok = api->beginExternal() != NULL;
	api->endExternal();

	api->releaseMesh2DTexture(tex);
	api->log(KZGPU_LOG_INFO, "plugin_c: drew a quad");
	return ok;
}
