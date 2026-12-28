#include "session/bell.h"

#include "transport/sleeper.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t MOST_US = 3600000000; // and then once more

} // namespace

#ifdef _WIN32

Bell::Bell()
    : m_event(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
      m_timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE)) {}

Bell::~Bell() {
	for (void* handle: {m_event, m_timer}) {
		if (handle != nullptr) {
			CloseHandle(handle);
		}
	}
}

void Bell::Ring() {
	SetEvent(m_event);
}

bool Bell::Wait(uint64_t until_us) {
	if (m_event == nullptr) { // the system had none left: looking again and again does as well
		Sleep(1);
		return true;
	}
	for (;;) {
		const uint64_t now = NowUs();
		if (now >= until_us) {
			return WaitForSingleObject(m_event, 0) == WAIT_OBJECT_0;
		}
		const uint64_t left = std::min(until_us - now, MOST_US);
		LARGE_INTEGER  due;
		due.QuadPart        = -static_cast<LONGLONG>(left * 10); // from now, in 100 ns
		const HANDLE what[] = {m_event, m_timer};
		const bool   exact  = m_timer != nullptr && SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE);
		if (WaitForMultipleObjects(exact ? 2 : 1, what, FALSE, exact ? INFINITE : static_cast<DWORD>((left + 999) / 1000)) == WAIT_OBJECT_0) {
			return true;
		}
	}
}

#else

Bell::Bell()  = default;
Bell::~Bell() = default;

void Bell::Ring() {
	{
		const std::lock_guard lock(m_mutex);
		m_rang = true;
	}
	m_wake.notify_all();
}

bool Bell::Wait(uint64_t until_us) {
	std::unique_lock lock(m_mutex);
	for (;;) {
		const uint64_t now = NowUs();
		if (m_rang || now >= until_us) {
			return std::exchange(m_rang, false);
		}
		m_wake.wait_for(lock, std::chrono::microseconds(std::min(until_us - now, MOST_US)));
	}
}

#endif

} // namespace KytyLink
