// Found before glibc's own by build.sh, so that the program also runs with a glibc that is older than the one it is built with: 2.36, on x86-64.
#pragma GCC system_header
#include_next <features.h>
// Since 2.38 C++ and C23 get other versions of strtol and scanf, which take 0b101 as a number too. Nothing here needs that.
#undef __GLIBC_USE_C2X_STRTOL
#define __GLIBC_USE_C2X_STRTOL 0
#undef __GLIBC_USE_C23_STRTOL
#define __GLIBC_USE_C23_STRTOL 0
// These were made anew in 2.35, 2.38 and 2.43, for what they do with errno. The ones before are in every glibc.
#ifndef __ASSEMBLER__
__asm__(".symver hypotf, hypotf@GLIBC_2.2.5\n"
        ".symver fmod, fmod@GLIBC_2.2.5\n"
        ".symver fmodf, fmodf@GLIBC_2.2.5\n"
        ".symver acosf, acosf@GLIBC_2.2.5\n"
        ".symver asinf, asinf@GLIBC_2.2.5\n"
        ".symver atan2f, atan2f@GLIBC_2.2.5\n"
        ".symver log10f, log10f@GLIBC_2.2.5\n"
        ".symver remainderf, remainderf@GLIBC_2.2.5\n"
        ".symver sqrtf, sqrtf@GLIBC_2.2.5\n");
#endif
