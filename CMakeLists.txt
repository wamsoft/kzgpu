#---------------------------------------------------------------------------
# kzgpu: 吉里吉里Z 由来の SDL_GPU 共通部 (デバイス抽象 / シェーダーパック / 組み込みシェーダー)
#
# 使う側 (エンジン) で SDL3 のターゲット (SDL3::SDL3 / SDL3::SDL3-static / SDL3-shared / SDL3-static)
# を先に用意してから add_subdirectory する。単体で試すときは KZGPU_FETCH_SDL3=ON で SDL3 を取りに行く。
#---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.22)
project(kzgpu CXX C)

option(KZGPU_BUILD_TESTS "kzgpu の単体の見本・確かめをビルドする" ${PROJECT_IS_TOP_LEVEL})
option(KZGPU_FETCH_SDL3 "SDL3 のターゲットが無ければ FetchContent で取る" ${PROJECT_IS_TOP_LEVEL})
set(KZGPU_SDL3_TAG "release-3.4.0" CACHE STRING "KZGPU_FETCH_SDL3 で取る SDL3 の版")

if (PROJECT_IS_TOP_LEVEL)
	set(CMAKE_CXX_STANDARD 17)
	set(CMAKE_CXX_STANDARD_REQUIRED ON)
	add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
endif ()

# SDL3 のターゲットを決める
set(_KZGPU_SDL3 "")
foreach (_t SDL3::SDL3 SDL3::SDL3-static SDL3::SDL3-shared SDL3-static SDL3-shared)
	if (TARGET ${_t})
		set(_KZGPU_SDL3 ${_t})
		break()
	endif ()
endforeach ()
if (NOT _KZGPU_SDL3)
	find_package(SDL3 CONFIG QUIET)
	if (TARGET SDL3::SDL3)
		set(_KZGPU_SDL3 SDL3::SDL3)
	elseif (KZGPU_FETCH_SDL3)
		include(FetchContent)
		FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG ${KZGPU_SDL3_TAG})
		set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
		FetchContent_MakeAvailable(SDL3)
		set(_KZGPU_SDL3 SDL3::SDL3)
	else ()
		message(FATAL_ERROR "kzgpu: SDL3 のターゲットがありません (先に SDL3 を用意するか KZGPU_FETCH_SDL3=ON)")
	endif ()
endif ()

add_library(kzgpu STATIC
	src/GpuHost.cpp
	src/GpuDevice.cpp
	src/GpuDeviceSDL.cpp
	src/GpuShaderLibrary.cpp
	src/GpuShaderProgram.cpp
	src/GpuMesh2D.cpp
	src/GpuHostApi.cpp
)
add_library(kzgpu::kzgpu ALIAS kzgpu)
target_include_directories(kzgpu
	PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include/kzgpu
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(kzgpu PUBLIC cxx_std_17)
target_link_libraries(kzgpu PUBLIC ${_KZGPU_SDL3})
if (MSVC)
	target_compile_options(kzgpu PRIVATE /utf-8 /bigobj)
endif ()

if (KZGPU_BUILD_TESTS)
	add_subdirectory(tests)
endif ()
