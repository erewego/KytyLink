# Dear ImGui (https://github.com/ocornut/imgui, MIT, by Omar Cornut) 1.92.9b makes the triangles of the app's pages. The commit is its
# checksum: git takes no other content for that name. It brings no CMake build. Without the network: -DFETCHCONTENT_SOURCE_DIR_IMGUI=<path>.
include_guard(GLOBAL)
include(FetchContent)
FetchContent_Declare(imgui
	GIT_REPOSITORY https://github.com/ocornut/imgui.git
	GIT_TAG f1cc2ae15e53a861a874c3034aae6798fde194ab # v1.92.9b
	SOURCE_SUBDIR no-cmake-here)
FetchContent_MakeAvailable(imgui)
add_library(imgui STATIC EXCLUDE_FROM_ALL "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp" "${imgui_SOURCE_DIR}/imgui_tables.cpp"
	"${imgui_SOURCE_DIR}/imgui_widgets.cpp")
target_include_directories(imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}")
target_compile_features(imgui PUBLIC cxx_std_20)
# Public, because they change what its headers say. No clipboard, input method or shell: the pages take their own events.
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEFAULT_FONT
	IMGUI_DISABLE_WIN32_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS IMGUI_DISABLE_FILE_FUNCTIONS)
target_compile_options(imgui PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>)

# Roboto Medium 2.001 (Christian Robertson, Google; Apache License 2.0, app/ui/Roboto-LICENSE.txt) comes with ImGui and is built into the app.
set(roboto_file "${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf")
set(roboto_code "${CMAKE_CURRENT_BINARY_DIR}/roboto/roboto.cpp")
if (NOT EXISTS "${roboto_code}" OR "${roboto_file}" IS_NEWER_THAN "${roboto_code}")
	file(READ "${roboto_file}" roboto_hex HEX)
	string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," roboto_hex "${roboto_hex}")
	string(REGEX REPLACE "((0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,))" "\\1\n" roboto_hex "${roboto_hex}")
	file(WRITE "${roboto_code}" "#include <cstddef>\nextern const unsigned char ROBOTO[];\nextern const size_t ROBOTO_BYTES;\nconst unsigned char ROBOTO[] = {\n${roboto_hex}};\nconst size_t ROBOTO_BYTES = sizeof(ROBOTO);\n")
endif()
add_library(roboto STATIC EXCLUDE_FROM_ALL "${roboto_code}")
