// How large the blocks of a frame's mark (protocol/frameMark.h) have to be: made-up pictures of 3840x2160 full of detail, with marks of several sizes, made smaller as a stream has them
// and coded with less and less, and then read. By it MARK_ACROSS was chosen.
//
//   mark_sizes code FILE    codes them; it needs a graphics card that can
//   mark_sizes read FILE    unpacks them and reads them, also on another machine: there are cards that code right and unpack wrong
#include "made-up-video.h"
#include "protocol/frameMark.h"

#include <volk.h>

#include <pyrowave.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace KytyLink;

namespace {

constexpr uint32_t WIDTH = 3840, HEIGHT = 2160;
constexpr uint32_t PICTURES = 6; // of each kind

struct Kind {
	uint32_t width = 0, height = 0, across = 0, share = 0; // hundredths of what such a picture is given in 4:2:0 (UsualBytes)
	bool     hdr = false, full = false;
};
struct Head {
	Kind         kind;
	PictureMark    mark;
	PictureFacts facts;
	uint32_t     packets = 0;
};

std::vector<Kind> Kinds() {
	std::vector<Kind> kinds;
	for (const auto& [width, height]: {std::pair {1280u, 720u}, std::pair {1920u, 1080u}}) {
		for (const uint32_t across: {320u, 240u, 200u, 160u, 128u}) {
			for (const uint32_t share: {100u, 25u, 10u, 5u, 3u}) {
				for (const bool hdr: {false, true}) {
					kinds.push_back({width, height, across, share, hdr, false});
				}
			}
		}
	}
	for (const uint32_t across: {240u, 160u}) {
		kinds.push_back({1280, 720, across, 25, false, true});
	}
	return kinds;
}

// Noise of all sizes, from a pixel to a quarter of the picture: as hard to code as a wood in the wind.
std::vector<float> Detail(std::mt19937& random) {
	std::vector<float> light(size_t {WIDTH} * HEIGHT, 0.45f);
	for (uint32_t step = 1; step <= 512; step *= 4) {
		const uint32_t     across = WIDTH / step + 2, down = HEIGHT / step + 2;
		std::vector<float> points(size_t {across} * down);
		for (float& p: points) {
			p = std::uniform_real_distribution<float>(-0.16f, 0.16f)(random);
		}
		for (uint32_t y = 0; y < HEIGHT; y++) {
			const uint32_t j = y / step;
			const float    v = static_cast<float>(y % step) / static_cast<float>(step);
			for (uint32_t x = 0; x < WIDTH; x++) {
				const uint32_t i = x / step;
				const float    u = static_cast<float>(x % step) / static_cast<float>(step);
				const float*   p = &points[size_t {j} * across + i];
				light[size_t {y} * WIDTH + x] += (p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[across] * (1 - u) + p[across + 1] * u) * v;
			}
		}
	}
	return light;
}

void Fill(std::vector<float>& light, const MarkPlace::Area& a, float with) {
	for (uint32_t y = a.y; y < a.y + a.height; y++) {
		std::fill_n(light.begin() + static_cast<std::ptrdiff_t>(size_t {y} * WIDTH + a.x), a.width, with);
	}
}

int Code(const char* path) {
	std::FILE* const to = std::fopen(path, "wb");
	MadeUpCoder      coder;
	if (to == nullptr || !coder.Begin()) {
		std::printf(to == nullptr ? "the file cannot be written\n" : "no graphics card can code\n");
		return 1;
	}
	std::mt19937 random(5);
	const auto   ground = Detail(random);
	for (const Kind& kind: Kinds()) {
		for (uint32_t n = 0; n < PICTURES; n++) {
			Head head {.kind = kind, .mark = {.generated = n % 2 != 0, .frame = static_cast<uint32_t>(random() % 200000), .before = static_cast<uint8_t>(n % 2), .phase = 128, .shown = static_cast<uint8_t>(random()), .at_us = static_cast<uint32_t>(random())}};
			auto            light = ground;
			const float     white = kind.hdr ? 0.579f : 1.0f; // 200 nits
			const MarkPlace place {WIDTH, HEIGHT, kind.across};
			Fill(light, place.Whole(), 0);
			std::array<MarkPlace::Area, MARK_AREAS> areas;
			for (size_t i = 0, count = MarkBlocks(place, head.mark, areas); i < count; i++) {
				Fill(light, areas[i], white);
			}
			Fill(light, MarkBar(place, head.mark.at_us), white);
			const uint32_t        by = WIDTH / kind.width; // whole numbers, or one and a half as two
			std::vector<uint16_t> rgb;
			std::vector<uint8_t>  rgba;
			for (uint32_t y = 0; y < kind.height; y++) {
				for (uint32_t x = 0; x < kind.width; x++) {
					float sum = 0;
					for (uint32_t k = 0; k < by * by; k++) {
						sum += light[size_t {y * by + k / by} * WIDTH + x * by + k % by];
					}
					const float l = std::clamp(sum / static_cast<float>(by * by), 0.0f, 1.0f);
					rgb.insert(rgb.end(), kind.hdr ? 3 : 0, static_cast<uint16_t>(std::lround(l * 1023)));
					rgba.insert(rgba.end(), kind.hdr ? 0 : 4, static_cast<uint8_t>(std::lround(l * 255)));
				}
			}
			head.facts = {.codec = kind.full ? Codec::PyroWave1Full : Codec::PyroWave1, .colour = kind.hdr ? Colour::Hdr10 : Colour::Sdr709, .coded_width = kind.width, .coded_height = kind.height,
			              .flat_width = kind.width, .flat_height = kind.height};
			MadeUpPicture picture;
			const size_t  bytes = size_t {kind.width} * kind.height / 8 * (kind.hdr ? 5 : 4) / 4 * kind.share / 100;
			if (!(kind.hdr ? coder.CodeHdr(rgb, head.facts, bytes, picture) : coder.Code(rgba, head.facts, {}, bytes, picture))) {
				std::printf("it could not be coded\n");
				return 1;
			}
			head.packets = static_cast<uint32_t>(picture.packets.size());
			std::fwrite(&head, sizeof(head), 1, to);
			for (const auto& packet: picture.packets) {
				const auto size = static_cast<uint32_t>(packet.size());
				std::fwrite(&size, sizeof(size), 1, to);
				std::fwrite(packet.data(), 1, size, to);
			}
		}
	}
	std::printf("coded\n");
	return std::fclose(to) == 0 ? 0 : 1;
}

int Read(const char* path) {
	std::FILE* const from   = std::fopen(path, "rb");
	pyrowave_device  device = nullptr;
	if (from == nullptr || pyrowave_create_default_device(&device) != PYROWAVE_SUCCESS) {
		std::printf("no file, or no graphics card\n");
		return 1;
	}
	std::printf("picture    colour       blocks (pixels)  bytes of the usual  read   wrong  the most doubtful block  the bar is off by\n");
	Kind     last;
	uint32_t read = 0, wrong = 0, count = 0;
	float    worst = 1, off = 0;
	const auto say = [&] {
		if (count != 0) {
			std::printf("%4ux%-4u  %s 4:%s  %3u  (%4.1f)       %3u %%               %u of %u  %u      %.2f                     %.2f\n", last.width, last.height, last.hdr ? "HDR" : "SDR", last.full ? "4:4" : "2:0", last.across,
			            static_cast<double>(last.width) / last.across, last.share, read, count, wrong, static_cast<double>(worst), static_cast<double>(off));
		}
		read = wrong = count = 0;
		worst                = 1;
		off                  = 0;
	};
	for (Head head; std::fread(&head, sizeof(head), 1, from) == 1; count++) {
		if (std::memcmp(&head.kind, &last, sizeof(last)) != 0) {
			say();
			last = head.kind;
		}
		pyrowave_decoder                   decoder = nullptr;
		const pyrowave_decoder_create_info info {device, static_cast<int>(last.width), static_cast<int>(last.height), last.full ? PYROWAVE_CHROMA_SUBSAMPLING_444 : PYROWAVE_CHROMA_SUBSAMPLING_420, false};
		if (pyrowave_decoder_create(&info, &decoder) != PYROWAVE_SUCCESS) {
			return 1;
		}
		std::vector<uint8_t> packet;
		for (uint32_t i = 0, size = 0; i < head.packets && std::fread(&size, sizeof(size), 1, from) == 1; i++) {
			packet.resize(size);
			if (std::fread(packet.data(), 1, size, from) != size || pyrowave_decoder_push_packet(decoder, packet.data(), size) != PYROWAVE_SUCCESS) {
				return 1;
			}
		}
		const size_t                        one = last.hdr ? 2 : 1, pixels = size_t {last.width} * last.height, less = last.full ? 1 : 2;
		std::array<std::vector<uint8_t>, 3> planes = {std::vector<uint8_t>(pixels * one), std::vector<uint8_t>(pixels / less / less * one), std::vector<uint8_t>(pixels / less / less * one)};
		pyrowave_cpu_buffer                 to {};
		for (size_t i = 0; i < 3; i++) {
			to.data[i]                = planes[i].data();
			to.row_stride_in_bytes[i] = (i == 0 ? last.width : last.width / less) * one;
			to.plane_size_in_bytes[i] = planes[i].size();
		}
		to.width  = static_cast<int>(last.width);
		to.height = static_cast<int>(last.height);
		to.format = last.full ? PYROWAVE_CPU_BUFFER_FORMAT_YUV444P : last.hdr ? PYROWAVE_CPU_BUFFER_FORMAT_YUV420P16 : PYROWAVE_CPU_BUFFER_FORMAT_YUV420P;
		if (!pyrowave_decoder_decode_is_ready(decoder, true) || pyrowave_decoder_decode_cpu_buffer_synchronous(decoder, &to) != PYROWAVE_SUCCESS) {
			std::printf("it could not be unpacked\n");
			return 1;
		}
		pyrowave_decoder_destroy(decoder);
		const MarkPlace place {last.width, last.height, last.across};
		const auto      seen = ReadFrameMark(place, {planes[0].data() + place.Whole().x * one, last.width * one, last.hdr});
		const bool      is   = seen.what == MarkSeen::What::Mark;
		read += is && seen.mark == head.mark ? 1 : 0;
		wrong += is && !(seen.mark == head.mark) ? 1 : 0;
		worst = std::min(worst, seen.worst);
		off   = std::max(off, seen.bar ? std::abs(seen.bar_at - MarkBarAt(head.mark.at_us)) : 99.0f);
	}
	say();
	return 0;
}

} // namespace

int main(int argc, char** argv) {
	const std::string what = argc == 3 ? argv[1] : "";
	return what == "code" ? Code(argv[2]) : what == "read" ? Read(argv[2]) : (std::printf("mark_sizes code|read FILE\n"), 1);
}
