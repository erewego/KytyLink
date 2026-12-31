# The pads: every one that SDL sees, and what comes back for them.
include(cmake/sdl3.cmake)
find_package(Threads REQUIRED)
# What the title gets to see of a pad, whoever holds it: also for a headset's controllers, without SDL. And what a finger on the screen is, for the pads and for the pages.
add_library(kytylink_pad_for_title STATIC
	app/pads/fingerMouse.cpp app/pads/fingerMouse.h
	app/pads/padForTitle.cpp app/pads/padForTitle.h
	app/pads/screenFingers.cpp app/pads/screenFingers.h)
target_link_libraries(kytylink_pad_for_title PUBLIC kytylink_protocol)
add_library(kytylink_pads STATIC
	app/pads/clickTicks.cpp app/pads/clickTicks.h
	app/pads/dualSense.cpp app/pads/dualSense.h
	app/pads/gamepad.cpp app/pads/gamepad.h
	app/pads/gyroAim.cpp app/pads/gyroAim.h
	app/pads/gripMark.cpp app/pads/gripMark.h
	app/pads/gripSounds.cpp app/pads/gripSounds.h
	app/pads/gripStream.cpp app/pads/gripStream.h
	app/pads/keyboardPad.cpp app/pads/keyboardPad.h
	app/pads/motionWatch.cpp app/pads/motionWatch.h
	app/pads/motors.cpp app/pads/motors.h
	app/pads/padEvents.cpp app/pads/padEvents.h
	app/pads/padNumbers.h
	app/pads/padSounds.cpp app/pads/padSounds.h
	app/pads/pieceBuffer.cpp app/pads/pieceBuffer.h
	app/pads/sdlPads.cpp app/pads/sdlPads.h
	app/pads/steamPads.cpp app/pads/steamPads.h
	app/pads/soundPlaces.cpp app/pads/soundPlaces.h $<IF:$<BOOL:${WIN32}>,app/pads/soundPlacesWindows.cpp,app/pads/soundPlacesLinux.cpp>
	app/pads/whichPads.cpp app/pads/whichPads.h)
target_link_libraries(kytylink_pads PUBLIC kytylink_pad_for_title kytylink_app_parts SDL3::SDL3-static Threads::Threads)
if (WIN32)
	target_link_libraries(kytylink_pads PRIVATE cfgmgr32 ole32)
endif()
foreach (library kytylink_pad_for_title kytylink_pads)
	target_compile_options(${library} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-fno-exceptions;-fno-rtti>)
endforeach()

if (PROJECT_IS_TOP_LEVEL)
	add_executable(pads_tests tests/pads-tests.cpp tests/pads-check.h)
	# With SDL's pads that are not there and its sound that goes into a file. It ends before it opens anything when there is a real pad to be seen.
	add_executable(pads_sdl_tests tests/pads-sdl-tests.cpp tests/pads-check.h tests/made-up-parts.h tests/own-name.h)
	target_link_libraries(pads_sdl_tests PRIVATE kytylink_ui_sdl) # (what the pages make of the same events)
	foreach (program pads_tests pads_sdl_tests)
		target_link_libraries(${program} PRIVATE kytylink_pads)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
		add_test(NAME ${program} COMMAND ${program})
	endforeach()
endif()
