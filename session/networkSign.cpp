#include "session/networkSign.h"

#include "session/meeting.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace KytyLink {

namespace {
constexpr uint64_t SECOND_US = 1000000;
constexpr uint32_t FROZEN_US = 100000; // a picture that stays for so long is seen by itself. Else one in 20 has to stay too long, as many as may have holes
// Of the bytes that a picture's size asks for (UsualBytes: in SDR one bit a pixel). With less than 30 % small letters fray, thin lines lose their colour, and edges get a halo; with 40 a picture is softer, and that
// is seen only beside the whole one (full_colour coarse, tests/full-colour.cpp).
constexpr uint32_t COARSE_SHARE = 30;
constexpr uint32_t FINE_SHARE   = 35; // and from here on it is not said any more, so that it does not change with each second
constexpr uint32_t ALL_SHARE    = 95; // of what the host may give it: with more the network takes nothing away, and a picture that is coarse all the same is so by the player's ceiling

int Describe(const Weakness& w, std::span<char> text) {
	switch (w.why) {
		case Weakness::Why::None:
		case Weakness::Why::Count: return 0;
		case Weakness::Why::Silent: return std::snprintf(text.data(), text.size(), "nothing came");
		case Weakness::Why::Lost: return std::snprintf(text.data(), text.size(), "%u.%u %% of the data lost", w.number / 10, w.number % 10);
		case Weakness::Why::Holes: return std::snprintf(text.data(), text.size(), "%u of %u pictures with holes", w.number, w.of);
		case Weakness::Why::Coarse: return std::snprintf(text.data(), text.size(), "coarse, with %u %% of the bytes", w.number);
		case Weakness::Why::LeftOut: return std::snprintf(text.data(), text.size(), "%u of %u pictures left out by the host", w.number, w.of);
		case Weakness::Why::Late: return std::snprintf(text.data(), text.size(), "%u of %u pictures late on the way", w.number, w.of);
	}
	return 0;
}
} // namespace

void Coarseness::Second(const Agreement& agreed, const NetworkFigures* network) {
	if (network == nullptr) {
		m_is = m_is && ++m_untold < 2;
		return;
	}
	m_untold = 0;
	// The host's share is of what the picture would have in 4:2:0. (In 4:4:4 as many bytes look about the same.) The ceiling is in it, for the eye does not know who took the bytes away.
	const uint64_t may = IsFullColour(agreed.codec) ? uint64_t {agreed.picture_bytes} * 2 / 3 : agreed.picture_bytes;
	m_share            = static_cast<uint32_t>(std::min<uint64_t>(may * network->share / std::max<uint64_t>(UsualBytes(agreed.colour, agreed.width, agreed.height), 1), 100));
	m_is               = network->share < ALL_SHARE && m_share < (m_is ? FINE_SHARE : COARSE_SHARE);
}

Weakness WithHoles(uint32_t seen, uint32_t some, uint32_t shown) {
	if (uint64_t {seen} * 20 > shown) {
		return {Weakness::Why::Holes, seen, shown};
	}
	// A few pieces are not seen in one picture. Whether they are not when each one lacks some, always at another place, nobody has looked at. (Not for one or two: a title may stand still.)
	if (some > 2 && uint64_t {some} * 2 > shown) {
		return {Weakness::Why::Holes, some, shown};
	}
	return {};
}

void NetworkSign::Second(uint64_t now_us, const Weakness& why) {
	std::shift_right(m_last.begin(), m_last.end(), 1);
	m_last[0] = {.end_us = now_us, .why = why};
	Add(why);
	for (auto& late: m_waiting) {
		if (late.from_us != 0 && late.from_us + SECOND_US <= now_us) {
			Count(std::exchange(late, {}));
		}
	}
	Look();
}

void NetworkSign::Uneven(const Evenness::Second& second) {
	if (second.where != Evenness::Where::Way || (second.too_long * 20 <= second.shown && second.shown_gap_us < FROZEN_US)) {
		return;
	}
	const Late late {second.from_us, {Weakness::Why::Late, second.too_long, second.shown}};
	if (second.from_us + SECOND_US <= m_last[0].end_us) {
		Count(late);
		Look();
	} else if (const auto free = std::ranges::find(m_waiting, 0u, &Late::from_us); free != m_waiting.end()) {
		*free = late;
	}
}

// The two count their seconds from different moments: so this one lies in two of the others. If one of them is bad already, that was this.
void NetworkSign::Count(const Late& late) {
	const uint64_t from_us = late.from_us;
	One*           most    = nullptr;
	uint64_t       shares  = 0;
	for (auto& one: m_last) {
		const uint64_t end   = std::min(one.end_us, from_us + SECOND_US);
		const uint64_t begin = std::max(one.end_us - std::min(one.end_us, SECOND_US), from_us);
		if (end <= begin) {
			continue;
		}
		if (one.IsBad()) {
			return;
		}
		if (end - begin > shares) {
			shares = end - begin;
			most   = &one;
		}
	}
	if (most != nullptr) {
		most->why = late.why;
		Add(late.why);
	}
}

void NetworkSign::Add(const Weakness& why) {
	if (m_is && why.why != Weakness::Why::None) {
		auto& sum = m_sums[static_cast<size_t>(why.why)];
		sum.seconds++;
		sum.last = why;
	}
}

void NetworkSign::Look() {
	const auto bad = static_cast<size_t>(std::ranges::count_if(m_last, &One::IsBad));
	const bool was = std::exchange(m_is, m_is ? bad != 0 : bad >= MOST);
	if (m_is && !was) {
		m_came_us = m_last[0].end_us;
		m_sums    = {};
		for (size_t i = m_last.size(); i-- > 0;) {
			Add(m_last[i].why);
		}
	}
}

bool NetworkSign::Say(std::span<char> text, bool over) {
	const bool is = m_is && !over;
	if (is == m_said) {
		return false;
	}
	m_said           = is;
	size_t     used  = 0;
	const auto rest  = [&] { return text.subspan(used); };
	const auto wrote = [&](int size) { used += std::min(static_cast<size_t>(std::max(size, 0)), text.size() - used - 1); };
	if (is) {
		wrote(std::snprintf(text.data(), text.size(), "weak network: begins. Weak of the last %zu s:", SECONDS));
	} else {
		wrote(std::snprintf(text.data(), text.size(), "weak network: over after %.0f s. Weak in all, those before it too:", static_cast<double>(m_last[0].end_us - m_came_us) / 1e6));
	}
	const char* between = " ";
	for (const auto& sum: m_sums) {
		if (sum.seconds != 0) {
			wrote(std::snprintf(rest().data(), rest().size(), "%s%u (%s", between, sum.seconds, sum.seconds > 1 ? "the last: " : ""));
			wrote(Describe(sum.last, rest()));
			wrote(std::snprintf(rest().data(), rest().size(), ")"));
			between = ", ";
		}
	}
	return true;
}

} // namespace KytyLink
