// How long the player takes for a picture, into memory: screen_bench [pictures of each size [fragment]]. With the last word by PyroWave's second way
#include "app/player/player.h"
#include "transport/sleeper.h"

#include "by-fragment.h"
#include "made-up-video.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <numeric>
#include <string_view>
#include <vector>

using namespace KytyLink;

namespace {

struct Times {
	std::vector<double> all;

	void Say(const char* what) {
		std::sort(all.begin(), all.end());
		const double mean = std::accumulate(all.begin(), all.end(), 0.0) / static_cast<double>(all.size());
		std::printf("  %-34s mean %6.3f, middle %6.3f, 99 %% %6.3f, most %6.3f ms\n", what, mean, all[all.size() / 2], all[all.size() * 99 / 100], all.back());
	}
};

} // namespace

int main(int argc, char** argv) {
	const int   count  = argc > 1 ? std::max(std::atoi(argv[1]), 10) : 600;
	const auto  folder = argc > 2 && std::string_view(argv[2]) == "fragment" ? FolderForFragment("screen-bench") : std::filesystem::path(); // empty: the usual way
	MadeUpCoder coder;
	if (!coder.Begin()) {
		std::printf("no graphics card can code\n");
		return 77;
	}
	struct Case {
		uint32_t from_width, from_height, to_width, to_height;
	};
	bool first = true;
	for (const auto& c: {Case {1280, 800, 1280, 800}, Case {1920, 1080, 1920, 1080}, Case {3840, 2160, 3840, 2160}, Case {1920, 1080, 3840, 2160}, Case {3840, 2160, 1920, 1080}}) {
		MadeUpFeed feed;
		Error      error;
		const auto screen = MakeScreen({.memory_width = c.to_width, .memory_height = c.to_height, .memory_rate = 0});
		screen->Use(nullptr, folder);
		if (!screen->Begin(nullptr, feed, error)) {
			std::printf("%s\n", error.Text());
			return 1;
		}
		if (first) {
			std::printf("%s, 1 bit a pixel, %d pictures each, one after the other as fast as it goes\n", screen->Figures().card, count);
			first = false;
		}
		const MadeUpVideo          video {.width = c.from_width, .height = c.from_height};
		std::vector<MadeUpPicture> some(4);
		size_t                     bytes = 0;
		for (uint32_t i = 0; i < some.size(); i++) {
			if (!coder.Make(video, i * 40, size_t {c.from_width} * c.from_height / 8, some[i])) {
				return 1;
			}
			for (const auto& packet: some[i].packets) {
				bytes += packet.size();
			}
		}
		Times decode;
		Times draw;
		Times call;
		Times through;
		for (int i = 0; i < count + 20; i++) {
			feed.Put(some[static_cast<size_t>(i) % some.size()]);
			const uint64_t before = NowUs();
			if (!screen->Draw(true, nullptr, error)) {
				std::printf("%s\n", error.Text());
				return 1;
			}
			const uint64_t handed = NowUs();
			screen->Draw(true, nullptr, error); // nothing new: until the card is through, and its times
			const uint64_t done = NowUs();
			const auto     f    = screen->Figures();
			if (i >= 20) {
				decode.all.push_back(f.decode_us / 1000.0);
				draw.all.push_back(f.draw_us / 1000.0);
				call.all.push_back(static_cast<double>(handed - before) / 1000);
				through.all.push_back(static_cast<double>(done - before) / 1000);
			}
		}
		std::printf("%ux%u (%zu KB) on %ux%u\n", c.from_width, c.from_height, bytes / some.size() / 1024, c.to_width, c.to_height);
		decode.Say("card: unpacking");
		draw.Say("card: drawing");
		call.Say("processor: until it is handed over");
		through.Say("from the packets to the pixels");
	}

	// When the network gives less the pictures become smaller, and larger again: what it costs each time that the decoder is made anew.
	MadeUpFeed    feed;
	Error         error;
	const auto    screen = MakeScreen({.memory_width = 1920, .memory_height = 1080, .memory_rate = 0});
	MadeUpPicture large;
	MadeUpPicture small;
	screen->Use(nullptr, folder);
	if (!screen->Begin(nullptr, feed, error) || !coder.Make({.width = 1920, .height = 1080}, 1, 1920 * 1080 / 8, large) ||
	    !coder.Make({.width = 1280, .height = 720}, 1, 1280 * 720 / 8, small)) {
		return 1;
	}
	std::vector<double> first_time;
	Times               change;
	for (int i = 0; i < 60; i++) {
		feed.Put(i % 2 == 0 ? large : small);
		const uint64_t before = NowUs();
		screen->Draw(true, nullptr, error);
		screen->Draw(true, nullptr, error);
		(i == 0 ? first_time : change.all).push_back(static_cast<double>(NowUs() - before) / 1000);
	}
	std::printf("another size with each picture, 1920x1080 and 1280x720; the very first took %.1f ms\n", first_time[0]);
	change.Say("from the packets to the pixels");
	if (!folder.empty()) {
		std::filesystem::remove_all(folder);
	}
	return 0;
}
