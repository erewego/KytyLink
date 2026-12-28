#ifndef KYTYLINK_APP_PADS_PIECEBUFFER_H_
#define KYTYLINK_APP_PADS_PIECEBUFFER_H_

#include "protocol/agreement.h"

#include <cstdint>
#include <mutex>
#include <span>

struct SDL_AudioStream;

namespace KytyLink {

// Between the pads' thread, which gets a piece when its time has come, and the sound device, which asks for a certain time's worth now and then. So
// it holds one such request and one piece, and no more: what comes from it is felt and heard so much later. Two channels at 48000 samples a second come
// out, whatever went in.
//
// Pieces that are lost or left out upstream are a gap here too. When the device's clock and the title's run apart it plays up to 0.5 % faster or slower.
class PieceBuffer {
public:
	PieceBuffer() = default;
	~PieceBuffer();
	PieceBuffer(const PieceBuffer&)            = delete;
	PieceBuffer& operator=(const PieceBuffer&) = delete;

	void Put(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece);
	// Left and right by turns; what there is none for is silence.
	void Take(uint64_t now_us, std::span<float> stereo);
	void Clear();

private:
	static constexpr int      RATE        = 48000;
	static constexpr uint32_t MOST_MORE   = RATE * 30 / 1000; // frames beyond what it is to hold: something was held up, and it begins anew
	static constexpr float    MOST_FASTER = 0.005f;

	[[nodiscard]] uint32_t Waiting() const; // frames
	[[nodiscard]] uint32_t Hold() const { return m_request + m_piece; }

	std::mutex       m_mutex;
	SDL_AudioStream* m_stream   = nullptr;
	SoundFormat      m_format   = {};
	uint32_t         m_request  = 0; // frames, the largest one of the device's
	uint32_t         m_piece    = 0;
	bool             m_plays    = false;
	uint64_t         m_begun_at = 0; // the first piece since it played last; 0: none
	float            m_level    = 0; // what waits, evened out
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_PIECEBUFFER_H_
