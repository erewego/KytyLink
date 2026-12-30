#ifndef KYTYLINK_APP_PLAYER_SOUNDSTORE_H_
#define KYTYLINK_APP_PLAYER_SOUNDSTORE_H_

#include "protocol/agreement.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace KytyLink {

// The short store between the network's uneven steps and the sound card. The two machines' clocks differ a little: how much is waiting says so, and the
// speed follows it by at most half a percent, by a filter that adds nothing that can be heard. Whatever has to be done to the sound, a piece that never
// came, a store that is empty or too full, is done without a click.
//
// Out come two channels, or 6 or 8 when so many come in, in the same order and rate. Memory is asked for once, in the constructor: sound's thread must not wait for any.
class SoundStore {
public:
	static constexpr float    TARGET_MS     = 40.0f;  // what is to be waiting
	static constexpr float    MOST_SPEED    = 0.005f; // faster or slower
	static constexpr float    TOO_LONG_MS   = 30.0f;  // more than the target, for LOOK_MS: it is only delay, and is cut at once
	static constexpr float    LOOK_MS       = 400.0f;
	static constexpr float    FAR_TOO_LONG_MS = 150.0f; // more than the target, now
	static constexpr uint32_t LEAST_RATE    = 8000;
	static constexpr uint32_t MOST_RATE     = 192000;

	SoundStore();

	// False: not a sound that can be played. `missing` pieces of the same size before it never came.
	bool Put(const SoundFormat& format, uint32_t missing, std::span<const uint8_t> piece);
	// Channels() in turn. Silence as long as there is nothing.
	void Take(std::span<float> out);
	void Silent(bool silent) { m_silent = silent; } // it goes on unheard

	[[nodiscard]] uint32_t Rate() const { return m_rate; } // 0: nothing has come yet
	[[nodiscard]] uint32_t Channels() const { return m_channels; } // of what Take gives. Only Put changes it
	[[nodiscard]] float    WaitingMs() const { return m_level; } // on average
	[[nodiscard]] uint64_t Pieces() const { return m_pieces; }
	[[nodiscard]] uint64_t Missing() const { return m_missing; }
	[[nodiscard]] uint32_t Dry() const { return m_dry; }
	[[nodiscard]] uint32_t Cut() const { return m_cut; }
	[[nodiscard]] float    Loud() const { return m_loud; }

private:
	static constexpr uint32_t MOST_CHANNELS = 8;
	static constexpr size_t   SAMPLES = 262144; // of the ring: two thirds of a second with two channels at the highest rate, or with 8 at 48000. No more than that is taken
	static constexpr uint32_t TAPS   = 32;
	static constexpr uint32_t PHASES = 256;
	static constexpr uint32_t FADE   = 240; // frames, 5 ms at 48000

	using Frame = std::array<float, MOST_CHANNELS>; // the first m_channels of it. The first two are left and right however many there are

	void                 Begin(uint32_t rate, uint32_t channels);
	void                 Stop(); // to play
	void                 Fill(uint32_t frames, std::span<const uint8_t> piece, uint32_t channels);
	void                 LookAtLevel(uint32_t frames);
	void                 CutTo(float ms);
	[[nodiscard]] Frame  At(uint64_t frame, float part) const;
	[[nodiscard]] float  Ms(uint64_t frames) const { return static_cast<float>(frames) * 1000.0f / static_cast<float>(m_rate); }
	[[nodiscard]] uint64_t Frames(float ms) const { return static_cast<uint64_t>(ms * static_cast<float>(m_rate) / 1000.0f); }
	[[nodiscard]] uint64_t Waiting() const { return m_end > m_at ? m_end - m_at : 0; }
	[[nodiscard]] float* Slot(uint64_t frame) { return &m_ring[frame % m_frames * m_channels]; }

	std::vector<float>       m_ring;
	uint32_t                 m_channels = 2;
	size_t                   m_frames   = SAMPLES / 2; // of the ring
	std::vector<float>       m_shares; // (PHASES + 1) * TAPS
	std::array<Frame, size_t {FADE} * 2> m_said = {}; // the last ones given out, for an end without a click. Twice, because it may play again during it
	uint64_t                 m_said_count = 0;
	uint64_t                 m_said_last  = 0; // so many it were when it ran dry
	uint32_t                 m_rate    = 0;
	uint64_t                 m_end     = 0; // frames that came, filled ones included; counts on for ever
	uint64_t                 m_at      = 0; // the next one to be played,
	double                   m_part    = 0; // and how far beyond it
	uint64_t                 m_from    = 0; // while something is cut: where the old place goes on,
	uint32_t                 m_crossing = 0; // and for how many frames more
	bool                     m_plays   = false; // else it fills up
	uint32_t                 m_ends    = 0;     // frames of the end after it ran dry
	uint32_t                 m_begins  = 0;     // and of the beginning
	bool                     m_silent  = false;
	float                    m_loud    = 1.0f;
	float                    m_level   = TARGET_MS;
	float                    m_least   = 0;     // waiting, in this look
	uint32_t                 m_looked  = 0;     // frames of it
	uint64_t                 m_pieces  = 0;
	uint64_t                 m_missing = 0;
	uint32_t                 m_dry     = 0;
	uint32_t                 m_cut     = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_SOUNDSTORE_H_
