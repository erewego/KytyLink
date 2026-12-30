#ifndef KYTYLINK_SESSION_HOSTSOUND_H_
#define KYTYLINK_SESSION_HOSTSOUND_H_

#include "protocol/agreement.h"
#include "protocol/sound.h"
#include "session/mediaEnd.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// The title's sound, cut into the pieces that were agreed on, or into those of SoundKind::Surround when it comes in more than two channels. Send is the emulator's, from its
// sound thread.
class HostSound {
public:
	// `takes`: so many channels at most, as the app has said.
	void Begin(MediaEnd& media, const std::optional<SoundFormat>& format, uint8_t takes = 2) {
		const std::lock_guard lock(m_mutex);
		m_media        = format ? &media : nullptr;
		m_agreed_bytes = format ? std::min(size_t {format->frames} * format->channels * 2, m_piece.size()) : 0;
		m_piece_bytes  = m_agreed_bytes;
		m_surround     = 0;
		m_takes        = format ? takes : uint8_t {0};
		m_here         = 0;
		m_sender.emplace();
	}
	void End() {
		const std::lock_guard lock(m_mutex);
		m_media = nullptr;
		m_takes = 0;
		m_sender.reset();
	}
	void Takes(uint8_t channels) {
		const std::lock_guard lock(m_mutex);
		m_takes = m_media != nullptr ? channels : uint8_t {0};
	}
	[[nodiscard]] uint8_t Channels() const { return m_takes; }

	// As many samples as there are. What does not fill a piece waits for the next call. More channels than the app takes, or a number that is none of 2, 6 and 8, are not sent.
	void Send(std::span<const uint8_t> samples, uint8_t channels = 2) {
		const std::lock_guard lock(m_mutex);
		const uint8_t         surround = channels > 2 ? channels : uint8_t {0};
		if (m_media == nullptr || (surround != 0 && (!IsSurround(surround) || surround > m_takes))) {
			return;
		}
		if (surround != m_surround) { // (what is left of the other kind, less than one piece, goes with it)
			m_surround    = surround;
			m_piece_bytes = surround != 0 ? size_t {SURROUND_FRAMES} * surround * 2 : m_agreed_bytes;
			m_here        = 0;
		}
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
					return m_sender->Send(piece, m_media->Way(), room, m_surround);
				});
				if (!room_left) {
					m_sender->LeftOut(piece, m_surround);
				}
			}
		}
	}

private:
	std::mutex                           m_mutex;
	MediaEnd*                            m_media        = nullptr;
	std::optional<SoundSender>           m_sender;
	std::array<uint8_t, MAX_SOUND_BYTES> m_piece        = {};
	size_t                               m_piece_bytes  = 0;
	size_t                               m_agreed_bytes = 0;
	uint8_t                              m_surround     = 0; // channels of what is in m_piece; 0: as agreed
	std::atomic<uint8_t>                 m_takes        = 0; // 0: nobody hears anything
	size_t                               m_here         = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTSOUND_H_
