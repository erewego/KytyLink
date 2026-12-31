#include "session/feed.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint32_t SOUND_PATIENCE_US = 5000;    // a lost piece comes again with the next one
constexpr int32_t  MOST_DELAY_US     = 5000000; // more than that is a wrong clock
constexpr uint64_t AWAY_US           = 1000000; // so long nobody asked for a picture: the title is not to be seen, and none of them is missed
// A picture that lacks one piece in so many, or fewer, looks whole: a piece has the fine detail of a few places, and all that is coarse has to be there for it to be shown at all. (Of 220 pieces the eye
// finds nothing with 10 missing, though it may look as long as it likes, and first marks with 20.)
constexpr uint32_t SEEN_OF = 20;
constexpr uint32_t SAYS_NONE  = 120;      // so many pictures without: this host does not say when they are due. Single ones go out before it knows
constexpr uint64_t COMPARE_US = 10000000; // so long each way of Pacing::Compare

} // namespace

// ---- Pictures

uint32_t Feed::Prepare(uint32_t most_packets) {
	const std::lock_guard lock(m_picture_mutex);
	m_receiver.reset(new (std::nothrow) PictureReceiver({.most_packets = most_packets}));
	// It refuses a picture of more packets than that, and with the facts there are a few pieces more.
	return m_receiver != nullptr ? std::min(m_receiver->RoomNow(), most_packets) : 0;
}

void Feed::Begin(const Agreement& agreed, bool hdr, bool full_colour) {
	{
		const std::lock_guard lock(m_picture_mutex);
		// So that a lack of memory shows now; the host hears of it with the first report.
		m_receiver->Reserve(agreed.picture_bytes / 1024 + 1, 1);
		m_running      = true;
		m_hdr          = hdr;
		m_full         = full_colour;
		m_whole        = 0;
		m_marks        = {};
		m_asked        = {};
		m_figures      = {};
		m_figures_from = 0;
		m_shown_number = m_came_whole = m_doubtful = 0;
		m_looked_at    = 0;
		(void)m_display.Take();
		(void)m_total.Take();
		(void)m_pose.Take();
		m_evenness.Begin();
		m_pacer.Begin();
		m_without = 0;
		Drop();
	}
	m_broken      = false;
	m_has_picture = false;
	m_apart_us    = NOT_KNOWN;
	{
		const std::lock_guard lock(m_sound_mutex);
		if (agreed.sound) {
			m_sound.emplace(SOUND_PATIENCE_US);
			m_format = *agreed.sound;
		}
		m_sound_gaps = 0;
	}
	const std::lock_guard lock(m_overlay_mutex);
	m_overlay = OverlayReceiver();
}

void Feed::MayBe(bool hdr, bool full_colour) {
	const std::lock_guard lock(m_picture_mutex);
	m_hdr  = m_hdr || hdr;
	m_full = m_full || full_colour;
}

void Feed::Forget() {
	const std::lock_guard lock(m_picture_mutex);
	m_receiver.reset();
}

void Feed::End() {
	{
		const std::lock_guard lock(m_picture_mutex);
		m_running = false;
		m_evenness.End();
		Drop();
		if (std::exchange(m_handed, false)) {
			m_kept = std::move(m_receiver); // and the one before that goes: its picture is not the last one any more
		}
		m_receiver.reset();
	}
	{
		const std::lock_guard lock(m_sound_mutex);
		m_sound.reset();
	}
	{
		const std::lock_guard lock(m_overlay_mutex);
		m_overlay = OverlayReceiver(); // which says once that there is nothing
	}
	m_wants_pads = false;
	m_news.Ring();
}

