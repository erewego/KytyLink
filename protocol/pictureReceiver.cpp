#include "protocol/pictureReceiver.h"

#include <algorithm>
#include <cstring>

namespace KytyLink {

namespace {

constexpr uint32_t LEAST_DISORDER  = 4;
constexpr uint32_t MOST_DISORDER   = 64;
constexpr uint64_t GATHER_US       = 100;    // a gap is noticed piece by piece; so long the question waits for the rest of it
constexpr uint64_t LATE_US         = 300;    // after this a missing piece counts as lost, also when few came after it
constexpr uint64_t LEAST_QUIET_US  = 1500;   // nothing at all for this long: what is missing is asked for
constexpr uint64_t MOST_PAUSE_US   = 6000;   // a network that often pauses is given longer: up to 5/4 of this
constexpr uint64_t REPEAT_US       = 700;    // each question goes out twice, in case the first is lost: that costs next to nothing
constexpr uint8_t  MOST_ROUNDS     = 16;     // of asking for one piece, these repeats included
constexpr uint64_t MOST_ANSWER_US  = 100000; // to wait for an answer
constexpr uint64_t ROOM_REPEAT_US  = 100000; // while nothing is heard from the host the room is said again, and after twice as long each time,
constexpr uint64_t MOST_REPEAT_US  = 1600000; // up to this
constexpr uint64_t MOST_GUESSED    = 32;     // pieces, of which nothing says that they were sent: more than most runs of losses take;
constexpr uint8_t  GUESS_ROUNDS    = 2;      // and so often
constexpr uint64_t WINDOW_US       = 2000000;
constexpr int32_t  BELIEVABLE_US   = 10000000; // stamps that say more than this are rubbish
constexpr uint32_t UNKNOWN_TRIP_US = 5000;

uint32_t Low(uint64_t us) {
	return static_cast<uint32_t>(us);
}

} // namespace

void PictureReceiver::Smallest::Note(uint64_t now_us, uint32_t value) {
	if (!m_any) {
		m_any    = true;
		m_now    = value;
		m_before = value;
		m_since  = now_us;
	} else if (now_us - m_since > WINDOW_US) {
		m_before = m_now;
		m_now    = value;
		m_since  = now_us;
	} else if (static_cast<int32_t>(value - m_now) < 0) {
		m_now = value;
	}
}

uint32_t PictureReceiver::Smallest::Value() const {
	return static_cast<int32_t>(m_before - m_now) < 0 ? m_before : m_now;
}

PictureReceiver::PictureReceiver(const PictureReceiverSettings& settings): m_most_packets(std::clamp(settings.most_packets, 1u, MAX_PACKETS)), m_room(MostPieces()) {}

bool PictureReceiver::Slot::AtLeast(size_t pieces) {
	// The sizes last: when there is room for so many of them, there is for the others too.
	return bytes.AtLeast(pieces * PIECE_BYTES) && seen_first.AtLeast(pieces) && rounds.AtLeast(pieces) && ask_at.AtLeast(pieces) &&
	       open.AtLeast(pieces) && sizes.AtLeast(pieces);
}

void PictureReceiver::Slot::Release() {
	bytes.Release();
	sizes.Release();
	seen_first.Release();
	rounds.Release();
	ask_at.Release();
	open.Release();
}

bool PictureReceiver::Reserve(uint32_t packets, uint32_t facts_bytes) {
	if (m_newest != 0) {
		return false;
	}
	const uint32_t pieces = FactsPieces(std::min(facts_bytes, MAX_FACTS_BYTES)) + std::min(packets, m_most_packets);
	for (auto& slot: m_slots) {
		if (!slot.AtLeast(pieces)) {
			FindRoom(m_time.Note(0), pieces);
			return false;
		}
	}
	if (pieces < m_room_wanted) { // what an earlier try found still holds
		m_room_again = 0;
	} else {
		m_room = MostPieces();
	}
	return true;
}

// Whether the free slot has memory for a picture of so many pieces, or gets it.
bool PictureReceiver::HasRoom(Slot& slot, uint32_t pieces) {
	if (m_room != MostPieces()) {
		if (slot.sizes.Count() < pieces || slot.sizes.Count() > m_room) { // it would keep what the others need
			slot.Release();
		}
		return slot.sizes.Count() >= pieces || slot.AtLeast(m_room);
	}
	if (slot.sizes.Count() >= pieces) {
		return true;
	}
	if (!slot.AtLeast(WithSpare(pieces, MostPieces())) && !slot.AtLeast(pieces)) {
		return false;
	}
	// The next picture has to fit beside it while it is shown, or nothing would ever arrive again.
	Slot* other = nullptr;
	for (auto& one: m_slots) {
		if (&one != &slot && one.sizes.Count() >= pieces / 2) {
			return true;
		}
		other = &one != &slot && one.use == Use::Free ? &one : other;
	}
	return other == nullptr || other->AtLeast(pieces);
}

// There was no memory for a picture of so many pieces, or it is time to look again: how big may one be? The memory of free slots is given
// back for it, and taken again when a picture needs it.
void PictureReceiver::FindRoom(uint64_t now_us, uint32_t pieces) {
	uint64_t all    = 0;
	uint32_t one    = 0;    // what can be had while the others stay
	bool     enough = true; // each free slot could have it
	for (auto& slot: m_slots) {
		if (slot.use == Use::Free) {
			slot.Release();
		}
	}
	for (auto& slot: m_slots) {
		for (uint32_t step = ROOM_STEPS; slot.use == Use::Free && step > 0; step--) {
			if (slot.AtLeast(uint64_t {pieces} * step / ROOM_STEPS)) {
				break;
			}
			slot.Release();
		}
		const auto got = static_cast<uint32_t>(slot.sizes.Count());
		all += got;
		if (slot.use == Use::Free) {
			one    = std::max(one, got);
			enough = enough && got >= pieces;
		}
	}
	for (auto& slot: m_slots) {
		if (slot.use == Use::Free) {
			slot.Release();
		}
	}
	const auto     fits   = static_cast<uint32_t>(std::min<uint64_t>(all / m_room_for, one));
	const uint32_t before = m_room;
	if ((enough || fits >= pieces) && pieces >= m_room_wanted) {
		m_room        = MostPieces();
		m_room_for    = 2;
		m_room_wanted = 0;
	} else {
		m_room        = fits - fits / 32; // the memory's own upkeep
		m_room_wanted = std::max(m_room_wanted, pieces);
		m_room_again  = now_us + m_room_wait;
		m_room_wait   = std::min(m_room_wait * 2, MOST_ROOM_AGAIN_US);
	}
	m_room_short  = m_room_short || m_room != MostPieces();
	m_reports_due = m_reports_due || m_room != before;
}

size_t PictureReceiver::MemoryBytes() const {
	size_t bytes = sizeof(*this);
	for (const auto& slot: m_slots) {
		bytes += slot.bytes.Bytes() + slot.sizes.Bytes() + slot.seen_first.Bytes() + slot.rounds.Bytes() + slot.ask_at.Bytes() + slot.open.Bytes();
	}
	return bytes;
}

PictureReceiver::Slot* PictureReceiver::Find(uint32_t number) {
	for (auto& slot: m_slots) {
		if (slot.use != Use::Free && slot.use != Use::HandedOut && slot.number == number) {
			return &slot;
		}
	}
	return nullptr;
}

PictureReceiver::Slot* PictureReceiver::Open(uint64_t now_us, const PieceHead& head) {
	Slot*    free   = nullptr;
	Slot*    oldest = nullptr;
	uint32_t in_use = 0;
	for (auto& slot: m_slots) {
		if (slot.use == Use::Free) { // the one with the most memory, so that those that are seldom needed get none
			free = free == nullptr || slot.sizes.Count() > free->sizes.Count() ? &slot : free;
			continue;
		}
		in_use++;
		if (slot.use != Use::HandedOut && slot.number < head.picture && (oldest == nullptr || slot.number < oldest->number)) {
			oldest = &slot;
		}
	}
	if (free == nullptr || (m_room != MostPieces() && in_use == 3)) {
		if (oldest == nullptr) {
			return nullptr; // it is older than all that are arriving
		}
		EndUpTo(oldest->number, nullptr);
		free = oldest;
	}
	const uint32_t pieces = FactsPieces(head.facts_bytes, head.facts_piece) + head.packets;
	bool           there  = pieces <= m_room && HasRoom(*free, pieces);
	if (!there && pieces <= m_room) {
		m_room_for = std::max(m_room_for, std::min(in_use + 1, 3u));
		FindRoom(now_us, pieces);
		there = pieces <= m_room && HasRoom(*free, pieces);
	}
	if (!there) {
		// In place of an older one that is not whole yet, or not at all.
		if (oldest == nullptr || oldest == free || oldest->use != Use::Arriving || oldest->sizes.Count() < pieces) {
			m_no_room     = head.picture;
			m_reports_due = true; // the host may not have heard yet how big one may be
			m_counts.no_room++;
			return nullptr;
		}
		EndUpTo(oldest->number, nullptr);
		free = oldest;
	}
	auto& slot            = *free;
	slot.use              = Use::Arriving;
	slot.reported         = false;
	slot.number           = head.picture;
	slot.facts_bytes      = head.facts_bytes;
	slot.facts            = FactsPieces(head.facts_bytes, head.facts_piece);
	slot.facts_piece      = head.facts_piece;
	slot.packets          = head.packets;
	slot.coarse           = head.coarse;
	slot.sent_so_far      = 0;
	slot.noticed_to       = 0;
	slot.mark             = 0;
	slot.mark_at          = now_us;
	slot.started_us       = head.started_us;
	slot.last_at          = now_us;
	slot.last_came        = now_us;
	slot.quiet_due        = NEVER;
	slot.overtaken        = head.picture < m_newest ? now_us : NEVER;
	slot.ask_due          = NEVER;
	slot.here             = 0;
	slot.here_must        = 0;
	slot.firsts           = 0;
	slot.asked            = 0;
	slot.first_at         = 0;
	slot.last_first_at    = 0;
	slot.arrived_bytes    = 0;
	slot.bytes_since      = 0;
	slot.behind_us        = UINT32_MAX;
	slot.waited_us        = UINT32_MAX;
	slot.last_wait_us     = 0;
	slot.open_count       = 0;
	std::fill_n(slot.sizes.Data(), pieces, uint16_t {0});
	std::fill_n(slot.seen_first.Data(), pieces, uint8_t {0});
	std::fill_n(slot.rounds.Data(), pieces, uint8_t {0});
	if (head.picture > m_newest) {
		const auto since = static_cast<int32_t>(head.started_us - m_newest_at);
		m_interval_us    = m_newest != 0 && head.picture == m_newest + 1 && since > 0 && since < BELIEVABLE_US ? static_cast<uint32_t>(since) : 0;
		m_newest_at      = head.started_us;
		m_newest         = head.picture;
		m_pause_us -= m_pause_us / 256;
		m_disorder -= (m_disorder - LEAST_DISORDER + 15) / 16; // what was seen once is forgotten slowly
		for (auto& other: m_slots) {
			if (other.use == Use::Arriving && other.number < m_newest && other.overtaken == NEVER) {
				other.overtaken = now_us;
				other.ask_due   = NEVER; // the host has ended it
			}
		}
	}
	return &slot;
}

void PictureReceiver::Close(Slot& slot) {
	slot.use = Use::Free;
}

// For another sender. The picture handed out stays.
void PictureReceiver::BeginAnew() {
	for (auto& slot: m_slots) {
		if (slot.use != Use::HandedOut) {
			Close(slot);
		}
	}
	m_newest        = 0;
	m_ended         = 0;
	m_no_room       = 0;
	m_reports.count = 0; // they would be taken for reports about its pictures
	m_reports_due   = m_room != MostPieces();
}

// Pictures up to `number` are over, except `keep`.
void PictureReceiver::EndUpTo(uint32_t number, const Slot* keep) {
	while (true) {
		Slot* oldest = nullptr;
		for (auto& slot: m_slots) {
			if ((slot.use == Use::Arriving || slot.use == Use::Whole) && slot.number <= number && &slot != keep &&
			    (oldest == nullptr || slot.number < oldest->number)) {
				oldest = &slot;
			}
		}
		if (oldest == nullptr) {
			break;
		}
		m_counts.replaced += oldest->use == Use::Whole ? 1 : 0;
		Report(*oldest, false);
		Close(*oldest);
	}
	m_ended = std::max(m_ended, keep != nullptr && keep->number == number ? number - 1 : number);
}

void PictureReceiver::Receive(uint64_t now_us, const Opened& message) {
	now_us             = m_time.Note(now_us);
	const uint8_t kind = message.header.kind;
	if (message.header.channel != Channel::Picture || kind < static_cast<uint8_t>(PictureKind::First) || kind > static_cast<uint8_t>(PictureKind::Again)) {
		return;
	}
	PieceHead                head;
	std::span<const uint8_t> data;
	if (!ReadPieceHead(message.body, head, data) || head.packets > m_most_packets) {
		m_counts.refused++;
		return;
	}
	const auto sender = m_sender.Note(message.header.sequence, head.picture);
	if (sender == SenderWatch::Is::Another) {
		BeginAnew();
	}
	if (sender == SenderWatch::Is::OneBefore || head.picture <= m_ended || head.picture == m_no_room) {
		m_counts.old++;
		return;
	}
	Slot* slot = Find(head.picture);
	if (slot == nullptr) {
		slot = Open(now_us, head);
		if (slot == nullptr) {
			m_counts.old++;
			return;
		}
	} else if (slot->facts_bytes != head.facts_bytes || slot->facts_piece != head.facts_piece || slot->packets != head.packets || slot->coarse != head.coarse ||
	           slot->started_us != head.started_us) {
		m_counts.refused++;
		return;
	}
	// What waited here for our thread did not wait in the network: whatever is told to the host of the way goes by when it came. What to ask for and when goes by now.
	m_came_us = message.came_us == 0 ? now_us : std::clamp(message.came_us, m_came_us, now_us);
	NoteClocks(m_came_us, head); // only now: what is refused or over says nothing about the way
	Store(*slot, now_us, m_came_us, head, kind == static_cast<uint8_t>(PictureKind::First), data);
}

void PictureReceiver::NoteClocks(uint64_t came_us, const PieceHead& head) {
	m_offset.Note(came_us, Low(came_us) - head.sent_us);
	// The newest stamp seen: it tells the host what we could know when we ask.
	if (!m_host_any || static_cast<int32_t>(head.sent_us - m_host_stamp) >= 0 || came_us - m_host_at > WINDOW_US) {
		m_host_any   = true;
		m_host_stamp = head.sent_us;
		m_host_at    = came_us;
	}
	const auto trip = static_cast<int32_t>(Low(came_us) - head.echo_us);
	if (head.echo_us == 0 || trip <= 0 || trip > BELIEVABLE_US) {
		return;
	}
	m_least_trip.Note(came_us, static_cast<uint32_t>(trip));
	// Every piece brings one, so each counts little.
	if (m_trip_us == 0) {
		m_trip_us     = static_cast<uint32_t>(trip);
		m_trip_dev_us = static_cast<uint32_t>(trip) / 4;
		return;
	}
	const int32_t off = trip - static_cast<int32_t>(m_trip_us);
	m_trip_us         = static_cast<uint32_t>(std::max(static_cast<int32_t>(m_trip_us) + off / 32, 1));
	m_trip_dev_us     = static_cast<uint32_t>(static_cast<int32_t>(m_trip_dev_us) + ((off < 0 ? -off : off) - static_cast<int32_t>(m_trip_dev_us)) / 32);
}

void PictureReceiver::Store(Slot& slot, uint64_t now_us, uint64_t came_us, const PieceHead& head, bool first, std::span<const uint8_t> data) {
	const uint32_t piece  = head.piece;
	const uint32_t pieces = slot.Pieces();
	if (first && slot.here != 0 && piece == slot.sent_so_far) { // the very next one: nothing was lost, it only took longer
		m_pause_us = std::max(m_pause_us, std::min(now_us - slot.last_at, MOST_PAUSE_US));
	}
	slot.last_at   = now_us;
	slot.last_came = came_us;
	if (first && slot.seen_first[piece] == 0) {
		slot.seen_first[piece] = 1;
		slot.firsts++;
		if (slot.sent_so_far > piece + 1) { // it came behind later ones
			m_disorder = std::clamp(slot.sent_so_far - piece, m_disorder, MOST_DISORDER);
		}
		const auto     longer = static_cast<int32_t>(Low(came_us) - head.sent_us - m_offset.Value());
		const uint32_t wait   = static_cast<uint32_t>(std::clamp(longer, 0, BELIEVABLE_US));
		slot.last_wait_us     = wait;
		// The least of some tens of pieces: a queue holds up all of them, unrest in the network only some. Not the very first ones:
		// where order is kept, unrest holds up the more the longer pieces flow, until one of them had the worst of it.
		if (piece >= pieces / 8 && piece <= pieces / 4) {
			slot.behind_us = std::min(slot.behind_us, wait);
		}
		if (piece >= pieces - pieces / 8 - 1) {
			slot.waited_us = std::min(slot.waited_us, wait);
		}
		if (slot.firsts == 1) {
			slot.first_at = came_us;
		}
		slot.last_first_at = came_us;
	}
	// Answers in between took their share of the network too.
	slot.bytes_since += slot.firsts != 0 ? static_cast<uint32_t>(data.size()) : 0;
	if (slot.last_first_at == came_us) {
		slot.arrived_bytes = static_cast<uint32_t>(std::min<size_t>(slot.arrived_bytes + slot.bytes_since, pieces * PIECE_BYTES * 2));
		slot.bytes_since   = 0;
	}
	const uint32_t so_far = std::max(slot.sent_so_far, std::max<uint32_t>(head.sent_so_far, first ? piece + 1 : 0));
	if (so_far > slot.sent_so_far && slot.noticed_to > slot.sent_so_far) { // of some that were guessed it is known now
		slot.ask_due = std::min(slot.ask_due, now_us + GATHER_US);
	}
	slot.sent_so_far = so_far;

	if (slot.sizes[piece] != 0) {
		m_counts.doubled++;
	} else {
		m_counts.pieces++;
		slot.sizes[piece] = static_cast<uint16_t>(data.size());
		// The facts lie one behind the other, each packet at a place of its own.
		std::memcpy(slot.bytes.Data() + piece * (piece < slot.facts ? slot.facts_piece : PIECE_BYTES), data.data(), data.size());
		slot.here++;
		slot.here_must += piece < slot.facts + slot.coarse ? 1 : 0;
		if (slot.here == pieces) {
			m_counts.whole++;
			slot.use     = Use::Whole;
			slot.ask_due = NEVER;
			EndUpTo(slot.number, &slot); // the older ones are of no use now
			Report(slot, true);
			return;
		}
	}
	if (slot.use != Use::Arriving || slot.overtaken != NEVER) {
		return;
	}
	if (slot.sent_so_far > slot.noticed_to + m_disorder) {
		Notice(slot, slot.sent_so_far - m_disorder, now_us);
	}
	if (slot.mark <= slot.noticed_to) {
		slot.mark    = slot.sent_so_far;
		slot.mark_at = now_us;
	}
	slot.quiet_due = slot.noticed_to < pieces ? now_us + QuietUs(slot) : NEVER;
}

// What is missing before `up_to` will be asked for.
void PictureReceiver::Notice(Slot& slot, uint32_t up_to, uint64_t now_us) {
	bool any = false;
	for (; slot.noticed_to < up_to; slot.noticed_to++) {
		if (slot.sizes[slot.noticed_to] == 0) {
			slot.ask_at[slot.noticed_to] = now_us + GATHER_US;
			slot.open[slot.open_count++] = static_cast<uint16_t>(slot.noticed_to);
			any                          = true;
		}
	}
	if (any) {
		slot.ask_due = std::min(slot.ask_due, now_us + GATHER_US);
	}
}

uint64_t PictureReceiver::GapUs(const Slot& slot) const {
	const auto took = static_cast<int32_t>(m_host_stamp - slot.started_us);
	return slot.sent_so_far != 0 && took > 0 ? std::min<uint64_t>(static_cast<uint64_t>(took) / slot.sent_so_far, 20000) : 0;
}

uint64_t PictureReceiver::LateUs(const Slot& slot) const {
	return LATE_US + std::min<uint64_t>(GapUs(slot) * m_disorder, 2000);
}

uint64_t PictureReceiver::QuietUs(const Slot& slot) const {
	return std::max({LEAST_QUIET_US, GapUs(slot) * 4, m_pause_us * 5 / 4});
}

uint64_t PictureReceiver::AnswerUs() const {
	return m_trip_us == 0 ? UNKNOWN_TRIP_US : std::min<uint64_t>(m_trip_us + 4ull * m_trip_dev_us + 500, MOST_ANSWER_US);
}

uint32_t PictureReceiver::EchoStamp(uint64_t now_us) const {
	return m_host_any && now_us - m_host_at < WINDOW_US ? std::max(m_host_stamp + Low(now_us - m_host_at), 1u) : 0;
}

uint64_t PictureReceiver::NextDue() const {
	if (m_reports_due) {
		return 0;
	}
	uint64_t due = std::min(m_room != MostPieces() ? m_room_again : NEVER, m_repeat_at);
	for (const auto& slot: m_slots) {
		if (slot.use != Use::Arriving) {
			continue;
		}
		if (slot.overtaken != NEVER) {
			if (!slot.reported) {
				due = std::min(due, slot.overtaken + AnswerUs());
			}
			continue;
		}
		due = std::min(due, slot.ask_due);
		if (slot.mark > slot.noticed_to) {
			due = std::min(due, slot.mark_at + LateUs(slot));
		}
		due = std::min(due, slot.quiet_due);
	}
	return due;
}

size_t PictureReceiver::Next(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram) {
	now_us = m_time.Note(now_us);
	if (datagram.size() < MAX_DATAGRAM) {
		return 0;
	}
	if (m_room_again == 0) { // not at once: that would give back what was reserved a moment ago
		m_room_again = now_us + m_room_wait;
	}
	if (m_room != MostPieces() && now_us >= m_room_again) {
		const uint32_t before = m_room;
		FindRoom(now_us, m_room_wanted);
		m_room = std::max(m_room, before); // when it is less, a picture will find out
	}
	for (auto& slot: m_slots) {
		if (slot.use != Use::Arriving) {
			continue;
		}
		if (slot.overtaken != NEVER) {
			// The last answers to it have had their time. It can still be handed out with its holes.
			if (!slot.reported && now_us >= slot.overtaken + AnswerUs()) {
				Report(slot, false);
			}
			continue;
		}
		if (slot.mark > slot.noticed_to && now_us >= slot.mark_at + LateUs(slot)) {
			Notice(slot, slot.mark, now_us);
			slot.mark    = slot.sent_so_far;
			slot.mark_at = now_us;
		}
		if (now_us >= slot.quiet_due) {
			// The end of the picture may be lost, or the host is late itself and nothing more was sent. So a few of the next ones are asked for:
			// if they were sent, the answer says how many more were.
			const uint64_t since = (now_us - slot.last_at) / std::max<uint64_t>(GapUs(slot), 1);
			Notice(slot, std::min(slot.sent_so_far + static_cast<uint32_t>(std::min(since, MOST_GUESSED)), slot.Pieces()), now_us);
			slot.quiet_due = NEVER;
		}
		if (now_us >= slot.ask_due) {
			if (const size_t size = AskAgain(slot, now_us, end, datagram); size != 0) {
				return size;
			}
		}
	}
	return m_reports_due || now_us >= m_repeat_at ? SendReports(now_us, end, datagram) : 0;
}

size_t PictureReceiver::AskAgain(Slot& slot, uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram) {
	const uint64_t answer = AnswerUs();
	Ask            ask;
	uint32_t       kept = 0;
	slot.ask_due        = NEVER;
	for (uint32_t i = 0; i < slot.open_count; i++) {
		const uint16_t piece = slot.open[i];
		if (slot.sizes[piece] != 0 || slot.rounds[piece] >= MOST_ROUNDS) {
			continue;
		}
		if (piece >= slot.sent_so_far && slot.rounds[piece] >= GUESS_ROUNDS) {
			slot.open[kept++] = piece;
			continue;
		}
		if (now_us >= slot.ask_at[piece]) {
			auto* last = ask.count != 0 ? &ask.ranges[ask.count - 1u] : nullptr;
			if (last != nullptr && last->first + last->count == piece) {
				last->count++;
			} else if (ask.count < Ask::MAX_RANGES) {
				ask.ranges[ask.count++] = {piece, 1};
			} else {
				slot.ask_due          = now_us; // the rest in the next one
				slot.open[kept++]     = piece;
				continue;
			}
			slot.asked += slot.rounds[piece] == 0 ? 1 : 0;
			m_counts.asked++;
			// `ask_at` is when to ask again: after the repeat each time after twice as long, in case the way is full.
			const uint64_t repeat = std::min(REPEAT_US, answer / 2);
			const uint64_t longer = std::min(answer << (slot.rounds[piece] / 2u), MOST_ANSWER_US);
			slot.ask_at[piece]    = now_us + (slot.rounds[piece] % 2 == 0 ? repeat : longer - repeat);
			slot.rounds[piece]++;
		}
		slot.ask_due      = std::min(slot.ask_due, slot.ask_at[piece]);
		slot.open[kept++] = piece;
	}
	slot.open_count = kept;
	if (ask.count == 0) {
		return 0;
	}
	m_counts.asks++;
	ask.stamp_us = std::max(Low(now_us), 1u);
	ask.echo_us  = EchoStamp(now_us);
	ask.picture  = slot.number;
	return end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Ask), datagram, WriteAsk(ask, DatagramEnd::BodyOf(datagram)));
}

