#ifndef KYTYLINK_TESTS_PADS_CHECK_H_
#define KYTYLINK_TESTS_PADS_CHECK_H_

#include <cstdio>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <crtdbg.h>
#include <cstdlib>
#include <windows.h>
#endif

inline int g_failed = 0;

inline void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		std::fflush(stdout);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

inline int Result() {
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}

// By itself Windows would open a window for a test that crashes, on the desktop of whoever works there, and wait for them.
inline void NoErrorWindows() {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	_set_error_mode(_OUT_TO_STDERR);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#ifdef _DEBUG
	for (const int kind: {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
		_CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
		_CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
	}
#endif
#endif
}

#endif // KYTYLINK_TESTS_PADS_CHECK_H_