void Feed::Receive(uint64_t now_us, const Opened& message) {
	if (message.header.channel == Channel::Sound) {
		const std::lock_guard lock(m_sound_mutex);
		if (m_sound) {
			m_sound->Receive(now_us, message);
		}
		return;
	}
	const std::lock_guard    lock(m_picture_mutex);
	PieceHead                head;
	std::span<const uint8_t> data;
	if (!m_running) {
		return;
	}
	const uint64_t whole = m_receiver->Counts().whole;
	m_receiver->Receive(now_us, message);
	if (ReadPieceHead(message.body, head, data)) {
		auto& mark = m_marks[head.picture % m_marks.size()];
		if (head.picture > mark.number) {
			mark = {.number = head.picture, .started_us = head.started_us};
			m_evenness.Began(head.picture, head.started_us, now_us);
			m_pacer.Began(head.picture, head.started_us);
		}
		if (mark.number == head.picture && m_receiver->Counts().whole != whole) {
			mark.whole_at = now_us;
			m_evenness.Whole(head.picture, now_us);
			m_came_whole++;
			Hold(mark);
		}
	}
}

// A picture has just become whole, and the ones before it are over: does it wait for its time? If one waited in its place, there has to be a picture at that one's time at the latest.
void Feed::Hold(Mark& mark) {
	const uint32_t before = std::exchange(m_held, 0);
	const uint64_t until  = m_held_until.exchange(0);
	PictureFacts             facts;
	std::span<const uint8_t> tables;
	if (!ReadPictureFacts(m_receiver->FactsOf(mark.number), facts, tables)) {
		return; // who takes it says so
	}
	if (facts.flat_width == 0) { // the headset's, though a window may show it
		return;
	}
	m_without = facts.due_us ? 0 : m_without + 1;
	m_paced.Came(facts.due_us.has_value());
	mark.due_us = facts.due_us;
	if (!facts.due_us || m_pacing == Pacing::Off) {
		return;
	}
	const uint64_t whole = mark.whole_at;
	const bool     even  = m_pacer.EvenFits(m_refresh_us) && m_pacing != Pacing::Automatic;
	uint64_t       at    = m_pacer.Whole(*facts.due_us, whole, even ? Pacing::Even : Pacing::Automatic);
	mark.paced           = m_pacing != Pacing::Compare || whole / COMPARE_US % 2 != 0;
	at                   = before != 0 && until > whole ? std::min(at, until) : at;
	if (mark.paced && at > whole) {
		m_held       = mark.number;
		m_held_until = at;
		m_paced.Waited(at - whole);
	}
}

void Feed::Paces(Pacing pacing) {
	const std::lock_guard lock(m_picture_mutex);
	if (pacing != m_pacing) {
		m_pacing = pacing;
		Drop();
	}
}

PacedSum Feed::TakePaced() {
	const std::lock_guard lock(m_picture_mutex);
	return std::exchange(m_paced, {});
}

// A picture that waits is news when its time has come.
bool Feed::Wait(uint64_t until_us) {
	const uint64_t held = m_held_until;
	if (held == 0 || held >= until_us) {
		return m_news.Wait(until_us);
	}
	(void)m_news.Wait(held);
	return true;
}

uint64_t Feed::NextDue() {
	const std::lock_guard lock(m_picture_mutex);
	return m_running ? m_receiver->NextDue() : NEVER;
}

void Feed::Fill(uint64_t now_us, MediaEnd& media) {
	const std::lock_guard lock(m_picture_mutex);
	while (m_running && media.Put([&](std::span<uint8_t> room) { return m_receiver->Next(now_us, media.Way(), room); })) {
	}
}

void Feed::Tell() {
	bool news = false;
	{
		const std::lock_guard lock(m_picture_mutex);
		if (m_running) {
			const uint64_t whole = m_receiver->Counts().whole;
			news                 = whole != std::exchange(m_whole, whole);
		}
	}
	if (news) {
		m_has_picture = true;
		m_news.Ring();
	}
}

