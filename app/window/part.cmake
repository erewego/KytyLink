# The program: the window or the headset, and in it all the other parts. Without the player there is none.
if (NOT TARGET kytylink_player)
	return()
endif()
add_library(kytylink_window STATIC
	app/window/appUpdate.cpp
	app/window/appWindow.cpp app/window/appWindow.h
	app/window/gamescopeFocus.cpp app/window/gamescopeFocus.h
	app/window/log.cpp app/window/log.h
	app/window/options.cpp app/window/options.h
	app/window/pagesData.cpp app/window/pagesData.h
	app/window/panelSwitch.cpp app/window/panelSwitch.h
	app/window/pictureSign.h
	app/window/selfCheck.cpp app/window/selfCheck.h
	app/window/settingsFile.cpp app/window/settingsFile.h
	app/window/steamVrMenu.cpp app/window/steamVrMenu.h
	app/window/windowFeed.cpp app/window/windowFeed.h
	app/window/windowPlace.cpp app/window/windowPlace.h
	app/window/windowPointer.cpp app/window/windowPointer.h)
target_link_libraries(kytylink_window PUBLIC kytylink_app_library kytylink_app_session kytylink_player kytylink_headset kytylink_pads kytylink_ui_sdl kytylink_report kytylink_steam kytylink_system kytylink_update)
target_compile_definitions(kytylink_window PRIVATE KYTYLINK_VERSION="${PROJECT_VERSION}")
if (CMAKE_SYSTEM_NAME STREQUAL Linux)
	include(CheckIncludeFileCXX)
	check_include_file_cxx(xcb/xcb.h KYTYLINK_HAS_XCB) # it comes with X11's headers; a build for Wayland alone may have none
	target_sources(kytylink_window PRIVATE $<IF:$<BOOL:${KYTYLINK_HAS_XCB}>,app/window/gamescopeRoot.cpp,app/window/gamescopeNowhere.cpp> app/window/installWindow.cpp app/window/installWindow.h)
else()
	target_sources(kytylink_window PRIVATE app/window/gamescopeNowhere.cpp)
endif()
if (NOT WIN32 AND NOT ANDROID) # Windows takes the one that is in the program's file (app/icon/icon.cmake)
	include(cmake/bytes.cmake)
	kytylink_bytes(kytylink_window "${CMAKE_CURRENT_SOURCE_DIR}/app/icon/kytylink-128.png" WINDOW_ICON)
	kytylink_bytes(kytylink_window "${CMAKE_CURRENT_SOURCE_DIR}/app/icon/kytylink-256.png" WINDOW_ICON_LARGE)
	target_compile_definitions(kytylink_window PRIVATE KYTYLINK_SETS_ICON)
endif()
if (ANDROID)
	# There the program is a library that SDL's activity loads (packages/quest).
	add_library(kytylink SHARED app/main.cpp)
	set_target_properties(kytylink PROPERTIES OUTPUT_NAME main)
	target_link_options(kytylink PRIVATE -Wl,--no-undefined -Wl,-z,max-page-size=16384 -u JNI_OnLoad "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/packages/quest/exports.map")
else()
	add_executable(kytylink WIN32 app/main.cpp) # (WIN32: no console window beside it.)
	if (WIN32)
		configure_file(app/window/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)
		target_sources(kytylink PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
	endif()
endif()
target_link_libraries(kytylink PRIVATE kytylink_window)
kytylink_icon(kytylink)
foreach (target kytylink_window kytylink)
	target_compile_options(${target} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-Wno-missing-field-initializers;-fno-exceptions;-fno-rtti>)
endforeach()

# What is handed on: the program, PyroWave's library, and the notices of all who have a part in it. On Windows in one folder, on Linux as the system has it.
set(KYTYLINK_NOTICES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_SOURCE_DIR}/THIRD-PARTY.md" "${CMAKE_CURRENT_SOURCE_DIR}/app/ui/Roboto-LICENSE.txt")
add_custom_command(TARGET kytylink POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${KYTYLINK_NOTICES} "$<TARGET_FILE_DIR:kytylink>" VERBATIM)
if (WIN32)
	install(TARGETS kytylink pyrowave-shared RUNTIME DESTINATION . COMPONENT kytylink)
	install(FILES ${KYTYLINK_NOTICES} DESTINATION . COMPONENT kytylink)
else()
	include(GNUInstallDirs)
	set_target_properties(kytylink PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}/kytylink")
	install(TARGETS kytylink RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT kytylink)
	install(TARGETS pyrowave-shared LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/kytylink" NAMELINK_SKIP COMPONENT kytylink)
	install(FILES ${KYTYLINK_NOTICES} DESTINATION "${CMAKE_INSTALL_DOCDIR}" COMPONENT kytylink)
endif()

if (PROJECT_IS_TOP_LEVEL)
	# All of it, hidden, against a host in the same program or in another one.
	add_executable(window_tests tests/window-tests.cpp tests/made-up-parts.h tests/made-up-releases.h tests/made-up-title.h tests/own-name.h tests/pads-check.h tests/relay.h)
	target_link_libraries(window_tests PRIVATE kytylink_window made_up_headset made_up_video sodium)
	# A bad network between two programs on one machine.
	add_executable(bad_network tests/bad-network.cpp tests/relay.h)
	target_link_libraries(bad_network PRIVATE kytylink_transport Threads::Threads)
	foreach (program window_tests bad_network)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
	endforeach()
	add_test(NAME window_tests COMMAND window_tests)
	if (CMAKE_SYSTEM_NAME STREQUAL Linux) # where nothing has a screen: SDL makes windows there that nobody sees
		add_test(NAME window_opens_tests COMMAND window_tests opens)
		set_tests_properties(window_opens_tests PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=offscreen SKIP_RETURN_CODE 77 RESOURCE_LOCK graphics)
	endif()
	# The packages for headsets begin with a bitrate of their own: what their build scripts say is built here once more, and looked at.
	foreach (package frame quest)
		set(script "${CMAKE_CURRENT_SOURCE_DIR}/packages/${package}/build.sh")
		set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${script}")
		file(STRINGS "${script}" said REGEX "^[^#]*-DKYTYLINK_USUAL_MBIT=[0-9]+")
		if (NOT said MATCHES "-DKYTYLINK_USUAL_MBIT=([0-9]+)")
			set(CMAKE_MATCH_1 ${KYTYLINK_USUAL_MBIT}) # it has lost it, and gets what all others get
		endif()
		add_executable(${package}_bitrate_tests tests/bitrate-tests.cpp app/window/settingsFile.cpp)
		target_link_libraries(${package}_bitrate_tests PRIVATE kytylink_transport)
		target_compile_definitions(${package}_bitrate_tests PRIVATE KYTYLINK_USUAL_MBIT=${CMAKE_MATCH_1})
		target_compile_options(${package}_bitrate_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
		add_test(NAME ${package}_bitrate_tests COMMAND ${package}_bitrate_tests)
	endforeach()
	# The file that a Steam Frame is given, from its download to Steam's entry: a made-up home, and a server on this machine.
	find_package(Python3 COMPONENTS Interpreter)
	if (CMAKE_SYSTEM_NAME STREQUAL Linux AND Python3_FOUND)
		foreach (part RANGE 1 4)
			add_test(NAME install_file_tests_${part} COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/install-file-tests.py" "$<TARGET_FILE:kytylink>" "$<TARGET_FILE:pyrowave-shared>" ${part}/4)
			set_tests_properties(install_file_tests_${part} PROPERTIES SKIP_RETURN_CODE 77)
		endforeach()
	endif()
	set_tests_properties(window_tests PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK graphics)
endif()
