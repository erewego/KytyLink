#include "protocol/pictureSender.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace KytyLink {

namespace {

// So many datagrams go out at once at most, whatever they are: 16 KB. The queues in small network devices hold twice that. A picture's pieces
// are due in groups of so many, and what else there is goes half a step later, between the groups.
constexpr uint32_t GROUP = 11;
// But a thread that sends does not wake more often than this for them, nor do pieces wait for others longer than that.
constexpr uint64_t LEAST_STEP_US = 50;
constexpr uint64_t MOST_STEP_US  = 250;
// What is missing after a caller came late goes out with the next groups, this part of it with each.
constexpr uint32_t CATCH_UP = 4;
// So many answers may go out at once; more follow at the pace of the picture, so that a long gap does not cause the next one.
constexpr uint32_t ANSWER_BURST = GROUP;
// So far a caller may be behind the plan; when it is more the plan moves back.
constexpr uint64_t MAX_CATCH_UP_US = 2000;
// An answer that is lost too comes too late the next time, so while few are asked for each goes out twice, so far apart that
// one run of losses does not take both.
constexpr uint32_t REPEATED_PART = 16; // up to this part of the picture's pieces
constexpr uint64_t REPEAT_US     = 1000;
// A piece does not go out more often than this, whoever asks: the first and second sending, and two answers to each of the eight
// questions that the app's end asks, not counting their repeats.
constexpr uint8_t MOST_TIMES = 18;
// A coder does not fill its packets evenly, so their smallest size in the last ones to two times so many pictures counts.
constexpr uint32_t PACKET_PICTURES = 16;
// After so many pictures in a row that could not be shown each gets twice the time, and half again after so many that could.
constexpr uint32_t STARVED       = 3;
constexpr uint32_t FED           = 4;
constexpr uint32_t MOST_PATIENCE = 8;

uint32_t StepUs(uint32_t whole_us, uint32_t pieces) {
	return static_cast<uint32_t>(std::clamp(uint64_t {whole_us} * GROUP / std::max(pieces, 1u), LEAST_STEP_US, MOST_STEP_US));
}

size_t RepeatsFor(size_t pieces) {
	return pieces / REPEATED_PART + 1;
}

} // namespace

PictureSender::PictureSender(const PictureSenderSettings& settings): m_settings(settings), m_app_room(settings.app_room), m_slot_left(GROUP) {
	m_settings.most_packets = std::clamp(m_settings.most_packets, 1u, MAX_PACKETS);
	m_own_room              = MostPieces();
}

bool PictureSender::Picture::AtLeast(size_t some_bytes, size_t some_pieces) {
	// The big one last: when one of these fails, nothing big is held for a picture that did not fit.
	return answers.AtLeast(some_pieces) && repeats.AtLeast(RepeatsFor(some_pieces)) && piece.AtLeast(some_pieces) && bytes.AtLeast(some_bytes);
}

void PictureSender::Picture::Release() {
	bytes.Release();
	piece.Release();
	answers.Release();
	repeats.Release();
}

uint32_t PictureSender::Picture::Holds() const {
	return static_cast<uint32_t>(std::min(piece.Count(), bytes.Count() / PIECE_BYTES));
}

bool PictureSender::Reserve(uint32_t packets, uint32_t facts_bytes) {
	if (m_number != 0) {
		return false;
	}
	packets     = std::min(packets, m_settings.most_packets);
	facts_bytes = std::min(facts_bytes, MAX_FACTS_BYTES);
	bool ok     = true;
	for (auto& p: m_pictures) {
		ok = ok && p.AtLeast(facts_bytes + packets * PIECE_BYTES, FactsPieces(facts_bytes) + packets);
	}
	for (auto& p: m_pictures) {
		if (!ok) {
			p.Release();
		}
	}
	return ok;
}

PictureRoom PictureSender::RoomNow() const {
	const uint32_t pieces = std::min(m_app_room, m_own_room);
	if (pieces >= MostPieces()) {
		return {};
	}
	const uint64_t bytes = uint64_t {pieces - std::min(pieces, m_facts_pieces)} * std::min(m_packet_bytes, m_packet_before);
	return {.of = m_app_room <= m_own_room ? PictureRoom::Of::App : PictureRoom::Of::Host, .bytes = static_cast<uint32_t>(bytes - bytes / 32)};
}