void PictureReceiver::Report(Slot& slot, bool whole) {
	if (slot.reported) {
		return;
	}
	slot.reported = true;
	PictureReport one;
	one.picture       = slot.number;
	one.whole         = whole;
	one.usable        = slot.Usable();
	one.pieces        = static_cast<uint16_t>(slot.Pieces());
	one.here          = static_cast<uint16_t>(slot.here);
	one.lost          = static_cast<uint16_t>(slot.sent_so_far > slot.firsts ? slot.sent_so_far - slot.firsts : 0);
	one.asked         = static_cast<uint16_t>(slot.asked);
	m_mended += ((one.lost != 0 ? 256 : 0) - m_mended) / 8;
	one.waited_us     = slot.waited_us != UINT32_MAX ? slot.waited_us : slot.last_wait_us;
	one.behind_us     = slot.behind_us != UINT32_MAX ? slot.behind_us : one.waited_us; // not known: then it says nothing
	one.arrived_us    = static_cast<uint32_t>(std::min<uint64_t>(slot.last_first_at - slot.first_at, UINT32_MAX));
	one.arrived_bytes = slot.arrived_bytes;
	if (whole) {
		// The host's clock at the arrival, as if the quickest way took no time, and that way: half of the quickest there and back.
		const auto took = static_cast<int32_t>(Low(slot.last_came) - m_offset.Value() - slot.started_us);
		one.on_way_us   = static_cast<uint32_t>(std::clamp(took, 0, BELIEVABLE_US)) + m_least_trip.Value() / 2;
	}
	if (m_reports.count == Reports::MAX_COUNT) {
		std::move(m_reports.list.begin() + 1, m_reports.list.end(), m_reports.list.begin());
		m_reports.count--;
	}
	m_reports.list[m_reports.count++] = one;
	m_reports_due                     = true;
}

