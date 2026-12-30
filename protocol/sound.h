#ifndef KYTYLINK_PROTOCOL_SOUND_H_
#define KYTYLINK_PROTOCOL_SOUND_H_

#include "protocol/clock.h"
#include "protocol/datagram.h"

#include <array>
#include <cstdint>
#include <span>

// Sound goes out in small pieces, and each datagram has its own piece and the one before, so that a lost one is not heard. What
// is in a piece is the caller's: samples or a coder's packet.
namespace KytyLink {

inline constexpr size_t SOUND_HEAD_BYTES = 8; // and one more for SoundKind::Surround
inline constexpr size_t MAX_SOUND_BYTES  = (MAX_BODY - SOUND_HEAD_BYTES) / 2; // 3.6 ms of 48 kHz, two channels, 16 bits

// Surround: more than two channels, for an app that has said Capability::SoundChannels. Each such piece says how many it has, so that the host can go from one to the other
// at any time: nothing has to be agreed on anew, and a piece that comes late is still read right.
enum class SoundKind : uint8_t { Piece = 1, Surround = 2 };

// In a piece of SoundKind::Surround, in turn, samples of 16 bits, the rate being that of the Agreement:
//   6: front left, front right, centre, LFE, left, right; the last two being the only ones that are not in front
//   8: front left, front right, centre, LFE, back left, back right, side left, side right
constexpr bool IsSurround(uint8_t channels) {
	return channels == 6 || channels == 8;
}
// Frames in each: 0.83 ms at 48 kHz. Two pieces with 8 channels have to fit into a datagram.
inline constexpr uint16_t SURROUND_FRAMES = 40;
static_assert(2 * size_t {SURROUND_FRAMES} * 8 * 2 + SOUND_HEAD_BYTES + 1 <= MAX_BODY);

// What a greeting may say of a device: the most of these that it has loudspeakers for.
constexpr uint8_t CheckedSoundChannels(uint64_t channels) {
	return channels >= 8 ? 8 : channels >= 6 ? 6 : 2;
}

class SoundSender {
public:
	// The datagram's size; 0: the piece is empty or too big, nothing was sent and no number used. `surround`: so many channels, IsSurround; 0: it is as was agreed on.
	size_t Send(std::span<const uint8_t> piece, DatagramEnd& end, std::span<uint8_t> datagram, uint8_t surround = 0);
	// One that could not go out counts all the same, so that the other end does not join what does not belong together. The next datagram has it with it.
	void LeftOut(std::span<const uint8_t> piece, uint8_t surround = 0);

private:
	void               Count(std::span<const uint8_t> piece, uint8_t surround);
	[[nodiscard]] bool Fits(std::span<const uint8_t> piece) const { return !piece.empty() && piece.size() <= MAX_SOUND_BYTES && m_number < UINT32_MAX - 1; }

	std::array<uint8_t, MAX_SOUND_BYTES> m_before          = {};
	size_t                               m_before_bytes    = 0;
	uint8_t                              m_before_surround = 0;
	uint32_t                             m_number          = 0;
};

struct SoundPiece {
	uint32_t                 number   = 0;
	uint32_t                 missing  = 0; // so many pieces before this one never came, MOST_MISSING at most: the caller fills the gap
	std::span<const uint8_t> bytes;       // until the next call
	uint64_t                 at_us    = 0; // when it came: how much later than that it is played is what the caller's buffer costs
	uint8_t                  surround = 0; // so many channels; 0: as was agreed on
};

struct SoundCounts {
	uint64_t pieces  = 0; // handed out
	uint64_t mended  = 0; // of these, taken from the datagram after
	uint64_t missing = 0;
	uint64_t refused = 0;
};

// Hands out each piece once, in order. Holds up to PIECES of them, SURROUND_PIECES of the short ones of SoundKind::Surround, which is as much sound; when more come than are taken, the oldest are dropped and
// count as missing, so that the sound never falls behind by more. After MOST_MISSING, some seconds, or with another sender it is
// not a gap that can be filled: it begins anew, with nothing missing.
class SoundReceiver {
public:
	static constexpr uint32_t PIECES          = 32;
	static constexpr uint32_t SURROUND_PIECES = PIECES * 3;
	static constexpr uint32_t MOST_MISSING    = 1000;

	// `patience_us`: how long to wait for a missing piece once a later one is here.
	explicit SoundReceiver(uint32_t patience_us): m_patience_us(patience_us) {}

	void Receive(uint64_t now_us, const Opened& message);
	// False: nothing to play yet.
	bool                             Take(uint64_t now_us, SoundPiece& piece);
	[[nodiscard]] uint32_t           Waiting() const; // pieces that are here
	[[nodiscard]] const SoundCounts& Counts() const { return m_counts; }

private:
	struct Slot {
		uint32_t                             number   = 0; // 0: empty
		uint16_t                             size     = 0;
		bool                                 mended   = false;
		uint8_t                              surround = 0;
		uint64_t                             at       = 0;
		std::array<uint8_t, MAX_SOUND_BYTES> bytes    = {};
	};

	void Keep(uint64_t now_us, uint32_t number, std::span<const uint8_t> bytes, bool mended, uint8_t surround);

	LatestTime                        m_time;
	SenderWatch                       m_sender;
	std::array<Slot, SURROUND_PIECES> m_slots;
	uint32_t                 m_patience_us;
	uint32_t                 m_next   = 0; // to hand out; 0: nothing came yet
	uint32_t                 m_newest = 0;
	uint32_t                 m_gap    = 0; // missing pieces to tell of
	SoundCounts              m_counts;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_SOUND_H_