bool PictureSender::HasRoom(Picture& next, size_t bytes, uint32_t pieces) {
	if (next.bytes.Count() >= bytes && next.piece.Count() >= pieces) {
		return true;
	}
	if ((pieces > m_own_room || !next.AtLeast(WithSpare(bytes, m_own_room * PIECE_BYTES), WithSpare(pieces, m_own_room))) && !next.AtLeast(bytes, pieces)) {
		return false;
	}
	// The next picture will need as much for itself.
	auto& other = m_pictures[m_going];
	return other.pieces != 0 || other.Holds() >= pieces / 2 || other.AtLeast(bytes, pieces);
}

// There was none for so many pieces. What there is has to do for both pictures, the one that goes out and the one after it. Nothing is given
// back for it: beside a title it could be gone at once.
void PictureSender::FindRoom(Picture& next, uint64_t now_us, uint32_t pieces) {
	const uint32_t going = Going().Holds();
	const uint32_t had   = next.Holds();
	for (uint32_t step = ROOM_STEPS - 1; step > 0; step--) {
		const uint32_t some = pieces * step / ROOM_STEPS;
		if (some <= had || next.AtLeast(some * PIECE_BYTES, some)) {
			break;
		}
	}
	m_own_room = next.Holds();
	if (going < m_own_room) {
		m_own_room = (going + m_own_room) / 2;
		next.Release();
		m_own_room = next.AtLeast(m_own_room * PIECE_BYTES, m_own_room) ? m_own_room : going;
	}
	m_room_wanted = std::max(m_room_wanted, pieces);
	m_room_again  = now_us + m_room_wait;
	m_room_wait   = std::min(m_room_wait * 2, MOST_ROOM_AGAIN_US);
}

// Whether there is memory again for what there was none for, first for one of the two, with the next picture for the other.
void PictureSender::LookForRoom(Picture& next, uint64_t now_us) {
	if (!next.AtLeast(m_room_wanted * PIECE_BYTES, m_room_wanted)) {
		m_room_again = now_us + m_room_wait;
		m_room_wait  = std::min(m_room_wait * 2, MOST_ROOM_AGAIN_US);
	} else if (Going().Holds() >= m_room_wanted) {
		m_own_room    = MostPieces();
		m_room_wanted = 0;
		m_room_wait   = ROOM_AGAIN_US;
	}
}

size_t PictureSender::MemoryBytes() const {
	size_t bytes = sizeof(*this);
	for (const auto& p: m_pictures) {
		bytes += p.bytes.Bytes() + p.piece.Bytes() + p.answers.Bytes() + p.repeats.Bytes();
	}
	return bytes;
}

