# The player: the title's picture, the emulator's menu and the app's pages on the screen, and the title's sound. Paths begin at the repository.
if (NOT KYTYLINK_PLAYER)
	return()
endif()
include(cmake/pyrowave.cmake)
include(cmake/imgui.cmake)
include(cmake/sdl3.cmake)

# ImGui's own renderer, as it comes.
add_library(imgui_vulkan STATIC EXCLUDE_FROM_ALL "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp")
target_link_libraries(imgui_vulkan PUBLIC imgui volk)
target_compile_definitions(imgui_vulkan PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK)
target_compile_options(imgui_vulkan PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>)

add_library(kytylink_player STATIC
	app/player/fit.cpp app/player/fit.h
	app/player/fullscreenKeys.cpp
	app/player/gpu.cpp app/player/gpu.h
	app/player/gpuMemory.cpp app/player/gpuMemory.h
	app/player/layer.cpp app/player/layer.h
	app/player/menuPicture.cpp app/player/menuPicture.h
	app/player/pagesDrawing.cpp app/player/pagesDrawing.h
	app/player/pictureDecoder.cpp app/player/pictureDecoder.h
	app/player/player.h
	app/player/screenVulkan.cpp
	app/player/soundOut.cpp
	app/player/soundStore.cpp app/player/soundStore.h
	app/player/swapchain.cpp app/player/swapchain.h)
target_link_libraries(kytylink_player PUBLIC kytylink_app_parts PRIVATE imgui_vulkan pyrowave_c SDL3::SDL3-static)
# (Vulkan's structures are begun with their type, and the rest is meant to be nothing.)
target_compile_options(kytylink_player PRIVATE
	$<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-Wno-missing-field-initializers;-fno-exceptions;-fno-rtti>)

if (PROJECT_IS_TOP_LEVEL)
	# Coded pictures that move, for the tests and for a host that is made up.
	add_library(made_up_video STATIC tests/made-up-video.cpp tests/made-up-video.h tests/made-up-parts.h)
	target_include_directories(made_up_video PUBLIC tests)
	target_link_libraries(made_up_video PUBLIC kytylink_app_parts PRIVATE pyrowave_c)
	# Without a graphics card: sums and sound. SDL's drivers that show and play nothing.
	add_executable(player_tests tests/player-tests.cpp)
	target_link_libraries(player_tests PRIVATE kytylink_player SDL3::SDL3-static)
	# With one, into memory and into a window that is not shown. Nothing to test with: skipped.
	add_executable(screen_tests tests/screen-tests.cpp)
	target_link_libraries(screen_tests PRIVATE kytylink_player made_up_video imgui roboto SDL3::SDL3-static)
	# How long it takes: screen_bench [pictures]
	add_executable(screen_bench tests/screen-bench.cpp)
	target_link_libraries(screen_bench PRIVATE kytylink_player made_up_video SDL3::SDL3-static)
	foreach (program made_up_video player_tests screen_tests screen_bench)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
	endforeach()
	add_test(NAME player_tests COMMAND player_tests)
	add_test(NAME screen_tests COMMAND screen_tests)
	set_tests_properties(screen_tests PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK graphics)
endif()
