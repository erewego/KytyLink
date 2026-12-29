#include "protocol/rate.h"

#include <algorithm>
#include <cstdio>

namespace KytyLink {

namespace {

constexpr uint64_t SILENCE_US     = 100000; // without a report, while pictures go out
constexpr uint32_t SILENT_PICTURES = 4;     // and so many went out, for a title that draws slowly or paused
constexpr uint64_t HOLD_US        = 500000; // after going down
constexpr uint32_t HOLES_ROUND    = 128; // pictures
constexpr uint32_t ROUNDS_QUIET   = 8;
constexpr uint64_t LEFT_OUT_US    = 1000000; // so long the status speaks of a picture that was left out
constexpr uint32_t STEPS          = 480; // pictures from nothing to all
constexpr uint32_t ALL            = 65536;
constexpr uint32_t LEAST_MEASURED = 16 * 1024; // bytes of a picture that arrived, to say anything about the rate
constexpr uint64_t MOST_QUEUE_US  = 250000; // that pictures are left out for, after the last report
constexpr uint32_t LEAST_PATIENCE = 4;      // reports in a row with a long round trip, before the queue is emptied;
constexpr uint32_t MOST_PATIENCE  = 64;     // twice as many each time that it came at once: spells of a longer way are not worth pictures

constexpr uint32_t START_PERCENT = 65;
constexpr uint32_t LEAST_PERCENT = 55;
constexpr uint32_t MOST_PERCENT  = 72;
constexpr uint32_t SHARE_EVERY   = 4;    // pictures; then it moves by one
constexpr uint32_t NOTICE_US      = 2000; // to see that something is missing, and between an answer and its repeat
constexpr uint32_t FULL_NOTICE_US = 4000; // the same where the network is the limit: question and answer wait behind what else is on its way
constexpr uint32_t MANY_LOST      = ALL / 16;   // so many pictures lost something: then time is left to mend
constexpr uint32_t ANY_LOST       = ALL / 1000; // and where the network is the limit: one of the last 180 or so. More than what Follow leaves of any

RateSettings Checked(RateSettings s) {
	s.most_bytes  = std::max(s.most_bytes, 1u);
	s.least_bytes = std::clamp(s.least_bytes, 1u, s.most_bytes);
	s.period_us   = std::clamp(s.period_us, 1000u, 1000000u);
	return s;
}

// The mean over about `over` pictures.
uint32_t Follow(uint32_t mean, uint32_t value, int32_t over) {
	return static_cast<uint32_t>(static_cast<int32_t>(mean) + (static_cast<int32_t>(value) - static_cast<int32_t>(mean)) / over);
}

unsigned Mbit(uint64_t bytes, uint32_t period_us) {
	return static_cast<unsigned>(bytes * 8 / period_us);
}

} // namespace

RateControl::RateControl(const RateSettings& settings)
    : m_asked(Checked(settings)), m_period_us(m_asked.period_us), m_scaled_for_us(m_period_us), m_first_percent(START_PERCENT),
      m_bytes(m_asked.most_bytes), m_patience(LEAST_PATIENCE) {}

// What the network carries in a second stays as it was found when the time that pictures get for it changes.
void RateControl::Scale(uint64_t to, uint64_t from) {
	if (m_limit != 0) {
		m_bytes = static_cast<uint32_t>(std::clamp<uint64_t>(m_bytes * to / from, m_asked.least_bytes, m_asked.most_bytes));
		m_limit = static_cast<uint32_t>(std::clamp<uint64_t>(m_limit * to / from, 1, UINT32_MAX));
	}
}

void RateControl::Change(const RateSettings& settings, bool carried) {
	m_limit             = carried ? 0 : m_limit;
	const bool as_asked = carried || (m_bytes >= m_asked.most_bytes && m_limit == 0);
	m_asked             = Checked(settings);
	m_period_us         = std::max(m_interval.Shorter(m_asked.period_us), 1000u);
	m_bytes             = as_asked ? m_asked.most_bytes : std::clamp(m_bytes, m_asked.least_bytes, m_asked.most_bytes);
	Scale(m_period_us, m_scaled_for_us);
	m_scaled_for_us = m_period_us;
	m_before_quiet  = 0;
	m_reason        = Reason::Rising;
}

bool RateControl::TriesNow() const {
	if (m_try_bytes == 0 || m_room.bytes < m_bytes) {
		return false;
	}
	return m_try_bytes > m_asked.most_bytes ? m_bytes >= m_asked.most_bytes : uint64_t {m_bytes} * 6 < uint64_t {m_try_bytes} * 5;
}

RateControl::Reason RateControl::Why() const {
	if (m_room.bytes < m_bytes) {
		return m_room.of == PictureRoom::Of::App ? Reason::AppRoom : Reason::HostRoom;
	}
	return m_bytes < m_asked.most_bytes ? m_reason : Reason::AsAsked;
}

uint32_t RateControl::Bytes() const {
	const uint64_t busy_us = m_busy_until - std::min(m_busy_until, NextAt());
	const uint64_t less    = std::min<uint64_t>(busy_us * m_through_kbit / 8000, m_bytes / 4 * 3);
	return std::min(std::max(m_bytes - static_cast<uint32_t>(less), m_asked.least_bytes), std::max(m_room.bytes, 1u));
}

bool RateControl::Lower(uint64_t now_us, uint64_t bytes, Reason reason) {
	const auto next = static_cast<uint32_t>(std::clamp<uint64_t>(bytes, m_asked.least_bytes, m_asked.most_bytes));
	if (next >= m_bytes) {
		return false;
	}
	m_bytes     = next;
	m_reason    = reason;
	m_rise_from = now_us + HOLD_US;
	return true;
}

// Reckons how long the network is busy with what was sent after this picture. False: longer than pictures may be left out for.
bool RateControl::Reckon(uint64_t now_us, const PictureReport& report) {
	uint64_t bytes = 0;
	for (uint32_t i = report.picture + 1; i <= m_sent; i++) {
		bytes += m_pictures[i % m_pictures.size()].bytes;
	}
	bytes -= bytes * report.lost / report.pieces; // what a full queue threw away does not have to pass
	const uint64_t busy_us = bytes * 8000 / m_through_kbit;
	const uint32_t queue   = report.queue_us - std::min(report.queue_us, m_longer_us);
	// So long ago had the network got rid of this one. Not more: when it was busy from the start, a queue is a part of the shortest trip.
	const uint32_t way     = std::min(report.trip_us - std::min(report.trip_us, queue), m_period_us / 2);
	m_busy_until           = now_us - std::min<uint64_t>(way, now_us) + std::min(busy_us, MOST_QUEUE_US);
	return busy_us <= MOST_QUEUE_US;
}

bool RateControl::LeaveOut(uint64_t now_us) {
	now_us = m_time.Note(now_us);
	// Once begun until the queue is empty: how long the way is shows only then.
	const uint32_t may = m_leaving ? 0 : m_bytes == m_asked.least_bytes ? m_period_us / 2 : m_period_us * 2; // smaller ones do up to there
	m_leaving          = m_busy_until > now_us + may;
	m_left_out         = m_leaving || (m_left_out && m_busy_until + LEFT_OUT_US > now_us);
	return m_leaving;
}

void RateControl::Sent(uint64_t now_us, uint32_t picture, uint32_t coded_bytes, uint32_t facts_bytes) {
	now_us = m_time.Note(now_us);
	if (picture < m_sent) { // another sender, which counts anew
		m_sent     = picture - 1;
		m_reported = picture - 1;
		m_emptied  = 0;
	}
	const bool instead = picture == m_sent; // of one that waited, which never went out
	if (m_sent == m_reported) {
		m_heard_at = now_us; // the first one that a report is awaited for
	}
	m_sent        = picture;
	m_facts_bytes = facts_bytes;

	const uint64_t bytes = static_cast<uint64_t>(coded_bytes) + facts_bytes * uint64_t {2}; // the facts go out twice
	const auto     first = static_cast<uint32_t>(uint64_t {m_period_us} * NextPace().first_percent / 100);
	m_pictures[picture % m_pictures.size()] = {picture, coded_bytes, static_cast<uint32_t>(std::min<uint64_t>(bytes, UINT32_MAX)), first, now_us, TriesNow()};
	// The report about this one comes late when the network is slow, so what it adds is reckoned ahead.
	if (m_reason == Reason::Queue && !instead) {
		m_busy_until = std::min(std::max(m_busy_until, now_us) + bytes * 8000 / m_through_kbit, now_us + MOST_QUEUE_US);
	}

	if (now_us - m_heard_at > SILENCE_US && m_sent - m_reported >= SILENT_PICTURES) {
		if (m_before_quiet == 0) {
			m_before_quiet = m_bytes;
		}
		Lower(now_us, m_bytes / 2, Reason::Silence);
		m_reason   = Reason::Silence;
		m_heard_at = now_us; // half again when it stays quiet
	}

	if (!instead) {
		m_interval.Note(now_us);
	}
	m_period_us = std::max(m_interval.Shorter(m_asked.period_us), 1000u);
	if (m_period_us > m_scaled_for_us / 16 * 17 || m_period_us < m_scaled_for_us / 16 * 15) { // more than unevenness does to the mean
		Scale(m_period_us, m_scaled_for_us);
		m_scaled_for_us = m_period_us;
	}
}

// Whether a queue has stood there for a while that is to be emptied now. It shows in the round trip, but so does a way that became longer: what
// is left when the queue was emptied is that.
bool RateControl::Stands(uint64_t now_us, const PictureReport& report, uint32_t grew_us) {
	const uint32_t met  = report.queue_us - std::min(report.queue_us, grew_us); // what was there when the picture came
	const bool     over = met > m_longer_us + m_period_us / 2;
	if (m_emptied != 0 && report.picture > m_emptied) {
		if (!over && m_patience == LEAST_PATIENCE && Lower(now_us, m_bytes / 16 * 15, Reason::Holding)) { // what filled it must not do so again
			m_limit = m_bytes;
		}
		m_patience  = std::min(m_patience * 2, MOST_PATIENCE);
		m_longer_us = over ? met : m_longer_us;
		m_emptied   = 0;
	}
	m_longer_us = std::min(m_longer_us, met);
	if (over && m_standing == 0 && met < m_met_us + m_period_us / 4) { // it came little by little, as a queue does and a way does not
		m_patience = LEAST_PATIENCE;
	}
	m_met_us   = met;
	m_standing = over && met > m_longer_us ? m_standing + 1 : 0;
	return m_standing >= m_patience;
}

void RateControl::ChooseShare(const PictureReport& report, bool holes) {
	m_to_mend = Follow(m_to_mend, report.lost != 0 || holes ? ALL : 0, 64);
	m_not_mended = Follow(m_not_mended, holes ? ALL : 0, 64);
	if (report.trip_us != 0) {
		m_trip_us = m_trip_us == 0 ? report.trip_us : Follow(m_trip_us, report.trip_us, 16);
	}
	if (++m_since_share < SHARE_EVERY) {
		return;
	}
	m_since_share = 0;
	const bool full = m_bytes < m_asked.most_bytes && m_limit != 0; // the network is the limit
	uint32_t   want = std::max(m_first_percent, START_PERCENT);
	if (m_to_mend > (full ? ANY_LOST : MANY_LOST)) {
		// One question and its answer. When 3 % of the pictures do not become whole with that, two.
		const uint64_t trips = ALL + std::min(m_not_mended * 32, ALL);
		const uint64_t rest  = (m_trip_us * trips / ALL + (full ? FULL_NOTICE_US : NOTICE_US)) * 100 / m_period_us;
		want                = std::clamp(100 - static_cast<uint32_t>(std::min<uint64_t>(rest, 100)), LEAST_PERCENT, MOST_PERCENT);
	} else if (full) {
		want = MOST_PERCENT;
	}
	if (want != m_first_percent) {
		const uint32_t next = want > m_first_percent ? m_first_percent + 1 : m_first_percent - 1;
		Scale(next, m_first_percent);
		m_first_percent = next;
	}
}

void RateControl::Reported(uint64_t now_us, const PictureReport& report) {
	now_us = m_time.Note(now_us);
	if (report.picture <= m_reported || report.picture > m_sent || report.pieces == 0) {
		return;
	}
	const bool     after_silence = m_reason == Reason::Silence;
	const uint32_t skipped       = report.picture - m_reported - 1; // of these not one piece arrived, nor a report about them
	m_reported                   = report.picture;
	m_heard_at                   = now_us;
	// What the host was late with itself is not in the network's time, and a picture that has holes for that alone says nothing of the network either.
	const auto&    sent     = m_pictures[report.picture % m_pictures.size()];
	const uint32_t first_us = sent.number == report.picture ? sent.first_us : FirstUs();
	const uint32_t late_us  = report.took_us - std::min(report.took_us, first_us);
	const uint32_t arrived  = report.arrived_us - std::min(report.arrived_us, late_us);
	const bool     holes    = !report.whole && !report.cut && (report.lost != 0 || late_us <= m_asked.waiting_us);
	if (after_silence) {
		// It says nothing about the rate, so the way back up is short.
		m_rise_from   = now_us;
		m_round_count = 0;
		m_round_holes = 0;
		m_waited      = 0;
		m_reason      = Reason::Rising;
	} else {
		ChooseShare(report, holes);
		CountHoles(now_us, skipped + 1, skipped + (holes ? 1 : 0));
	}
	m_lost_share = Follow(m_lost_share, report.lost * ALL / report.pieces, 16);

	// A queue that this picture made, not one that was there: its end waited longer than its beginning, and it took longer to arrive
	// than to send. Unrest in the network makes one of the two look long, seldom both.
	const uint32_t longer   = report.waited_us - std::min(report.waited_us, report.behind_us);
	const uint32_t bytes    = sent.number == report.picture ? sent.coded_bytes : 0;
	const uint32_t grew     = std::min(longer, arrived - std::min(arrived, first_us));
	const bool     much     = m_lost_share > ALL / 10;
	const bool     long_way = grew > m_period_us / 2;
	const bool     stands   = Stands(now_us, report, grew);
	m_waited                = grew > m_asked.waiting_us ? m_waited + 1 : 0;

	const bool measured = arrived != 0 && !report.cut && report.arrived_bytes >= LEAST_MEASURED;
	if (measured && sent.number == report.picture && sent.tried) {
		m_tried.pictures++;
		m_tried.waited += holes || grew > m_asked.waiting_us ? 1 : 0;
	}
	// One that went out faster than it had to, and would have come without waiting in its usual time, is no reason to go down.
	const bool fast     = sent.number == report.picture && sent.tried && uint64_t {report.arrived_bytes} * FirstUs() >= uint64_t {sent.coded_bytes} * arrived;
	const bool slowly   = !after_silence && measured && !fast && (much || long_way || m_waited >= 2);
	const bool empties  = stands && measured && m_emptied == 0;
	if (slowly || empties) {
		m_through_kbit = static_cast<uint32_t>(std::clamp<uint64_t>(uint64_t {report.arrived_bytes} * 8000 / arrived, 1, UINT32_MAX));
	}
	if (m_reason == Reason::Queue && m_busy_until > now_us && m_emptied == 0) { // it knows better than the one before; later the rate is an old one
		Reckon(now_us, report);
	}
	if (slowly) {
		// Less 5 %, so that a queue also gets shorter.
		const uint64_t fits  = static_cast<uint64_t>(report.arrived_bytes) * FirstUs() / arrived * 95 / 100;
		const uint64_t coded = fits > m_facts_bytes ? fits - m_facts_bytes : 0;
		if (Lower(now_us, coded, much && !long_way && m_waited == 0 ? Reason::Lost : Reason::Queue)) {
			m_limit        = m_bytes;
			m_before_quiet = 0;
			m_lost_share /= 2; // seen; more of it counts again
			Reckon(now_us, report);
		} else if (m_bytes == m_asked.least_bytes) {
			m_reason    = Reason::Queue;
			m_rise_from = now_us + HOLD_US;
			Reckon(now_us, report);
		}
		return;
	}
	if (empties) {
		m_emptied    = Reckon(now_us, report) ? m_sent : 0;
		m_busy_until = std::max(m_busy_until, NextAt() + m_period_us / 4); // one picture at least, or nothing would be tried
		m_leaving    = true;
		return;
	}
	if (!report.whole || grew > m_asked.waiting_us * 2 / 5 || m_lost_share > ALL / 20) {
		m_reason = now_us < m_rise_from ? m_reason : Reason::Holding;
		return;
	}
	if (m_reason == Reason::Queue && bytes > m_bytes && std::max(longer, arrived - std::min(arrived, first_us)) <= m_asked.waiting_us) {
		// Sent before they were made smaller, and it came through all the same.
		m_bytes      = std::min(bytes, m_asked.most_bytes);
		m_busy_until = now_us;
		m_rise_from  = now_us;
	}
	if (now_us < m_rise_from || bytes < m_bytes / 2) { // a small one says nothing about bigger ones
		return;
	}
	uint32_t step = m_asked.most_bytes / STEPS + 1;
	if (m_before_quiet != 0 && m_bytes < m_before_quiet / 4 * 3) {
		step *= 4;
	} else if (m_limit != 0 && m_bytes > m_limit / 10 * 9 && m_bytes < m_limit / 10 * 11) {
		step = step / 4 + 1;
	}
	m_bytes  = std::min(m_asked.most_bytes, m_bytes + step);
	m_reason = Reason::Rising;
}

// Pieces that were asked for came too late again and again. On a radio fewer bytes often mean fewer losses. When they do not, a
// small picture with holes is worse than a big one. And not below half: that would cost more than the holes.
void RateControl::CountHoles(uint64_t now_us, uint32_t pictures, uint32_t holes) {
	m_round_count += pictures;
	m_round_holes += holes;
	if (m_round_count < HOLES_ROUND) {
		return;
	}
	const auto share = static_cast<uint32_t>(static_cast<uint64_t>(m_round_holes) * ALL / m_round_count);
	m_round_count    = 0;
	m_round_holes    = 0;
	m_rounds_quiet -= m_rounds_quiet != 0 ? 1 : 0;
	if (m_holes_before != 0 && share > m_holes_before / 4 * 3) {
		// Only what this took: when the network gave less in the meantime, that stays.
		m_bytes        = m_reason == Reason::Queue ? m_bytes : std::max(m_bytes, std::min(m_bytes_before, m_asked.most_bytes));
		m_rounds_quiet = ROUNDS_QUIET;
		m_holes_before = 0;
	} else if (share > ALL / 10 && m_rounds_quiet == 0 && m_bytes > m_asked.most_bytes / 2) {
		m_holes_before = share;
		m_bytes_before = m_bytes;
		if (Lower(now_us, m_bytes / 100 * 85, Reason::Holes)) {
			m_limit = m_bytes;
		}
	} else {
		m_holes_before = 0;
	}
}

size_t RateControl::Describe(std::span<char> text) const {
	if (text.empty()) {
		return 0;
	}
	const unsigned asked = Mbit(m_asked.most_bytes, m_period_us);
	const unsigned runs  = Mbit(std::min(m_bytes, m_room.bytes), m_period_us);
	const unsigned gets  = m_through_kbit / 1000;
	int            size  = 0;
	switch (Why()) {
		case Reason::AsAsked: size = std::snprintf(text.data(), text.size(), "%u Mbit/s, as asked", asked); break;
		case Reason::Rising:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u and rising: the network keeps up", asked, runs);
			break;
		case Reason::Holding:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u: more would begin to wait in the network", asked, runs);
			break;
		case Reason::Queue:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u%s: the network gives %u while a picture goes out", asked, runs,
			                     m_left_out ? " with pictures left out" : "", gets);
			break;
		case Reason::Lost:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u: much was lost on the way", asked, runs);
			break;
		case Reason::Holes:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u: too many pictures came with holes", asked, runs);
			break;
		case Reason::Silence:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u: nothing is heard from the app", asked, runs);
			break;
		case Reason::AppRoom:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u: the app has no memory for more", asked, runs);
			break;
		case Reason::HostRoom:
			size = std::snprintf(text.data(), text.size(), "asked %u Mbit/s, running %u: there is no memory for more here", asked, runs);
			break;
	}
	return size < 0 ? 0 : std::min(static_cast<size_t>(size), text.size() - 1);
}

} // namespace KytyLink
