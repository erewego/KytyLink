#include "transport/sleeper.h"

#include "transport/udpSocket.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <ctime>
#include <poll.h>
#include <sys/prctl.h>
#endif

#include <algorithm>
#include <chrono>

namespace KytyLink {

uint64_t NowUs() {
	return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

uint64_t Sleeper::Until(uint64_t at_us) {
	Wait(at_us, nullptr);
	return NowUs();
}

bool Sleeper::Until(uint64_t at_us, const UdpSocket& socket) {
	if (m_gather_us != 0) {
		Wait(std::min(at_us, m_looked_at + m_gather_us), nullptr);
	}
	const bool something = Wait(at_us, &socket);
	m_looked_at          = NowUs();
	return something;
}

#ifdef _WIN32

Sleeper::Sleeper(uint32_t gather_us, bool exact)
    : m_gather_us(gather_us),
      m_timer(exact ? CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE) : nullptr) {}

Sleeper::~Sleeper() {
	if (m_timer != nullptr) {
		CloseHandle(m_timer);
	}
}

bool Sleeper::Wait(uint64_t at_us, const UdpSocket* socket) {
	void* event = socket != nullptr ? socket->m_event : nullptr;
	for (;;) {
		const uint64_t now = NowUs();
		if (now >= at_us) {
			return event != nullptr && WaitForSingleObject(event, 0) == WAIT_OBJECT_0;
		}
		if (at_us == NEVER) {
			if (event == nullptr) {
				Sleep(INFINITE);
			}
			return WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0;
		}
		LARGE_INTEGER due;
		due.QuadPart = -static_cast<LONGLONG>((at_us - now) * 10); // from now, in 100 ns
		if (m_timer == nullptr || !SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE)) {
			const auto left_ms = static_cast<DWORD>(std::min<uint64_t>((at_us - now + 999) / 1000, 1000000));
			if (event == nullptr) {
				Sleep(left_ms);
			} else if (WaitForSingleObject(event, left_ms) == WAIT_OBJECT_0) {
				return true;
			}
			continue;
		}
		const HANDLE what[] = {event != nullptr ? event : m_timer, m_timer};
		if (WaitForMultipleObjects(event != nullptr ? 2 : 1, what, FALSE, INFINITE) == WAIT_OBJECT_0 && event != nullptr) {
			return true;
		}
	}
}

#else

Sleeper::Sleeper(uint32_t gather_us, bool exact): m_gather_us(gather_us) {
	if (exact) {
		prctl(PR_SET_TIMERSLACK, 1UL); // nanoseconds
	}
}

Sleeper::~Sleeper() {
	prctl(PR_SET_TIMERSLACK, 0UL); // what the thread had
}

bool Sleeper::Wait(uint64_t at_us, const UdpSocket* socket) {
	if (socket == nullptr) {
		timespec at = {};
		at.tv_sec   = static_cast<time_t>(at_us / 1000000);
		at.tv_nsec  = static_cast<long>(at_us % 1000000 * 1000);
		while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &at, nullptr) == EINTR) {
		}
		return false;
	}
	for (;;) {
		const uint64_t now  = NowUs();
		const uint64_t left = at_us > now ? at_us - now : 0;
		timespec       time = {};
		time.tv_sec         = static_cast<time_t>(left / 1000000);
		time.tv_nsec        = static_cast<long>(left % 1000000 * 1000);
		pollfd    one       = {static_cast<int>(socket->m_socket), POLLIN, 0};
		const int ready     = ppoll(&one, 1, at_us == NEVER ? nullptr : &time, nullptr);
		if (ready > 0) {
			return true;
		}
		if (ready == 0 || errno != EINTR) {
			return false;
		}
	}
}

#endif

} // namespace KytyLink
