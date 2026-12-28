#include "protocol/padSound.h"

#include "protocol/bytes.h"
#include "protocol/control.h"
#include "protocol/entries.h"

#include <algorithm>
#include <cstring>

namespace KytyLink {

namespace {

enum class Item : uint16_t { Number = 1, Sent = 2, Format = 3, Piece = 4, Earlier = 5 };
enum class AskItem : uint16_t { Pad = 1, Listen = 2 };

constexpr uint64_t MOST_AHEAD_US = 50000; // blocks of 2048 frames, and no title may pile up more
static_assert(MOST_AHEAD_US <= UINT16_MAX);

// Pieces follow each other closer than they are long, by this part of their length: so what a title hands over too much of at once does not stay late.
//
// The waveform makes up a block of 512 frames within 200 ms. Pieces that lie a little closer or further apart cannot be felt. What is heard needs them
// even: at a 16th a pad that plays evenly had a hole almost every second when a title was up to 5 ms uneven, at a 64th one in a minute. Slower than
// that, a title that is 1 % faster than its samples say would stay 50 ms ahead.
uint64_t CatchesUp(PadSound what) {
	return what == PadSound::Waveform ? 16 : 64;
}

uint32_t PadCanFor(PadSound what) {
	switch (what) {
		case PadSound::Waveform: return PAD_WAVEFORM;
		case PadSound::Speaker: return PAD_SPEAKER | PAD_HEADPHONES; // either will do
		case PadSound::Microphone: return PAD_MICROPHONE;
	}
	return 0;
}

uint64_t LengthUs(const SoundFormat& f) {
	return f.frames * uint64_t {1000000} / f.rate;
}

// A piece of `size` bytes. A coding of a later build is refused: its size could not be checked, and nobody sends it before a pad says it can.
bool IsRight(const SoundFormat& f, size_t size, bool two_channels) {
	return f.coding == SoundCoding::Pcm16 && f.rate >= 1000 && f.rate <= 48000 && (f.channels == 2 || (f.channels == 1 && !two_channels)) && f.frames != 0 &&
	       size == size_t {f.frames} * f.channels * 2 && size <= MAX_PAD_SOUND_BYTES && LengthUs(f) <= MOST_PAD_SOUND_US;
}

// What a datagram says may be any number, and so may a trip.
int64_t Sum(int64_t a, uint64_t b) {
	return static_cast<int64_t>(static_cast<uint64_t>(a) + b);
}

bool IsWaveform(uint8_t kind) {
	return kind / 16 == static_cast<uint8_t>(PadSound::Waveform);
}

} // namespace

void PadSoundSender::Described(const PadDescription& pad) {
	if (pad.pad == m_pad) {
		m_can    = (pad.can & PadCanFor(m_what)) != 0;
		m_again  = m_again && m_can;
		m_silent = m_silent && m_can;
	}
}

void PadSoundSender::Gone(uint8_t pad) {
	Described({.pad = pad});
}

size_t PadSoundSender::Send(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece, std::span<uint8_t> datagram) {
	if (!m_can || m_pad >= MAX_PADS || !IsRight(format, piece.size(), m_what == PadSound::Waveform) || m_number >= UINT32_MAX - 1) {
		return 0;
	}
	// A title hands over whole blocks and not evenly. A piece's time is after the one before it, never before now, and always a little sooner than
	// that: so after a block that was late the others do not stay late.
	const uint64_t length = LengthUs(format);
	const uint64_t at     = m_next_at > now_us && m_next_at - now_us <= MOST_AHEAD_US ? m_next_at : now_us;
	m_next_at             = at + length - length / CatchesUp(m_what);

	const bool silent = std::all_of(piece.begin(), piece.end(), [](uint8_t b) { return b == 0; });
	if (silent && m_silent) {
		m_again = false; // it was sent twice
		return 0;
	}
	m_silent = silent;

	ByteWriter w(DatagramEnd::BodyOf(datagram));
	WriteBlock<Item>(w, [&](EntryWriter<Item>& e) {
		e.Add(Item::Number).U32(m_number + 1);
		e.Add(Item::Sent).U64(now_us);
		w.U16(static_cast<uint16_t>(at - now_us));
		e.Add(Item::Format).U16(static_cast<uint16_t>(format.coding));
		w.U32(format.rate);
		w.U8(format.channels);
		w.U16(format.frames);
		e.Add(Item::Piece).Bytes(piece);
		if (m_again && format == m_format && at > m_before_at && at - m_before_at <= UINT16_MAX) {
			e.Add(Item::Earlier).U16(static_cast<uint16_t>(at - m_before_at));
			w.Bytes(std::span<const uint8_t>(m_before).first(piece.size()));
		}
	});
	if (!w.Ok()) {
		return 0;
	}
	m_number++;
	m_format    = format;
	m_before_at = at;
	m_again     = true;
	std::memcpy(m_before.data(), piece.data(), piece.size());
	return m_end.Seal(Channel::Sound, PadSoundKind(m_what, m_pad), datagram, w.Written());
}

void PadSoundReceiver::ShortestTrip::Begin(uint64_t now_us, int64_t trip_us) {
	m_since  = now_us;
	m_before = trip_us;
	m_lately = trip_us;
}

void PadSoundReceiver::ShortestTrip::Note(uint64_t now_us, int64_t trip_us) {
	const uint64_t past = now_us - m_since;
	if (past >= 2 * WINDOW_US) {
		Begin(now_us, trip_us);
	} else if (past >= WINDOW_US) {
		m_since  = now_us;
		m_before = m_lately;
		m_lately = trip_us;
	} else {
		m_lately = std::min(m_lately, trip_us);
	}
}

bool PadSoundReceiver::TooLong() const {
	return m_waits.longer_us != PadSoundWaits::ANY && m_best && Sum(m_trip.Value(), 0 - static_cast<uint64_t>(*m_best)) > int64_t {m_waits.longer_us};
}

void PadSoundReceiver::Receive(uint64_t now_us, const Opened& message) {
	now_us = m_time.Note(now_us);
	if (m_kind == NO_KIND || message.header.channel != Channel::Sound || message.header.kind != m_kind) {
		return;
	}
	uint32_t                 number = 0;
	uint64_t                 sent   = 0;
	uint64_t                 at     = 0;
	bool                     timed  = false;
	SoundFormat              format {.coding = SoundCoding {}};
	std::span<const uint8_t> piece, earlier;
	const bool               read = ReadBlock<Item>(message.body, [&](Item id, ByteReader& v) {
		switch (id) {
			case Item::Number: number = v.U32(); break;
			case Item::Sent:
				sent  = v.U64();
				at    = sent + v.U16();
				timed = true;
				break;
			case Item::Format:
				format.coding   = static_cast<SoundCoding>(v.U16());
				format.rate     = v.U32();
				format.channels = v.U8();
				format.frames   = v.U16();
				break;
			case Item::Piece: piece = v.Rest(); break;
			case Item::Earlier: earlier = v.Rest(); break;
			default: return false;
		}
		return true;
	});
	const size_t each  = piece.size() + 2;
	const size_t again = earlier.size() / each;
	// No sender uses the last number, and after it `m_next` would begin at 0 again.
	if (!read || !timed || number == 0 || number == UINT32_MAX || !IsRight(format, piece.size(), IsWaveform(m_kind)) || again * each != earlier.size() ||
	    again >= number) {
		m_counts.refused++;
		return;
	}
	const auto sender = m_sender.Note(message.header.sequence, number);
	if (sender == SenderWatch::Is::OneBefore) {
		return;
	}
	const auto trip = static_cast<int64_t>(now_us - sent);
	if (m_next == 0 || sender == SenderWatch::Is::Another || (number > m_next && number - m_next > MOST_MISSING)) {
		for (auto& slot: m_slots) {
			slot.number = 0;
		}
		m_next   = number - static_cast<uint32_t>(again);
		m_newest = 0;
		m_gap    = 0;
		m_trip.Begin(now_us, trip);
	} else {
		m_trip.Note(now_us, trip);
	}
	ByteReader r(earlier);
	for (uint32_t back = 1; back <= again; back++) {
		const uint16_t ahead = r.U16();
		Keep(number - back, at - ahead, format, r.Bytes(piece.size()), true);
	}
	Keep(number, at, format, piece, false);
}

void PadSoundReceiver::Keep(uint32_t number, uint64_t at, const SoundFormat& format, std::span<const uint8_t> bytes, bool mended) {
	if (number < m_next) {
		return; // handed out, or given up
	}
	if (number - m_next >= PIECES) {
		// Too far ahead: the oldest go.
		const uint32_t next = number - PIECES + 1;
		const auto     here = static_cast<uint32_t>(
            std::count_if(m_slots.begin(), m_slots.end(), [&](const Slot& s) { return s.number >= m_next && s.number < next; }));
		m_counts.late += here;
		m_counts.missing += next - m_next - here;
		m_gap  = std::min(m_gap + (next - m_next), MOST_MISSING);
		m_next = next;
	}
	auto& slot = m_slots[number % PIECES];
	if (slot.number == number) {
		return;
	}
	slot.number = number;
	slot.size   = static_cast<uint16_t>(bytes.size());
	slot.mended = mended;
	slot.at     = at;
	slot.format = format;
	std::memcpy(slot.bytes.data(), bytes.data(), bytes.size());
	m_newest = std::max(m_newest, number);
}

bool PadSoundReceiver::Take(uint64_t now_us, PadSoundPiece& piece) {
	now_us = m_time.Note(now_us);
	if (m_next == 0) {
		return false;
	}
	const bool slow = TooLong();
	// One that is due ends the waiting for those before it. m_newest is less than PIECES ahead.
	for (uint32_t n = m_next; n <= m_newest; n++) {
		const auto& slot = m_slots[n % PIECES];
		if (slot.number != n) {
			continue;
		}
		const auto past = static_cast<int64_t>(now_us - slot.at - static_cast<uint64_t>(m_trip.Value()));
		if (past < static_cast<int64_t>(m_waits.hold_us)) {
			return false;
		}
		const uint32_t lost = n - m_next;
		m_gap               = std::min(m_gap + lost, MOST_MISSING);
		m_next              = n + 1;
		m_counts.missing += lost;
		if (slow || past > static_cast<int64_t>(m_waits.late_us)) {
			m_counts.late++;
			m_counts.slow += slow ? 1 : 0;
			m_gap = std::min(m_gap + 1, MOST_MISSING);
			continue;
		}
		m_counts.pieces++;
		m_counts.mended += slot.mended ? 1 : 0;
		piece = {n, m_gap, slot.format, std::span<const uint8_t>(slot.bytes).first(slot.size)};
		m_gap = 0;
		return true;
	}
	return false;
}

size_t WriteMicrophoneAsk(const MicrophoneAsk& ask, std::span<uint8_t> out) {
	return ask.pad >= MAX_PADS ? 0 : WriteControl(ControlKind::Microphone, out, [&](ByteWriter& w) {
		EntryWriter<AskItem> e(w);
		e.Add(AskItem::Pad).U8(ask.pad);
		e.Add(AskItem::Listen).U8(ask.listen ? 1 : 0);
		e.End();
	});
}

bool ReadMicrophoneAsk(std::span<const uint8_t> message, MicrophoneAsk& ask) {
	std::span<const uint8_t> entries;
	MicrophoneAsk            a;
	bool                     said = false;
	const bool               ok   = ReadControl(message, ControlKind::Microphone, entries) && ReadEntries<AskItem>(entries, [&](AskItem id, ByteReader& v) {
		switch (id) {
			case AskItem::Pad: a.pad = v.U8(); break;
			case AskItem::Listen:
				a.listen = v.Flag();
				said     = true;
				break;
			default: return false;
		}
		return true;
	}) && said && a.pad < MAX_PADS;
	ask = ok ? a : MicrophoneAsk {};
	return ok;
}

void PadListener::Described(const PadDescription& pad) {
	if (pad.pad == m_pad) {
		m_can  = (pad.can & PAD_MICROPHONE) != 0;
		m_told = m_told && m_can; // without it the app has stopped, and has to be asked anew
	}
}

void PadListener::Gone(uint8_t pad) {
	Described({.pad = pad});
}

void PadListener::Listen(bool listen) {
	if (listen && !m_listen) {
		m_sound = PadSoundReceiver(PadSound::Microphone, m_pad, PAD_MICROPHONE_WAITS); // nothing from the last time
	}
	m_listen = listen;
}

size_t PadListener::Next(uint64_t now_us, std::span<uint8_t> out) {
	const bool listen = m_listen && m_can;
	if (listen ? m_told && LatestTime::Since(m_told_at, now_us) < AGAIN_US : !m_owe) {
		return 0;
	}
	const size_t size = WriteMicrophoneAsk({m_pad, listen}, out);
	if (size != 0) {
		m_told    = listen;
		m_owe     = listen;
		m_told_at = now_us;
	}
	return size;
}

void PadListener::Receive(uint64_t now_us, const Opened& message) {
	if (m_listen) {
		m_sound.Receive(now_us, message);
	}
}

bool PadListener::Take(uint64_t now_us, PadSoundPiece& piece) {
	return m_listen && m_sound.Take(now_us, piece);
}

void PadMicrophone::Described(const PadDescription& pad) {
	m_sound.Described(pad);
	m_listened_to = m_listened_to && m_sound.Can();
}

void PadMicrophone::Gone(uint8_t pad) {
	Described({.pad = pad});
}

void PadMicrophone::Asked(uint64_t now_us, const MicrophoneAsk& ask) {
	if (ask.pad == m_pad) {
		m_listened_to = ask.listen && m_sound.Can();
		m_asked_at    = now_us;
	}
}

size_t PadMicrophone::Send(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece, std::span<uint8_t> datagram) {
	return On(now_us) ? m_sound.Send(now_us, format, piece, datagram) : 0;
}

} // namespace KytyLink
