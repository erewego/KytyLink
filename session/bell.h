#ifndef KYTYLINK_SESSION_BELL_H_
#define KYTYLINK_SESSION_BELL_H_

#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace KytyLink {

// Wakes one thread that waits, from any other. A ring while nobody waits is kept, and several count as one.
//
// Not the standard's condition variable alone: on Windows that wakes up to 15 ms late when nobody rings, which is a refresh of the screen.
class Bell {
public:
	Bell();
	~Bell();
	Bell(const Bell&)            = delete;
	Bell& operator=(const Bell&) = delete;

	void Ring();
	// Until it rings or until then (NowUs). True: it rang since the last call that said so.
	bool Wait(uint64_t until_us);

private:
	std::mutex              m_mutex;
	std::condition_variable m_wake;
	bool                    m_rang  = false;
	[[maybe_unused]] void*  m_event = nullptr; // Windows
	[[maybe_unused]] void*  m_timer = nullptr; // Windows; null: before 10 (1803)
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_BELL_H_
