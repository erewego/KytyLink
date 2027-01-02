cmake_minimum_required(VERSION 3.28) # (FetchContent with EXCLUDE_FROM_ALL)
project(KytyLink VERSION 0.1.5 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if (ANDROID) # a package there has everything with it, and what nobody calls is not to be
	add_compile_options(-ffunction-sections -fdata-sections -fvisibility=hidden "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=." "-ffile-prefix-map=${CMAKE_BINARY_DIR}=." "-ffile-prefix-map=${ANDROID_NDK}=ndk")
	add_link_options(-Wl,--gc-sections)
endif()

include(cmake/libsodium.cmake)

# How the two ends talk: the standard library alone, no sockets, threads, clock or graphics, and neither exceptions nor RTTI.
add_library(kytylink_protocol STATIC
	protocol/agreement.cpp protocol/agreement.h
	protocol/bestWay.cpp protocol/bestWay.h
	protocol/bytes.h
	protocol/clock.h
	protocol/control.cpp protocol/control.h
	protocol/datagram.cpp protocol/datagram.h
	protocol/entries.h
	protocol/figures.cpp protocol/figures.h
	protocol/fkat.cpp protocol/fkat.h
	protocol/greeting.cpp protocol/greeting.h
	protocol/headsetState.cpp protocol/headsetState.h
	protocol/library.cpp protocol/library.h
	protocol/local.cpp protocol/local.h
	protocol/multicastDns.cpp protocol/multicastDns.h
	protocol/overlay.cpp protocol/overlay.h
	protocol/overlayCode.cpp protocol/overlayCode.h
	protocol/pads.cpp protocol/pads.h
	protocol/padSound.cpp protocol/padSound.h
	protocol/pairing.cpp protocol/pairing.h
	protocol/pictureFacts.cpp protocol/pictureFacts.h
	protocol/pictureMessages.cpp protocol/pictureMessages.h
	protocol/pictureReceiver.cpp protocol/pictureReceiver.h
	protocol/pictureSender.cpp protocol/pictureSender.h
	protocol/pose.cpp protocol/pose.h
	protocol/rate.cpp protocol/rate.h
	protocol/room.h
	protocol/screenLight.h
	protocol/sound.cpp protocol/sound.h
	protocol/state.cpp protocol/state.h
	protocol/text.cpp protocol/text.h
	protocol/times.h
	protocol/meanTurning.h
	protocol/unread.h
	protocol/waveformFilter.cpp protocol/waveformFilter.h
	protocol/wishes.h)
target_include_directories(kytylink_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(kytylink_protocol PUBLIC cxx_std_20)
if (MSVC)
	target_compile_options(kytylink_protocol PRIVATE /W4 /GR-)
else()
	target_compile_options(kytylink_protocol PRIVATE -Wall -Wextra -fno-exceptions -fno-rtti)
endif()

# What puts its datagrams and messages on a real network, encrypted. Linux and Windows.
add_library(kytylink_transport STATIC
	transport/address.h
	transport/codeExchange.cpp transport/codeExchange.h
	transport/controlWay.cpp transport/controlWay.h
	transport/cpace.cpp transport/cpace.h
	transport/datagramBatch.h
	transport/datagramCipher.cpp transport/datagramCipher.h
	transport/datagramWay.h
	transport/devices.cpp transport/devices.h
	transport/door.cpp transport/door.h
	transport/error.h
	transport/groupSocket.cpp transport/groupSocket.h
	transport/handshake.cpp transport/handshake.h
	transport/heartbeat.cpp transport/heartbeat.h
	transport/keys.cpp transport/keys.h
	transport/noise.cpp transport/noise.h
	transport/offer.h
	transport/ownFile.cpp transport/ownFile.h
	transport/pathSize.cpp transport/pathSize.h
	transport/record.h
	transport/sleeper.cpp transport/sleeper.h
	transport/system.cpp transport/system.h
	transport/tcpSocket.cpp transport/tcpSocket.h
	transport/udpSocket.cpp transport/udpSocket.h $<IF:$<BOOL:${WIN32}>,transport/udpSocketWindows.cpp,transport/udpSocketLinux.cpp>)
target_link_libraries(kytylink_transport PUBLIC kytylink_protocol PRIVATE sodium)
if (WIN32)
	target_link_libraries(kytylink_transport PRIVATE ws2_32 qwave iphlpapi)
endif()
if (MSVC)
	target_compile_options(kytylink_transport PRIVATE /W4 /GR-)
else()
	target_compile_options(kytylink_transport PRIVATE -Wall -Wextra -fno-exceptions -fno-rtti)
endif()

option(KYTYLINK_APP "Build the app" ${PROJECT_IS_TOP_LEVEL})
# 400 in the packages for headsets, which are on Wi-Fi: there more than that brings no more, and pictures that come late.
set(KYTYLINK_USUAL_MBIT 0 CACHE STRING "What Bitrate in the settings is until the player changes it, in Mbit/s: one of BITRATES in app/ui/sizes.h; 0: Automatic")
option(KYTYLINK_PLAYER "With the player, which takes PyroWave. Without it there is no program, only the other parts and their tests" ON)
if (KYTYLINK_APP)
	# Where the parts of the app meet: headers only (app/README-parts.md).
	add_library(kytylink_app_parts INTERFACE)
	target_link_libraries(kytylink_app_parts INTERFACE kytylink_protocol kytylink_transport)
	target_compile_definitions(kytylink_app_parts INTERFACE KYTYLINK_USUAL_MBIT=${KYTYLINK_USUAL_MBIT})
endif()

# The emulator takes this repository in as a part of its own build and has no use for the tests.
if (PROJECT_IS_TOP_LEVEL)
	enable_testing()
	# A long one goes as several beside each other (tests/some-of-them.h).
	function(kytylink_test_in_parts program parts)
		foreach (part RANGE 1 ${parts})
			add_test(NAME ${program}_${part} COMMAND ${program} ${part}/${parts})
		endforeach()
	endfunction()
	add_executable(sodium_check tests/sodium-check.cpp)
	target_link_libraries(sodium_check PRIVATE sodium)
	add_test(NAME sodium_check COMMAND sodium_check)
	find_package(Threads REQUIRED)
	add_executable(pad_sound_tests tests/pad-sound-tests.cpp tests/made-up-network.h tests/pass-through-cipher.h)
	target_link_libraries(pad_sound_tests PRIVATE kytylink_protocol)
	target_compile_options(pad_sound_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
	add_test(NAME pad_sound_tests COMMAND pad_sound_tests)
	# These two count what is asked of memory with an operator new of their own. The thread checker of clang has one as well, and does not link with them; that of g++ does.
	if (NOT (CMAKE_CXX_FLAGS MATCHES "fsanitize=thread" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang"))
		add_executable(protocol_tests tests/protocol-tests.cpp tests/made-up-network.h tests/pass-through-cipher.h tests/some-of-them.h)
		target_link_libraries(protocol_tests PRIVATE kytylink_protocol Threads::Threads)
		target_compile_options(protocol_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
		kytylink_test_in_parts(protocol_tests 4)
		add_executable(overlay_tests tests/overlay-tests.cpp tests/made-up-network.h)
		target_link_libraries(overlay_tests PRIVATE kytylink_protocol)
		target_compile_options(overlay_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
		add_test(NAME overlay_tests COMMAND overlay_tests)
	endif()
	add_executable(fkat_tests tests/fkat-tests.cpp)
	target_link_libraries(fkat_tests PRIVATE kytylink_protocol)
	target_compile_options(fkat_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
	add_test(NAME fkat_tests COMMAND fkat_tests)
	find_package(Python3 COMPONENTS Interpreter)
	if (Python3_FOUND)
		add_test(NAME fkat_script COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/fkat-script-tests.py")
	endif()
	# docs/ says the same numbers as the code.
	add_executable(document_tests tests/document-tests.cpp)
	target_link_libraries(document_tests PRIVATE kytylink_host sodium)
	target_compile_options(document_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
	add_test(NAME document_tests COMMAND document_tests "${CMAKE_CURRENT_SOURCE_DIR}/docs/PROTOCOL.md" "${CMAKE_CURRENT_SOURCE_DIR}/docs/SECURITY.md"
		"${CMAKE_CURRENT_SOURCE_DIR}/docs/SERVICE.md")
	# The emulator may be built with -ffast-math, and the floats that come from the network are checked all the same.
	add_executable(fast_math_tests tests/fast-math-tests.cpp protocol/control.cpp protocol/datagram.cpp protocol/headsetState.cpp protocol/pads.cpp
		protocol/pose.cpp protocol/state.cpp protocol/text.cpp)
	target_include_directories(fast_math_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
	target_compile_options(fast_math_tests PRIVATE "$<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/fp:fast,-Wall;-Wextra;-O2;-ffast-math>")
	add_test(NAME fast_math_tests COMMAND fast_math_tests)
	add_executable(transport_tests tests/transport-tests.cpp)
	add_executable(security_tests tests/security-tests.cpp tests/noise-vectors.h)
	target_link_libraries(security_tests PRIVATE sodium)
	add_executable(two_ends tests/two-ends.cpp)
	foreach (program transport_tests security_tests two_ends)
		target_link_libraries(${program} PRIVATE kytylink_transport Threads::Threads)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
	endforeach()
	if (KYTYLINK_APP)
		add_executable(app_parts_tests tests/app-parts-tests.cpp tests/made-up-parts.h)
		target_link_libraries(app_parts_tests PRIVATE kytylink_app_parts Threads::Threads)
		target_compile_options(app_parts_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
		add_test(NAME app_parts_tests COMMAND app_parts_tests)
	endif()
	add_test(NAME transport_tests COMMAND transport_tests)
	add_test(NAME security_tests COMMAND security_tests)
	add_test(NAME two_ends COMMAND two_ends alone --seconds 2 --lose 10)
	add_test(NAME two_ends_paired COMMAND two_ends alone --paired --seconds 2 --lose 10)
endif()

# Makes the key of the releases, signs one and checks one (packages/release.sh). In no package, and it needs nothing of the app but how a release's text is read.
if (PROJECT_IS_TOP_LEVEL AND NOT ANDROID)
	add_executable(release_key EXCLUDE_FROM_ALL tools/release-key.cpp tools/releaseSigning.h app/update/release.cpp app/update/release.h app/update/releaseKeys.h)
	target_include_directories(release_key PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
	target_link_libraries(release_key PRIVATE kytylink_transport sodium $<$<BOOL:${WIN32}>:advapi32>)
	target_compile_options(release_key PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
endif()

# The parts, each with its libraries and tests in a file of its own.
if (KYTYLINK_APP)
	foreach (part system update report ui player pads headset window)
		include(app/${part}/part.cmake OPTIONAL)
	endforeach()
endif()

# Both ends of a connection, on top of protocol/ and transport/. Last: its made-up host takes the player's pictures when they are there.
include(session/session.cmake)
