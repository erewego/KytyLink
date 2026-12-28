#ifndef KYTYLINK_SESSION_HOSTSOUND_H_
#define KYTYLINK_SESSION_HOSTSOUND_H_

#include "protocol/agreement.h"
#include "protocol/sound.h"
#include "session/mediaEnd.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// The title's sound, cut into the pieces that were agreed on. Send is the emulator's, from its sound thread.
class HostSound {
public:
	void Begin(MediaEnd& media, const std::optional<SoundFormat>& format) {
		const std::lock_guard lock(m_mutex);
		m_media       = format ? &media : nullptr;
		m_piece_bytes = format ? std::min(size_t {format->frames} * format->channels * 2, m_piece.size()) : 0;
		m_here        = 0;
		m_sender.emplace();
	}
	void End() {
		const std::lock_guard lock(m_mutex);
		m_media = nullptr;
		m_sender.reset();
	}

	// As many samples as there are. What does not fill a piece waits for the next call.
	void Send(std::span<const uint8_t> samples) {
		const std::lock_guard lock(m_mutex);
		while (m_media != nullptr && m_piece_bytes != 0 && !samples.empty()) {
			const size_t some = std::min(samples.size(), m_piece_bytes - m_here);
			std::memcpy(m_piece.data() + m_here, samples.data(), some);
			samples = samples.subspan(some);
			m_here += some;
			if (m_here == m_piece_bytes) {
				m_here = 0;
				const auto piece = std::span<const uint8_t>(m_piece).first(m_piece_bytes);
				bool       room_left = false;
				m_media->Leave([&](std::span<uint8_t> room) {
					room_left = true;
					return m_sender->Send(piece, m_media->Way(), room);
				});
				if (!room_left) {
					m_sender->LeftOut(piece);
				}
			}
		}
	}

private:
	std::mutex                           m_mutex;
	MediaEnd*                            m_media = nullptr;
	std::optional<SoundSender>           m_sender;
	std::array<uint8_t, MAX_SOUND_BYTES> m_piece       = {};
	size_t                               m_piece_bytes = 0;
	size_t                               m_here        = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTSOUND_H_
