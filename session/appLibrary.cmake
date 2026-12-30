# The app's end of the library (docs/SERVICE.md): a library of its own, because it unpacks pictures with SDL, which the session has no use for.
include(cmake/sdl3.cmake)
add_library(kytylink_app_library STATIC
	session/appLibrary.cpp session/appLibrary.h
	session/keptArt.cpp session/keptArt.h)
target_link_libraries(kytylink_app_library PUBLIC kytylink_app_session PRIVATE SDL3::SDL3-static)
list(APPEND session_targets kytylink_app_library)

if (PROJECT_IS_TOP_LEVEL)
	add_executable(library_tests tests/library-tests.cpp tests/some-of-them.h tests/pads-check.h)
	target_link_libraries(library_tests PRIVATE kytylink_app_library ui_test_parts SDL3::SDL3-static) # (the pages, for what they make of the pictures)
	target_compile_options(library_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
	kytylink_test_in_parts(library_tests 4)
	if (TARGET window_tests AND TARGET made_up_service) # the whole app and a service, each a program of its own
		add_test(NAME window_library_tests COMMAND window_tests library $<TARGET_FILE:made_up_service>)
		set_tests_properties(window_library_tests PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK graphics)
	endif()
endif()
