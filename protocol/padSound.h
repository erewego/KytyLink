#ifndef KYTYLINK_PROTOCOL_PADSOUND_H_
#define KYTYLINK_PROTOCOL_PADSOUND_H_

#include "protocol/agreement.h"
#include "protocol/clock.h"
#include "protocol/datagram.h"
#include "protocol/pads.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// What a pad itself plays and hears, each pad for itself: datagrams on the sound channel with PadSoundKind as their kind, so a build that does
// not know them skips them. They follow the sound channel's rule, only stricter: each piece has its time, is handed out when that comes, and
// is left out when it is over. Every datagram says what its samples are, so the title and the pad may change that at any time.
//
// Every object here is for one pad and one connection: the next connection gets new ones. What sends is tied to its connection when it is made, so
// that what one app described and one host asked for can never count for another.
namespace KytyLink {

enum class PadSound : uint8_t {
	Waveform   = 1, // to the app: what the left and the right actuator do. Always two channels
	Speaker    = 2, // to the app: the pad's speaker, or the headphones plugged into it. Not mixed into the title's sound as well
	Microphone = 3  // to the host, only while it listens (PadMicrophone)
};

constexpr uint8_t PadSoundKind(PadSound what, uint8_t pad) {
	return static_cast<uint8_t>(static_cast<uint8_t>(what) * 16 + pad);
}
static_assert(MAX_PADS <= 16);

// The formats to send, unless there is a reason for another. Titles give 48000 samples a second in blocks of 256 or 512 frames, and all of these
// divide such a block.
//
// The waveform at a sixteenth of that rate: it holds all up to 1500 Hz, which is what a DualSense takes over Bluetooth in any case, and more than can
// be felt. At 48000 a pad would need twelve times as much of the network. The host makes it with a WaveformFilter; the app makes 48000 of it again for a
// pad on a cable.
inline constexpr SoundFormat PAD_WAVEFORM_FORMAT   {.rate = 3000, .channels = 2, .frames = 16};
inline constexpr SoundFormat PAD_SPEAKER_FORMAT    {.rate = 48000, .channels = 1, .frames = 256}; // it is one speaker
inline constexpr SoundFormat PAD_HEADPHONES_FORMAT {.rate = 48000, .channels = 2, .frames = 128};
inline constexpr SoundFormat PAD_MICROPHONE_FORMAT {.rate = 48000, .channels = 1, .frames = 256};

inline constexpr size_t   MAX_PAD_SOUND_BYTES = 640;   // of a piece: it and the one before fit into a datagram
inline constexpr uint32_t MOST_PAD_SOUND_US   = 22000; // of a piece

// One kind of sound for one pad. Sends nothing for a pad whose description does not say that it can (PadCan). One caller at a time.
class PadSoundSender {
public:
	// `end` is the connection's and lives longer than this. A microphone made here sends nothing, ever: only a PadMicrophone knows whether it may.
	PadSoundSender(PadSound what, uint8_t pad, DatagramEnd& end): PadSoundSender(end, what, what == PadSound::Microphone ? MAX_PADS : pad) {}

	// Every description that comes, or in the app every one that is sent, and when a pad is gone. Those of other pads change nothing.
	void Described(const PadDescription& pad);
	void Gone(uint8_t pad);
	[[nodiscard]] bool Can() const { return m_can; }

	// The datagram's size, or 0: nothing is to be sent. The pad cannot play it, the piece is not what `format` says, or all is silent, and has been
	// long enough that the last sound was sent again. All pieces of one block of the title are sent at once: each gets its own time.
	size_t Send(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece, std::span<uint8_t> datagram);

private:
	friend class PadMicrophone;
	PadSoundSender(DatagramEnd& end, PadSound what, uint8_t pad): m_end(end), m_what(what), m_pad(pad) {}

