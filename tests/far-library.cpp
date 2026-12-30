// A library for memory-tests.cpp, with something of each kind on several pages: code, constants, what the loader fills in, and what can be written to.
#define OUT __attribute__((visibility("default")))
#define FOUR(m, n) m((n)), m((n) + 1), m((n) + 2), m((n) + 3)
#define SIXTEEN(m, n) FOUR(m, n), FOUR(m, (n) + 4), FOUR(m, (n) + 8), FOUR(m, (n) + 12)
#define MANY(m, n) SIXTEEN(m, n), SIXTEEN(m, (n) + 16), SIXTEEN(m, (n) + 32), SIXTEEN(m, (n) + 48)
#define MOST(m, n) MANY(m, n), MANY(m, (n) + 64), MANY(m, (n) + 128), MANY(m, (n) + 192)
#define ALL(m) MOST(m, 0), MOST(m, 256), MOST(m, 512), MOST(m, 768), MOST(m, 1024), MOST(m, 1280), MOST(m, 1536), MOST(m, 1792)
#define NUMBER(n) (n) + 1
#define TEXT(n) ((n) >= 0 ? FAR : nullptr)

namespace {
constexpr char FAR[] = "far";
}

extern "C" {
OUT extern const int         far_count;
OUT extern const int         far_constants[];
OUT extern int               far_data[];
OUT extern const char* const far_pointers[];
OUT int                      far_code(int n);
}

const int         far_count       = 2048;
const int         far_constants[] = {ALL(NUMBER)};
int               far_data[]      = {ALL(NUMBER)};
const char* const far_pointers[]  = {ALL(TEXT)};

__attribute__((aligned(4096), noinline)) int far_code(int n) {
	return 2 * n + 1;
}
