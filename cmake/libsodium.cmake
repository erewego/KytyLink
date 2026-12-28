# libsodium (https://libsodium.org, ISC, by Frank Denis) encrypts what goes over the network. It brings no CMake build: this one follows
# its build.zig, without the assembler files (they speed up what is not used here). The checksum is that of the signed release file.
include(FetchContent)
FetchContent_Declare(libsodium
	URL https://github.com/jedisct1/libsodium/releases/download/1.0.23-RELEASE/libsodium-1.0.23.tar.gz
	URL_HASH SHA256=7a43b97568d3a6b6dbfe1ccef8f13a7a0a04d8ec06499c0353014d5bfe47adf4
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SOURCE_SUBDIR no-cmake-here) # (it has none; its sources are listed below)
FetchContent_MakeAvailable(libsodium)
set(sodium_src "${libsodium_SOURCE_DIR}/src/libsodium")
file(GLOB_RECURSE sodium_files "${sodium_src}/*.c")
add_library(sodium STATIC EXCLUDE_FROM_ALL ${sodium_files})
# The release's own version.h, made for its Visual Studio projects.
configure_file("${libsodium_SOURCE_DIR}/builds/msvc/version.h" "${CMAKE_CURRENT_BINARY_DIR}/sodium-include/sodium/version.h" COPYONLY)
target_include_directories(sodium SYSTEM PUBLIC "${sodium_src}/include" "${sodium_src}/include/sodium" "${CMAKE_CURRENT_BINARY_DIR}/sodium-include") # (version.h looks for export.h beside itself)
target_include_directories(sodium PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/sodium-include/sodium")
target_compile_definitions(sodium PUBLIC SODIUM_STATIC=1)
if (MSVC)
	target_compile_options(sodium PRIVATE /w)
	target_link_libraries(sodium PRIVATE advapi32)
else()
	target_compile_options(sodium PRIVATE -w -fno-strict-aliasing -fno-strict-overflow -fvisibility=hidden)
	target_compile_definitions(sodium PRIVATE _GNU_SOURCE=1 CONFIGURED=1 TLS=_Thread_local ASM_HIDE_SYMBOL=.hidden NATIVE_LITTLE_ENDIAN=1
		HAVE_ATOMIC_OPS=1 HAVE_C11_MEMORY_FENCES=1 HAVE_GCC_MEMORY_FENCES=1 HAVE_INLINE_ASM=1 HAVE_INTTYPES_H=1 HAVE_STDINT_H=1 HAVE_TI_MODE=1
		HAVE_CATCHABLE_ABRT=1 HAVE_CATCHABLE_SEGV=1 HAVE_CLOCK_GETTIME=1 HAVE_GETPID=1 HAVE_MADVISE=1 HAVE_MLOCK=1 HAVE_MMAP=1 HAVE_MPROTECT=1
		HAVE_NANOSLEEP=1 HAVE_POSIX_MEMALIGN=1 HAVE_PTHREAD=1 HAVE_PTHREAD_PRIO_INHERIT=1 HAVE_RAISE=1 HAVE_SYSCONF=1 HAVE_SYS_MMAN_H=1
		HAVE_SYS_PARAM_H=1 HAVE_SYS_RANDOM_H=1 HAVE_WEAK_SYMBOLS=1)
	if (NOT APPLE)
		target_compile_definitions(sodium PRIVATE HAVE_GETAUXVAL=1 HAVE_SYS_AUXV_H=1)
	endif()
	if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
		target_compile_definitions(sodium PRIVATE HAVE_CPUID=1 HAVE_XGETBV_ASM=1 HAVE_MMINTRIN_H=1 HAVE_EMMINTRIN_H=1 HAVE_PMMINTRIN_H=1 HAVE_TMMINTRIN_H=1
			HAVE_SMMINTRIN_H=1 HAVE_AVXINTRIN_H=1 HAVE_AVX2INTRIN_H=1 HAVE_AVX512FINTRIN_H=1 HAVE_WMMINTRIN_H=1 HAVE_RDRAND=1)
	elseif (CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
		target_compile_definitions(sodium PRIVATE HAVE_ARMCRYPTO=1)
	endif()
endif()