	DatagramEnd&                             m_end;
	PadSound                                 m_what;
	uint8_t                                  m_pad;
	bool                                     m_can       = false;
	bool                                     m_silent    = false; // the last piece was
	bool                                     m_again     = false; // m_before is to be sent again with the next
	SoundFormat                              m_format    = {};
	uint32_t                                 m_number    = 0;
	uint64_t                                 m_next_at   = 0; // when the next piece begins if the title goes on evenly
	uint64_t                                 m_before_at = 0;
	std::array<uint8_t, MAX_PAD_SOUND_BYTES> m_before    = {};
};

struct PadSoundPiece {
	uint32_t                 number  = 0;
	uint32_t                 missing = 0; // so many before this one were lost or came too late, and are not to be made up for
	SoundFormat              format;
	std::span<const uint8_t> bytes; // until the next call
};

struct PadSoundCounts {
	uint64_t pieces  = 0; // handed out
	uint64_t mended  = 0; // of these, taken from a later datagram
	uint64_t missing = 0; // never came, or after a later one was handed out
	uint64_t late    = 0; // came, and were too late or too many
	uint64_t slow    = 0; // of these, because the way is longer than PadSoundWaits::longer_us allows: while it rises, nothing is felt
	uint64_t refused = 0; // datagrams
};

// When a piece is handed out, measured from its time in the title and the fastest way there was lately.
struct PadSoundWaits {
	static constexpr uint32_t ANY = UINT32_MAX;

	uint32_t hold_us; // not before this: that evens out the network and leaves time for a lost one to come again
	uint32_t late_us; // not after this
	// A way that gets longer and stays so is followed until it takes so much more than the best there was. Beyond that all are too late. Needs
	// PadSoundReceiver::BestTrip.
	uint32_t longer_us = ANY;

	bool operator==(const PadSoundWaits&) const = default;
};
// A lost piece comes again with the next one, 5.3 ms later. What is felt must not come after what is seen and heard: so little more than that, and
// rather nothing at all than late. What is heard follows the way, as the title's own sound does.
//
// Between the two there has to be room for more than one piece: a pad that asks once for each piece comes at any time between two of them.
inline constexpr PadSoundWaits PAD_WAVEFORM_WAITS   {.hold_us = 6000, .late_us = 14000, .longer_us = 30000};
inline constexpr PadSoundWaits PAD_SPEAKER_WAITS    {.hold_us = 8000, .late_us = 16000};
inline constexpr PadSoundWaits PAD_MICROPHONE_WAITS {.hold_us = 12000, .late_us = 30000}; // nobody sees what belongs to it: more room for an uneven network

// The other end of one PadSoundSender. Hands out each piece once and in order, or not at all. To be asked at least every millisecond or two, or when
// the pad wants its next piece: what is not taken in time is dropped, so nothing piles up. One caller at a time.
class PadSoundReceiver {
public:
	static constexpr uint32_t PIECES       = 32; // a block of 2048 frames in the smallest pieces, and what is held
	static constexpr uint32_t MOST_MISSING = 1000; // after more than that it begins anew, with nothing missing

	PadSoundReceiver(PadSound what, uint8_t pad, PadSoundWaits waits): m_waits(waits), m_kind(pad < MAX_PADS ? PadSoundKind(what, pad) : NO_KIND) {}

	// How long the best way there was would take now, on the two clocks that the pieces go by: BestWay of the connection's pings (in transport/ it is
	// Heartbeat::BestTrip). After each ping that was answered. Until the first one a longer way is followed.
	void BestTrip(int64_t trip_us) { m_best = trip_us; }

	void Receive(uint64_t now_us, const Opened& message);
	// False: nothing to play now.
	bool                                Take(uint64_t now_us, PadSoundPiece& piece);
	[[nodiscard]] const PadSoundCounts& Counts() const { return m_counts; }
	// A network that needs other ones shows in Counts().late.
	void SetWaits(PadSoundWaits waits) { m_waits = waits; }

private:
	static constexpr uint8_t NO_KIND = 0; // no pad's sound has it

	struct Slot {
		uint32_t                                 number = 0; // 0: empty
		uint16_t                                 size   = 0;
		bool                                     mended = false;
		uint64_t                                 at     = 0; // the sender's clock
		SoundFormat                              format;
		std::array<uint8_t, MAX_PAD_SOUND_BYTES> bytes = {};
	};

