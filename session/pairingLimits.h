#ifndef KYTYLINK_SESSION_PAIRINGLIMITS_H_
#define KYTYLINK_SESSION_PAIRINGLIMITS_H_

#include "protocol/pairing.h"
#include "transport/address.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace KytyLink {

// When a host may show a code. Whoever is in the network can ask for one, so this keeps the screen and the million codes from him:
//
// - One code at a time, good for one try and for CODE_US.
// - Who asked and did not try his code gets the next one SAME_US after that one went, then after twice as long and so on, up to SHUT_US; whoever else after
//   OTHERS_US. It counts from when the code goes: else one who only asks has the next one as soon as the first has run out, and nobody else ever gets any.
//   Who tried it may ask again at once: that is a player with slow fingers, and the next rule counts his tries.
// - Who has typed MOST_WRONG wrong codes, each less than SHUT_US after the one before, gets none for a while, and nobody else is kept waiting for that: one minute the
//   first time, then twice as long each time, up to SHUT_US. A right code of his, or CALM_US without a wrong one, and it begins at one minute again.
// - After MANY_WRONG wrong codes of all together, each less than CALM_US after the one before, a new one comes SLOW_US after the last at the earliest, whoever asks, until
//   there was no wrong one for CALM_US. This shuts nobody out, and holds for one who has ever new addresses as well: MANY_WRONG and one a minute, 1,460 tries in a day, of
//   a million. A right code changes nothing about it, for it may be another one's.
// - Whom the player at the host has turned away waits for SHUT_US, and whoever else for OTHERS_US from then on.
// - Who has to wait for others is in line, and the next code is for the first one there. He keeps his place as long as he comes when he was told to, or LATE_US after that
//   at most. Who has had a code is behind all others that wait. So nobody is passed over because a stranger asks more often: each one before him costs him
//   CODE_US + OTHERS_US at most. Only when the line is full, of MOST_IN_LINE addresses, is it luck who gets the next place in it.
//
// A device is its address here, for a stranger has nothing else that he cannot change at will. He can have several: IPv4 and IPv6, and with IPv6 ever new ones.
// OTHERS_US, the slow codes and the line hold for him then.
class PairingLimits {
public:
	static constexpr uint64_t CODE_US      = 120000000;
	static constexpr uint64_t SAME_US      = 60000000;
	static constexpr uint64_t OTHERS_US    = 10000000;
	static constexpr uint64_t SHUT_US      = 600000000;
	static constexpr uint64_t CALM_US      = 3600000000;
	static constexpr uint64_t SLOW_US      = 60000000;
	static constexpr uint64_t LINE_US      = 10000000; // so often one asks who has others before him, or while a code is there: nobody knows when it goes
	static constexpr uint64_t LATE_US      = 5000000;
	static constexpr uint32_t MOST_WRONG   = 5;
	static constexpr uint32_t MANY_WRONG   = 20;
	static constexpr size_t   MOST_IN_LINE = 64;
	// So many addresses are remembered. The one with the least left to wait goes, and of those that need not wait the one that was here the longest ago. A stranger
	// cannot push out one that is locked before its time: for each new address he needs a code, and there are not that many in SHUT_US.
	static constexpr size_t MOST_DEVICES = 64;

	struct No {
		NotNow   why     = NotNow::Later; // or Shut, for this one alone
		uint64_t left_us = 0;             // then it is to ask again
	};
	// Nothing: a code may be shown to this one, now. Else it is in line, if it has not to wait for its own sake. `busy`: there is a code on the screen.
	std::optional<No> Ask(const Address& from, bool busy, uint64_t now_us);

	void Shown(const Address& from, uint64_t now_us);
	// What became of it: one of these four, or nothing when the host itself wants no more of it.
	void NotTried(const Address& from, uint64_t now_us);
	void TurnedAway(const Address& from, uint64_t now_us);
	// For how long this one gets no code now; 0: it may ask again.
	uint64_t Wrong(const Address& from, uint64_t now_us);
	void     Right(const Address& from);

	[[nodiscard]] bool IsSlow(uint64_t now_us) const { return m_wrong >= MANY_WRONG && now_us < m_wrong_at + CALM_US; }

private:
	struct Device {
		Address  who;
		uint64_t until     = 0; // it waits; also a time that has gone
		NotNow   why       = NotNow::Later;
		uint32_t not_tried = 0; // so many of its codes in a row
		uint32_t wrong     = 0; // the same
		uint32_t shuts     = 0; // so often it was locked, one soon after the other
		uint64_t wrong_at  = 0; // the last one
	};
	struct Place {
		Address  who;
		uint64_t number = 0; // the least one is the first
		uint64_t until  = 0; // it is his. A time that has gone: it is free
	};

	Device* Find(const Address& who);
	Device& PlaceOf(const Address& who);

	std::array<Device, MOST_DEVICES> m_devices      = {};
	std::array<Place, MOST_IN_LINE>  m_line         = {};
	uint64_t                         m_came         = 0; // the last number
	uint64_t                         m_others_until = 0;
	uint64_t                         m_shown_at     = 0; // the last code
	uint32_t                         m_wrong        = 0; // of all together, up to MANY_WRONG
	uint64_t                         m_wrong_at     = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_PAIRINGLIMITS_H_