// The coder's packets into m_out, those together that were cut. False: there is no memory for it.
bool Feed::Join(const ReceivedPicture& picture, std::span<const uint8_t> joined) {
	const size_t cuts = joined.size() / 2;
	if (!m_packets.AtLeast(picture.packets) || !m_joined.AtLeast(cuts * 2 * PIECE_BYTES)) { // (no more than two pieces for each cut)
		return false;
	}
	size_t   cut   = 0;
	size_t   used  = 0;
	uint32_t count = 0;
	for (uint32_t i = 0; i < picture.packets; count++) {
		const uint32_t first = i++;
		m_out.coarse += first < picture.coarse ? 1 : 0;
		m_packets[count] = picture.Packet(first);
		if (cut < cuts && TablePlace(joined, cut) == i) {
			const size_t begin = used;
			bool         whole = true;
			const auto   add   = [&](std::span<const uint8_t> piece) {
				std::copy(piece.begin(), piece.end(), m_joined.Data() + used);
				used += piece.size();
				whole = whole && !piece.empty();
			};
			for (add(m_packets[count]); cut < cuts && TablePlace(joined, cut) == i; cut++) {
				add(picture.Packet(i++));
			}
			m_packets[count] = {m_joined.Data() + begin, whole ? used - begin : 0};
		}
		m_out.missing += m_packets[count].empty() ? 1 : 0;
	}
	m_out.packets = {m_packets.Data(), count};
	return true;
}

PictureTimes Feed::TimesOf(uint32_t number, uint64_t now_us) const {
	const Mark&   mark  = m_marks[number % m_marks.size()];
	const int64_t apart = m_apart_us;
	PictureTimes  times;
	if (mark.number == number) {
		times.whole_us = mark.whole_at;
		times.paced    = mark.paced;
	}
	if (apart != NOT_KNOWN) {
		times.apart_us = apart;
		times.trip_us  = m_trip_us;
		if (mark.number == number) { // (of the host's clock only the low half came)
			const uint64_t theirs = now_us - static_cast<uint64_t>(apart);
			times.sent_us         = theirs - static_cast<uint32_t>(static_cast<uint32_t>(theirs) - mark.started_us);
		}
	}
	return times;
}

const PictureToShow* Feed::TakePicture(uint64_t now_us, uint64_t next_us) {
	const std::lock_guard  lock(m_picture_mutex);
	if (now_us > m_looked_at + AWAY_US) {
		m_shown_number = m_doubtful = 0;
	}
	m_looked_at                    = std::max(m_looked_at, now_us);
	if (m_held_until > now_us) {
		return nullptr;
	}
	Drop();
	const ReceivedPicture* picture = m_running && !m_broken ? m_receiver->TakeAtDeadline(now_us, next_us) : nullptr;
	if (picture == nullptr) {
		return nullptr;
	}
	m_handed = true;
	m_kept.reset();
	m_out        = {};
	std::span<const uint8_t> joined;
	const bool read = ReadPictureFacts(picture->facts, m_out.facts, m_out.tables, &joined) &&
	                  (joined.empty() || TablePlace(joined, joined.size() / 2 - 1) < picture->packets);
	const bool known = m_out.facts.codec == Codec::PyroWave1 || (m_full && m_out.facts.codec == Codec::PyroWave1Full);
	if (!read || !known || (m_out.facts.colour != Colour::Sdr709 && !(m_hdr && m_out.facts.colour == Colour::Hdr10))) {
		m_out    = {};
		m_broken = true;
		return nullptr;
	}
	if (!Join(*picture, joined)) {
		m_out = {};
		return nullptr;
	}
	m_out.number = picture->number;
	m_out.times  = TimesOf(m_out.number, now_us);

	m_evenness.Watched(!std::exchange(m_unwatched, false));
	m_evenness.Taken(m_out.number, now_us);

	const auto& f = m_out.facts;
	m_has_picture = true;
	m_figures.holes += uint64_t {picture->missing} * SEEN_OF > picture->packets ? 1 : 0;
	m_figures.width  = f.eye_width != 0 ? f.eye_width * 2 : f.flat_width;
	m_figures.height = f.eye_width != 0 ? f.eye_height : f.flat_height;
	return &m_out;
}

