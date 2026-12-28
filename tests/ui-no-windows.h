#ifndef KYTYLINK_TESTS_UI_NO_WINDOWS_H_
#define KYTYLINK_TESTS_UI_NO_WINDOWS_H_

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX // std::min and std::max
#endif
#include <crtdbg.h>
#include <cstdlib>
#include <windows.h>
#endif

// A test that fails says so on stderr. By itself Windows would open a window on the desktop of whoever works there, and wait for them.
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

#endif // KYTYLINK_TESTS_UI_NO_WINDOWS_H_