Begun PictureSender::Begin(const CodedPicture& coded, uint64_t now_us, const Pace& pace) {
	now_us = m_time.Note(now_us);
	if (coded.facts.size() > MAX_FACTS_BYTES || coded.packets.size() > m_settings.most_packets || coded.coarse > coded.packets.size() ||
	    (coded.facts.empty() && coded.packets.empty()) || coded.facts_piece < LEAST_FACTS_PIECE || coded.facts_piece > PIECE_BYTES || m_number == UINT32_MAX) {
		return Begun::BreaksLimit;
	}
	size_t bytes = coded.facts.size();
	for (const auto& p: coded.packets) {
		if (p.size == 0 || p.size > PIECE_BYTES || p.offset > coded.bytes.size() || p.size > coded.bytes.size() - p.offset) {
			return Begun::BreaksLimit;
		}
		bytes += p.size;
	}
	const auto     facts_bytes  = static_cast<uint32_t>(coded.facts.size());
	const auto     packets      = static_cast<uint32_t>(coded.packets.size());
	const uint32_t facts_pieces = FactsPieces(facts_bytes, coded.facts_piece);
	const uint32_t pieces       = facts_pieces + packets;
	auto&          next         = m_pictures[1 - m_going];
	m_facts_pieces              = facts_pieces;
	if (packets != 0) {
		const auto mean = static_cast<uint32_t>((bytes - facts_bytes) / packets);
		if (m_packets_seen++ % PACKET_PICTURES == 0) {
			m_packet_before = m_packets_seen == 1 ? mean : m_packet_bytes;
			m_packet_bytes  = mean;
		}
		m_packet_bytes = std::min(m_packet_bytes, mean);
	}
	if (pieces > m_app_room) {
		m_counts.no_room++;
		return Begun::AppNoRoom;
	}
	if (m_own_room != MostPieces() && now_us >= m_room_again && !m_waiting) {
		LookForRoom(next, now_us);
	}
	if (!HasRoom(next, bytes, pieces)) {
		FindRoom(next, now_us, pieces);
		if (m_waiting) { // it was in that memory
			m_waiting = false;
			m_number--;
			m_counts.left_out++;
		}
		m_counts.no_room++;
		return Begun::NoRoom;
	}
	const uint32_t period = std::clamp(pace.period_us, 1000u, 1000000u);
	const uint32_t first  = std::clamp(pace.first_percent, 1u, 100u);
	m_counts.pictures++;
	m_counts.left_out += m_waiting ? 1 : 0;
	m_number += m_waiting ? 0 : 1;
	next.number      = m_number;
	next.facts_bytes = facts_bytes;
	next.facts_piece = coded.facts_piece;
	next.packets     = packets;
	next.coarse      = coded.coarse;
	next.pieces      = pieces;
	next.period_us   = period;
	next.first_us    = period * first / 100;
	next.second_us   = period * std::min(pace.second_percent, 100 - first) / 100;
	next.second_end  = next.second_us != 0 ? facts_pieces + next.coarse : 0;
	next.first_step  = StepUs(next.first_us, pieces);
	next.second_step = StepUs(next.second_us, next.second_end);

	if (!coded.facts.empty()) {
		std::memcpy(next.bytes.Data(), coded.facts.data(), coded.facts.size());
	}
	for (uint32_t i = 0; i < facts_pieces; i++) {
		const uint32_t offset = i * coded.facts_piece;
		next.piece[i]         = {offset, 0, static_cast<uint16_t>(std::min(facts_bytes - offset, coded.facts_piece)), 0, false};
	}
	uint32_t offset = facts_bytes;
	for (uint32_t i = 0; i < packets; i++) {
		const auto& p = coded.packets[i];
		std::memcpy(next.bytes.Data() + offset, coded.bytes.data() + p.offset, p.size);
		next.piece[facts_pieces + i] = {offset, 0, static_cast<uint16_t>(p.size), 0, false};
		offset += p.size;
	}

	const auto& going = Going();
	if (m_first_next < going.pieces) {
		// Not when the title was slow and is quick now: then the old one would hold up more than one new one. Nor when nobody called
		// Next for long.
		const uint64_t rest = static_cast<uint64_t>(going.first_us) * (going.pieces - m_first_next) / going.pieces;
		if (rest < period && now_us < FirstEnd() + MAX_CATCH_UP_US) {
			m_waiting = true;
			return Begun::Yes;
		}
		m_counts.left_out++;
	} else if (going.pieces != 0 && now_us < NextFrom()) {
		m_waiting = true;
		return Begun::Yes;
	}
	Start(now_us);
	return Begun::Yes;
}

void PictureSender::Start(uint64_t now_us) {
	m_waiting       = false;
	m_going         = 1 - m_going;
	m_started_us    = now_us;
	m_shift_us      = 0;
	m_first_next    = 0;
	m_second_next   = 0;
	m_answers_at    = 0;
	m_answers_count = 0;
	m_answers_until = 0;
	m_repeats_at    = 0;
	m_repeats_count = 0;
}

void PictureSender::End() {
	m_pictures[m_going].pieces = 0;
	m_first_next               = 0;
	m_waiting                  = false;
}

uint64_t PictureSender::NextFrom() const {
	return m_patience > 1 ? std::max(FirstEnd(), m_started_us + uint64_t {Going().period_us} * m_patience) : FirstEnd();
}

