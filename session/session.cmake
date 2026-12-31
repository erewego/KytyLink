# Both ends of a connection. The host's end is all that the emulator needs; the app's end is built with the app.
find_package(Threads REQUIRED)
add_library(kytylink_host STATIC
	session/announcer.cpp session/announcer.h
	session/bell.cpp session/bell.h
	session/calendar.cpp session/calendar.h
	session/fullColour.cpp session/fullColour.h
	session/hostOverlay.cpp session/hostOverlay.h
	session/hostPads.cpp session/hostPads.h
	session/hostPairing.cpp session/hostPairing.h
	session/hostPictures.cpp session/hostPictures.h
	session/hostSession.cpp session/hostSession.h
	session/hostSound.h
	session/line.cpp session/line.h
	session/mediaEnd.cpp session/mediaEnd.h
	session/meeting.cpp session/meeting.h
	session/pairingLimits.cpp session/pairingLimits.h
	session/repeats.h
	session/secretFile.cpp session/secretFile.h
	session/thread.cpp session/thread.h)
target_link_libraries(kytylink_host PUBLIC kytylink_transport Threads::Threads PRIVATE sodium)
set(session_targets kytylink_host)
if (KYTYLINK_APP)
	add_library(kytylink_app_session STATIC
		session/appPairing.cpp session/appPairing.h
		session/appSession.cpp session/appSession.h
		session/evenness.cpp session/evenness.h
		session/systemList.cpp session/systemList.h
		session/feed.cpp session/feed.h
		session/finder.cpp session/finder.h
		session/fkatFile.cpp session/fkatFile.h
		session/knownSystems.cpp session/knownSystems.h
		session/networkSign.cpp session/networkSign.h
		session/pacer.cpp session/pacer.h
		session/padPace.h
		session/padsEnd.cpp session/padsEnd.h)
	target_link_libraries(kytylink_app_session PUBLIC kytylink_host kytylink_app_parts PRIVATE sodium)
	list(APPEND session_targets kytylink_app_session)
endif()
# docs/SERVICE.md: the service's and the title's end, and the app's. Each says what it adds to the targets above, and has its tests with it.
include(session/service.cmake OPTIONAL)
if (KYTYLINK_APP)
	include(session/appLibrary.cmake OPTIONAL)
endif()
foreach (target ${session_targets})
	if (MSVC)
		target_compile_options(${target} PRIVATE /W4 /GR-)
	else()
		target_compile_options(${target} PRIVATE -Wall -Wextra -fno-exceptions -fno-rtti)
	endif()
endforeach()

if (PROJECT_IS_TOP_LEVEL AND KYTYLINK_APP)
	add_executable(session_tests tests/session-tests.cpp tests/made-up-network.h tests/made-up-title.h tests/relay.h tests/some-of-them.h)
	target_link_libraries(session_tests PRIVATE kytylink_app_session)
	add_executable(evenness_tests tests/evenness-tests.cpp tests/pads-check.h)
	target_link_libraries(evenness_tests PRIVATE kytylink_app_session)
	add_test(NAME evenness_tests COMMAND evenness_tests)
	add_executable(pacer_tests tests/pacer-tests.cpp tests/made-up-network.h tests/pads-check.h)
	target_link_libraries(pacer_tests PRIVATE kytylink_app_session)
	add_test(NAME pacer_tests COMMAND pacer_tests)
	add_executable(pairing_tests tests/pairing-tests.cpp tests/cpace-vectors.h tests/some-of-them.h)
	target_link_libraries(pairing_tests PRIVATE kytylink_app_session sodium)
	add_executable(made_up_host tests/made-up-host.cpp tests/made-up-library.h tests/made-up-title.h)
	target_link_libraries(made_up_host PRIVATE kytylink_host)
	if (TARGET made_up_video) # with the player: pictures that are really coded
		target_link_libraries(made_up_host PRIVATE made_up_video)
		target_compile_definitions(made_up_host PRIVATE KYTYLINK_MADE_UP_VIDEO)
	endif()
	foreach (program session_tests evenness_tests pacer_tests pairing_tests made_up_host)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
	endforeach()
	kytylink_test_in_parts(session_tests 4)
	# In none of the parts (tests/some-of-them.h): last, and nothing runs beside it.
	add_test(NAME session_tests_by_itself COMMAND session_tests "colour on a slow network")
	set_tests_properties(session_tests_by_itself PROPERTIES RUN_SERIAL ON COST -1)
	kytylink_test_in_parts(pairing_tests 4)
endif()
