# What each system does in its own way. Everything that is to run on another one begins here.
include(cmake/sdl3.cmake)
add_library(kytylink_system STATIC app/system/thisSystem.cpp app/system/thisSystem.h
	$<IF:$<BOOL:${WIN32}>,app/system/thisSystemWindows.cpp,$<IF:$<BOOL:${ANDROID}>,app/system/thisSystemAndroid.cpp,app/system/thisSystemLinux.cpp>>)
target_include_directories(kytylink_system PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(kytylink_system PRIVATE SDL3::SDL3-static)
if (WIN32)
	target_link_libraries(kytylink_system PRIVATE advapi32)
endif()
target_compile_options(kytylink_system PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/GR-,-Wall;-Wextra;-fno-exceptions;-fno-rtti>)
