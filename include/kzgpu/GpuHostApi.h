//---------------------------------------------------------------------------
// 外部描画部へ渡す関数表 (kzgpu_host_api) をホスト側で組み立てる
//
// ホストは
//   1. SetHostMesh2D でテクスチャ作成・描画に使う Mesh2DRenderer を渡す (省略時は内部で作る)
//   2. 描画中は SetCurrentTarget で描画先を知らせ、終わったら ClearCurrentTarget
//   3. GetHostApi() の表を描画部へ渡す
// beforeDraw は描画部が描く前・コマンドバッファを借りる前に呼ばれる。ホストが自分の描画を
// まとめて積んでいるなら、ここで送り出す (描く順番を守るため)。
//---------------------------------------------------------------------------
#ifndef GpuHostApiH
#define GpuHostApiH

#include "kzgpu_host_api.h"
#include "GpuMesh2D.h"
#include <functional>

namespace TVPGpu {

//! 関数表 (中身はプロセスで 1 つ。ホストの状態はこのあとの Set* で決まる)
const kzgpu_host_api* GetHostApi();

//! テクスチャ作成・描画に使う Mesh2DRenderer (所有はホスト)。nullptr で内部のものに戻す
void SetHostMesh2D( Mesh2DRenderer* mesh );

//! いま描画中の描画先。target はコピーして持つ
void SetCurrentTarget( const DrawTarget& target, std::function<void()> beforeDraw = nullptr );
void ClearCurrentTarget();

//! 描画先をその都度ホストに問い合わせる (SetCurrentTarget が無いときに使う)。
//! 描画中の入れ子や行列・クリップがホスト側で頻繁に変わる場合 (吉里吉里Z の Canvas) 向け。
//! provider は描画中なら target を埋めて true、描画中でなければ false を返す。nullptr で外す
void SetCurrentTargetProvider( std::function<bool( DrawTarget& target )> provider, std::function<void()> beforeDraw = nullptr );

//! 内部の状態を捨てる (Device::Shutdown の前に呼ぶ)
void ResetHostApi();

} // namespace TVPGpu

#endif
