#ifndef KYTYLINK_PROTOCOL_WAVEFORMFILTER_H_
#define KYTYLINK_PROTOCOL_WAVEFORMFILTER_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// For the host: makes what a title has a pad's actuators do, two channels at 48000 samples a second, into PAD_WAVEFORM_FORMAT. Each frame that comes out
// is a mean of 128 that went in, weighted so that
// - tones up to 1000 Hz stay as strong as they were, to within 3 %, and a knock keeps its shape,
// - what is above 2000 Hz comes out 250 times weaker. With 3000 samples a second it would be felt as a tone below 1000 Hz that nobody made. What lies in
//   between is felt little, whether as itself or as what becomes of it.
//
// Whole numbers only: so silence comes out as silence, which PadSoundSender does not send. One object for each pad, and a new one when the title opens it
// again. One caller at a time.
class WaveformFilter {
public:
	static constexpr size_t   ONE_OF   = 16;   // frames
	static constexpr size_t   CHANNELS = 2;
	static constexpr uint32_t DELAY_US = 1010; // so much later than in the title is all that comes out, whatever its frequency

	// `samples` are left and right by turns, as many frames as you like. Bytes for PadSoundSender::Send go to the start of `piece`, four for each 16 frames
	// that are complete: 256 frames make one piece. Their number; 0 also when `piece` is too small or a sample is left over, and then nothing was taken.
	size_t Filter(std::span<const int16_t> samples, std::span<uint8_t> piece);

private:
	static constexpr size_t TAPS = 128;

	// Each sample is there twice, TAPS apart: so the last TAPS of them always lie in one row.
	std::array<std::array<int16_t, 2 * TAPS>, CHANNELS> m_last = {};
	size_t                                              m_at   = 0; // where the next goes, and the oldest is
	size_t                                              m_new  = 0; // frames since the last one that came out
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_WAVEFORMFILTER_H_
