#include "session/evenness.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t SECOND_US  = 1000000;
constexpr uint64_t SETTLES_US = 400000; // until then the pictures after a second have come, and the driver has said when they were seen
constexpr uint32_t STILL_US   = 500000; // the host sent nothing for so long: the title stood still, as while it loads
constexpr uint32_t SLOW_US    = 100000; // what is slower than this has no pace that somebody could see break
constexpr uint32_t BUCKET_US  = 500;
constexpr size_t   COVERED    = 8;      // in a row that were never seen: something was in front of the window

// The time between two moments that may be out of order.
uint32_t Between(uint64_t before, uint64_t after) {
	return static_cast<uint32_t>(std::min<uint64_t>(after - std::min(before, after), UINT32_MAX));
}

double Ms(uint32_t us) {
	return static_cast<double>(us) / 1000.0;
}

} // namespace

Evenness::Picture* Evenness::Find(uint32_t number) {
	auto& picture = m_pictures[number % ROOM];
	return number != 0 && picture.number == number ? &picture : nullptr;
}

void Evenness::Began(uint32_t number, uint32_t sent_us, uint64_t at_us) {
	if (auto& picture = m_pictures[number % ROOM]; picture.number < number) {
		picture  = {.number = number, .sent_us = sent_us};
		m_newest = std::max(m_newest, number);
		if (m_begin == 0) {
			m_begin = m_from = at_us;
		}
		m_last_at = std::max(m_last_at, at_us);
	}
}

void Evenness::Whole(uint32_t number, uint64_t at_us) {
	if (auto* const picture = Find(number); picture != nullptr) {
		picture->whole_at = at_us;
	}
}

void Evenness::Taken(uint32_t number, uint64_t at_us) {
	if (auto* const picture = Find(number); picture != nullptr) {
		picture->taken_at = at_us;
	}
}

void Evenness::Shown(uint32_t number, uint64_t at_us) {
	if (auto* const picture = Find(number); picture != nullptr) {
		picture->shown_at = at_us;
		picture->anew     = std::exchange(m_anew, false);
		m_last_at         = std::max(m_last_at, at_us);
	}
}

void Evenness::Seen(uint32_t number, uint64_t at_us, bool ever) {
	if (auto* const picture = Find(number); picture != nullptr && picture->shown_at != 0) {
		picture->seen_at = ever ? at_us : 0;
		picture->never   = !ever;
	}
}

// Those that are still known, by their numbers.
void Evenness::Sort(size_t& count) {
	count = 0;
	for (uint32_t number = m_newest - std::min<uint32_t>(m_newest, ROOM - 1); number <= m_newest; number++) {
		const auto* const picture = Find(number);
		if (picture == nullptr) {
			continue;
		}
		if (count != 0) {
			const auto& before = *m_row[count - 1];
			const auto  since  = static_cast<int32_t>(picture->sent_us - before.sent_us);
			m_steps[count]     = {static_cast<uint32_t>(std::max(since, 0)) / (number - before.number), number - before.number};
		} else {
			m_steps[0] = {};
		}
		m_row[count++] = picture;
	}
}

// How far apart the title's pictures are around this one. Of the times before it and those after it the slower counts, so that the first one of another pace is not a late
// one. 0: not known, or there is none, as while a title loads: then it draws now and then, and stands still between.
uint32_t Evenness::PaceAt(size_t i, size_t count) const {
	const size_t first = std::max<size_t>(i - std::min(i, BESIDE), 1);
	const size_t end   = std::min(i + 1 + BESIDE, count);
	uint32_t     pace  = 0;
	uint64_t     all   = 0;
	const auto   still = [](const Step& step) { return step.us >= STILL_US; };
	if (std::any_of(m_steps.begin() + static_cast<ptrdiff_t>(first), m_steps.begin() + static_cast<ptrdiff_t>(end), still)) {
		return 0;
	}
	const auto middle = [&](size_t from, size_t to) {
		std::array<uint32_t, BESIDE> some = {};
		size_t                       k    = 0;
		for (size_t j = from; j < to && k < BESIDE; j++, k++) { // in order of length
			size_t at = k;
			for (; at > 0 && some[at - 1] > m_steps[j].us; at--) {
				some[at] = some[at - 1];
			}
			some[at] = m_steps[j].us;
		}
		pace = k >= 3 ? std::max(pace, some[k / 2]) : pace;
	};
	middle(first, i);
	middle(i + 1, end);
	if (pace == 0 || pace > SLOW_US) {
		return 0;
	}
	// One that draws 40 for a screen of 60 has short and long ones in turn: then it is their mean.
	for (size_t j = first; j < end; j++) {
		all += std::min(m_steps[j].us, pace * 2);
	}
	return std::max(pace, static_cast<uint32_t>(all / (end - first)));
}

