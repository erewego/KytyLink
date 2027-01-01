# The headset's face: a session with OpenXR, and the title, the menu and the pages in the room. Nothing in it knows of windows or of one maker's headset.
if (NOT TARGET kytylink_player)
	return()
endif()
include(cmake/openxr.cmake)

add_library(kytylink_headset STATIC
	app/headset/controllerPad.cpp app/headset/controllerPad.h
	app/headset/controllersNow.h
	app/headset/eyeSize.cpp app/headset/eyeSize.h
	app/headset/gripNotes.cpp app/headset/gripNotes.h
	app/headset/glbReader.cpp app/headset/glbReader.h
	app/headset/handControls.cpp app/headset/handControls.h
	app/headset/handDrive.h
	app/headset/handModel.cpp app/headset/handModel.h
	app/headset/handMotion.cpp app/headset/handMotion.h
	app/headset/handModels.cpp app/headset/handModels.h
	app/headset/handPlaces.cpp app/headset/handPlaces.h
	app/headset/handsLayer.cpp app/headset/handsLayer.h
	app/headset/headset.cpp app/headset/headset.h
	app/headset/headsetFacts.cpp app/headset/headsetFacts.h
	app/headset/headsetImage.cpp app/headset/headsetImage.h
	app/headset/headsetScreen.cpp app/headset/headsetScreen.h
	app/headset/hdrWay.cpp app/headset/hdrWay.h
	app/headset/json.cpp app/headset/json.h
	app/headset/matrix.h
	app/headset/mayBeThere.cpp app/headset/mayBeThere.h
	app/headset/modelPicture.cpp app/headset/modelPicture.h
	app/headset/overlayPlace.cpp app/headset/overlayPlace.h
	app/headset/poses.cpp app/headset/poses.h
	app/headset/roomPipes.cpp app/headset/roomPipes.h
	app/headset/runtime.cpp app/headset/runtime.h
	app/headset/shownLight.h
	app/headset/speedCheck.cpp app/headset/speedCheck.h
	app/headset/trackpad.cpp app/headset/trackpad.h
	app/headset/trueRate.cpp app/headset/trueRate.h
	app/headset/xrCalls.cpp app/headset/xrCalls.h app/headset/xrLoader.cpp
	app/headset/xrStart.cpp app/headset/xrStart.h)
target_link_libraries(kytylink_headset PUBLIC kytylink_player kytylink_ui kytylink_pad_for_title openxr_headers PRIVATE kytylink_report kytylink_system volk pyrowave_c openxr_loader SDL3::SDL3-static)
target_compile_options(kytylink_headset PRIVATE
	$<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-Wno-missing-field-initializers;-fno-exceptions;-fno-rtti>)

if (PROJECT_IS_TOP_LEVEL)
	# A headset that is not there: OpenXR's calls, answered within the program.
	add_library(made_up_headset STATIC tests/made-up-headset.cpp tests/made-up-headset.h tests/made-up-model.cpp tests/made-up-model.h tests/openxr-places.h)
	target_include_directories(made_up_headset PUBLIC tests)
	target_link_libraries(made_up_headset PUBLIC kytylink_headset volk SDL3::SDL3-static)
	add_executable(model_tests tests/model-tests.cpp tests/pads-check.h tests/some-of-them.h)
	target_link_libraries(model_tests PRIVATE made_up_headset)
	add_test(NAME model_tests COMMAND model_tests)
	add_executable(hand_tests tests/hand-tests.cpp tests/made-up-parts.h tests/own-name.h tests/pads-check.h tests/some-of-them.h)
	target_link_libraries(hand_tests PRIVATE made_up_headset made_up_video pyrowave_c)
	add_executable(headset_tests tests/headset-tests.cpp tests/by-fragment.h tests/made-up-parts.h tests/own-name.h tests/pads-check.h)
	target_link_libraries(headset_tests PRIVATE kytylink_window made_up_headset made_up_video pyrowave_c) # (with the whole app)
	foreach (program made_up_headset hand_tests headset_tests model_tests)
		target_compile_options(${program} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
	endforeach()
	add_test(NAME headset_tests COMMAND headset_tests)
	set_tests_properties(headset_tests PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK graphics)
	foreach (part RANGE 1 4)
		add_test(NAME hand_tests_${part} COMMAND hand_tests ${part}/4)
		set_tests_properties(hand_tests_${part} PROPERTIES SKIP_RETURN_CODE 77) # (small pictures: it may run beside the others)
	endforeach()
endif()
