// A picture with a strip (protocol/frameMark.h) on its way through the player: unpacked, drawn, and the strip read from what was unpacked. The pictures were coded beforehand
// (marked-pictures.bits, by mark_sizes on a card that can: 1280x720 with a twentieth of the usual bytes, one in SDR and one in HDR), so that a Vulkan driver for the processor will do.
// Without any it is skipped (77).
#include "app/player/player.h"
#include "made-up-parts.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>

extern const unsigned char MARKED_PICTURES[];
extern const size_t        MARKED_PICTURES_BYTES;

using namespace KytyLink;

namespace {

#define CHECK(CONDITION) ((CONDITION) ? void() : (std::printf("%s:%d: %s\n", __FILE__, __LINE__, #CONDITION), std::exit(1)))

class Feed: public PlayerFeed {
public:
	MadeUpFeed              from;
	std::optional<MarkSeen> seen;
	uint32_t                number = 0;

	bool                 Wait(uint64_t until_us) override { return from.Wait(until_us); }
	const PictureToShow* TakePicture(uint64_t now_us, uint64_t next_us) override { return from.TakePicture(now_us, next_us); }
	void                 Shown(uint32_t n, uint64_t at_us) override { from.Shown(n, at_us); }
	void                 Marked(uint32_t n, const MarkSeen& s) override {
		number = n;
		seen   = s;
	}
	bool TakeOverlay(std::span<uint8_t> room, OverlayChange& change) override { return from.TakeOverlay(room, change); }
	void TakeOverlayAgain() override { from.TakeOverlayAgain(); }
	bool TakeSound(uint64_t now_us, SoundToPlay& piece) override { return from.TakeSound(now_us, piece); }
};

// For each picture the number of its packets, and for each of these its size and its bytes. The numbers have 32 bits, the lowest byte first.
std::vector<MadeUpPicture> Pictures() {
	std::vector<MadeUpPicture> pictures;
	size_t                     at     = 0;
	const auto                 number = [&] {
		uint32_t n = 0;
		for (int i = 0; i < 4; i++) {
			n |= uint32_t {MARKED_PICTURES[at++]} << (8 * i);
		}
		return n;
	};
	while (at < MARKED_PICTURES_BYTES) {
		auto& p = pictures.emplace_back();
		p.facts = {.colour = pictures.size() == 2 ? Colour::Hdr10 : Colour::Sdr709, .coded_width = 1280, .coded_height = 720, .flat_width = 1280, .flat_height = 720};
		p.packets.resize(number());
		for (auto& packet: p.packets) {
			const uint32_t size = number();
			packet.assign(MARKED_PICTURES + at, MARKED_PICTURES + at + size);
			at += size;
		}
	}
	return pictures;
}

} // namespace

int main() {
	const auto pictures = Pictures();
	CHECK(pictures.size() == 2);
	for (const bool marks: {true, false}) {
		const auto screen = MakeScreen({.memory_width = 640, .memory_height = 360, .memory_rate = 0, .marks = marks}); // (smaller than the picture: that is not to matter)
		Feed       feed;
		Error      error;
		if (!screen->Begin(nullptr, feed, error)) {
			std::printf("marked_screen_tests: skipped, %s\n", error.Text());
			return 77;
		}
		for (size_t i = 0; i < pictures.size(); i++) {
			feed.seen.reset();
			feed.from.Put(pictures[i]);
			for (int n = 0; n < 200 && !feed.seen; n++) { // (what a frame unpacked is read when the next one begins; the first ones find out how this card unpacks)
				CHECK(screen->Draw(true, nullptr, error));
				if (!marks && feed.from.AllShown().size() > i && n > 5) {
					break;
				}
			}
			CHECK(feed.from.AllShown().size() == i + 1);
			CHECK(feed.seen.has_value() == marks);
			if (marks) {
				const auto& s = *feed.seen;
				CHECK(feed.number == i + 1 && s.what == MarkSeen::What::Mark && s.mark.generated && s.mark.before == 1 && s.mark.phase == 128);
				CHECK(s.bar && std::abs(s.bar_at - MarkBarAt(s.mark.at_us)) < 0.15f && s.worst > 0.3f);
				CHECK(std::abs(s.white - (i == 0 ? 1.0f : 0.579f)) < 0.05f);
			}
		}
		screen->End();
	}
	std::printf("marked_screen_tests: ok\n");
	return 0;
}