// Longer than this it is seen. A screen shows a picture for whole refreshes, now one more and now one less when the pace is no multiple of them: that is not a late one.
uint32_t Evenness::Limit(uint32_t pace_us) const {
	const uint64_t refresh = m_refresh_us;
	const uint64_t even    = refresh == 0 ? 0 : (uint64_t {pace_us} + refresh * 9 / 10) / refresh * refresh + refresh / 2;
	return static_cast<uint32_t>(std::max<uint64_t>(uint64_t {pace_us} * 145 / 100, even));
}

// The second from m_from on. False: it was even, or there was nothing to be judged.
bool Evenness::Judge(Second& second) {
	const auto within = [&](uint64_t at) { return at >= m_from && at < m_from + SECOND_US; };
	size_t     count  = 0;
	Sort(count);
	second               = {.at_s = static_cast<uint32_t>((m_from - m_begin) / SECOND_US), .from_us = m_from};
	bool           any   = false; // something was judged
	uint32_t       worst = 0;     // so much too long
	const Picture* whole = nullptr; // the last one that was,
	size_t         last  = count; // and the last one on the screen; `count`: none, or it is not known how long it stayed
	size_t         never = 0;     // in a row
	for (size_t i = 0; i < count; i++) {
		const auto& p = *m_row[i];
		if (within(p.whole_at)) {
			second.came++;
			if (whole != nullptr && m_steps[i].us < STILL_US) {
				second.came_gap_us = std::max(second.came_gap_us, Between(whole->whole_at, p.whole_at));
				second.sent_gap_us = std::max(second.sent_gap_us, m_steps[i].us);
			}
		}
		whole = p.whole_at != 0 ? &p : whole;
		if (p.anew) {
			last = count;
		}
		if (p.never && ++never >= COVERED) {
			last = count;
		}
		if (p.whole_at != 0 && within(p.shown_at)) {
			second.taken_us  = std::max(second.taken_us, Between(p.whole_at, p.taken_at));
			second.handed_us = std::max(second.handed_us, Between(p.whole_at, p.shown_at));
		}
		if (p.shown_at == 0 || p.never) {
			continue;
		}
		const bool   skipped = std::exchange(never, 0) != 0;
		const size_t from    = std::exchange(last, i);
		if (!within(p.shown_at)) {
			continue;
		}
		second.shown++;
		if (from == count) {
			continue;
		}
		// What became of it on the way from the one that was on the screen before it.
		const auto& before = *m_row[from];
		uint32_t    sent = 0, came = 0, lost = 0, replaced = 0;
		uint64_t    whole_before = before.whole_at;
		for (size_t j = from + 1; j <= i; j++) {
			const auto& one = *m_row[j];
			sent            = std::max(sent, m_steps[j].us);
			lost += m_steps[j].apart - 1 + (one.whole_at == 0 ? 1 : 0);
			replaced += one.whole_at != 0 && j != i ? 1 : 0;
			if (one.whole_at != 0) {
				came         = whole_before != 0 ? std::max(came, Between(whole_before, one.whole_at)) : came;
				whole_before = one.whole_at;
			}
		}
		second.lost += lost;
		second.replaced += replaced;
		if (sent >= STILL_US) {
			m_sum.still++;
			continue;
		}
		const bool     by_screen = before.seen_at != 0 && p.seen_at != 0;
		const uint32_t gap       = by_screen ? Between(before.seen_at, p.seen_at) : Between(before.shown_at, p.shown_at);
		const uint32_t pace      = PaceAt(i, count);
		// In its first second a connection finds out what the network can do. And between two of which it is not said when they were seen, none may be that was not.
		if (pace == 0 || m_from == m_begin || (skipped && !by_screen)) {
			continue;
		}
		any = true;
		m_sum.gaps++;
		m_by_screen += by_screen ? 1 : 0;
		m_counts[std::min<size_t>(gap / BUCKET_US, MOST_GAP - 1)]++;
		m_sum.longest_us    = std::max(m_sum.longest_us, gap);
		second.shown_gap_us = std::max(second.shown_gap_us, gap);
		if (gap <= Limit(pace)) {
			continue;
		}
		second.too_long++;
		if (const uint32_t over = gap - pace; over > worst) {
			const auto makes = [&](uint32_t us) { return us > pace && us - pace >= over / 2; };
			worst            = over;
			second.pace_us   = pace;
			second.where     = makes(sent) ? Where::Host : lost != 0 || makes(came) ? Where::Way : Where::Here;
		}
	}
	m_sum.seconds += any ? 1 : 0;
	if (second.too_long == 0) {
		return false;
	}
	m_sum.uneven++;
	m_sum.too_long += second.too_long;
	m_sum.by_where[static_cast<size_t>(second.where)]++;
	Sum::Bad bad {second.at_s, second.shown_gap_us};
	for (auto& one: m_sum.worst) {
		if (bad.gap_us > one.gap_us) {
			std::swap(bad, one);
		}
	}
	return true;
}

