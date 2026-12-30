#ifndef KYTYLINK_SESSION_FEED_H_
#define KYTYLINK_SESSION_FEED_H_

#include "app/playerFeed.h"
#include "protocol/figures.h"
#include "protocol/overlay.h"
#include "protocol/pictureReceiver.h"
#include "protocol/room.h"
#include "protocol/sound.h"
#include "protocol/times.h"
#include "session/bell.h"
#include "session/evenness.h"
#include "session/mediaEnd.h"
#include "session/pacer.h"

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
	bool                  Wait(uint64_t until_us) override;
	[[nodiscard]] bool    Holds() const override { return m_held_until != 0; }
	const PictureToShow*  TakePicture(uint64_t now_us, uint64_t next_us) override;
	void                  Refreshes(uint64_t every_us) override { m_refresh_us = every_us; }
	void                  Shown(uint32_t number, uint64_t at_us) override;
	void                  Seen(uint32_t number, uint64_t at_us, bool ever) override;
	bool                  TakeOverlay(std::span<uint8_t> room, OverlayChange& change) override;
	void                  TakeOverlayAgain() override;
	bool                  TakeSound(uint64_t now_us, SoundToPlay& piece) override;

	// The window's thread: how evenly the pictures of this connection came, or of the last one when there is none (evenness.h).
	void          Watched(bool is) { m_unwatched = m_unwatched || !is; }
	bool          TakeUneven(uint64_t now_us, bool over, Evenness::Second& second);
	Evenness::Sum AllEvenness();
	// Whether pictures that are here before their time wait for it. For a flat picture in a window: a headset's runtime says itself when it wants one, and there nothing may wait.
	void     Paces(Pacing pacing);
	PacedSum TakePaced(); // since the last call

	// The connection's thread.

	// Before the greeting: how many pieces the largest picture may have; 0: there is no memory at all.
	uint32_t Prepare(uint32_t most_packets);
	void     Begin(const Agreement& agreed, bool hdr, bool full_colour);
	void     MayBe(bool hdr, bool full_colour); // from now on, too: said to the host next. What was right before stays so, for what is on its way
	void     End();
	// Nothing came of it: what Prepare made goes again.
	void     Forget();
	// What came over the connection. Of the menu it says when the host broke the rules.
	OverlayReceiver::Got ReceiveOverlay(std::span<const uint8_t> message);
	[[nodiscard]] bool   WantsPads() const { return m_wants_pads; }
	// Our clock less the host's.
	void ClocksAre(int64_t apart_us, uint32_t trip_us = 0) {
		m_trip_us  = trip_us;
		m_apart_us = apart_us;
	}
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

	// A headset was asked where the head is, for this state (HeadsetState::number). Any thread.
	void HeadsetAsked(uint64_t state, bool worn, uint64_t now_us);

	struct Figures { // since the last call
		AppFigures says; // what the host is told
		uint32_t   holes     = 0; // of those that were taken, so many had some that can be seen
		uint32_t   width     = 0; // of the last one
		uint32_t   height    = 0;
		bool       says_due = true; // false: the host does not say when its pictures are due, though it was asked
		bool       even     = true; // Even is to be had on this screen
	};
	Figures TakeFigures(uint64_t now_us);

private:
	// Of a picture that began to arrive, for the figures.
	struct Mark {
		uint32_t number     = 0;
		uint32_t started_us = 0; // the host's clock
		uint64_t whole_at   = 0; // ours; 0: it is not whole
		std::optional<uint32_t> due_us = {}; // the host's
		bool     paced      = false; // it was let wait, if it had to
	};
	struct Asked { // the headset
		uint64_t state = 0;
		uint64_t at    = 0;
	};

	static constexpr int64_t NOT_KNOWN = INT64_MIN;

	bool Join(const ReceivedPicture& picture, std::span<const uint8_t> joined);
	void Hold(Mark& mark);
	void Drop() { // nothing waits any more
		m_held       = 0;
		m_held_until = 0;
	}
	void CountNotShown(uint32_t number, uint64_t at_us, bool whole);
	[[nodiscard]] PictureTimes TimesOf(uint32_t number, uint64_t now_us) const; // with m_picture_mutex

	Bell m_news;

	std::mutex                       m_picture_mutex;
	std::unique_ptr<PictureReceiver> m_receiver; // of this connection; null: there is none
	std::unique_ptr<PictureReceiver> m_kept;     // of an earlier one, for the picture that was handed out last
	bool                             m_running = false;
	bool                             m_handed  = false; // the last one is m_receiver's
	bool                             m_hdr     = false;
	bool                             m_full    = false; // full colour is right
	uint64_t                         m_whole   = 0;
	PictureToShow                    m_out;
	Room<std::span<const uint8_t>>   m_packets;
	Room<uint8_t>                    m_joined; // packets that came in several pieces
	std::array<Mark, 16>             m_marks = {};
	Figures                          m_figures;
	uint64_t                         m_figures_from = 0;
	TimesTaken                       m_display, m_total, m_pose;
	uint32_t                         m_shown_number = 0; // the last one that was shown; 0: the next one is the first that counts
	uint64_t                         m_shown_at     = 0;
	uint64_t                         m_looked_at    = 0; // somebody wanted a picture
	uint32_t                         m_came_whole   = 0; // since that one
	uint32_t                         m_doubtful     = 0; // were replaced just before it, without a refresh to spare
	std::array<Asked, 32>            m_asked        = {};
	Evenness                         m_evenness;
	bool                             m_unwatched = false; // since the last picture that was taken. The window's thread
	Pacer                            m_pacer;
	PacedSum                         m_paced;
	Pacing                           m_pacing   = Pacing::Off;
	uint32_t                         m_without  = 0;     // whole pictures for a screen, one after the other, that did not say when they are due
	uint32_t                         m_held     = 0;     // the whole picture that waits for its time; 0: none does
	std::atomic<uint64_t>            m_held_until {0};   // and that time. Wait looks at it
	std::atomic<uint64_t>            m_refresh_us {0};
	std::atomic<int64_t>             m_apart_us {NOT_KNOWN};
	std::atomic<uint32_t>            m_trip_us {0};
	std::atomic<bool>                m_broken {false};
	std::atomic<bool>                m_has_picture {false};

	std::mutex                           m_sound_mutex;
	std::optional<SoundReceiver>         m_sound;
	SoundFormat                          m_format;
	std::array<uint8_t, MAX_SOUND_BYTES> m_playing = {};
	uint32_t                             m_sound_gaps = 0;

	std::mutex        m_overlay_mutex; // held while a change is unpacked, which may take some ms: the one who draws does not wait for it
	OverlayReceiver   m_overlay;
	bool              m_overlay_wants = false; // the change that is arriving
	std::atomic<bool> m_wants_pads {false};
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_FEED_H_