// Never later than evenly: a group goes out when its first one is due.
uint64_t PictureSender::FirstDue() const {
	return m_started_us + m_shift_us + static_cast<uint64_t>(Going().first_us) * m_first_next / Going().pieces / Going().first_step * Going().first_step;
}

// So many pieces are due and were not sent yet.
uint32_t PictureSender::FirstsBehind(uint64_t now_us) const {
	const uint64_t steps = LatestTime::Since(m_started_us + m_shift_us, now_us) / Going().first_step + 1;
	const uint64_t due   = std::min<uint64_t>(steps * Going().first_step * Going().pieces / Going().first_us, Going().pieces);
	return static_cast<uint32_t>(due - std::min<uint64_t>(due, m_first_next));
}

uint64_t PictureSender::SecondDue() const {
	return FirstEnd() + static_cast<uint64_t>(Going().second_us) * m_second_next / Going().second_end / Going().second_step * Going().second_step;
}

uint64_t PictureSender::AnswerGap() const {
	return Going().first_us / Going().pieces + 1;
}

uint64_t PictureSender::AnswerDue() const {
	const uint64_t burst = AnswerGap() * ANSWER_BURST;
	const uint64_t step  = Going().first_step;
	return m_answers_until > burst ? (m_answers_until - burst + step - 1) / step * step : 0;
}

uint64_t PictureSender::NextDue() const {
	if (Going().pieces == 0) {
		return m_waiting ? 0 : NEVER;
	}
	uint64_t due = m_answers_count != 0 ? AnswerDue() : NEVER;
	if (m_repeats_at != m_repeats_count) {
		due = std::min(due, Going().repeats[m_repeats_at].due);
	}
	if (m_first_next < Going().pieces) {
		due = std::min(due, FirstDue());
	} else {
		if (m_waiting) {
			due = std::min(due, NextFrom());
		}
		if ((!m_waiting || m_patience > 1) && m_second_next < Going().second_end) {
			due = std::min(due, SecondDue());
		}
	}
	return m_slot_left == 0 && due != NEVER ? std::max(due, m_slot_at + SlotUs()) : due;
}

size_t PictureSender::Next(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram) {
	now_us = m_time.Note(now_us);
	if (m_waiting && (Going().pieces == 0 || (m_first_next == Going().pieces && now_us >= NextFrom()))) {
		Start(now_us);
	}
	auto&          going  = m_pictures[m_going];
	const uint32_t pieces = going.pieces;
	if (pieces == 0 || datagram.size() < MAX_DATAGRAM) {
		return 0;
	}
	if (now_us >= m_slot_at + SlotUs()) {
		// As many as go out between two calls of this caller. When it is late for once twice as much at most, and a part of what is still missing.
		const uint64_t since  = std::min(now_us - m_slot_at, MAX_CATCH_UP_US);
		const uint32_t behind = m_first_next != 0 ? FirstsBehind(now_us) : 0;
		m_usual_us            = m_first_next != 0 && m_first_next < pieces ? static_cast<uint32_t>((m_usual_us * uint64_t {7} + since) / 8) : m_usual_us;
		m_slot_left           = std::max(GROUP, static_cast<uint32_t>(uint64_t {pieces} * m_usual_us / going.first_us));
		if (behind > m_slot_left && since > going.first_step) {
			m_slot_left = std::max(m_slot_left, static_cast<uint32_t>(pieces * std::min<uint64_t>(since, going.first_step * uint64_t {2}) / going.first_us) + 1);
			m_slot_left += (behind - std::min(behind, m_slot_left)) / CATCH_UP;
		}
		m_slot_at = now_us;
	}
	if (m_slot_left == 0) {
		return 0;
	}
	while (m_answers_count != 0 && now_us >= AnswerDue()) {
		const uint32_t piece = going.answers[m_answers_at];
		m_answers_at         = (m_answers_at + 1) % static_cast<uint32_t>(going.answers.Count());
		m_answers_count--;
		going.piece[piece].in_answers = false;
		if (going.piece[piece].times >= MOST_TIMES) {
			continue;
		}
		m_answers_until = std::max(m_answers_until, now_us - std::min(now_us, MAX_CATCH_UP_US)) + AnswerGap();
		if (m_repeats_count < RepeatsFor(pieces)) {
			going.repeats[m_repeats_count++] = {now_us + REPEAT_US, static_cast<uint16_t>(piece)};
		}
		return Send(piece, PictureKind::Again, now_us, end, datagram);
	}
	while (m_repeats_at != m_repeats_count && now_us >= going.repeats[m_repeats_at].due) {
		const uint32_t piece = going.repeats[m_repeats_at++].piece;
		if (going.piece[piece].times < MOST_TIMES) {
			return Send(piece, PictureKind::Again, now_us, end, datagram);
		}
	}
	if (m_first_next < pieces) {
		const uint64_t due = FirstDue();
		if (now_us < due) {
			return 0;
		}
		if (now_us - due > MAX_CATCH_UP_US) {
			m_shift_us += now_us - due - MAX_CATCH_UP_US;
		}
		auto& took = m_took[going.number % m_took.size()];
		if (m_first_next == 0) {
			took = {.number = going.number, .from_us = now_us};
		}
		took.to_us = now_us;
		took.all   = m_first_next + 1 == pieces;
		m_leaves   = true;
		return Send(m_first_next++, PictureKind::First, now_us, end, datagram);
	}
	while ((!m_waiting || m_patience > 1) && m_second_next < going.second_end && now_us >= SecondDue()) {
		const uint32_t piece = m_second_next++;
		if (going.piece[piece].times < 2) { // else it was asked for in the meantime
			return Send(piece, PictureKind::Second, now_us, end, datagram);
		}
	}
	return 0;
}

