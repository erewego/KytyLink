#ifndef KYTYLINK_APP_PADS_PADNUMBERS_H_
#define KYTYLINK_APP_PADS_PADNUMBERS_H_

#include "protocol/pads.h"

#include <array>
#include <cstdint>
#include <cstring>

namespace KytyLink {

// Which one a pad is, for as long as it can be told: its serial number, or where it is plugged in, or what it is. Cut where it is too long.
using PadIdentity = std::array<char, 128>;

// Gives the pads their numbers. One that comes back gets the number it had, unless another has it by now; any other gets the one that is free for
// the longest time, so that nothing of the last pad with it is still on its way.
class PadNumbers {
public:
	// MAX_PADS: all are given.
	uint8_t Take(const PadIdentity& who) {
		uint8_t best = MAX_PADS;
		for (uint8_t i = 0; i < MAX_PADS; i++) {
			const auto& n = m_numbers[i];
			if (!n.taken && n.freed != 0 && std::strcmp(n.who.data(), who.data()) == 0) {
				best = i;
				break;
			}
			if (!n.taken && (best == MAX_PADS || n.freed < m_numbers[best].freed)) {
				best = i;
			}
		}
		return Give(best, who);
	}
	// Before any other: the one that they would get last.
	uint8_t TakeLast(const PadIdentity& who) { return Give(MAX_PADS - 1, who); }
	void Free(uint8_t number) {
		if (number < MAX_PADS && m_numbers[number].taken) {
			m_numbers[number].taken = false;
			m_numbers[number].freed = ++m_frees;
		}
	}

private:
	struct Number {
		bool        taken = false;
		uint64_t    freed = 0; // the count of Free then; 0: never given
		PadIdentity who   = {};
	};

	uint8_t Give(uint8_t number, const PadIdentity& who) {
		if (number < MAX_PADS) {
			m_numbers[number].taken = true;
			m_numbers[number].who   = who;
		}
		return number;
	}

	std::array<Number, MAX_PADS> m_numbers;
	uint64_t                     m_frees = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_PADNUMBERS_H_
