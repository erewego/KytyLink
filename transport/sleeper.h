#ifndef KYTYLINK_TRANSPORT_SLEEPER_H_
#define KYTYLINK_TRANSPORT_SLEEPER_H_

#include "protocol/clock.h"

#include <cstdint>

namespace KytyLink {

class UdpSocket;

// The clock for everything that protocol/ wants the time of.
uint64_t NowUs();

// Sleeps for a thread that sends in groups 125 us apart. Each such thread makes its own, itself: on Linux the system would otherwise let
// it wake 50 us late to save power.
//
// It never wakes early. How late depends on the system: some microseconds on Linux, up to half a millisecond on Windows, more when all
// processors are busy. The caller then finds more than one group due and sends them at once; PictureSender moves its plan back
// when it is more than 2 ms. Nothing here waits in a loop to be more exact: that would cost a title a processor.
class Sleeper {
public:
	// `gather_us`: with a socket, look at it so long after the last time at the soonest. Whoever receives pictures is otherwise woken for nearly
	// each datagram; with 200 it takes less than half of the processor's time, and a picture is there 0.1 ms later (Windows: 0.7).
	// `exact`: false for a test of what is left without the system's exact timer, which Windows before 10 (1803) does not have.
	explicit Sleeper(uint32_t gather_us = 0, bool exact = true);
	~Sleeper();
	Sleeper(const Sleeper&)            = delete;
	Sleeper& operator=(const Sleeper&) = delete;

	// Returns the time.
	uint64_t Until(uint64_t at_us);
	// Or until something came on the socket: true.
	bool Until(uint64_t at_us, const UdpSocket& socket);

private:
	bool Wait(uint64_t at_us, const UdpSocket* socket);

	uint32_t               m_gather_us;
	uint64_t               m_looked_at = 0;
	[[maybe_unused]] void* m_timer     = nullptr; // Windows
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_SLEEPER_H_