size_t PictureReceiver::SendReports(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram) {
	// Only a host that knows of the room sends pictures, and only pictures are a reason for reports: one that is lost would be the last.
	m_repeat_us        = m_reports_due ? ROOM_REPEAT_US : std::min(m_repeat_us * 2, MOST_REPEAT_US);
	m_repeat_at        = m_room_short ? now_us + m_repeat_us : NEVER;
	m_reports_due      = false;
	m_reports.stamp_us = std::max(Low(now_us), 1u);
	m_reports.echo_us  = EchoStamp(now_us);
	m_reports.room     = static_cast<uint16_t>(m_room);
	return end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Report), datagram, WriteReports(m_reports, DatagramEnd::BodyOf(datagram)));
}

const ReceivedPicture* PictureReceiver::HandOut(Slot& slot) {
	for (auto& other: m_slots) {
		if (other.use == Use::HandedOut) {
			Close(other);
		}
	}
	EndUpTo(slot.number, &slot);
	Report(slot, false); // unless it was reported as whole
	m_ended                 = slot.number;
	slot.use                = Use::HandedOut;
	const std::span<const uint8_t>  bytes(slot.bytes.Data(), slot.bytes.Count());
	const std::span<const uint16_t> sizes(slot.sizes.Data(), slot.sizes.Count());
	m_out.number            = slot.number;
	m_out.facts             = bytes.first(slot.facts_bytes);
	m_out.packets           = slot.packets;
	m_out.coarse            = slot.coarse;
	m_out.missing           = slot.Pieces() - slot.here;
	m_out.m_packets         = bytes.subspan(slot.facts * PIECE_BYTES, slot.packets * PIECE_BYTES);
	m_out.m_sizes           = sizes.subspan(slot.facts, slot.packets);
	return &m_out;
}

