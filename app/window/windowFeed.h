#ifndef KYTYLINK_APP_WINDOW_WINDOWFEED_H_
#define KYTYLINK_APP_WINDOW_WINDOWFEED_H_

#include "app/playerFeed.h"
#include "app/window/log.h"
#include "session/fkatFile.h"

#include <cstdint>
#include <filesystem>
#include <span>

namespace KytyLink {

// The session's feed on its way to the screen, for two things that only the window can do. All but the sound is in the window's thread.
class WindowFeed final: public PlayerFeed {
public:
	// How many pictures came to the screen, for the log.
	struct Counts {
		uint64_t taken  = 0;
		uint64_t holes  = 0;
		uint64_t passed = 0; // numbers that were left out between two of them
	};

	explicit WindowFeed(PlayerFeed& feed): m_feed(feed) {}

	// Keyboard and mouse are the title's: while the screen waits for a picture SDL is asked for them every few milliseconds. Else they would wait as long.
	void LooksAtKeys(bool looks) { m_looks = looks; }
	// Another screen draws from now on: it gets the menu, and if there is a `picture` the last one until the next one comes. A title that stands still sends none.
	void AnotherScreen(bool picture) {
		m_again = picture;
		m_feed.TakeOverlayAgain();
	}
	// A line for each picture: the title's number of it, when it was taken and when shown (NowUs), how many pieces were missing, and the host's number. Later, where the driver
	// says it, "seen", the host's number and when the screen began with it, 0: never.
	bool                 Trace(const std::filesystem::path& path);
	bool                 Fkat(const std::filesystem::path& path); // session/fkatFile.h. The screen has to look for them (ScreenWish::fkat)
	void                 Agreed(const Agreement& agreed, uint64_t now_us) { m_fkat.Agreed(agreed, now_us); }
	[[nodiscard]] Counts All() const { return m_counts; }

	bool                 Wait(uint64_t until_us) override;
	[[nodiscard]] bool   Holds() const override { return m_feed.Holds(); }
	const PictureToShow* TakePicture(uint64_t now_us, uint64_t next_us) override;
	void                 Refreshes(uint64_t every_us) override { m_feed.Refreshes(every_us); }
	void                 Shown(uint32_t number, uint64_t at_us) override;
	void                 Seen(uint32_t number, uint64_t at_us, bool ever) override;
	void                 SawFkat(uint32_t number, const FkatSeen& seen, const FkatEdge& edge) override { m_fkat.Mark(number, seen, edge); }
	bool                 TakeOverlay(std::span<uint8_t> room, OverlayChange& change) override { return m_feed.TakeOverlay(room, change); }
	void                 TakeOverlayAgain() override { m_feed.TakeOverlayAgain(); }
	bool                 TakeSound(uint64_t now_us, SoundToPlay& piece) override { return m_feed.TakeSound(now_us, piece); }

private:
	PlayerFeed& m_feed;
	bool        m_looks = false;
	bool        m_again = false; // m_picture is still to be given to the screen that draws now
	bool        m_shown = false; // m_picture was
	Counts      m_counts;
	uint32_t    m_number = 0; // of the last one
	File        m_trace;
	File        m_fkat_to;
	FkatFile   m_fkat;
	const PictureToShow* m_picture = nullptr; // the last one that was taken
	uint64_t    m_frame   = 0;
	uint64_t    m_taken   = 0;
	uint32_t    m_missing = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_WINDOWFEED_H_
