# Looks once a day for a newer KytyLink, and puts it in this one's place when the player wants it.
add_library(kytylink_update STATIC
	app/update/disk.cpp app/update/disk.h
	app/update/fetcher.h
	app/update/place.h
	app/update/release.cpp app/update/release.h
	app/update/releaseKeys.h
	app/update/updateFile.cpp app/update/updateFile.h
	app/update/updater.cpp app/update/updater.h)
target_link_libraries(kytylink_update PUBLIC kytylink_app_parts kytylink_host PRIVATE sodium)
if (WIN32)
	target_sources(kytylink_update PRIVATE app/update/fetchWindows.cpp app/update/placeWindows.cpp app/update/placeWindows.h)
	target_link_libraries(kytylink_update PRIVATE winhttp ktmw32 version)
elseif (ANDROID)
	target_sources(kytylink_update PRIVATE app/update/fetchAndroid.cpp app/update/placeAndroid.cpp)
	target_link_libraries(kytylink_update PRIVATE SDL3::SDL3-static)
else()
	target_sources(kytylink_update PRIVATE app/update/child.cpp app/update/child.h app/update/fetchCurl.cpp app/update/placeLinux.cpp app/update/placeLinux.h)
	target_link_libraries(kytylink_update PRIVATE kytylink_steam)
endif()
target_compile_options(kytylink_update PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-Wno-missing-field-initializers;-fno-exceptions;-fno-rtti>)

if (PROJECT_IS_TOP_LEVEL AND NOT ANDROID)
	add_executable(update_tests tests/update-tests.cpp tests/made-up-releases.h tests/own-name.h tests/pads-check.h tools/releaseSigning.h)
	target_link_libraries(update_tests PRIVATE kytylink_update sodium $<$<PLATFORM_ID:Linux>:kytylink_steam>)
	target_compile_options(update_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wno-missing-field-initializers>)
	add_test(NAME update_tests COMMAND update_tests)
	find_package(Python3 COMPONENTS Interpreter)
	if (Python3_FOUND)
		add_test(NAME update_https_tests COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/update-https-tests.py" "$<TARGET_FILE:update_tests>")
		set_tests_properties(update_https_tests PROPERTIES SKIP_RETURN_CODE 77)
		add_test(NAME fetch_java_tests COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/fetch-java-tests.py")
		set_tests_properties(fetch_java_tests PROPERTIES SKIP_RETURN_CODE 77)
		if (NOT WIN32)
			add_test(NAME release_tests COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/release-tests.py")
			set_tests_properties(release_tests PROPERTIES SKIP_RETURN_CODE 77)
		endif()
	endif()
endif()
