#include "session/feed.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint32_t SOUND_PATIENCE_US = 5000;    // a lost piece comes again with the next one
constexpr int32_t  MOST_DELAY_US     = 5000000; // more than that is a wrong clock

} // namespace

// ---- Pictures

uint32_t Feed::Prepare(uint32_t most_packets) {
	const std::lock_guard lock(m_picture_mutex);
	m_receiver.reset(new (std::nothrow) PictureReceiver({.most_packets = most_packets}));
	// It refuses a picture of more packets than that, and with the facts there are a few pieces more.
	return m_receiver != nullptr ? std::min(m_receiver->RoomNow(), most_packets) : 0;
}

void Feed::Begin(const Agreement& agreed, bool hdr) {
	{
		const std::lock_guard lock(m_picture_mutex);
		// So that a lack of memory shows now; the host hears of it with the first report.
		m_receiver->Reserve(agreed.picture_bytes / 1024 + 1, 1);
		m_running     = true;
		m_hdr         = hdr;
		m_whole       = 0;
		m_marks       = {};
		m_figures     = {};
		m_delays      = 0;
		m_delay_count = 0;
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
	}
	const std::lock_guard lock(m_overlay_mutex);
	m_overlay = OverlayReceiver();
}

void Feed::Forget() {
	const std::lock_guard lock(m_picture_mutex);
	m_receiver.reset();
}

void Feed::End() {
	{
		const std::lock_guard lock(m_picture_mutex);
		m_running = false;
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
	m_receiver->Receive(now_us, message);
	if (ReadPieceHead(message.body, head, data)) {
		auto& mark = m_marks[head.picture % m_marks.size()];
		if (mark.number != head.picture) {
			mark = {.number = head.picture, .started_us = head.started_us};
		}
	}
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

const PictureToShow* Feed::TakePicture(uint64_t now_us, uint64_t next_us) {
	const std::lock_guard  lock(m_picture_mutex);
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
	if (!read || m_out.facts.codec != Codec::PyroWave1 || (m_out.facts.colour != Colour::Sdr709 && !(m_hdr && m_out.facts.colour == Colour::Hdr10))) {
		m_out    = {};
		m_broken = true;
		return nullptr;
	}
	if (!Join(*picture, joined)) {
		m_out = {};
		return nullptr;
	}
	m_out.number = picture->number;

	const auto& f = m_out.facts;
	m_has_picture = true;
	m_figures.not_whole += picture->missing != 0 ? 1 : 0;
	m_figures.width  = f.eye_width != 0 ? f.eye_width * 2 : f.flat_width;
	m_figures.height = f.eye_width != 0 ? f.eye_height : f.flat_height;
	if (auto& mark = m_marks[picture->number % m_marks.size()]; mark.number == picture->number) {
		mark.code_us = f.code_us;
	}
	return &m_out;
}

void Feed::Shown(uint32_t number, uint64_t at_us) {
	const int64_t         apart = m_apart_us;
	const std::lock_guard lock(m_picture_mutex);
	m_figures.shown++;
	const auto& mark = m_marks[number % m_marks.size()];
	if (apart == NOT_KNOWN || mark.number != number) {
		return;
	}
	const auto since = static_cast<int32_t>(static_cast<uint32_t>(at_us - static_cast<uint64_t>(apart)) - mark.started_us);
	if (since >= 0 && since < MOST_DELAY_US) {
		m_delays += static_cast<uint32_t>(since) + std::min<uint32_t>(mark.code_us, MOST_DELAY_US);
		m_delay_count++;
	}
}

Feed::Figures Feed::TakeFigures() {
	const std::lock_guard lock(m_picture_mutex);
	Figures               f = m_figures;
	f.delay_us              = m_delay_count != 0 ? static_cast<uint32_t>(m_delays / m_delay_count) : 0;
	m_figures               = {.width = f.width, .height = f.height};
	m_delays                = 0;
	m_delay_count           = 0;
	return f;
}

// ---- Sound

bool Feed::TakeSound(uint64_t now_us, SoundToPlay& piece) {
	const std::lock_guard lock(m_sound_mutex);
	const size_t          bytes = size_t {m_format.frames} * m_format.channels * 2;
	for (SoundPiece one; m_sound && m_sound->Take(now_us, one);) {
		if (one.bytes.size() != bytes) { // not what was agreed on
			continue;
		}
		std::memcpy(m_playing.data(), one.bytes.data(), bytes); // the next one may arrive in its place
		piece = {.number = one.number, .missing = one.missing, .format = m_format, .at_us = one.at_us, .bytes = std::span(m_playing).first(bytes)};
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
