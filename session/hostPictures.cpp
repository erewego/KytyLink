#include "session/hostPictures.h"

#include "session/meeting.h"

#include <algorithm>
#include <utility>

namespace KytyLink {

namespace {

constexpr size_t   AROUND_PIECE    = MAX_DATAGRAM - PIECE_BYTES; // what a datagram takes besides
static_assert(PathSize::LEAST - AROUND_PIECE >= LEAST_FACTS_PIECE);
constexpr uint32_t LEAST_BYTES     = 60000;                      // of a picture for a screen, below which it is not worth sending
constexpr size_t   MOST_FACTS      = MAX_FACTS_BYTES;
constexpr size_t   FACTS_ENTRIES   = 1024 + MAX_JOINED * 2; // all but the tables
constexpr uint64_t NO_ROOM_US      = 5000000; // so long without any memory, and the session ends
constexpr uint64_t IDLE_US         = 100000;  // the title stands still, or draws no picture of its own
constexpr uint64_t LOOK_US         = 500;     // how late a picture may begin because the thread that sends sleeps
constexpr uint64_t LOOK_IDLE_US    = 2000;
constexpr uint32_t PACKET_BYTES    = 1000; // as long as no picture has shown it

} // namespace

RateSettings HostPictures::Rate() const {
	const uint32_t rate   = std::max(m_agreed.rate, 1u);
	const uint64_t period = 1000000000ull / rate;
	// What each has of the ceiling at the agreed rate. The least is less than that, however large the pictures of a slow title are: it may be quick again at once.
	const auto     share  = static_cast<uint32_t>(m_a_second != 0 ? std::min<uint64_t>(m_a_second * 1000 / rate, m_agreed.picture_bytes) : m_agreed.picture_bytes);
	// A picture that is larger because the title makes fewer goes out as fast as a smaller one would, and not faster: a ceiling is there because the network does not carry more. RateControl's limits for
	// queues grow with that time. Taken from the agreed rate they made such pictures much smaller after each short delay, and none came sooner.
	const uint64_t takes = m_a_second != 0 ? uint64_t {m_agreed.picture_bytes} * 1000000 / m_a_second : 0;
	return {.least_bytes = std::min(LEAST_BYTES, std::max(share / 4, 1u)),
	        .most_bytes  = m_agreed.picture_bytes,
	        .period_us   = static_cast<uint32_t>(std::min<uint64_t>(std::max(period, takes), 1000000))};
}

// What the ceiling leaves the next picture: what came together since the last one, and what those before did not take. That is kept for one picture at the agreed rate, for titles do not draw evenly.
uint32_t HostPictures::CeilingNow(uint64_t now_us) {
	if (m_a_second == 0) {
		return m_agreed.picture_bytes;
	}
	const uint64_t most  = m_agreed.picture_bytes + m_a_second * 1000 / std::max(m_agreed.rate, 1u);
	const uint64_t since = std::min<uint64_t>(LatestTime::Since(m_unspent_at, now_us), 1000000);
	m_unspent            = std::min(m_unspent + m_a_second * since / 1000000, most);
	m_unspent_at         = std::max(m_unspent_at, now_us);
	return static_cast<uint32_t>(std::clamp<uint64_t>(m_unspent, 1, m_agreed.picture_bytes));
}

void HostPictures::Begin(uint32_t connection, MediaEnd& media, const Agreement& agreed, uint64_t a_second, const SdrLook& look, bool fine, bool due_times) {
	const std::lock_guard lock(m_mutex);
	const uint32_t        packets = std::min(agreed.picture_pieces, MAX_PACKETS);
	m_sender.emplace(PictureSenderSettings {.most_packets = packets, .app_room = agreed.picture_pieces});
	m_agreed     = agreed;
	m_a_second   = a_second;
	m_unspent    = 0;
	m_unspent_at = 0;
	m_may_us     = 0;
	m_rate.emplace(Rate());
	// So that a lack of memory shows before the first picture. What it means then is the same as later: smaller ones.
	m_sender->Reserve(agreed.picture_bytes / 1024 + 1, 1);
	m_most_packets = packets;
	m_packet_bytes = PACKET_BYTES;
	m_look         = look;
	m_fine         = fine;
	m_due_times    = due_times;
	m_tries        = false;
	m_media        = &media;
	m_next_at      = 0;
	m_begun_at     = 0;
	m_no_room_at   = 0;
	m_figures      = {};
	m_bytes_before = 0;
	m_not_wanted   = nullptr;
	m_given        = 0;
	m_shares       = 0;
	m_share_count  = 0;
	(void)m_encode.Take();
	(void)m_network.Take();
	m_connection   = connection;
}

void HostPictures::Change(const Agreement& agreed, uint64_t a_second) {
	const std::lock_guard lock(m_mutex);
	if (m_rate && (agreed != m_agreed || a_second != m_a_second)) {
		const bool carried = IsFullColour(agreed.codec) && !IsFullColour(m_agreed.codec); // (it comes only after a try)
		m_agreed           = agreed;
		m_a_second         = a_second;
		m_rate->Change(Rate(), carried);
		Try();
	}
}

void HostPictures::Change(const SdrLook& look, bool fine, bool due_times) {
	const std::lock_guard lock(m_mutex);
	m_look      = look;
	m_fine      = fine;
	m_due_times = due_times;
}

void HostPictures::TryFullColour(bool on) {
	const std::lock_guard lock(m_mutex);
	m_tries = on;
	Try();
}

void HostPictures::Try() {
	if (m_rate) {
		m_rate->Try(!m_tries ? 0 : IsFullColour(m_agreed.codec) ? m_agreed.picture_bytes : static_cast<uint32_t>(FullColourBytes(m_agreed.picture_bytes)));
	}
}

void HostPictures::End() {
	const std::lock_guard lock(m_mutex);
	m_connection = 0;
	m_media      = nullptr;
	m_sender.reset();
	m_rate.reset();
	m_facts.Release();
	m_cut.Release();
}

// Packets that are too large into several pieces each; there will be so many in all. False: no memory for it, or more than anybody could mean.
bool HostPictures::Cut(uint32_t most, size_t pieces, CoderOutput& coded) {
	if (pieces - coded.packets.size() > m_joined.size() || !m_cut.AtLeast(WithSpare(pieces, m_most_packets))) {
		return false;
	}
	uint32_t count  = 0;
	uint32_t coarse = 0;
	for (size_t i = 0; i < coded.packets.size(); i++) {
		const auto& p = coded.packets[i];
		for (uint32_t at = 0; at == 0 || at < p.size; at += most) {
			if (at != 0) {
				m_joined[m_joined_count++] = static_cast<uint16_t>(count);
			}
			m_cut[count++] = {p.offset + at, std::min(most, p.size - at)};
		}
		coarse = i < coded.coarse ? count : coarse;
	}
	coded.packets = {m_cut.Data(), count};
	coded.coarse  = coarse;
	return true;
}

PictureWanted HostPictures::Next(uint64_t now_us, bool again) {
	const std::lock_guard lock(m_mutex);
	const uint64_t        period = 1000000000ull / std::max(m_agreed.rate, 1u);
	if (m_connection == 0) {
		return {};
	}
	const auto not_wanted = [this](uint32_t& count, NotWanted why) {
		count++;
		m_not_wanted = &count;
		return PictureWanted {.why = why};
	};
	if (uint32_t* const count = std::exchange(m_not_wanted, nullptr); again && count != nullptr && *count != 0) {
		(*count)--;
	}
	// Titles do not draw evenly, and an emulator draws a frame ahead when it can: one may come a whole picture early, or two at once, and is not one too many as long as
	// there are not more than agreed over some of them.
	if (now_us + period * 5 / 4 < m_next_at) {
		return not_wanted(m_figures.spare, NotWanted::Spare);
	}
	const auto room = m_sender->RoomNow();
	m_no_room_at    = room.bytes != 0 ? 0 : m_no_room_at != 0 ? m_no_room_at : now_us;
	m_rate->RoomIs(room);
	m_next_at = std::max(m_next_at + period, now_us - std::min(now_us, period / 4));
	if (m_rate->LeaveOut(now_us)) {
		return not_wanted(m_figures.left_out, NotWanted::LeftOut);
	}
	const uint64_t fit   = uint64_t {m_most_packets} * m_packet_bytes; // PictureSender's room does not know of the most packets
	const uint32_t may   = std::max(CeilingNow(now_us), Rate().least_bytes);
	const auto     bytes = static_cast<uint32_t>(std::min<uint64_t>({m_rate->Bytes(), fit - fit / 16, may}));
	m_unspent -= std::min<uint64_t>(m_unspent, bytes);
	m_may_us = m_a_second != 0 ? static_cast<uint32_t>(uint64_t {may} * 1000000 / m_a_second) : 0;
	m_shares += std::min<uint64_t>(uint64_t {bytes} * 1000 / std::max(may, 1u), 1000);
	m_share_count++;
	return {.connection  = m_connection,
	        .width       = m_agreed.width,
	        .height      = m_agreed.height,
	        .eyes        = m_agreed.eyes,
	        .codec       = m_agreed.codec,
	        .colour      = m_agreed.colour,
	        .look        = m_look,
	        .fine        = m_fine && m_agreed.colour == Colour::Sdr709,
	        .due_times   = m_due_times,
	        .bytes       = bytes,
	        .most_packet = MostPiece(),
	        .why         = NotWanted::No};
}

uint32_t HostPictures::MostPiece() const {
	return static_cast<uint32_t>(std::min(m_media->PathBytes() - AROUND_PIECE, PIECE_BYTES));
}

PictureSent HostPictures::Send(uint64_t now_us, const PictureWanted& wanted, const PictureFacts& made, std::span<const uint16_t> tables,
                               const CoderOutput& output, Replaced* replaced) {
	PictureFacts facts = made;
	facts.bits         = wanted.fine ? made.bits : USUAL_BITS; // (an app that did not ask for more is not told a word of it)
	facts.due_us       = wanted.due_times ? made.due_us : std::nullopt;
	const std::lock_guard lock(m_mutex);
	if (m_connection == 0 || wanted.connection != m_connection) {
		return PictureSent::Nobody;
	}
	const bool     starved = m_sender->IsStarved();
	const uint32_t before  = m_sender->Number();
	const auto     sent    = Begin(now_us, wanted.most_packet, facts, tables, output);
	const uint32_t more    = m_sender->Number() - before; // one that waited for its turn may have lost it, and its number
	if (sent == PictureSent::Yes) {
		// It waited behind one that goes out in its usual time, whatever the network does: then the title was uneven. Only when that gets longer because nothing arrives is it the network.
		m_figures.begun += more;
		(starved ? m_figures.left_out : m_figures.crowded) += 1 - more;
		if (const uint64_t given = std::exchange(m_given, facts.frame); more == 0 && replaced != nullptr) {
			*replaced = {given, starved};
		}
		m_encode.Note(facts.code_us);
	} else {
		m_figures.left_out += 1 - more;
		m_figures.not_taken += 1 - more;
	}
	return sent;
}

PictureSent HostPictures::Begin(uint64_t now_us, uint32_t most_packet, const PictureFacts& facts, std::span<const uint16_t> tables, const CoderOutput& output) {
	if (!m_facts.AtLeast(std::min(FACTS_ENTRIES + tables.size() * 2, MOST_FACTS))) {
		return PictureSent::NoRoom;
	}
	CoderOutput coded  = output;
	uint64_t    bytes  = 0;
	size_t      pieces = 0;
	for (const auto& p: coded.packets) {
		if (p.size > MOST_PACKET || most_packet == 0) {
			return PictureSent::Wrong;
		}
		bytes += p.size;
		pieces += std::max((p.size + most_packet - 1) / most_packet, 1u);
	}
	if (pieces != 0) { // the least counts at once, and is forgotten slowly
		const auto mean = static_cast<uint32_t>(std::min<uint64_t>(bytes / pieces, PIECE_BYTES));
		m_packet_bytes  = std::max(mean < m_packet_bytes ? mean : m_packet_bytes + (mean - m_packet_bytes) / 16, 1u);
	}
	m_joined_count = 0;
	if (pieces > m_most_packets || (pieces != coded.packets.size() && !Cut(most_packet, pieces, coded))) {
		return PictureSent::NoRoom;
	}
	const size_t facts_bytes = WritePictureFacts(facts, tables, {m_facts.Data(), m_facts.Count()}, std::span(m_joined).first(m_joined_count));
	if (facts_bytes == 0) {
		return PictureSent::Wrong;
	}
	const CodedPicture picture {
	    .facts = {m_facts.Data(), facts_bytes}, .bytes = coded.bytes, .packets = coded.packets, .coarse = coded.coarse, .facts_piece = MostPiece()};
	Pace pace = m_rate->NextPace();
	if (m_may_us != 0) { // the title is suddenly quicker: a picture that may have less takes less time as well, or it holds up those behind it
		pace.period_us = std::min(pace.period_us, std::max(m_may_us, 1000000000 / std::max(m_agreed.rate, 1u)));
	}
	switch (m_sender->Begin(picture, now_us, pace)) {
		case Begun::Yes: break;
		case Begun::BreaksLimit: return PictureSent::Wrong;
		case Begun::NoRoom:
		case Begun::AppNoRoom: return PictureSent::NoRoom;
	}
	m_rate->Sent(now_us, m_sender->Number(), static_cast<uint32_t>(bytes), static_cast<uint32_t>(facts_bytes));
	m_begun_at = now_us;
	return PictureSent::Yes;
}

void HostPictures::Receive(uint64_t now_us, const Opened& message) {
	const std::lock_guard lock(m_mutex);
	if (!m_sender) {
		return;
	}
	m_sender->Receive(now_us, message);
	for (PictureReport report; m_sender->TakeReport(report);) {
		m_rate->Reported(now_us, report);
		m_figures.not_whole += report.whole ? 0 : 1;
		if (report.whole) {
			m_network.Note(report.on_way_us);
		}
	}
}

uint64_t HostPictures::NextDue(uint64_t now_us) {
	const std::lock_guard lock(m_mutex);
	const uint64_t        look = now_us + (now_us < m_begun_at + IDLE_US ? LOOK_US : LOOK_IDLE_US);
	return m_sender ? std::min(m_sender->NextDue(), look) : look;
}

bool HostPictures::Fill(uint64_t now_us, MediaEnd& media) {
	const std::lock_guard lock(m_mutex);
	while (m_sender && media.Put([&](std::span<uint8_t> room) { return m_sender->Next(now_us, media.Way(), room); })) {
	}
	return media.Full();
}

void HostPictures::Left(uint64_t now_us) {
	const std::lock_guard lock(m_mutex);
	if (m_sender) {
		m_sender->Left(now_us);
	}
}

bool HostPictures::Hopeless(uint64_t now_us) {
	const std::lock_guard lock(m_mutex);
	return m_no_room_at != 0 && now_us > m_no_room_at + NO_ROOM_US;
}

NetworkFigures HostPictures::Figures::ForTheApp(Codec codec) const {
	const uint32_t share = IsFullColour(codec) ? static_cast<uint32_t>(FullColourBytes(NetworksShare())) : NetworksShare();
	return {.share = std::min(share, 100u), .pictures = begun, .left_out = NetworkLeftOut()};
}

HostPictures::Figures HostPictures::TakeFigures() {
	const std::lock_guard lock(m_mutex);
	Figures               f = std::exchange(m_figures, {});
	const uint64_t        shares = std::exchange(m_shares, 0);
	const uint32_t        count  = std::exchange(m_share_count, 0);
	f.quality                    = count != 0 ? static_cast<uint32_t>(std::max<uint64_t>((shares / count + 5) / 10, 1)) : 0;
	f.encode                     = m_encode.Take();
	f.network                    = m_network.Take();
	if (m_sender) {
		const auto&    c     = m_sender->Counts();
		const uint64_t bytes = c.first_bytes + c.second_bytes + c.again_bytes;
		f.bytes              = bytes - std::exchange(m_bytes_before, bytes);
		m_rate->Describe(f.rate);
		f.why   = m_rate->Why();
		f.tried = m_rate->TakeTried();
	}
	return f;
}

} // namespace KytyLink
