# SDL (https://github.com/libsdl-org/SDL, Zlib, by Sam Lantinga and others) 3.4.22: the app's window, pads and sound. The commit is its
# checksum, as with ImGui. Without the network: -DFETCHCONTENT_SOURCE_DIR_SDL3=<path>.
include_guard(GLOBAL)
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(sdl3
	GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
	GIT_TAG 4efb4a0d95e8187a77f2574d197e6843e483c5bf # release-3.4.22
	EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(sdl3)
