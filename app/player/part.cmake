# The player: the title's picture, the emulator's menu and the app's pages on the screen, and the title's sound. Paths begin at the repository.
if (NOT KYTYLINK_PLAYER)
	return()
endif()
include(cmake/pyrowave.cmake)
include(cmake/imgui.cmake)
include(cmake/sdl3.cmake)
include(cmake/bytes.cmake)

# ImGui's own renderer, as it comes.
add_library(imgui_vulkan STATIC EXCLUDE_FROM_ALL "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp")
target_link_libraries(imgui_vulkan PUBLIC imgui volk)
target_compile_definitions(imgui_vulkan PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK)
target_compile_options(imgui_vulkan PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>)

add_library(kytylink_player STATIC
	app/player/decoderChoice.cpp app/player/decoderChoice.h
	app/player/fit.cpp app/player/fit.h
	app/player/fullscreenKeys.cpp
	app/player/gpu.cpp app/player/gpu.h
	app/player/gpuMemory.cpp app/player/gpuMemory.h
	app/player/hdrScreen.cpp app/player/hdrScreen.h
	app/player/knownPicture.cpp app/player/knownPicture.h
	app/player/layer.cpp app/player/layer.h
	app/player/loudspeakers.h
	app/player/menuPicture.cpp app/player/menuPicture.h
	app/player/pagesDrawing.cpp app/player/pagesDrawing.h
	app/player/pictureDecoder.cpp app/player/pictureDecoder.h
	app/player/player.h
	app/player/screenVulkan.cpp
	app/player/soundOut.cpp
	app/player/soundStore.cpp app/player/soundStore.h
	app/player/swapchain.cpp app/player/swapchain.h)
kytylink_bytes(kytylink_player "${CMAKE_CURRENT_SOURCE_DIR}/app/player/knownPicture.bits" KNOWN_PICTURE)
kytylink_bytes(kytylink_player "${CMAKE_CURRENT_SOURCE_DIR}/app/player/knownPictureFull.bits" KNOWN_PICTURE_FULL)
target_link_libraries(kytylink_player PUBLIC kytylink_app_parts kytylink_report PRIVATE imgui_vulkan pyrowave_c SDL3::SDL3-static)
# (Vulkan's structures are begun with their type, and the rest is meant to be nothing.)
target_compile_options(kytylink_player PRIVATE
	$<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-Wno-missing-field-initializers;-fno-exceptions;-fno-rtti>)

if (PROJECT_IS_TOP_LEVEL)
	# Coded pictures that move, for the tests and for a host that is made up.
	add_library(made_up_video STATIC tests/made-up-video.cpp tests/made-up-video.h tests/made-up-parts.h tests/processor-coder.cpp tests/processor-coder.h)
	target_include_directories(made_up_video PUBLIC tests)
	target_link_libraries(made_up_video PUBLIC kytylink_app_parts PRIVATE pyrowave_c)
	# Without a graphics card: sums and sound. SDL's drivers that show and play nothing.
	add_executable(player_tests tests/player-tests.cpp)
	target_link_libraries(player_tests PRIVATE kytylink_player volk SDL3::SDL3-static)
	# Sound in 5.1 and 7.1 from a title to the sound card, with both ends of the session.
	add_executable(surround_tests tests/surround-tests.cpp tests/relay.h)
	target_link_libraries(surround_tests PRIVATE kytylink_player kytylink_app_session SDL3::SDL3-static)
	target_compile_options(surround_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
	add_test(NAME surround_tests COMMAND surround_tests)
	# With one, into memory and into a window that is not shown. Nothing to test with: skipped.
	add_executable(screen_tests tests/screen-tests.cpp tests/by-fragment.h tests/own-name.h)
	target_link_libraries(screen_tests PRIVATE kytylink_player pyrowave_c made_up_video imgui roboto SDL3::SDL3-static)
	# How long it takes: screen_bench [pictures [fragment]]
	add_executable(screen_bench tests/screen-bench.cpp tests/by-fragment.h tests/own-name.h)
	target_link_libraries(screen_bench PRIVATE kytylink_player pyrowave_c made_up_video SDL3::SDL3-static)
	# What full colour needs beside half colour: full_colour [folder for pictures]
	add_executable(full_colour tests/full-colour.cpp)
	target_link_libraries(full_colour PRIVATE ui_test_parts made_up_video pyrowave_c roboto SDL3::SDL3-static)
	# Makes knownPicture.bits and knownPictureFull.bits, when another picture is wanted.
	add_executable(known_picture EXCLUDE_FROM_ALL tests/known-picture.cpp)
	target_link_libraries(known_picture PRIVATE kytylink_player pyrowave_c)
	add_executable(decoder_tests tests/decoder-tests.cpp tests/own-name.h tests/pads-check.h)
	target_link_libraries(decoder_tests PRIVATE kytylink_player pyrowave_c)
	# How large the blocks of FKAT have to be: fkat_sizes code|read FILE, and fkat_sizes check
	add_executable(fkat_sizes tests/fkat-sizes.cpp)
	target_link_libraries(fkat_sizes PRIVATE made_up_video pyrowave_c)
	add_executable(fkat_screen_tests tests/fkat-screen-tests.cpp)
	kytylink_bytes(fkat_screen_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/fkat-pictures.bits" FKAT_PICTURES)
	target_link_libraries(fkat_screen_tests PRIVATE kytylink_player)
	foreach (program made_up_video player_tests screen_tests screen_bench full_colour known_picture decoder_tests fkat_sizes fkat_screen_tests)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
	endforeach()
	add_test(NAME player_tests COMMAND player_tests)
	add_test(NAME screen_tests COMMAND screen_tests)
	add_test(NAME decoder_tests COMMAND decoder_tests)
	add_test(NAME fkat_screen_tests COMMAND fkat_screen_tests)
	add_test(NAME fkat_sizes COMMAND fkat_sizes check) # what a coder with few bytes leaves of the marks: none is read wrong, and no whole picture is torn
	set_tests_properties(screen_tests decoder_tests fkat_screen_tests fkat_sizes PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK graphics)
endif()
