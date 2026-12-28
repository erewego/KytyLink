#ifndef KYTYLINK_SESSION_NETWORKSIGN_H_
#define KYTYLINK_SESSION_NETWORKSIGN_H_

#include "session/evenness.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace KytyLink {

// Whether the player is to be told that the network is the trouble. Each second is bad or it is not: the connection's own figures say so at its end (Quality), and Evenness some time
// later, when it has seen pictures come late that the host had sent in time. A second that both speak of counts once. What the host or this app was late with is not the network's, and a title
// that stands still or loads has no pictures that could be late.
//
// The sign comes with the third bad second of five and goes after five in a row without one. So it stays for five seconds at least, and a single hitch does not bring it.
class NetworkSign {
public:
	static constexpr size_t SECONDS = 5;
	static constexpr size_t MOST    = 3; // bad ones

	void Begin() { *this = NetworkSign(); } // a new connection
	// The figures of the second that ends now.
	void Second(uint64_t now_us, bool bad);
	// What Evenness has found out.
	void Uneven(const Evenness::Second& second);

	[[nodiscard]] bool Is() const { return m_is; }

private:
	struct One {
		uint64_t end_us = 0; // 0: there was none
		bool     bad    = false;
	};
	void Count(uint64_t from_us);
	void Look();

	std::array<One, SECONDS> m_last    = {}; // the newest first
	std::array<uint64_t, 3>  m_waiting = {}; // when uneven seconds began that the figures have not come to the end of; 0: none
	bool                     m_is      = false;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_NETWORKSIGN_H_
