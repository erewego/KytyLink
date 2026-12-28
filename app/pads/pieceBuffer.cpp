#include "app/pads/pieceBuffer.h"

#include <SDL3/SDL_audio.h>

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {
constexpr int   FRAME      = 2 * sizeof(float);
constexpr float LEVEL_STEP = 1.0f / 32;
constexpr float ENOUGH     = 0.05f; // enough: it is left as it is
} // namespace

PieceBuffer::~PieceBuffer() {
	SDL_DestroyAudioStream(m_stream);
}

uint32_t PieceBuffer::Waiting() const {
	return m_stream != nullptr ? static_cast<uint32_t>(std::max(SDL_GetAudioStreamAvailable(m_stream), 0) / FRAME) : 0;
}

void PieceBuffer::Put(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece) {
	if (format.coding != SoundCoding::Pcm16 || format.channels == 0 || format.channels > 2 || format.rate == 0) {
		return;
	}
	const std::lock_guard lock(m_mutex);
	const SDL_AudioSpec   in {SDL_AUDIO_S16LE, format.channels, static_cast<int>(format.rate)};
	const SDL_AudioSpec   out {SDL_AUDIO_F32, 2, RATE};
	if (m_stream == nullptr) {
		m_stream = SDL_CreateAudioStream(&in, &out);
	} else if (format != m_format) {
		SDL_SetAudioStreamFormat(m_stream, &in, nullptr);
	}
	m_format = format;
	m_piece  = static_cast<uint32_t>(uint64_t {format.frames} * RATE / format.rate);
	if (m_stream == nullptr) {
		return;
	}
	if (Waiting() > Hold() + MOST_MORE) {
		SDL_ClearAudioStream(m_stream);
		m_plays    = false;
		m_begun_at = 0;
	}
	if (m_begun_at == 0) {
		m_begun_at = std::max<uint64_t>(now_us, 1);
	}
	SDL_PutAudioStreamData(m_stream, piece.data(), static_cast<int>(piece.size()));
}

void PieceBuffer::Take(uint64_t now_us, std::span<float> stereo) {
	const std::lock_guard lock(m_mutex);
	const auto            frames = static_cast<uint32_t>(stereo.size() / 2);
	size_t                got    = 0;
	m_request                    = std::max(m_request, std::min<uint32_t>(frames, RATE / 20));
	if (m_stream != nullptr && m_begun_at != 0) {
		const uint32_t waiting = Waiting();
		// By the time as well: a single piece is all of a short knock.
		if (!m_plays && (waiting >= Hold() || now_us - std::min(m_begun_at, now_us) >= uint64_t {Hold()} * 1000000 / RATE)) {
			m_plays = true;
			m_level = static_cast<float>(Hold());
		}
		if (m_plays) {
			const auto hold = static_cast<float>(Hold());
			m_level += (static_cast<float>(waiting) - m_level) * LEVEL_STEP;
			const float off = std::clamp((m_level - hold) / hold, -1.0f, 1.0f);
			SDL_SetAudioStreamFrequencyRatio(m_stream, std::abs(off) < ENOUGH ? 1.0f : 1.0f + off * MOST_FASTER);

			const auto take = [&] {
				const int bytes = SDL_GetAudioStreamData(m_stream, stereo.data() + got, static_cast<int>((stereo.size() - got) * sizeof(float)));
				got += static_cast<size_t>(std::max(bytes, 0)) / sizeof(float);
			};
			take();
			if (got < stereo.size()) { // it is over, or a piece is late. SDL keeps a little of the end until it is told
				SDL_FlushAudioStream(m_stream);
				take();
				m_plays    = Waiting() != 0;
				m_begun_at = m_plays ? m_begun_at : 0;
			}
		}
	}
	std::fill(stereo.begin() + static_cast<ptrdiff_t>(got), stereo.end(), 0.0f);
}

void PieceBuffer::Clear() {
	const std::lock_guard lock(m_mutex);
	if (m_stream != nullptr) {
		SDL_ClearAudioStream(m_stream);
	}
	m_plays    = false;
	m_begun_at = 0;
}

} // namespace KytyLink
