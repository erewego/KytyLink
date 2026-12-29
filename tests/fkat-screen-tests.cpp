// A picture with FKAT's marks (protocol/fkat.h) on its way through the player: unpacked, drawn, and the marks read from what was unpacked. The pictures were coded beforehand
// (fkat-pictures.bits: 1280x720 with a twentieth of the usual bytes, SDR and HDR in turn), so that a Vulkan driver for the processor will do. The first two a graphics card has coded, and
// they have the strip alone; the others are from "fkat_sizes screen", two whole ones and two that are torn at row 300. Without any driver it is skipped (77).
#include "app/player/player.h"
#include "made-up-parts.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>

extern const unsigned char FKAT_PICTURES[];
extern const size_t        FKAT_PICTURES_BYTES;

using namespace KytyLink;

namespace {

#define CHECK(CONDITION) ((CONDITION) ? void() : (std::printf("%s:%d: %s\n", __FILE__, __LINE__, #CONDITION), std::exit(1)))

class Feed: public PlayerFeed {
public:
	MadeUpFeed              from;
	std::optional<FkatSeen> seen;
	FkatEdge                edge;
	uint32_t                number = 0;

	bool                 Wait(uint64_t until_us) override { return from.Wait(until_us); }
	const PictureToShow* TakePicture(uint64_t now_us, uint64_t next_us) override { return from.TakePicture(now_us, next_us); }
	void                 Shown(uint32_t n, uint64_t at_us) override { from.Shown(n, at_us); }
	void                 SawFkat(uint32_t n, const FkatSeen& s, const FkatEdge& e) override {
		number = n;
		edge   = e;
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
			n |= uint32_t {FKAT_PICTURES[at++]} << (8 * i);
		}
		return n;
	};
	while (at < FKAT_PICTURES_BYTES) {
		auto& p = pictures.emplace_back();
		p.facts = {.colour = pictures.size() % 2 == 0 ? Colour::Hdr10 : Colour::Sdr709, .coded_width = 1280, .coded_height = 720, .flat_width = 1280, .flat_height = 720};
		p.packets.resize(number());
		for (auto& packet: p.packets) {
			const uint32_t size = number();
			packet.assign(FKAT_PICTURES + at, FKAT_PICTURES + at + size);
			at += size;
		}
	}
	return pictures;
}

} // namespace

int main() {
	const auto pictures = Pictures();
	CHECK(pictures.size() == 6);
	for (const bool fkat: {true, false}) {
		const auto screen = MakeScreen({.memory_width = 640, .memory_height = 360, .memory_rate = 0, .fkat = fkat}); // (smaller than the picture: that is not to matter)
		Feed       feed;
		Error      error;
		if (!screen->Begin(nullptr, feed, error)) {
			std::printf("fkat_screen_tests: skipped, %s\n", error.Text());
			return 77;
		}
		for (size_t i = 0; i < pictures.size(); i++) {
			feed.seen.reset();
			feed.from.Put(pictures[i]);
			for (int n = 0; n < 200 && !feed.seen; n++) { // (what a frame unpacked is read when the next one begins; the first ones find out how this card unpacks)
				CHECK(screen->Draw(true, nullptr, error));
				if (!fkat && feed.from.AllShown().size() > i && n > 5) {
					break;
				}
			}
			CHECK(feed.from.AllShown().size() == i + 1);
			CHECK(feed.seen.has_value() == fkat);
			if (fkat) {
				const auto& s = *feed.seen;
				CHECK(feed.number == i + 1 && s.what == FkatSeen::What::Read && s.mark.generated && s.mark.before == 1 && s.mark.phase == 128);
				CHECK(s.bar && std::abs(s.bar_at - FkatBarAt(s.mark.at_us)) < 0.2f && s.worst > (i < 2 ? 0.3f : 0.0f));
				CHECK(std::abs(s.white - (i % 2 == 0 ? 1.0f : 0.579f)) < 0.05f);
				const auto& e = feed.edge;
				if (i < 2) {
					CHECK(e.what == FkatEdge::What::Nothing);
				} else {
					CHECK(e.what == (i < 4 ? FkatEdge::What::Whole : FkatEdge::What::Torn) && e.count == (i < 4 ? 1 : 2) && e.read >= FKAT_SEGMENTS - 3);
					CHECK(e.parts[0].generated && e.parts[0].shown == s.mark.shown % FKAT_EDGE_COUNT);
					CHECK(i < 4 || (!e.parts[1].generated && e.parts[1].shown == (s.mark.shown + 1u) % FKAT_EDGE_COUNT && std::abs(e.parts[1].from - 300.0f / 720) < 0.03f));
				}
			}
		}
		screen->End();
	}
	std::printf("fkat_screen_tests: ok\n");
	return 0;
}
