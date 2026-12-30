// How large the blocks of FKAT (protocol/fkat.h) have to be, and whether a bar that the coder has worn down is ever taken for a torn picture: made-up pictures of 3840x2160 full of detail,
// with marks of several sizes, made smaller as a stream has them, half of them put together from two, coded with less and less, and then read. By it FKAT_ACROSS was chosen.
//
//   fkat_sizes code FILE            codes them; it needs a graphics card that can
//   fkat_sizes code FILE processor  the same without one (processor-coder.h); some minutes
//   fkat_sizes read FILE            unpacks them and reads them, also on another machine: there are cards that code right and unpack wrong. A Vulkan driver for the processor will do
//   fkat_sizes check                some of them, coded on the processor; ends with 1 when one is read wrong
//   fkat_sizes screen FILE          those of tests/fkat-screen-tests.cpp
#include "made-up-video.h"
#include "protocol/fkat.h"

#include <volk.h>

#include <pyrowave.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace KytyLink;

namespace {

constexpr uint32_t WIDTH = 3840, HEIGHT = 2160;
constexpr uint32_t PICTURES = 6; // of each kind; every second one is torn

struct Kind {
	uint32_t width = 0, height = 0, across = 0, share = 0; // hundredths of what such a picture is given in 4:2:0 (UsualBytes)
	bool     hdr = false, full = false;
};
struct Head {
	Kind         kind;
	FkatMark     mark, below;
	uint32_t     torn = 0; // from this row on it is `below`; 0: whole
	PictureFacts facts;
	uint32_t     packets = 0;
};
struct Coded {
	Head                              head;
	std::vector<std::vector<uint8_t>> packets;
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
	for (const uint32_t share: {25u, 5u, 3u, 1u}) {
		kinds.push_back({WIDTH, HEIGHT, FKAT_ACROSS, share, share % 2 == 0, false});
	}
	for (const uint32_t across: {240u, 160u}) {
		kinds.push_back({1280, 720, across, 25, false, true});
	}
	return kinds;
}

std::vector<Kind> SomeKinds() {
	std::vector<Kind> kinds;
	for (const auto& [width, height]: {std::pair {1280u, 720u}, std::pair {1920u, 1080u}}) {
		for (const uint32_t share: {25u, 5u, 3u, 1u}) {
			for (const bool hdr: {false, true}) {
				kinds.push_back({width, height, FKAT_ACROSS, share, hdr, false});
			}
		}
	}
	kinds.push_back({WIDTH, HEIGHT, FKAT_ACROSS, 5, true, false});
	kinds.push_back({1280, 720, FKAT_ACROSS, 25, false, true});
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

void Fill(std::vector<float>& light, const FkatPlace::Area& a, float with) {
	for (uint32_t y = a.y; y < a.y + a.height; y++) {
		std::fill_n(light.begin() + static_cast<std::ptrdiff_t>(size_t {y} * WIDTH + a.x), a.width, with);
	}
}

// The ground with this mark, as large as the kind wants it: three numbers a pixel.
std::vector<float> Marked(std::vector<float> light, const Kind& kind, const FkatMark& mark) {
	const float     white = kind.hdr ? 0.579f : 1.0f; // 200 nits
	const FkatPlace place {WIDTH, HEIGHT, kind.across};
	Fill(light, place.Whole(), 0);
	Fill(light, place.Edge(), 0);
	std::array<FkatPlace::Area, FKAT_AREAS>      areas;
	std::array<FkatPlace::Area, FKAT_EDGE_AREAS> edge;
	for (size_t i = 0, count = FkatBlocks(place, mark, areas); i < count; i++) {
		Fill(light, areas[i], white);
	}
	for (size_t i = 0, count = FkatEdgeBlocks(place, mark, edge); i < count; i++) {
		Fill(light, edge[i], white);
	}
	Fill(light, FkatBar(place, mark.at_us), white);
	const auto         stripe = place.EdgeColour();
	const auto         colour = FkatColour(mark.shown);
	const uint32_t     by     = WIDTH / kind.width; // whole numbers
	std::vector<float> rgb;
	rgb.reserve(size_t {kind.width} * kind.height * 3);
	for (uint32_t y = 0; y < kind.height; y++) {
		for (uint32_t x = 0; x < kind.width; x++) {
			std::array<float, 3> sum {};
			for (uint32_t k = 0; k < by * by; k++) {
				const uint32_t from = x * by + k % by;
				const bool     in   = from - stripe.x < stripe.width;
				for (size_t c = 0; c < 3; c++) {
					sum[c] += in ? colour[c] * white : light[size_t {y * by + k / by} * WIDTH + from];
				}
			}
			for (const float s: sum) {
				rgb.push_back(std::clamp(s / static_cast<float>(by * by), 0.0f, 1.0f));
			}
		}
	}
	return rgb;
}

bool Code(MadeUpCoder& coder, const std::vector<float>& ground, Head& head, std::vector<std::vector<uint8_t>>& packets) {
	const Kind& kind = head.kind;
	auto        rgb  = Marked(ground, kind, head.mark);
	if (head.torn != 0) {
		const auto below = Marked(ground, kind, head.below);
		const auto from  = static_cast<std::ptrdiff_t>(size_t {head.torn} * kind.width * 3);
		std::copy(below.begin() + from, below.end(), rgb.begin() + from);
	}
	head.facts = {.codec = kind.full ? Codec::PyroWave1Full : Codec::PyroWave1, .colour = kind.hdr ? Colour::Hdr10 : Colour::Sdr709, .coded_width = kind.width, .coded_height = kind.height,
	              .flat_width = kind.width, .flat_height = kind.height};
	MadeUpPicture picture;
	const size_t  bytes = size_t {kind.width} * kind.height / 8 * (kind.hdr ? 5 : 4) / 4 * kind.share / 100;
	bool          ok    = false;
	if (kind.hdr) {
		std::vector<uint16_t> ten;
		ten.reserve(rgb.size());
		for (const float l: rgb) {
			ten.push_back(static_cast<uint16_t>(std::lround(l * 1023)));
		}
		ok = coder.CodeTen(ten, head.facts, bytes, picture);
	} else {
		std::vector<uint8_t> rgba;
		rgba.reserve(rgb.size() / 3 * 4);
		for (size_t i = 0; i < rgb.size(); i++) {
			rgba.push_back(static_cast<uint8_t>(std::lround(rgb[i] * 255)));
			if (i % 3 == 2) {
				rgba.push_back(0);
			}
		}
		ok = coder.Code(rgba, head.facts, {}, bytes, picture);
	}
	head.packets = static_cast<uint32_t>(picture.packets.size());
	packets      = std::move(picture.packets);
	if (!ok) {
		std::printf("it could not be coded\n");
	}
	return ok;
}

// Whoever takes them says false when it cannot go on.
bool Make(MadeUpCoder& coder, const std::vector<Kind>& kinds, const std::function<bool(const Coded&)>& take) {
	std::mt19937 random(5);
	const auto   ground = Detail(random);
	for (const Kind& kind: kinds) {
		for (uint32_t n = 0; n < PICTURES; n++) {
			Coded one;
			auto& h    = one.head;
			h.kind     = kind;
			h.mark     = {.generated = n / 2 % 2 != 0, .frame = static_cast<uint32_t>(random() % 200000), .before = static_cast<uint8_t>(n / 2 % 2), .phase = 128, .shown = static_cast<uint8_t>(random()), .at_us = static_cast<uint32_t>(random())};
			h.below    = h.mark;
			h.below.shown++;
			h.below.generated = !h.mark.generated;
			h.torn            = n % 2 != 0 ? static_cast<uint32_t>(static_cast<float>(kind.height) * std::uniform_real_distribution<float>(0.1f, 0.9f)(random)) : 0;
			if (!Code(coder, ground, h, one.packets) || !take(one)) {
				return false;
			}
		}
	}
	return true;
}

class Reader {
public:
	int wrong = 0, unread = 0; // of those with a twentieth of the usual or more

	~Reader() {
		if (m_device != nullptr) {
			pyrowave_device_destroy(m_device);
		}
	}
	bool Begin() {
		if (pyrowave_create_default_device(&m_device) != PYROWAVE_SUCCESS) {
			m_device = nullptr;
			std::printf("no graphics card, and no driver for the processor\n");
			return false;
		}
		std::printf("                                                        | the strip                              | the bar at the edge\n"
		            "picture    colour       blocks (pixels)  of the usual   | read     wrong  doubt  moving bar off by | whole    torn: found  missed  off by  not read  wrong  segments read\n");
		return true;
	}
	bool Read(const Coded& one) {
		const Head& head = one.head;
		if (std::memcmp(&head.kind, &m_last, sizeof(m_last)) != 0) {
			Say();
			m_last = head.kind;
		}
		pyrowave_decoder                   decoder = nullptr;
		const pyrowave_decoder_create_info info {m_device, static_cast<int>(m_last.width), static_cast<int>(m_last.height), m_last.full ? PYROWAVE_CHROMA_SUBSAMPLING_444 : PYROWAVE_CHROMA_SUBSAMPLING_420, false};
		if (pyrowave_decoder_create(&info, &decoder) != PYROWAVE_SUCCESS) {
			return false;
		}
		for (const auto& packet: one.packets) {
			if (pyrowave_decoder_push_packet(decoder, packet.data(), packet.size()) != PYROWAVE_SUCCESS) {
				return false;
			}
		}
		const size_t                        size = m_last.hdr ? 2 : 1, pixels = size_t {m_last.width} * m_last.height, less = m_last.full ? 1 : 2;
		std::array<std::vector<uint8_t>, 3> planes = {std::vector<uint8_t>(pixels * size), std::vector<uint8_t>(pixels / less / less * size), std::vector<uint8_t>(pixels / less / less * size)};
		pyrowave_cpu_buffer                 to {};
		for (size_t i = 0; i < 3; i++) {
			to.data[i]                = planes[i].data();
			to.row_stride_in_bytes[i] = (i == 0 ? m_last.width : m_last.width / less) * size;
			to.plane_size_in_bytes[i] = planes[i].size();
		}
		to.width  = static_cast<int>(m_last.width);
		to.height = static_cast<int>(m_last.height);
		to.format = m_last.full ? PYROWAVE_CPU_BUFFER_FORMAT_YUV444P : m_last.hdr ? PYROWAVE_CPU_BUFFER_FORMAT_YUV420P16 : PYROWAVE_CPU_BUFFER_FORMAT_YUV420P;
		if (!pyrowave_decoder_decode_is_ready(decoder, true) || pyrowave_decoder_decode_cpu_buffer_synchronous(decoder, &to) != PYROWAVE_SUCCESS) {
			std::printf("it could not be unpacked\n");
			return false;
		}
		pyrowave_decoder_destroy(decoder);
		const FkatPlace place {m_last.width, m_last.height, m_last.across};
		const auto      seen = ReadFkat(place, {planes[0].data() + place.Whole().x * size, m_last.width * size, m_last.hdr});
		const auto      edge = ReadFkatEdge(place, {planes[0].data(), m_last.width * size, m_last.hdr}, seen);
		const bool      is   = seen.what == FkatSeen::What::Read;
		m_count++;
		m_read += is && seen.mark == head.mark ? 1 : 0;
		m_misread += is && !(seen.mark == head.mark) ? 1 : 0;
		m_worst = std::min(m_worst, seen.worst);
		m_off   = std::max(m_off, seen.bar ? std::abs(seen.bar_at - FkatBarAt(head.mark.at_us)) : 99.0f);
		m_segments += edge.read;
		const auto same = [](const FkatEdge::Part& part, const FkatMark& mark) { return part.generated == mark.generated && part.shown == mark.shown % FKAT_EDGE_COUNT; };
		const bool said = edge.what == FkatEdge::What::Whole || edge.what == FkatEdge::What::Torn;
		m_torn += head.torn != 0 ? 1 : 0;
		if (!said) {
			m_unread++;
		} else if (head.torn == 0 && edge.what == FkatEdge::What::Whole && same(edge.parts[0], head.mark)) {
			m_whole++;
		} else if (head.torn != 0 && edge.count == 2 && same(edge.parts[0], head.mark) && same(edge.parts[1], head.below)) {
			m_found++;
			m_height = std::max(m_height, std::abs(edge.parts[1].from - static_cast<float>(head.torn) / static_cast<float>(m_last.height)));
		} else if (head.torn != 0 && edge.what == FkatEdge::What::Whole && (same(edge.parts[0], head.mark) || same(edge.parts[0], head.below))) {
			m_missed++; // (the smaller part cannot be read)
		} else {
			m_wrong++;
		}
		return true;
	}
	void Say() {
		if (m_count == 0) {
			return;
		}
		std::printf("%4ux%-4u  %s 4:%s  %3u  (%4.1f)       %3u %%          | %u of %u   %u      %.2f   %5.2f             | %u of %u   %u of %u       %u       %.3f   %u         %u      %.0f %%\n", m_last.width, m_last.height, m_last.hdr ? "HDR" : "SDR",
		            m_last.full ? "4:4" : "2:0", m_last.across, static_cast<double>(m_last.width) / m_last.across, m_last.share, m_read, m_count, m_misread, static_cast<double>(m_worst),
		            static_cast<double>(m_off), m_whole, m_count - m_torn, m_found, m_torn, m_missed, static_cast<double>(m_height), m_unread, m_wrong, 100.0 * m_segments / m_count / FKAT_SEGMENTS);
		wrong += static_cast<int>(m_wrong + m_misread) + (m_last.share >= 5 ? static_cast<int>(m_missed) + (m_height > 1.0f / FKAT_SEGMENTS ? 1 : 0) : 0);
		unread += m_last.share >= 5 ? static_cast<int>(m_unread) : 0;
		m_read = m_misread = m_count = m_segments = m_whole = m_torn = m_found = m_missed = m_unread = m_wrong = 0;
		m_worst                                                                                   = 1;
		m_off = m_height = 0;
	}

private:
	pyrowave_device m_device = nullptr;
	Kind            m_last;
	uint32_t        m_read = 0, m_misread = 0, m_count = 0, m_segments = 0, m_whole = 0, m_torn = 0, m_found = 0, m_missed = 0, m_unread = 0, m_wrong = 0;
	float           m_worst = 1, m_off = 0, m_height = 0; // the most
};

using File = std::unique_ptr<std::FILE, int (*)(std::FILE*)>;

int CodeAll(const char* path, bool processor) {
	const File  to {std::fopen(path, "wb"), std::fclose};
	MadeUpCoder coder;
	if (processor) {
		coder.BeginOnProcessor();
	}
	if (to == nullptr || (!processor && !coder.Begin())) {
		std::printf(to == nullptr ? "the file cannot be written\n" : "no graphics card can code\n");
		return 1;
	}
	const bool ok = Make(coder, Kinds(), [&](const Coded& one) {
		std::fwrite(&one.head, sizeof(one.head), 1, to.get());
		for (const auto& packet: one.packets) {
			const auto size = static_cast<uint32_t>(packet.size());
			std::fwrite(&size, sizeof(size), 1, to.get());
			std::fwrite(packet.data(), 1, size, to.get());
		}
		return true;
	});
	std::printf(ok ? "coded\n" : "");
	return ok && std::fflush(to.get()) == 0 ? 0 : 1;
}

int ReadAll(const char* path) {
	const File from {std::fopen(path, "rb"), [](std::FILE* f) { return f != nullptr ? std::fclose(f) : 0; }};
	Reader     reader;
	if (from == nullptr || !reader.Begin()) {
		return 1;
	}
	for (Coded one; std::fread(&one.head, sizeof(one.head), 1, from.get()) == 1;) {
		one.packets.assign(one.head.packets, {});
		for (auto& packet: one.packets) {
			uint32_t size = 0;
			if (std::fread(&size, sizeof(size), 1, from.get()) != 1) {
				return 1;
			}
			packet.resize(size);
			if (std::fread(packet.data(), 1, size, from.get()) != size) {
				return 1;
			}
		}
		if (!reader.Read(one)) {
			return 1;
		}
	}
	reader.Say();
	return 0;
}

int Check() {
	Reader reader;
	if (!reader.Begin()) {
		return 77;
	}
	MadeUpCoder coder;
	coder.BeginOnProcessor();
	if (!Make(coder, SomeKinds(), [&](const Coded& one) { return reader.Read(one); })) {
		return 1;
	}
	reader.Say();
	std::printf("fkat_sizes: %d read wrong, %d not read with a twentieth of the usual bytes or more\n", reader.wrong, reader.unread);
	return reader.wrong == 0 && reader.unread == 0 ? 0 : 1;
}

// Two whole ones of 1280x720 with a twentieth of the usual bytes, SDR and HDR, and the same torn: for each the number of its packets, and for each of these its size and its bytes. The
// numbers have 32 bits, the lowest byte first.
int ForTheScreen(const char* path) {
	const File   to {std::fopen(path, "wb"), std::fclose};
	MadeUpCoder  coder;
	std::mt19937 random(5);
	const auto   ground = Detail(random);
	coder.BeginOnProcessor();
	const auto number = [&](size_t n) {
		for (int i = 0; i < 4; i++) {
			std::fputc(static_cast<int>(n >> (8 * i) & 0xffu), to.get());
		}
	};
	for (uint32_t i = 0; i < 4 && to != nullptr; i++) {
		Coded one;
		one.head.kind  = {1280, 720, FKAT_ACROSS, 5, i % 2 != 0, false};
		one.head.mark  = {.generated = true, .frame = 1000 + i, .before = 1, .phase = 128, .shown = static_cast<uint8_t>(20 + i), .at_us = 300000 * (i + 1)};
		one.head.below = {.frame = 1000 + i, .shown = static_cast<uint8_t>(21 + i), .at_us = 300000 * (i + 1) + 8000};
		one.head.torn  = i < 2 ? 0 : 300;
		if (!Code(coder, ground, one.head, one.packets)) {
			return 1;
		}
		number(one.packets.size());
		for (const auto& packet: one.packets) {
			number(packet.size());
			std::fwrite(packet.data(), 1, packet.size(), to.get());
		}
	}
	return to != nullptr && std::fflush(to.get()) == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
	const std::string what = argc >= 2 ? argv[1] : "", how = argc == 4 ? argv[3] : "";
	if (what == "check") {
		return Check();
	}
	if (argc >= 3 && (what == "code" || what == "read" || what == "screen")) {
		return what == "code" ? CodeAll(argv[2], how == "processor") : what == "read" ? ReadAll(argv[2]) : ForTheScreen(argv[2]);
	}
	std::printf("fkat_sizes code FILE [processor] | read FILE | check | screen FILE\n");
	return 1;
}