bool Evenness::TakeUneven(uint64_t now_us, Second& second) {
	while (m_begin != 0 && (m_over ? m_from <= m_last_at : m_from + SECOND_US + SETTLES_US <= now_us)) {
		const bool uneven = Judge(second);
		m_from += SECOND_US;
		if (uneven) {
			return true;
		}
	}
	return false;
}

// So long at most did all but the longest stay.
uint32_t Evenness::Within(uint32_t of_1000) const {
	const uint64_t want = (uint64_t {m_sum.gaps} * of_1000 + 999) / 1000;
	uint64_t       have = 0;
	for (size_t i = 0; i < m_counts.size() - 1; i++) {
		have += m_counts[i];
		if (have >= want) {
			return std::min(static_cast<uint32_t>((i + 1) * BUCKET_US), m_sum.longest_us);
		}
	}
	return m_sum.longest_us;
}

Evenness::Sum Evenness::All() const {
	Sum sum           = m_sum;
	sum.by_screen     = m_by_screen > sum.gaps / 2;
	sum.half_us       = Within(500);
	sum.most_us       = Within(990);
	sum.nearly_all_us = Within(999);
	return sum;
}

void Evenness::Say(const Second& s, std::span<char> text) {
	const char* const where = s.where == Where::Host ? "from the host" : s.where == Where::Way ? "on the way" : "here";
	std::snprintf(text.data(), text.size(),
	              "uneven at %u s, %s: %u stayed on the screen too long, up to %.1f ms at a pace of %.1f; longest gaps: sent %.1f, came %.1f ms; %u came, %u shown, %u replaced, %u lost; from whole to "
	              "taken %.1f ms at most, to the screen %.1f",
	              s.at_s, where, s.too_long, Ms(s.shown_gap_us), Ms(s.pace_us), Ms(s.sent_gap_us), Ms(s.came_gap_us), s.came, s.shown, s.replaced, s.lost, Ms(s.taken_us), Ms(s.handed_us));
}

void Evenness::Say(const Sum& s, std::span<char> text) {
	std::array<char, 100> worst = {};
	size_t                used  = 0;
	for (const auto& bad: s.worst) {
		if (bad.gap_us != 0 && used < worst.size()) {
			used += static_cast<size_t>(std::snprintf(worst.data() + used, worst.size() - used, "%s%.1f ms at %u s", used == 0 ? "; worst: " : ", ", Ms(bad.gap_us), bad.at_s));
		}
	}
	const double share = s.seconds != 0 ? 100.0 * s.uneven / s.seconds : 0;
	std::snprintf(text.data(), text.size(),
	              "evenness: %u of %u s uneven (%.1f %%), %u from the host, %u on the way, %u here; a picture stayed %.1f ms, 99 %% of them up to %.1f, 99.9 %% up to %.1f, the longest %.1f (%s)%s; "
	              "the title stood still %u times",
	              s.uneven, s.seconds, share, s.by_where[0], s.by_where[1], s.by_where[2], Ms(s.half_us), Ms(s.most_us), Ms(s.nearly_all_us), Ms(s.longest_us),
	              s.by_screen ? "by the screen" : "as handed to the screen", worst.data(), s.still);
}

bool FewLines::May(uint64_t now_us, uint32_t gap_us) {
	if (now_us >= m_minute_at) {
		m_minute_at = now_us + 60 * SECOND_US;
		m_minute    = 0;
	}
	if (m_minute < IN_A_MINUTE && m_all < IN_ALL) {
		m_minute++;
		m_all++;
		return true;
	}
	m_left_out.lines++;
	m_left_out.gap_us = std::max(m_left_out.gap_us, gap_us);
	return false;
}

FewLines::LeftOut FewLines::TakeLeftOut() {
	return std::exchange(m_left_out, {});
}

} // namespace KytyLink
