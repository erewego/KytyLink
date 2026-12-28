// The compiler's C++ library, which is built in, was made with a newer glibc and asks for this one (features.h).
#include <stdlib.h>
__attribute__((visibility("hidden"))) unsigned long __isoc23_strtoul(const char* text, char** end, int base) {
	return strtoul(text, end, base);
}
