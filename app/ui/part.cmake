# The app's pages: events in, triangles out, and nothing of windows, headsets or graphics interfaces. Paths begin at the repository.
include(cmake/imgui.cmake)
include(cmake/sdl3.cmake)
include(app/icon/icon.cmake)
add_library(kytylink_ui STATIC
	app/ui/backdrop.cpp app/ui/backdrop.h
	app/ui/data.h
	app/ui/drawing.cpp
	app/ui/element.h
	app/ui/events.h
	app/ui/focus.cpp app/ui/focus.h
	app/ui/installPage.cpp app/ui/installPage.h
	app/ui/layout.cpp
	app/ui/look.h
	app/ui/pages.cpp app/ui/pages.h
	app/ui/painter.cpp app/ui/painter.h
	app/ui/pictures.cpp app/ui/pictures.h
	app/ui/ray.cpp app/ui/ray.h
	app/ui/sizes.h
	app/ui/texts.cpp app/ui/texts.h
	app/ui/texture.cpp app/ui/texture.h)
target_include_directories(kytylink_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(kytylink_ui PUBLIC imgui kytylink_app_parts PRIVATE roboto)
# What a window gives them. By itself, because a headset's face has no use for it.
add_library(kytylink_ui_sdl STATIC app/ui/sdlEvents.cpp app/ui/sdlEvents.h)
target_link_libraries(kytylink_ui_sdl PUBLIC kytylink_ui kytylink_pad_for_title SDL3::SDL3-static)
foreach (library kytylink_ui kytylink_ui_sdl)
	target_compile_options(${library} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-fno-exceptions;-fno-rtti>)
endforeach()

if (PROJECT_IS_TOP_LEVEL)
	add_library(ui_test_parts STATIC tests/ui-made-up-data.cpp tests/ui-made-up-data.h tests/ui-no-windows.h tests/ui-raster.cpp tests/ui-raster.h)
	target_link_libraries(ui_test_parts PUBLIC kytylink_ui)
	target_compile_definitions(ui_test_parts PUBLIC KYTYLINK_VERSION="${PROJECT_VERSION}")
	add_executable(ui_tests tests/ui-tests.cpp tests/some-of-them.h)
	target_link_libraries(ui_tests PRIVATE ui_test_parts)
	target_compile_definitions(ui_tests PRIVATE "PRIVACY_FILE=\"${CMAKE_CURRENT_SOURCE_DIR}/PRIVACY.md\"")
	add_executable(ui_sdl_tests tests/ui-sdl-tests.cpp)
	target_link_libraries(ui_sdl_tests PRIVATE kytylink_ui_sdl ui_test_parts)
	target_compile_definitions(ui_sdl_tests PRIVATE "ICON_DIR=\"${KYTYLINK_ICON_DIR}\"")
	kytylink_icon(ui_sdl_tests)
	# Every page as a PNG, drawn by the processor: ui_pictures <folder>
	add_executable(ui_pictures tests/ui-pictures.cpp)
	target_link_libraries(ui_pictures PRIVATE ui_test_parts SDL3::SDL3-static)
	foreach (program ui_test_parts ui_tests ui_sdl_tests ui_pictures)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
	endforeach()
	kytylink_test_in_parts(ui_tests 4)
	add_test(NAME ui_sdl_tests COMMAND ui_sdl_tests)
endif()
