#include "app/window/windowFeed.h"

#include "transport/sleeper.h"

#include <SDL3/SDL_events.h>

#include <algorithm>
#include <cinttypes>
#include <utility>

namespace KytyLink {

namespace {
constexpr uint64_t LOOK_US = 2000;
constexpr uint64_t MEND_US = 4000; // there and back in a home network, and some room
} // namespace

bool WindowFeed::Trace(const std::filesystem::path& path) {
	m_trace = OpenToWrite(path);
	return m_trace != nullptr;
}

bool WindowFeed::Fkat(const std::filesystem::path& path) {
	m_fkat_to = OpenToWrite(path);
	m_fkat    = FkatFile(m_fkat_to.get());
	return m_fkat.Is();
}

bool WindowFeed::Wait(uint64_t until_us) {
	while (m_looks) {
		SDL_PumpEvents(); // the pads' part sees them as they come, and the window's loop takes them later
		const uint64_t next = NowUs() + LOOK_US;
		if (m_feed.Wait(std::min(until_us, next))) {
			return true;
		}
		if (next >= until_us) {
			return false;
		}
	}
	return m_feed.Wait(until_us);
}

const PictureToShow* WindowFeed::TakePicture(uint64_t now_us, uint64_t next_us) {
	// When the screen really takes the next picture nobody knows here, so this moment is not to the millisecond the last one. A picture that lacks a piece
	// which is just being sent again gets a little longer: else it depends on how the two clocks happen to lie whether one in thirty has holes or one in three.
	const uint64_t mended  = now_us + std::min(MEND_US, (next_us - std::min(now_us, next_us)) / 2);
	m_feed.Refreshes(next_us - std::min(now_us, next_us)); // (what it is told below is not that)
	const auto*    picture = m_feed.TakePicture(now_us, mended);
	if (picture == nullptr && !m_feed.Holds()) { // (one that waits for its time lacks nothing)
		Wait(mended);
		now_us  = NowUs();
		picture = m_feed.TakePicture(now_us, std::max(next_us, now_us));
	}
	const bool again = std::exchange(m_again, false);
	if (picture == nullptr) {
		return again ? m_picture : nullptr; // (the feed keeps the last one)
	}
	m_counts.taken++;
	m_counts.holes += picture->missing != 0 ? 1 : 0;
	m_counts.passed += m_number != 0 && picture->number > m_number ? picture->number - m_number - 1 : 0;
	m_picture = picture;
	m_number  = picture->number;
	m_frame   = picture->facts.frame;
	m_taken   = now_us;
	m_missing = picture->missing;
	m_shown   = false;
	return picture;
}

void WindowFeed::Shown(uint32_t number, uint64_t at_us) {
	if (number == m_number && std::exchange(m_shown, true)) { // on the screen before this one
		return;
	}
	m_feed.Shown(number, at_us);
	if (m_fkat.Is() && m_picture != nullptr && number == m_number) {
		m_fkat.Picture(*m_picture, m_taken, at_us);
	}
	if (m_trace != nullptr && number == m_number) {
		std::fprintf(m_trace.get(), "%" PRIu64 " %" PRIu64 " %" PRIu64 " %u %u\n", m_frame, m_taken, at_us, m_missing, number);
	}
}

void WindowFeed::Seen(uint32_t number, uint64_t at_us, bool ever) {
	m_feed.Seen(number, at_us, ever);
	m_fkat.Seen(number, ever ? at_us : 0);
	if (m_trace != nullptr) {
		std::fprintf(m_trace.get(), "seen %u %" PRIu64 "\n", number, ever ? at_us : 0);
	}
}

} // namespace KytyLink
