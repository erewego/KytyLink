#ifndef KYTYLINK_SESSION_FEED_H_
#define KYTYLINK_SESSION_FEED_H_

#include "app/playerFeed.h"
#include "protocol/overlay.h"
#include "protocol/pictureReceiver.h"
#include "protocol/room.h"
#include "protocol/sound.h"
#include "session/bell.h"
#include "session/mediaEnd.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

namespace KytyLink {

// What the app shows and plays, over all connections: between Begin and End there is one. The picture handed out last outlives it.
class Feed final: public PlayerFeed {
public:
	bool                  Wait(uint64_t until_us) override { return m_news.Wait(until_us); }
	const PictureToShow*  TakePicture(uint64_t now_us, uint64_t next_us) override;
	void                  Shown(uint32_t number, uint64_t at_us) override;
	bool                  TakeOverlay(std::span<uint8_t> room, OverlayChange& change) override;
	void                  TakeOverlayAgain() override;
	bool                  TakeSound(uint64_t now_us, SoundToPlay& piece) override;

	// The connection's thread.

	// Before the greeting: how many pieces the largest picture may have; 0: there is no memory at all.
	uint32_t Prepare(uint32_t most_packets);
	void     Begin(const Agreement& agreed, bool hdr);
	void     End();
	// Nothing came of it: what Prepare made goes again.
	void     Forget();
	// What came over the connection. Of the menu it says when the host broke the rules.
	OverlayReceiver::Got ReceiveOverlay(std::span<const uint8_t> message);
	[[nodiscard]] bool   WantsPads() const { return m_wants_pads; }
	// Our clock less the host's.
	void ClocksAre(int64_t apart_us) { m_apart_us = apart_us; }
	// The host sent facts that cannot be, or a picture that was not agreed on.
	[[nodiscard]] bool Broken() const { return m_broken; }
	[[nodiscard]] bool HasPicture() const { return m_has_picture; }

	// The datagrams' thread.
	void                   Receive(uint64_t now_us, const Opened& message);
	[[nodiscard]] uint64_t NextDue();
	// Questions and reports that are due.
	void Fill(uint64_t now_us, MediaEnd& media);
	// After all that was there has been received.
	void Tell();

	struct Figures { // since the last call
		uint32_t shown     = 0;
		uint32_t delay_us  = 0; // from the title's picture to the screen, in the middle; 0: not known
		uint32_t not_whole = 0; // of those that were taken
		uint32_t width     = 0; // of the last one
		uint32_t height    = 0;
	};
	Figures TakeFigures();

private:
	// Of a picture that began to arrive, for the delay.
	struct Mark {
		uint32_t number     = 0;
		uint32_t started_us = 0; // the host's clock
		uint32_t code_us    = 0;
	};

	static constexpr int64_t NOT_KNOWN = INT64_MIN;

	bool Join(const ReceivedPicture& picture, std::span<const uint8_t> joined);

	Bell m_news;

	std::mutex                       m_picture_mutex;
	std::unique_ptr<PictureReceiver> m_receiver; // of this connection; null: there is none
	std::unique_ptr<PictureReceiver> m_kept;     // of an earlier one, for the picture that was handed out last
	bool                             m_running = false;
	bool                             m_handed  = false; // the last one is m_receiver's
	bool                             m_hdr     = false;
	uint64_t                         m_whole   = 0;
	PictureToShow                    m_out;
	Room<std::span<const uint8_t>>   m_packets;
	Room<uint8_t>                    m_joined; // packets that came in several pieces
	std::array<Mark, 16>             m_marks = {};
	Figures                          m_figures;
	uint64_t                         m_delays = 0; // added up
	uint32_t                         m_delay_count = 0;
	std::atomic<int64_t>             m_apart_us {NOT_KNOWN};
	std::atomic<bool>                m_broken {false};
	std::atomic<bool>                m_has_picture {false};

	std::mutex                           m_sound_mutex;
	std::optional<SoundReceiver>         m_sound;
	SoundFormat                          m_format;
	std::array<uint8_t, MAX_SOUND_BYTES> m_playing = {};

	std::mutex        m_overlay_mutex; // held while a change is unpacked, which may take some ms: the one who draws does not wait for it
	OverlayReceiver   m_overlay;
	bool              m_overlay_wants = false; // the change that is arriving
	std::atomic<bool> m_wants_pads {false};
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_FEED_H_
