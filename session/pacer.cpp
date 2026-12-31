#include "session/pacer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace KytyLink {

namespace {

constexpr uint32_t STILL_US = 100000;  // the title stood still, or is so slow that it has no pace
constexpr int32_t  JUMP_US  = 1000000; // so far from the one before: one of the two clocks was set to another time, or this machine slept

double Ms(uint64_t us) {
	return static_cast<double>(us) / 1000.0;
}

} // namespace

void Pacer::Began(uint32_t number, uint32_t started_us) {
	const uint32_t apart = number - m_number;
	const auto     since = static_cast<int32_t>(started_us - m_started_us);
	if (m_number != 0 && number > m_number && since > 0 && static_cast<uint32_t>(since) < STILL_US) { // (what was lost between them was the title's as well)
		m_steps_sum -= m_steps_count == ROOM ? m_steps[m_steps_at] : 0;
		m_steps[m_steps_at] = static_cast<uint32_t>(since) / apart;
		m_steps_sum += m_steps[m_steps_at];
		m_steps_at    = (m_steps_at + 1) % ROOM;
		m_steps_count = std::min(m_steps_count + 1, ROOM);
	}
	if (number > m_number) {
		m_number     = number;
		m_started_us = started_us;
	}
}

void Pacer::Forget() {
	m_late_count = 0;
	m_uneven     = true;
}

uint64_t Pacer::Whole(uint32_t due_us, uint64_t whole_at, Pacing pacing) {
	const uint32_t since = static_cast<uint32_t>(whole_at) - due_us; // and how far the clocks are apart; it may run over
	if (const auto last = m_late_count != 0 ? m_late[(m_late_count - 1) % ROOM] : 0; std::abs(int64_t {static_cast<int32_t>(since - m_base)} - last) > JUMP_US) {
		Forget();
	}
	if (m_late_count == 0) {
		m_base = since;
	}
	const auto   late   = static_cast<int32_t>(since - m_base);
	const size_t count  = std::min(m_late_count, ROOM);
	uint64_t     moment = whole_at;
	if (const uint32_t pace = PaceUs(); count >= LEAST && pace != 0) {
		auto       sorted = m_late;
		const auto end    = sorted.begin() + static_cast<ptrdiff_t>(count);
		const auto place  = [&](size_t at) {
			std::nth_element(sorted.begin(), sorted.begin() + static_cast<ptrdiff_t>(at), end);
			return int64_t {sorted[at]};
		};
		const int64_t middle = place(count / 2);
		const auto    near   = static_cast<size_t>(std::count_if(sorted.begin(), end, [&](int32_t one) { return std::abs(one - middle) <= NEAR_US; }));
		m_uneven             = near * 100 < count * (m_uneven ? EVEN_NOW : UNEVEN_AGAIN);
		if (m_uneven) {
			const int64_t early = place(count * (pacing == Pacing::Even ? EVEN : AUTOMATIC) / 100) - late;
			moment += static_cast<uint64_t>(std::clamp<int64_t>(early, 0, static_cast<int64_t>(std::min<uint64_t>(MOST_US, pace / 2))));
		}
	}
	m_late[m_late_count++ % ROOM] = late;
	return moment;
}

bool Pacer::EvenFits(uint64_t refresh_us) {
	const uint64_t pace = PaceUs();
	if (pace == 0 || refresh_us == 0) {
		m_even_fits = true; // nothing speaks against it yet
	} else {
		m_even_fits = pace * 100 >= refresh_us * (m_even_fits ? 135 : 145);
	}
	return m_even_fits;
}

void PacedSum::Note(Counts& counts, int64_t us) {
	counts[static_cast<size_t>(std::clamp<int64_t>((us - LEAST_US) / BUCKET_US, 0, BUCKETS - 1))]++;
}

void PacedSum::Shown(bool paced, int64_t whole_us, int64_t shown_us) {
	Note(m_shown[paced ? 1 : 0], shown_us);
	Note(m_were_whole[paced ? 1 : 0], whole_us);
}

PacedSum::Way PacedSum::Of(const Counts& counts) {
	Way way;
	for (const uint32_t n: counts) {
		way.pictures += n;
	}
	const auto place = [&](uint32_t of_100) { // the bucket up to which there are so many
		const uint64_t want = (uint64_t {way.pictures} * of_100 + 99) / 100;
		uint64_t       have = 0;
		size_t         i    = 0;
		while (i + 1 < BUCKETS && (have += counts[i]) < want) {
			i++;
		}
		return static_cast<int64_t>(i);
	};
	if (way.pictures == 0) {
		return way;
	}
	const auto us     = [](int64_t bucket) { return static_cast<uint32_t>(std::max<int64_t>(LEAST_US + bucket * BUCKET_US + BUCKET_US / 2, 0)); };
	const auto middle = place(50);
	way.half_us       = us(middle);
	way.most_us       = us(place(95));
	for (int64_t i = std::max<int64_t>(middle - TIGHT_US / BUCKET_US, 0); i <= std::min<int64_t>(middle + TIGHT_US / BUCKET_US, BUCKETS - 1); i++) {
		way.in_time += counts[static_cast<size_t>(i)];
	}
	return way;
}

void PacedSum::Say(std::span<char> text) const {
	std::snprintf(text.data(), text.size(), "due times: %u of %u pictures had one; %u waited, %.1f ms on average", m_due, m_whole, m_waited, Ms(m_waited != 0 ? m_waited_us / m_waited : 0));
}

bool PacedSum::Say(bool paced, std::span<char> text) const {
	const auto share = [](const Way& way) { return way.pictures != 0 ? 100.0 * way.in_time / way.pictures : 0; };
	const Way  whole = AsWhole(paced);
	const Way  shown = AsShown(paced);
	if (shown.pictures != 0) {
		std::snprintf(text.data(), text.size(),
		              "%s waiting: %u pictures, within %d ms of their time %.1f %% as they came and %.1f %% on the screen; from due to the screen %.1f ms in the middle and %.1f for all but one of 20, as they came %.1f and %.1f",
		              paced ? "with" : "without", shown.pictures, static_cast<int>(TIGHT_US / 1000), share(whole), share(shown), Ms(shown.half_us), Ms(shown.most_us), Ms(whole.half_us), Ms(whole.most_us));
	}
	return shown.pictures != 0;
}

} // namespace KytyLink