std::span<const uint8_t> PictureReceiver::FactsOf(uint32_t number) const {
	for (const auto& slot: m_slots) {
		if (slot.use == Use::Whole && slot.number == number) {
			return {slot.bytes.Data(), slot.facts_bytes};
		}
	}
	return {};
}

const ReceivedPicture* PictureReceiver::TakeWhole() {
	for (auto& slot: m_slots) {
		if (slot.use == Use::Whole) { // there is one at most: it ended the older ones
			return HandOut(slot);
		}
	}
	return nullptr;
}

const ReceivedPicture* PictureReceiver::TakeAtDeadline(uint64_t now_us, uint64_t next_us) {
	now_us = m_time.Note(now_us);
	if (const auto* whole = TakeWhole(); whole != nullptr) {
		return whole;
	}
	Slot* best = nullptr;
	for (auto& slot: m_slots) {
		if (slot.use != Use::Arriving || !slot.Usable()) {
			continue;
		}
		if (slot.overtaken == NEVER && slot.sent_so_far < slot.Pieces() && now_us < slot.last_at + QuietUs(slot)) {
			continue;
		}
		const bool more = slot.overtaken == NEVER && (slot.ask_due != NEVER || slot.quiet_due != NEVER); // may come
		// The next one takes as long, and a round trip more for its answers when most pictures lose something.
		const uint64_t next_whole = slot.first_at + m_interval_us + (slot.last_first_at - slot.first_at) + (m_mended > 128 ? m_trip_us : 0);
		if (more && m_interval_us != 0 && next_us < next_whole) {
			continue;
		}
		const uint64_t here = static_cast<uint64_t>(slot.here) * (best != nullptr ? best->Pieces() : 1);
		const uint64_t than = best != nullptr ? static_cast<uint64_t>(best->here) * slot.Pieces() : 0;
		if (best == nullptr || here > than || (here == than && slot.number > best->number)) {
			best = &slot;
		}
	}
	return best != nullptr ? HandOut(*best) : nullptr;
}

} // namespace KytyLink