	// The two clocks have nothing to do with each other: only the difference between two such trips means something.
	class ShortestTrip {
	public:
		void                  Begin(uint64_t now_us, int64_t trip_us);
		void                  Note(uint64_t now_us, int64_t trip_us);
		[[nodiscard]] int64_t Value() const { return std::min(m_before, m_lately); }

	private:
		// Clocks run apart and ways change: what was the shortest counts for one to two of these. When the way gets longer, that long nothing is heard.
		static constexpr uint64_t WINDOW_US = 250000;

		uint64_t m_since  = 0;
		int64_t  m_before = 0;
		int64_t  m_lately = 0;
	};
	// The way takes longer than PadSoundWaits::longer_us allows.
	[[nodiscard]] bool TooLong() const;

	void Keep(uint32_t number, uint64_t at, const SoundFormat& format, std::span<const uint8_t> bytes, bool mended);

	PadSoundWaits            m_waits;
	uint8_t                  m_kind;
	LatestTime               m_time;
	SenderWatch              m_sender;
	ShortestTrip             m_trip;
	std::optional<int64_t>   m_best;
	std::array<Slot, PIECES> m_slots;
	uint32_t                 m_next   = 0; // to hand out; 0: nothing came yet
	uint32_t                 m_newest = 0;
	uint32_t                 m_gap    = 0; // left out before m_next, to tell of
	PadSoundCounts           m_counts;
};

// The microphone. The host says that it listens and says it again as long as it does; the app sends only from the first of these messages to the
// one that says that it ends, or until none came for a while. A pad has PAD_MICROPHONE in its description only while the player allows it.
struct MicrophoneAsk {
	uint8_t pad    = MAX_PADS;
	bool    listen = false;

	bool operator==(const MicrophoneAsk&) const = default;
};
size_t WriteMicrophoneAsk(const MicrophoneAsk& ask, std::span<uint8_t> out);
bool   ReadMicrophoneAsk(std::span<const uint8_t> message, MicrophoneAsk& ask);

// The host's end of one pad's microphone. One caller at a time.
class PadListener {
public:
	static constexpr uint64_t AGAIN_US = 1000000;

	explicit PadListener(uint8_t pad): m_pad(pad), m_sound(PadSound::Microphone, pad, PAD_MICROPHONE_WAITS) {}

	void Described(const PadDescription& pad);
	void Gone(uint8_t pad);
	// Whether the title wants to hear it now.
	void Listen(bool listen);
	// The next message for the connection that keeps order, 0: none is due. To be called at each change and at least a few times in AGAIN_US.
	size_t Next(uint64_t now_us, std::span<uint8_t> out);

	void Receive(uint64_t now_us, const Opened& message);
	bool Take(uint64_t now_us, PadSoundPiece& piece);

private:
	uint8_t          m_pad;
	bool             m_can     = false;
	bool             m_listen  = false;
	bool             m_told    = false; // the app, that we listen, and it has not ended that by itself
	bool             m_owe     = false; // a stop: the last message was a start. One may still be on its way when the app ends it by itself
	uint64_t         m_told_at = 0;
	PadSoundReceiver m_sound;
};

// The app's end of it. One caller at a time.
class PadMicrophone {
public:
	static constexpr uint64_t GONE_US = 3000000; // without a word from the host

	PadMicrophone(uint8_t pad, DatagramEnd& end): m_pad(pad), m_sound(end, PadSound::Microphone, pad) {}

	// Each description before it is sent. One without PAD_MICROPHONE ends it at once.
	void Described(const PadDescription& pad);
	void Gone(uint8_t pad);
	void Asked(uint64_t now_us, const MicrophoneAsk& ask);

	// The device is to be open only while this is true.
	[[nodiscard]] bool On(uint64_t now_us) const { return m_listened_to && LatestTime::Since(m_asked_at, now_us) < GONE_US; }
	// As PadSoundSender::Send; 0 also when it is not on.
	size_t Send(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece, std::span<uint8_t> datagram);

private:
	uint8_t        m_pad;
	bool           m_listened_to = false;
	uint64_t       m_asked_at    = 0;
	PadSoundSender m_sound;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_PADSOUND_H_