// What became of the pictures between the last one that was shown and this one.
void Feed::CountNotShown(uint32_t number, uint64_t at_us, bool whole) {
	auto&    f     = m_figures.says;
	uint32_t newer = 0; // that are whole already: the next one's business
	for (const auto& mark: m_marks) {
		newer += mark.number > number && mark.whole_at != 0 ? 1 : 0;
	}
	if (m_shown_number != 0 && number > m_shown_number) {
		const uint32_t between  = number - m_shown_number - 1;
		const uint32_t mine     = newer + (whole ? 1 : 0);
		const uint32_t replaced = std::min(between, m_came_whole - std::min(m_came_whole, mine));
		const uint64_t gap      = at_us - std::min(m_shown_at, at_us);
		f.lost += between - replaced;
		f.longest_gap_us = std::max(f.longest_gap_us, static_cast<uint32_t>(std::min<uint64_t>(gap, AWAY_US * 10)));
		// One that was replaced is missed when a refresh went by without a new picture, just before it or just after. Else there was none to spare for it.
		const uint64_t every = m_refresh_us;
		const uint64_t empty = every == 0 ? UINT32_MAX : std::max<uint64_t>((gap + every / 2) / every, 1) - 1;
		const auto     late  = static_cast<uint32_t>(std::min<uint64_t>(m_doubtful + replaced, empty));
		f.late += late;
		f.spare += m_doubtful - std::min(m_doubtful, late);
		m_doubtful = replaced - (late - std::min(m_doubtful, late));
	}
	m_came_whole   = newer;
	m_shown_number = number;
	m_shown_at     = at_us;
}

void Feed::Shown(uint32_t number, uint64_t at_us) {
	const int64_t         apart = m_apart_us;
	const std::lock_guard lock(m_picture_mutex);
	if (!m_handed || number != m_out.number) { // of a connection that is over
		return;
	}
	const Mark mark  = m_marks[number % m_marks.size()].number == number ? m_marks[number % m_marks.size()] : Mark {};
	const bool whole = mark.whole_at != 0;
	m_evenness.Shown(number, at_us);
	m_figures.says.shown++;
	m_figures.says.damaged += m_out.missing != 0 ? 1 : 0;
	CountNotShown(number, at_us, whole);
	if (whole) {
		m_display.Note(static_cast<uint32_t>(std::min<uint64_t>(LatestTime::Since(mark.whole_at, at_us), MOST_DELAY_US)));
	}
	if (const uint64_t state = m_out.facts.headset_state; state != 0 && m_out.facts.eye_width != 0 && m_asked[state % m_asked.size()].state == state) {
		m_pose.Note(static_cast<uint32_t>(std::min<uint64_t>(LatestTime::Since(m_asked[state % m_asked.size()].at, at_us), MOST_DELAY_US)));
	}
	if (apart == NOT_KNOWN || mark.number != number) {
		return;
	}
	if (mark.due_us && whole) {
		const auto after = [&](uint64_t at) { return int64_t {static_cast<int32_t>(static_cast<uint32_t>(at - static_cast<uint64_t>(apart)) - *mark.due_us)}; };
		m_paced.Shown(mark.paced, after(mark.whole_at), after(at_us));
	}
	const auto since = static_cast<int32_t>(static_cast<uint32_t>(at_us - static_cast<uint64_t>(apart)) - mark.started_us);
	if (since >= 0 && since < MOST_DELAY_US) {
		m_total.Note(static_cast<uint32_t>(since) + std::min<uint32_t>(m_out.facts.code_us, MOST_DELAY_US));
	}
}

void Feed::Seen(uint32_t number, uint64_t at_us, bool ever) {
	const std::lock_guard lock(m_picture_mutex);
	m_evenness.Seen(number, at_us, ever);
}

bool Feed::TakeUneven(uint64_t now_us, bool over, Evenness::Second& second) {
	const std::lock_guard lock(m_picture_mutex);
	m_evenness.Refreshes(m_refresh_us);
	if (over) {
		m_evenness.End();
	}
	return m_evenness.TakeUneven(now_us, second);
}

Evenness::Sum Feed::AllEvenness() {
	const std::lock_guard lock(m_picture_mutex);
	return m_evenness.All();
}

