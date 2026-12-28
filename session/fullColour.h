#ifndef KYTYLINK_SESSION_FULLCOLOUR_H_
#define KYTYLINK_SESSION_FULLCOLOUR_H_

#include <cstdint>

namespace KytyLink {

// Whether the network carries pictures in full colour (4:4:4), for a host whose app wants them. They take half as many bytes again, and with too few of those they look worse than 4:2:0
// does. That is not to be found out by showing them.
//
// So 4:2:0 goes out first, in two thirds of its time: then it is as fast on its way as full colour would be (RateControl::Try), and looks as good as ever. When such a second came without
// waiting, full colour follows, about a second after the first picture. A network that is quick for a moment only shows it then: two bad seconds in a row are enough at first, and three of
// five once it has carried large pictures for a while. The next try is after one minute, then two, four and eight, and then every ten. What does not pass costs the player nothing.
//
// A second without pictures says nothing: the title stands still, or loads. What is short of memory, and a title that is slow by itself, never comes here as the network's fault.
class FullColour {
public:
	struct Second {
		uint32_t pictures = 0;     // that went out
		uint32_t left_out = 0;     // or did not, since the network was busy
		uint32_t share    = 100;   // so many per cent of the bytes that were asked for was a picture allowed on average, as far as it is up to the network
		uint32_t tried    = 0;     // RateControl::Tried
		uint32_t waited   = 0;
		bool     large    = false; // the pictures used at least half of what they may have
	};

	void Begin(); // for a new connection, and when the player has changed what he wants: it is tried at once
	// What pictures in full colour take now. Much less than what was too much: it is tried at once. More than what was tried: 4:2:0 first, once more.
	void Asks(uint64_t kbit);
	void Look(uint64_t now_us, const Second& second);

	[[nodiscard]] bool May() const { return m_state == State::Runs; }
	[[nodiscard]] bool Tries() const { return m_state == State::Tries; }
	[[nodiscard]] bool TooSlow() const { return m_too_slow; } // the network was, the last time

private:
	enum class State : uint8_t { Tries, Runs, Rests };

	void Rest(uint64_t now_us);

	State    m_state    = State::Tries;
	bool     m_too_slow = false;
	bool     m_proven   = false; // it has carried large pictures for a while
	uint32_t m_seconds  = 0;     // that failed, or, while it runs, that were good and large
	uint32_t m_below    = 0;     // in a row, in which 4:2:0 did not get what it asks for either
	uint32_t m_bad      = 0;     // of the last ones, a bit for each, the newest lowest
	uint64_t m_from     = 0;     // it runs since then
	uint64_t m_until    = 0;     // it rests
	uint64_t m_pause    = 0;     // the last one; 0: none lately
	uint64_t m_kbit     = 0;
	uint64_t m_judged   = 0;     // what was tried, or was too much
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_FULLCOLOUR_H_
