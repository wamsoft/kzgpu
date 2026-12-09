//---------------------------------------------------------------------------
// kzgpu: ホスト (エンジン本体) との連携口
//
// 共通部はエンジン固有の機構 (ログ・例外・起動オプション・ファイル) を直接呼ばず、
// ここに登録されたフックを通す。何も登録しなければ SDL_Log / std::runtime_error /
// SDL の入出力で動く。
//
// - 吉里吉里Z: TVPLOG_* / TVPThrowExceptionMessage / Storage / -gpudriver 等で埋める
// - jsengine / novelengine: 各エンジンのログ・ファイル層で埋める
//---------------------------------------------------------------------------
#ifndef KZGPU_GpuHostH
#define KZGPU_GpuHostH

#include <cstdint>
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace TVPGpu {

enum class LogLevel : uint8_t { Debug, Info, Warn, Error };

//! 共有デバイス (Device::Get) を作るときの指定
struct DeviceCreateParams {
	std::string driver;   //!< SDL_GPU のドライバ名 ("vulkan" / "direct3d12" / "metal" ...)。空なら SDL に任せる
	int debug = -1;       //!< SDL_GPU のデバッグモード。-1 = ビルド既定 (Debug ビルドのみ有効)、0 / 1 で明示
};

struct HostHooks {
	//! ログ (UTF-8)
	std::function<void( LogLevel level, const std::string& message )> log;
	//! 続行できないエラー (UTF-8)。戻らない (例外を投げる等) 想定。戻ったときは std::runtime_error を投げる
	std::function<void( const std::string& message )> fatal;
	//! ファイルを丸ごと読む (ユーザーのシェーダーパック)。path はホストの名前空間 (吉里吉里ならストレージ名)
	std::function<bool( const std::string& path, std::vector<uint8_t>& out )> readFile;
	//! ファイルを書く (見つからなかったシェーダーの収集)。途中のフォルダの作成もホストが行う
	std::function<bool( const std::string& path, const void* data, size_t size )> writeFile;
	//! ShaderLibrary::LoadUserPacks で読むパックの一覧 (無ければ空)
	std::function<std::vector<std::string>()> userShaderPacks;
	//! 見つからなかったシェーダーのソースを書き出すフォルダ (末尾の / 付き。空なら書き出さない)
	std::function<std::string()> shaderCollectDir;
	//! 共有デバイスを作る直前に呼ぶ (SetDeviceCreateParams の値を渡すので、書き換えてよい)。
	//! 起動オプションをフック登録時にはまだ読めないホスト (吉里吉里Z) 向け
	std::function<void( DeviceCreateParams& params )> configureDevice;
};

//! フックを登録する (デバイス生成より前に 1 回)
void SetHostHooks( const HostHooks& hooks );
const HostHooks& GetHostHooks();

void SetDeviceCreateParams( const DeviceCreateParams& params );
const DeviceCreateParams& GetDeviceCreateParams();

//---------------------------------------------------------------------------
// 共通部の中から使う補助
//---------------------------------------------------------------------------
void Log( LogLevel level, const std::string& message );
[[noreturn]] void Fatal( const std::string& message );

namespace detail {
inline void FormatOne( std::ostringstream& os, const std::string& spec, uint64_t v, std::true_type )
{
	if( spec == ":016x" ) { char buf[32]; std::snprintf( buf, sizeof(buf), "%016llx", (unsigned long long)v ); os << buf; }
	else os << v;
}
template<class T> void FormatOne( std::ostringstream& os, const std::string&, const T& v, std::false_type ) { os << v; }
template<class T> void FormatArg( std::ostringstream& os, const std::string& spec, const T& v )
{
	if constexpr ( std::is_integral<T>::value && !std::is_same<T, bool>::value ) FormatOne( os, spec, (uint64_t)v, std::true_type() );
	else FormatOne( os, spec, v, std::false_type() );
}
inline void FormatRest( std::ostringstream& os, const char* fmt ) { os << fmt; }
template<class T, class... R> void FormatRest( std::ostringstream& os, const char* fmt, const T& v, const R&... rest )
{
	while( *fmt ) {
		if( *fmt == '{' ) {
			const char* end = fmt;
			while( *end && *end != '}' ) end++;
			if( !*end ) break;
			FormatArg( os, std::string( fmt + 1, end ), v );
			FormatRest( os, end + 1, rest... );
			return;
		}
		os << *fmt++;
	}
	os << fmt;
}
} // namespace detail

//! "{}" / "{:016x}" だけを解釈する小さな書式化 (吉里吉里の TVPLOG_* と同じ書き方で書けるように)
template<class... A> std::string Format( const char* fmt, const A&... args )
{
	std::ostringstream os;
	os << std::boolalpha;
	detail::FormatRest( os, fmt, args... );
	return os.str();
}
template<class... A> void LogF( LogLevel level, const char* fmt, const A&... args ) { Log( level, Format( fmt, args... ) ); }

} // namespace TVPGpu

#endif
