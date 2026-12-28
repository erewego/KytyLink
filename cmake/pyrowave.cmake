# PyroWave (https://github.com/Themaister/pyrowave, MIT, by Hans-Kristian Arntzen) unpacks the pictures, and with it come volk and the Vulkan headers.
# It is a library of its own beside the program, as its author means it to be used: what is inside does not get mixed up with ours.
# The commit is its checksum, as with ImGui, and that of Granite, which it stands on, is the one in its checkout_granite.sh.
# Without the network: -DFETCHCONTENT_SOURCE_DIR_PYROWAVE=<path>, its source after that script.
include_guard(GLOBAL)
include(FetchContent)
FetchContent_Declare(pyrowave
	GIT_REPOSITORY https://github.com/Themaister/pyrowave.git
	GIT_TAG a32b05e03d70826b19d4d11ff74fe166ed74371b
	SOURCE_SUBDIR no-cmake-here) # (it has one, which is taken in below)
FetchContent_Declare(granite
	GIT_REPOSITORY https://github.com/Themaister/Granite.git
	GIT_TAG 53090429539bf3404250d18fe58db971f0907c04
	GIT_SUBMODULES third_party/volk third_party/khronos/vulkan-headers # what the script takes of them
	GIT_SUBMODULES_RECURSE FALSE
	SOURCE_SUBDIR no-cmake-here)
if (FETCHCONTENT_SOURCE_DIR_PYROWAVE AND NOT FETCHCONTENT_SOURCE_DIR_GRANITE)
	set(FETCHCONTENT_SOURCE_DIR_GRANITE "${FETCHCONTENT_SOURCE_DIR_PYROWAVE}/Granite")
endif()
FetchContent_MakeAvailable(pyrowave granite)
foreach (unused SHADER_MANAGER_RUNTIME_COMPILER SPIRV_CROSS SYSTEM_HANDLES FOSSILIZE)
	set(GRANITE_VULKAN_${unused} OFF CACHE BOOL "" FORCE)
endforeach()
foreach (unused SHADER_COMPILER_OPTIMIZE RENDERER TOOLS INSTALL_TARGETS FFMPEG FFMPEG_VULKAN)
	set(GRANITE_${unused} OFF CACHE BOOL "" FORCE)
endforeach()
set(GRANITE_POSITION_INDEPENDENT ON CACHE BOOL "" FORCE)
set(GRANITE_SHIPPING ON CACHE BOOL "" FORCE)
set(GRANITE_PLATFORM "null" CACHE STRING "" FORCE)
add_subdirectory("${granite_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/granite" EXCLUDE_FROM_ALL)
add_subdirectory("${pyrowave_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/pyrowave" EXCLUDE_FROM_ALL)

# On a card that has only some of three linear picture formats, as phones' chips do, the first picture is read through a view that was never made. Until its
# author has a better way: the memory is then made anew, with its views.
file(READ "${pyrowave_SOURCE_DIR}/pyrowave_decoder.cpp" pyrowave_was)
string(REPLACE "		LOGI(\"Using linear textures instead of texel buffers.\\n\");
" "		LOGI(\"Using linear textures instead of texel buffers.\\n\");
	else
	{
		payload_r8_image.reset();
		payload_r16_image.reset();
		payload_r32_image.reset();
		payload_data.reset();
	}
" pyrowave_is "${pyrowave_was}")
if (pyrowave_is STREQUAL pyrowave_was)
	message(FATAL_ERROR "pyrowave_decoder.cpp is another one: cmake/pyrowave.cmake changes it")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/pyrowave-changed/pyrowave_decoder.cpp" CONTENT "${pyrowave_is}" @ONLY)
get_target_property(pyrowave_sources pyrowave SOURCES)
list(TRANSFORM pyrowave_sources REPLACE "^(.*/)?pyrowave_decoder\\.cpp$" "${CMAKE_CURRENT_BINARY_DIR}/pyrowave-changed/pyrowave_decoder.cpp")
set_target_properties(pyrowave PROPERTIES SOURCES "${pyrowave_sources}")

# Its own build makes this one only when it is built alone.
add_library(pyrowave-shared SHARED EXCLUDE_FROM_ALL "${pyrowave_SOURCE_DIR}/pyrowave_c.cpp" "${granite_SOURCE_DIR}/video/scaler.cpp")
target_link_libraries(pyrowave-shared PRIVATE pyrowave granite-vulkan granite-math)
target_compile_definitions(pyrowave-shared PRIVATE PYROWAVE_EXPORT_SYMBOLS)
target_include_directories(pyrowave-shared PRIVATE "${pyrowave_SOURCE_DIR}/shaders" "${granite_SOURCE_DIR}/video")
target_compile_options(pyrowave-shared PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w;-fvisibility=hidden>)
# Named as by its own build, and beside the programs, where Windows looks for it.
set_target_properties(pyrowave-shared PROPERTIES VERSION 1.0.0 SOVERSION 1 DLL_NAME_WITH_SOVERSION ON RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
if (WIN32)
	set_target_properties(pyrowave-shared PROPERTIES PREFIX lib)
	target_sources(pyrowave-shared PRIVATE "${pyrowave_SOURCE_DIR}/pyrowave-shared.def")
elseif (NOT APPLE)
	target_link_libraries(pyrowave-shared PRIVATE -pthread)
	target_link_options(pyrowave-shared PRIVATE "-Wl,--version-script=${pyrowave_SOURCE_DIR}/link.T")
endif()
if (ANDROID)
	target_link_libraries(pyrowave-shared PRIVATE log)
	target_link_options(pyrowave-shared PRIVATE -Wl,-z,max-page-size=16384)
endif()

add_library(volk STATIC EXCLUDE_FROM_ALL "${granite_SOURCE_DIR}/third_party/volk/volk.c")
target_include_directories(volk SYSTEM PUBLIC "${granite_SOURCE_DIR}/third_party/volk"
	"${granite_SOURCE_DIR}/third_party/khronos/vulkan-headers/include")
target_compile_definitions(volk PUBLIC VK_NO_PROTOTYPES)
target_link_libraries(volk PUBLIC ${CMAKE_DL_LIBS})
target_compile_options(volk PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)

add_library(pyrowave_c INTERFACE)
target_include_directories(pyrowave_c SYSTEM INTERFACE "${pyrowave_SOURCE_DIR}")
target_link_libraries(pyrowave_c INTERFACE pyrowave-shared volk)
