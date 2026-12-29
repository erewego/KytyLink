# The service's and the title's end of docs/SERVICE.md.
target_sources(kytylink_transport PRIVATE
	transport/handOver.cpp transport/handOver.h
	transport/localSocket.cpp transport/localSocket.h)
target_sources(kytylink_host PRIVATE
	session/linkService.cpp session/linkService.h
	session/titleAtService.cpp session/titleAtService.h)

if (PROJECT_IS_TOP_LEVEL AND KYTYLINK_APP AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
	add_executable(made_up_service tests/made-up-service.cpp tests/made-up-library.h)
	target_link_libraries(made_up_service PRIVATE kytylink_host)
	add_executable(service_tests tests/service-tests.cpp tests/made-up-library.h tests/made-up-title.h tests/some-of-them.h)
	target_link_libraries(service_tests PRIVATE kytylink_app_session sodium)
	foreach (program made_up_service service_tests)
		target_compile_options(${program} PRIVATE -Wall -Wextra)
	endforeach()
	add_dependencies(service_tests made_up_service made_up_host)
	kytylink_test_in_parts(service_tests 4)
endif()
