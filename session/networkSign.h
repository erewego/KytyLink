#ifndef KYTYLINK_SESSION_NETWORKSIGN_H_
#define KYTYLINK_SESSION_NETWORKSIGN_H_

#include "app/ui/data.h"
#include "protocol/agreement.h"
#include "protocol/figures.h"
#include "session/evenness.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// Whether pictures are seen to be coarse because the network does not carry more, by what the host says once a second. Not by what was wanted: with half of that a picture looks nearly as good.
class Coarseness {
public:
	// `network`: null when the host has said nothing. Its word may come a little after its time, and none comes while the title stands still.
	void Second(const Agreement& agreed, const NetworkFigures* network);

	[[nodiscard]] bool     Is() const { return m_is; }
	[[nodiscard]] uint32_t Share() const { return m_share; } // so many per cent of the bytes that their size asks for do the pictures have

private:
	bool     m_is     = false;
	uint32_t m_share  = 100;
	uint32_t m_untold = 0; // seconds
};

// Whether a second is bad for the pictures that came without some of their pieces: `seen` had so many missing that one sees it, `some` had any.
Weakness WithHoles(uint32_t seen, uint32_t some, uint32_t shown);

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
	void Second(uint64_t now_us, const Weakness& why);
	// What Evenness has found out.
	void Uneven(const Evenness::Second& second);

	[[nodiscard]] bool Is() const { return m_is; }
	// A line for the report when it has come or gone since the last call, with how many seconds were bad for which reason. False: it has not. `over`: the connection is, and the sign with it.
	bool Say(std::span<char> text, bool over = false);

private:
	struct One {
		uint64_t end_us = 0; // 0: there was none
		Weakness why    = {};

		[[nodiscard]] bool IsBad() const { return why.why != Weakness::Why::None; }
	};
	struct Late {
		uint64_t from_us = 0; // 0: none
		Weakness why     = {};
	};
	struct Sum { // of the seconds that were bad for one reason
		uint32_t seconds = 0;
		Weakness last    = {};
	};
	void Count(const Late& late);
	void Add(const Weakness& why);
	void Look();

	std::array<One, SECONDS> m_last    = {}; // the newest first
	std::array<Late, 3>      m_waiting = {}; // uneven seconds that the figures have not come to the end of
	bool                     m_is      = false;
	bool                     m_said    = false; // Say has told that it is there
	uint64_t                 m_came_us = 0;
	std::array<Sum, static_cast<size_t>(Weakness::Why::Count)> m_sums = {}; // since it came, and of those that brought it
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_NETWORKSIGN_H_
