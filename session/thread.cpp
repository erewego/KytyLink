#include "session/thread.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#else
#include <pthread.h>
#endif

#include <cstring>

namespace KytyLink {

struct ThreadStart {
#ifdef _WIN32
	static unsigned __stdcall Run(void* thread) {
#else
	static void* Run(void* thread) {
		pthread_setname_np(pthread_self(), static_cast<Thread*>(thread)->m_name);
#endif
		const auto& t = *static_cast<Thread*>(thread);
		t.m_run(t.m_object);
		return {};
	}
};

bool Thread::Begin(void (*run)(void*), void* object, const char* name) {
	Join();
	m_run    = run;
	m_object = object;
	m_name   = name;
#ifdef _WIN32
	m_handle = _beginthreadex(nullptr, 0, &ThreadStart::Run, this, 0, nullptr);
	m_there  = m_handle != 0;
#else
	pthread_t thread = {};
	m_there          = pthread_create(&thread, nullptr, &ThreadStart::Run, this) == 0;
	static_assert(sizeof(thread) <= sizeof(m_handle));
	std::memcpy(&m_handle, &thread, sizeof(thread));
#endif
	return m_there;
}

void Thread::Join() {
	if (!m_there) {
		return;
	}
	m_there = false;
#ifdef _WIN32
	const auto handle = reinterpret_cast<HANDLE>(m_handle);
	WaitForSingleObject(handle, INFINITE);
	CloseHandle(handle);
#else
	pthread_t thread = {};
	std::memcpy(&thread, &m_handle, sizeof(thread));
	pthread_join(thread, nullptr);
#endif
}

} // namespace KytyLink
