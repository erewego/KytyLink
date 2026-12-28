# OpenXR (https://github.com/KhronosGroup/OpenXR-SDK, Apache 2.0, by the Khronos Group) 1.1.63: its headers, and its loader, which finds the
# headset's runtime. The commit is its checksum, as with ImGui. Without the network: -DFETCHCONTENT_SOURCE_DIR_OPENXR=<path>.
include_guard(GLOBAL)
include(FetchContent)
FetchContent_Declare(openxr
	GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK.git
	GIT_TAG f2448a8797c85814aa892efc1ab8707900fbcc78 # release-1.1.63
	SOURCE_SUBDIR no-cmake-here) # (its own brings tests, an installation and a search for Python along)
FetchContent_MakeAvailable(openxr)
find_package(Threads REQUIRED)

add_library(openxr_headers INTERFACE)
target_include_directories(openxr_headers SYSTEM INTERFACE "${openxr_SOURCE_DIR}/include")

set(openxr_at "${openxr_SOURCE_DIR}/src")
add_library(openxr_loader STATIC EXCLUDE_FROM_ALL
	"${openxr_at}/common/filesystem_utils.cpp"
	"${openxr_at}/common/object_info.cpp"
	"${openxr_at}/external/jsoncpp/src/lib_json/json_reader.cpp"
	"${openxr_at}/external/jsoncpp/src/lib_json/json_value.cpp"
	"${openxr_at}/external/jsoncpp/src/lib_json/json_writer.cpp"
	"${openxr_at}/loader/api_layer_interface.cpp"
	"${openxr_at}/loader/loader_core.cpp"
	"${openxr_at}/loader/loader_init_data.cpp"
	"${openxr_at}/loader/loader_instance.cpp"
	"${openxr_at}/loader/loader_logger.cpp"
	"${openxr_at}/loader/loader_logger_recorders.cpp"
	"${openxr_at}/loader/loader_properties.cpp"
	"${openxr_at}/loader/manifest_file.cpp"
	"${openxr_at}/loader/runtime_interface.cpp"
	"${openxr_at}/loader/xr_generated_loader.cpp"
	"${openxr_at}/xr_generated_dispatch_table_core.c")
target_include_directories(openxr_loader PRIVATE "${openxr_at}" "${openxr_at}/common" "${openxr_at}/loader" "${openxr_at}/external/jsoncpp/include")
target_compile_definitions(openxr_loader PRIVATE JSON_USE_EXCEPTION=0)
target_link_libraries(openxr_loader PUBLIC openxr_headers PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if (ANDROID)
	# There the runtime is another app, which the loader asks for through Java.
	file(GLOB openxr_java "${openxr_at}/external/android-jni-wrappers/wrap/*.cpp")
	target_sources(openxr_loader PRIVATE "${openxr_at}/loader/android_utilities.cpp" "${openxr_at}/external/jnipp/jnipp.cpp" ${openxr_java})
	target_include_directories(openxr_loader PRIVATE "${openxr_at}/external/jnipp" "${openxr_at}/external/android-jni-wrappers")
	target_compile_definitions(openxr_loader PRIVATE XR_OS_ANDROID XR_USE_PLATFORM_ANDROID XR_USE_TIMESPEC SYSCONFDIR="/system/etc" FALLBACK_CONFIG_DIRS="/etc/xdg"
		FALLBACK_DATA_DIRS="/usr/share")
	target_link_libraries(openxr_loader PRIVATE android log)
elseif (WIN32)
	target_compile_definitions(openxr_loader PRIVATE XR_OS_WINDOWS XR_USE_PLATFORM_WIN32 NOMINMAX WIN32_LEAN_AND_MEAN)
	target_link_libraries(openxr_loader PRIVATE advapi32)
else()
	target_compile_definitions(openxr_loader PRIVATE XR_OS_LINUX XR_USE_TIMESPEC HAVE_SECURE_GETENV SYSCONFDIR="/etc" FALLBACK_CONFIG_DIRS="/etc/xdg"
		FALLBACK_DATA_DIRS="/usr/local/share:/usr/share")
endif()
target_compile_options(openxr_loader PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>)