void Feed::HeadsetAsked(uint64_t state, bool worn, uint64_t now_us) {
	const std::lock_guard lock(m_picture_mutex);
	if (m_running && worn) {
		m_asked[state % m_asked.size()] = {state, now_us};
		if (!m_figures.says.headset) {
			m_figures.says.headset.emplace();
		}
		m_figures.says.headset->frames++;
	}
}

Feed::Figures Feed::TakeFigures(uint64_t now_us) {
	uint32_t gaps = 0;
	{
		const std::lock_guard lock(m_sound_mutex);
		gaps = std::exchange(m_sound_gaps, 0);
	}
	const std::lock_guard lock(m_picture_mutex);
	Figures               f = m_figures;
	f.says.period_us  = static_cast<uint32_t>(std::clamp<uint64_t>(LatestTime::Since(m_figures_from, now_us), 1, AWAY_US * 10));
	f.says.display    = m_display.Take();
	f.says.total      = m_total.Take();
	f.says.sound_gaps = gaps;
	if (const auto pose = m_pose.Take(); f.says.headset) {
		f.says.headset->pose = pose;
	}
	if (m_shown_number != 0 && now_us <= m_looked_at + AWAY_US) { // one that is not over is felt as well
		f.says.longest_gap_us = std::max(f.says.longest_gap_us, static_cast<uint32_t>(std::min<uint64_t>(LatestTime::Since(m_shown_at, now_us), AWAY_US * 10)));
	}
	f.even = m_pacer.EvenFits(m_refresh_us);
	f.says_due = m_without < SAYS_NONE;
	m_figures        = {};
	m_figures.width  = f.width;
	m_figures.height = f.height;
	m_figures_from   = now_us;
	return f;
}

// ---- Sound

bool Feed::TakeSound(uint64_t now_us, SoundToPlay& piece) {
	const std::lock_guard lock(m_sound_mutex);
	const size_t          agreed = size_t {m_format.frames} * m_format.channels * 2;
	for (SoundPiece one; m_sound && m_sound->Take(now_us, one);) {
		SoundFormat  format = m_format;
		const size_t bytes  = one.bytes.size();
		if (one.surround != 0) { // it says itself what it is
			format.channels = one.surround;
			format.frames   = static_cast<uint16_t>(bytes / (size_t {one.surround} * 2));
		} else if (bytes != agreed) { // not what was agreed on
			continue;
		}
		std::memcpy(m_playing.data(), one.bytes.data(), bytes); // the next one may arrive in its place
		m_sound_gaps += one.missing != 0 ? 1 : 0;
		piece = {.number = one.number, .missing = one.missing, .format = format, .at_us = one.at_us, .bytes = std::span(m_playing).first(bytes)};
		return true;
	}
	return false;
}

// ---- The menu

OverlayReceiver::Got Feed::ReceiveOverlay(std::span<const uint8_t> message) {
	OverlayHead head;
	if (ReadOverlayHead(message, head)) {
		m_overlay_wants = head.wants_input;
	}
	OverlayReceiver::Got got = OverlayReceiver::Got::Nothing;
	{
		const std::lock_guard lock(m_overlay_mutex);
		got = m_overlay.Receive(message);
	}
	if (got == OverlayReceiver::Got::Change || got == OverlayReceiver::Got::NoRoom) { // it has the pads also when it cannot be seen
		m_wants_pads = m_overlay_wants;
		m_news.Ring();
	}
	return got;
}

bool Feed::TakeOverlay(std::span<uint8_t> room, OverlayChange& change) {
	const std::unique_lock lock(m_overlay_mutex, std::try_to_lock);
	if (!lock.owns_lock()) {
		return false; // there will be news when it is unpacked
	}
	return m_overlay.Take(room, change);
}

void Feed::TakeOverlayAgain() {
	const std::lock_guard lock(m_overlay_mutex);
	m_overlay.TakeAllAgain();
}

} // namespace KytyLink
