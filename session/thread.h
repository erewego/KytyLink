#ifndef KYTYLINK_SESSION_THREAD_H_
#define KYTYLINK_SESSION_THREAD_H_

#include <cstdint>

namespace KytyLink {

// A thread that may not come about: std::thread ends the program then, and that would be the title's. Not to be moved while it runs.
class Thread {
public:
	Thread() = default;
	~Thread() { Join(); }
	Thread(const Thread&)            = delete;
	Thread& operator=(const Thread&) = delete;

	// Calls (of.*Run)(). False: the system has no thread to give. `name`: 15 letters at most, for a debugger.
	template <auto Run, typename T>
	bool Start(T& of, const char* name) {
		return Begin([](void* object) { (static_cast<T*>(object)->*Run)(); }, &of, name);
	}
	// Waits for its end, if there is one. Not from the thread itself.
	void               Join();
	[[nodiscard]] bool IsThere() const { return m_there; }

private:
	bool Begin(void (*run)(void*), void* object, const char* name);

	bool      m_there  = false;
	uintptr_t m_handle = 0;
	void (*m_run)(void*)  = nullptr;
	void*       m_object  = nullptr;
	const char* m_name    = nullptr;

	friend struct ThreadStart;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_THREAD_H_
