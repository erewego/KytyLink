# What went wrong, for somebody who was not there.
add_library(kytylink_report STATIC app/report/crashes.cpp app/report/crashes.h app/report/reportFile.cpp app/report/reportFile.h)
target_link_libraries(kytylink_report PUBLIC kytylink_host)
target_compile_options(kytylink_report PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-Wformat=0;-fno-exceptions;-fno-rtti>)

if (PROJECT_IS_TOP_LEVEL)
	add_executable(report_tests tests/report-tests.cpp tests/own-name.h tests/pads-check.h)
	target_link_libraries(report_tests PRIVATE kytylink_report kytylink_system)
	target_compile_options(report_tests PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra>)
	add_test(NAME report_tests COMMAND report_tests)
endif()
