# kzgpu

吉里吉里Z の GPU モード (SDL_GPU) から切り出した、エンジン非依存の共通部。
吉里吉里Z・SDL3 ベースの他のスクリプトエンジンで同じ描画の土台を使うためのもの。

依存は **SDL3 だけ**。

## 中身

| | 内容 |
|---|---|
| `include/kzgpu/GpuDevice.h` | デバイス抽象 (`TVPGpu::Device` / Texture / Buffer / Program / DrawCall)。SDL_GPU の作法 (パイプライン事前確定・パス内描画・stage ごとの std140 ブロック・左上原点) に合わせた薄い層 |
| `include/kzgpu/GpuHost.h` | ホスト (エンジン) との連携口: ログ・続行不能エラー・ファイル読み書き・ユーザーのシェーダーパック・収集フォルダ (`HostHooks`)、デバイス生成の指定 (`DeviceCreateParams`) |
| `include/kzgpu/GpuShaderPack.h` | 変換済みシェーダーパック (`.kzgs`) の読み込み (ヘッダ単体) |
| `include/kzgpu/GpuShaderLibrary.h` | パックの登録と検索 (ソースのハッシュで引く)、組み込みシェーダーのソース、見つからないソースの収集 |
| `include/kzgpu/GpuShaderProgram.h` | シェーダープログラムの中核 (パックから引いた Program + stage ごとの uniform ブロック、`SetUniformFloats` / `SetUniformInts`) |
| `include/kzgpu/GpuMesh2D.h` + `kzgpu_mesh2d.h` | 2D メッシュの実行部 (`Mesh2DRenderer`) と描画先の口 (`DrawTarget`)。batch / item の構造体は純 C で、吉里吉里の `tTVPGpuMesh2DBatch` と同じ配置 |
| `include/kzgpu/kzgpu_host_api.h` + `GpuHostApi.h` | 外部描画部 (プラグイン) へ GPU を渡す純 C の関数表 (`kzgpu_host_api`) と、ホスト側でそれを組み立てる口 (`GetHostApi` / `SetCurrentTarget` / `SetHostMesh2D`)。吉里吉里の `TVPGpu*` (GpuPluginIntf.h) と同じ意味・同じ構造体の配置。SDL_GPU を持たないホスト (OpenGL ES など) は 2D メッシュの 4 関数だけを実装してよい (吉里吉里の OpenGL ES 版がそうしている。描画部は `getDevice` ではなく 4 関数の有無で判定する) |
| `src/GpuDeviceSDL.cpp` | SDL_GPU の実装 (Vulkan / D3D12 / Metal / 機種専用形式) |
| `shaders/` + `src/GpuBuiltinShaders*.inc` | 組み込みシェーダー (default / fill / transition / clip / effect / mesh2d)。SPIR-V / DXIL / MSL を生成済みで置いている |
| `tools/gpushaderc.py` | GLSL ES → `#version 450` → SPIR-V / DXIL / MSL / 機種専用形式 へのオフライン変換とパック作成 |

機種専用形式の組み込みパックと機種向けの設定は、このリポジトリには入れない (非公開の別リポジトリ)。

## 使い方

```cmake
# 先に SDL3 のターゲットを用意しておく
add_subdirectory(${KZGPU_DIR} kzgpu)
target_link_libraries(myengine PRIVATE kzgpu::kzgpu)
```

```cpp
TVPGpu::HostHooks hooks;
hooks.log = [](TVPGpu::LogLevel lv, const std::string& m) { /* エンジンのログへ */ };
hooks.fatal = [](const std::string& m) { throw MyEngineError(m); };  // 戻らない
TVPGpu::SetHostHooks(hooks);

TVPGpu::DeviceCreateParams p;
p.driver = "vulkan";            // 空なら SDL に任せる
TVPGpu::SetDeviceCreateParams(p);

TVPGpu::Device* dev = TVPGpu::Device::Get();
```

フックを登録しなければ SDL_Log / `std::runtime_error` / SDL の入出力で動く。

## 確かめ

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64    # 単体では SDL3 を FetchContent で取る
cmake --build build --config Release
build/tests/Release/kzgpu_selftest.exe vulkan
build/tests/Release/kzgpu_selftest.exe direct3d12
```

窓を開かずにデバイスを作り、組み込みの fill シェーダーで BGRA8 / RGBA8 のオフスクリーンへ描いて読み戻し、画素を見る。
Mesh2DRenderer はテクスチャ付き四角形の合成とステンシルのマスク (CLEAR → WRITE → TEST) を確かめる。
関数表は C で書いた描画部の見本 (`tests/plugin_c.c`) がホストの描画先へ描けることを確かめる。

## 吉里吉里Z からの変更点

切り出し元: 吉里吉里Z 本体 `common/visual/gpu/` と `sdl3/visual/GpuDeviceSDL.*` (core c747f090)。

- 本体への依存 (TVPLOG_* / TVPThrowExceptionMessage / TVPGetCommandLine / Storage / 文字コード変換) を `GpuHost.h` のフックへ置き換えた
  - `-gpudriver` → `DeviceCreateParams::driver`、`-gpushaderpack` → `HostHooks::userShaderPacks`、`-gpushadercollect` → `HostHooks::shaderCollectDir`
  - SDL_GPU のデバッグモードを `DeviceCreateParams::debug` で明示できるようにした (既定は従来どおり Debug ビルドのみ)
- `ShaderLibrary::AddPackFile(path)` を追加
- `TextureFormat::RGBA8` を追加 (R,G,B,A 並びの実テクスチャ。描画先・読み戻しにも使える)
- 2D メッシュの実行部を Canvas から切り離した (`DrawTarget` に行列・矩形クリップ・ステンシル・パスの戻し方を詰めて渡す)
  - `KZGPU_MESH2D_TEXTURE_RGBA` を追加 (RGBA の実テクスチャで持ち、RGBA の更新で並べ替えない)
- シェーダープログラムの中核 (`ShaderProgram`) を TJS のクラスから切り離した
- 外部描画部との契約を純 C の関数表 (`kzgpu_host_api`) にした。吉里吉里の `TVPGpuGetTextureInfo` (TJS の値を受ける) だけは入れていない
- 描画先をその都度ホストに問い合わせる `SetCurrentTargetProvider` を追加 (描画中の入れ子や行列・クリップがホスト側で頻繁に変わる吉里吉里の Canvas 向け)
- `HostHooks::configureDevice` を追加 (デバイスを作る直前に `DeviceCreateParams` を書き換える。フック登録時にまだ起動オプションを読めないホスト向け)
- 関数表の関数は例外を外へ出さない (ホストの Fatal が投げる例外も含めて受け止めてログに出す)

## 使っているエンジン

- 吉里吉里Z (2026-12-10〜): 本体の submodule `external/kzgpu` (場所は `KRKRZ_KZGPU_DIR` で変えられる)。GPU モード (`KRKRZ_CANVAS_GPU`) でそのソースを本体に直接組み込む。フックは本体の `GpuHostKrkrz.cpp`、tp_stub の `TVPGpu*` はこの関数表を呼ぶ包みで、表そのものも `TVPGpuGetHostApi()` で渡す
- ほかの SDL_GPU 系エンジン: `add_subdirectory` で組み込む

## ライセンス

MIT (`LICENSE`)。SDL3 (zlib) はビルド時に取得してリンクする (同梱しない)。シェーダーの変換 (`tools/gpushaderc.py`) は
Vulkan SDK の glslangValidator / spirv-cross を外部コマンドとして呼ぶだけで、同梱しない。
