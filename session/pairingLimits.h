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
// - After MOST_WRONG wrong codes there is none for SHUT_US, for nobody: 5 in 10 minutes are 720 in a day, of a million.
// - Whom the player at the host has turned away waits for SHUT_US.
//
// A device is its address here, for a stranger has nothing else that he cannot change at will. In a home network with IPv6 he can also have ever new addresses;
// OTHERS_US holds for him then.
class PairingLimits {
public:
	static constexpr uint64_t CODE_US    = 120000000;
	static constexpr uint64_t SAME_US    = 60000000;
	static constexpr uint64_t OTHERS_US  = 10000000;
	static constexpr uint64_t SHUT_US    = 600000000;
	static constexpr uint32_t MOST_WRONG = 5;

	struct No {
		NotNow   why     = NotNow::Later;
		uint64_t left_us = 0;
	};
	// Nothing: a code may be shown to this one.
	[[nodiscard]] std::optional<No> MayAsk(const Address& from, uint64_t now_us) const;

	void Shown(const Address& from, uint64_t now_us);
	// What became of it: one of these four, or nothing when the host itself wants no more of it.
	void NotTried(const Address& from, uint64_t now_us);
	void TurnedAway(const Address& from, uint64_t now_us);
	void Wrong(const Address& from, uint64_t now_us);
	void Right(const Address& from);

	// How long nobody gets a code because of wrong ones; 0: that is not so.
	[[nodiscard]] uint64_t ShutFor(uint64_t now_us) const { return m_shut_until > now_us ? m_shut_until - now_us : 0; }

private:
	struct Waits {
		Address  who;
		uint64_t until     = 0;
		uint32_t not_tried = 0; // so many of his codes in a row
	};
	// So many can wait at once. The one with the least left goes.
	static constexpr size_t MOST_WAIT = 64;

	Waits& PlaceOf(const Address& who);
	void   Tried(const Address& from);

	std::array<Waits, MOST_WAIT> m_waits        = {};
	uint64_t                     m_others_until = 0;
	uint64_t                     m_shut_until   = 0;
	uint64_t                     m_wrong_at     = 0; // the last one
	uint32_t                     m_wrong        = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_PAIRINGLIMITS_H_