void PictureSender::Left(uint64_t now_us) {
	now_us = m_time.Note(now_us);
	if (std::exchange(m_leaves, false)) { // (one that was reported in the meantime is not going any more, and its number is not needed either)
		auto& took = m_took[Going().number % m_took.size()];
		took.to_us = std::max(took.to_us, now_us);
	}
}

size_t PictureSender::Send(uint32_t piece, PictureKind kind, uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram) {
	auto&     going = m_pictures[m_going];
	auto&     p     = going.piece[piece];
	PieceHead head;
	head.picture     = going.number;
	head.piece       = static_cast<uint16_t>(piece);
	head.packets     = static_cast<uint16_t>(going.packets);
	head.coarse      = static_cast<uint16_t>(going.coarse);
	head.sent_so_far = static_cast<uint16_t>(m_first_next);
	head.facts_bytes = going.facts_bytes;
	head.facts_piece = static_cast<uint16_t>(going.facts_piece);
	head.started_us  = static_cast<uint32_t>(m_started_us);
	head.sent_us     = static_cast<uint32_t>(now_us);
	if (m_app_stamp) {
		head.echo_us = std::max(m_app_stamp_us + static_cast<uint32_t>(now_us - m_app_stamp_at), 1u);
	}
	p.sent_us = head.sent_us;
	p.times++;
	m_slot_left--;

	const auto   body      = DatagramEnd::BodyOf(datagram);
	const size_t head_size = WritePieceHead(head, body);
	std::memcpy(body.data() + head_size, going.bytes.Data() + p.offset, p.size);
	const size_t size = end.Seal(Channel::Picture, static_cast<uint8_t>(kind), datagram, head_size + p.size);
	if (kind == PictureKind::First) {
		m_counts.first++;
		m_counts.first_bytes += size;
	} else if (kind == PictureKind::Second) {
		m_counts.second++;
		m_counts.second_bytes += size;
	} else {
		m_counts.again++;
		m_counts.again_bytes += size;
	}
	return size;
}

