add_executable(kzgpu_selftest selftest.cpp plugin_c.c)
target_link_libraries(kzgpu_selftest PRIVATE kzgpu::kzgpu)
if (MSVC)
	target_compile_options(kzgpu_selftest PRIVATE /utf-8)
endif ()
# SDL3 が共有ライブラリなら exe の隣へ置く
if (TARGET SDL3::SDL3-shared)
	add_custom_command(TARGET kzgpu_selftest POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3-shared> $<TARGET_FILE_DIR:kzgpu_selftest>)
endif ()
