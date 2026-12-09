//---------------------------------------------------------------------------
// kzgpu: ホスト連携口の既定実装
//---------------------------------------------------------------------------
#include "GpuHost.h"

#include <SDL3/SDL.h>
#include <stdexcept>

namespace TVPGpu {

static HostHooks Hooks;
static DeviceCreateParams CreateParams;

void SetHostHooks( const HostHooks& hooks ) { Hooks = hooks; }
const HostHooks& GetHostHooks() { return Hooks; }

void SetDeviceCreateParams( const DeviceCreateParams& params ) { CreateParams = params; }
const DeviceCreateParams& GetDeviceCreateParams() { return CreateParams; }

void Log( LogLevel level, const std::string& message )
{
	if( Hooks.log ) { Hooks.log( level, message ); return; }
	switch( level ) {
	case LogLevel::Debug: SDL_LogDebug( SDL_LOG_CATEGORY_RENDER, "%s", message.c_str() ); break;
	case LogLevel::Info:  SDL_LogInfo( SDL_LOG_CATEGORY_RENDER, "%s", message.c_str() ); break;
	case LogLevel::Warn:  SDL_LogWarn( SDL_LOG_CATEGORY_RENDER, "%s", message.c_str() ); break;
	case LogLevel::Error: SDL_LogError( SDL_LOG_CATEGORY_RENDER, "%s", message.c_str() ); break;
	}
}

void Fatal( const std::string& message )
{
	if( Hooks.fatal ) Hooks.fatal( message );
	// フックが戻った (または未登録)
	throw std::runtime_error( message );
}

} // namespace TVPGpu