void PictureSender::Receive(uint64_t now_us, const Opened& message) {
	now_us = m_time.Note(now_us);
	if (message.header.channel != Channel::Picture) {
		return;
	}
	if (message.header.kind == static_cast<uint8_t>(PictureKind::Ask)) {
		Ask ask;
		if (ReadAsk(message.body, ask)) {
			NoteStamps(ask.stamp_us, ask.echo_us, now_us);
			Answer(ask, now_us);
		}
	} else if (message.header.kind == static_cast<uint8_t>(PictureKind::Report)) {
		Reports reports;
		if (!ReadReports(message.body, reports)) {
			return;
		}
		const uint32_t trip = NoteStamps(reports.stamp_us, reports.echo_us, now_us);
		m_app_room          = reports.room;
		for (size_t i = 0; i < reports.count; i++) {
			auto& one = reports.list[i];
			if (one.picture <= m_reported || one.picture > m_number) {
				continue;
			}
			m_usable   = one.usable ? m_usable + 1 : 0;
			m_unusable = one.usable ? 0 : m_unusable + (one.picture - m_reported); // of those in between nothing arrived at all
			if (m_unusable >= STARVED) {
				m_patience = std::min(m_patience * 2, MOST_PATIENCE);
				m_unusable = 0;
			} else if (m_usable >= FED) {
				m_patience = std::max(m_patience / 2, 1u);
				m_usable   = 0;
			}
			m_reported   = one.picture;
			one.trip_us  = trip;
			one.queue_us = trip != 0 ? trip - m_least_trip_us : 0;
			if (const auto& took = m_took[one.picture % m_took.size()]; took.number == one.picture) {
				one.took_us = static_cast<uint32_t>(std::min<uint64_t>(took.to_us - took.from_us, UINT32_MAX));
				one.cut     = !took.all;
			}
			if (one.picture == Going().number && m_first_next == Going().pieces) {
				m_pictures[m_going].pieces = 0; // whole, or shown as it was: nothing of it is needed any more
				m_first_next               = 0;
			}
			// A caller that never looks loses the oldest.
			const auto size = static_cast<uint32_t>(m_reports.size());
			if (m_reports_count == size) {
				m_reports_at = (m_reports_at + 1) % size;
				m_reports_count--;
			}
			m_reports[(m_reports_at + m_reports_count++) % size] = one;
		}
	}
}

void PictureSender::Answer(const Ask& ask, uint64_t now_us) {
	auto&          going  = m_pictures[m_going];
	const uint32_t pieces = going.pieces;
	if (pieces == 0 || ask.picture != going.number) {
		return;
	}
	// Refused as a whole when one range is wrong: then the app means something else.
	for (size_t i = 0; i < ask.count; i++) {
		if (static_cast<uint32_t>(ask.ranges[i].first) + ask.ranges[i].count > pieces) {
			return;
		}
	}
	if (m_answers_count == 0) {
		m_answers_until = std::max(m_answers_until, now_us);
	}
	for (size_t i = 0; i < ask.count; i++) {
		for (uint32_t n = 0; n < ask.ranges[i].count; n++) {
			const uint32_t piece = ask.ranges[i].first + n;
			auto&          p     = going.piece[piece];
			// Not sent at all yet, or sent after what the app had seen when it asked: that one is still on its way.
			const bool on_its_way = p.times != 0 && ask.echo_us != 0 && static_cast<int32_t>(p.sent_us - ask.echo_us) > 0;
			if (piece >= m_first_next || on_its_way || p.in_answers || p.times >= MOST_TIMES) {
				continue;
			}
			p.in_answers = true;
			going.answers[(m_answers_at + m_answers_count++) % static_cast<uint32_t>(going.answers.Count())] = static_cast<uint16_t>(piece);
		}
	}
}

uint32_t PictureSender::NoteStamps(uint32_t stamp_us, uint32_t echo_us, uint64_t now_us) {
	m_app_stamp    = true;
	m_app_stamp_us = stamp_us;
	m_app_stamp_at = now_us;
	const auto trip = static_cast<int32_t>(static_cast<uint32_t>(now_us) - echo_us);
	if (echo_us == 0 || trip <= 0 || trip >= 10000000) {
		return 0;
	}
	const auto us   = static_cast<uint32_t>(trip);
	m_round_trip_us = m_round_trip_us == 0 ? us : (m_round_trip_us * 7 + us) / 8;
	m_least_trip_us = std::min(m_least_trip_us, us);
	return us;
}

bool PictureSender::TakeReport(PictureReport& report) {
	if (m_reports_count == 0) {
		return false;
	}
	report       = m_reports[m_reports_at];
	m_reports_at = (m_reports_at + 1) % static_cast<uint32_t>(m_reports.size());
	m_reports_count--;
	return true;
}

} // namespace KytyLink
