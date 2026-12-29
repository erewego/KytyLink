// What full colour (4:4:4) needs beside half colour (4:2:0): made-up pictures through PyroWave and back, and how near they come to what they were, in dB, for
// brightness and for colour at every pixel. full_colour [folder]: and there the two beside each other as PNGs, enlarged four times. It needs a graphics card that can code.
//
//   full_colour coarse [folder [PNG...]]   the same pictures, and those of 1920x1080 or more that are named, with fewer and fewer bytes: from where on is it seen? COARSE_SHARE in
//                                          session/networkSign.cpp is from here. It codes on the processor (processor-coder.h), and a driver for the processor may unpack
#include "protocol/pictureFacts.h"

#include "processor-coder.h"
#include "ui-raster.h"

#include <SDL3/SDL_surface.h>
#include <volk.h>

#include <pyrowave.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

extern const unsigned char ROBOTO[];
extern const size_t        ROBOTO_BYTES;

using namespace KytyLink;

namespace {

constexpr uint32_t WIDTH  = 1920;
constexpr uint32_t HEIGHT = 1080;
constexpr size_t   POINTS = size_t {WIDTH} * HEIGHT;
constexpr float    MOST   = 65535;

using Rgb    = std::array<float, 3>; // what the screen is given, from 0 to 1
using Points = std::vector<Rgb>;
using Planes = std::array<std::vector<uint16_t>, 3>;

// ---- What is drawn

class Drawing {
public:
	Drawing() {
		ImGui::CreateContext();
		auto& io       = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.DisplaySize = {WIDTH, HEIGHT};
		ImFontConfig config;
		config.FontDataOwnedByAtlas = false;
		m_font   = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(ROBOTO), static_cast<int>(ROBOTO_BYTES), 20, &config);
		m_raster = std::make_unique<Raster>();
	}
	~Drawing() {
		m_raster.reset();
		ImGui::DestroyContext();
	}
	Drawing(const Drawing&)            = delete;
	Drawing& operator=(const Drawing&) = delete;

	// Over `ground`, which is one colour or a picture: drawn on black and on white, and what the two have in common is what covers it.
	Points Over(const std::function<Rgb(uint32_t, uint32_t)>& ground, const std::function<void(ImDrawList&, ImFont*)>& what) {
		std::array<std::vector<uint32_t>, 2> on;
		for (int turn = 0; turn < 3; turn++) { // (the letters of the first are still being made)
			ImGui::GetIO().DeltaTime = 0.016f;
			ImGui::NewFrame();
			what(*ImGui::GetBackgroundDrawList(), m_font);
			ImGui::Render();
			m_raster->Textures(ImGui::GetDrawData());
		}
		m_raster->Draw(ImGui::GetDrawData(), WIDTH, HEIGHT, IM_COL32_BLACK, on[0]);
		m_raster->Draw(ImGui::GetDrawData(), WIDTH, HEIGHT, IM_COL32_WHITE, on[1]);
		Points out(POINTS);
		for (size_t i = 0; i < POINTS; i++) {
			const Rgb under = ground(static_cast<uint32_t>(i % WIDTH), static_cast<uint32_t>(i / WIDTH));
			for (size_t k = 0; k < 3; k++) {
				const auto black = static_cast<float>(on[0][i] >> (8 * k) & 0xffu) / 255, white = static_cast<float>(on[1][i] >> (8 * k) & 0xffu) / 255;
				out[i][k] = std::round(std::clamp(black + under[k] * std::max(white - black, 0.0f), 0.0f, 1.0f) * 255) / 255;
			}
		}
		return out;
	}

private:
	ImFont*                 m_font = nullptr;
	std::unique_ptr<Raster> m_raster;
};

constexpr std::array<ImU32, 8> STRONG = {IM_COL32(255, 40, 30, 255), IM_COL32(40, 110, 255, 255), IM_COL32(30, 210, 60, 255), IM_COL32(255, 60, 220, 255),
                                         IM_COL32(20, 220, 230, 255), IM_COL32(255, 150, 20, 255), IM_COL32(245, 225, 40, 255), IM_COL32(150, 70, 255, 255)};

void Text(ImDrawList& list, ImFont* font) {
	int   n = 0;
	float y = 20;
	for (const float size: {14.0f, 16.0f, 18.0f, 22.0f, 28.0f, 36.0f}) {
		for (int row = 0; row < 5; row++, y += size * 1.35f) {
			for (float x = 30 + static_cast<float>(row) * 13; x < WIDTH - 260; x += size * 15) {
				list.AddText(font, size, {x, y}, STRONG[static_cast<size_t>(n++) % STRONG.size()], "Quest 27: 1,480 m, HP 93%");
			}
		}
	}
}

void Lines(ImDrawList& list, ImFont*) {
	for (int i = 0; i < 60; i++) {
		const float turn = static_cast<float>(i) * 0.105f, x = 480, y = 540;
		list.AddLine({x + std::cos(turn) * 60, y + std::sin(turn) * 60}, {x + std::cos(turn) * 440, y + std::sin(turn) * 440}, STRONG[static_cast<size_t>(i) % STRONG.size()], i % 2 == 0 ? 1.0f : 2.0f);
	}
	for (int i = 0; i < 40; i++) {
		const float at = 1000.0f + static_cast<float>(i) * 22;
		list.AddRectFilled({at, 60}, {at + 1 + static_cast<float>(i % 3), 500}, STRONG[static_cast<size_t>(i) % STRONG.size()]);
		list.AddRectFilled({1000, 540 + static_cast<float>(i) * 12}, {1880, 541 + static_cast<float>(i) * 12 + static_cast<float>(i % 3)}, STRONG[static_cast<size_t>(i + 3) % STRONG.size()]);
	}
}

void Hud(ImDrawList& list, ImFont* font) {
	const auto outlined = [&](float x, float y, float size, ImU32 colour, const char* text) {
		list.AddText(font, size, {x + 1, y + 1}, IM_COL32(0, 0, 0, 200), text);
		list.AddText(font, size, {x, y}, colour, text);
	};
	list.AddRectFilled({60, 960}, {460, 984}, IM_COL32(0, 0, 0, 130));
	list.AddRectFilled({62, 962}, {330, 982}, STRONG[0]);
	list.AddRect({60, 990}, {460, 1004}, STRONG[4]);
	list.AddRectFilled({62, 992}, {400, 1002}, STRONG[1]);
	outlined(60, 925, 24, STRONG[0], "HP 268 / 400");
	outlined(60, 1015, 18, STRONG[4], "Stamina 338   Shield 12");
	outlined(1500, 40, 26, STRONG[6], "Find the lighthouse");
	outlined(1500, 74, 18, STRONG[2], "340 m   North-east");
	outlined(1500, 100, 16, STRONG[3], "Rare: Coral ring +12");
	outlined(1500, 124, 16, STRONG[5], "Bounty 1,250");
	list.AddCircleFilled({1740, 900}, 130, IM_COL32(10, 14, 20, 150), 96);
	list.AddCircle({1740, 900}, 130, STRONG[4], 96, 1.5f);
	for (int i = 0; i < 9; i++) {
		const float turn = static_cast<float>(i) * 0.7f;
		list.AddLine({1740, 900}, {1740 + std::cos(turn) * 126, 900 + std::sin(turn) * 126}, STRONG[static_cast<size_t>(i) % STRONG.size()], 1);
		list.AddCircleFilled({1740 + std::cos(turn * 2) * 70, 900 + std::sin(turn * 3) * 80}, 3, STRONG[static_cast<size_t>(i + 1) % STRONG.size()]);
	}
	for (int i = 0; i < 6; i++) {
		outlined(700 + static_cast<float>(i) * 95, 1010, 20, STRONG[static_cast<size_t>(i)], ("[" + std::to_string(i + 1) + "] x" + std::to_string(i * 7 + 3)).c_str());
	}
}

void RedOnBlue(ImDrawList& list, ImFont* font) {
	float y = 20;
	for (const float size: {14.0f, 18.0f, 24.0f, 32.0f, 48.0f}) {
		for (int row = 0; row < 4; row++, y += size * 1.35f) {
			for (float x = 30; x < WIDTH - 200; x += size * 13) {
				list.AddText(font, size, {x, y}, IM_COL32(230, 20, 20, 255), "Danger: 12 enemies");
			}
		}
	}
	for (int i = 0; i < 60; i++) {
		list.AddRectFilled({30 + static_cast<float>(i) * 30, 800}, {31 + static_cast<float>(i) * 30 + static_cast<float>(i % 4), 1050}, IM_COL32(230, 20, 20, 255));
	}
}

// Waves of all sizes, as clouds, hills and leaves have them.
float Grain(float x, float y) {
	const auto dot = [](int32_t a, int32_t b) {
		uint32_t h = static_cast<uint32_t>(a) * 374761393u + static_cast<uint32_t>(b) * 668265263u;
		h          = (h ^ (h >> 13u)) * 1274126177u;
		return static_cast<float>((h ^ (h >> 16u)) & 0xffffu) / MOST;
	};
	const float fx = std::floor(x), fy = std::floor(y);
	const auto  ix = static_cast<int32_t>(fx), iy = static_cast<int32_t>(fy);
	const auto  ease = [](float t) { return t * t * (3 - 2 * t); };
	const float u = ease(x - fx), v = ease(y - fy);
	return std::lerp(std::lerp(dot(ix, iy), dot(ix + 1, iy), u), std::lerp(dot(ix, iy + 1), dot(ix + 1, iy + 1), u), v);
}
float Rough(float x, float y, int octaves) {
	float sum = 0, strong = 0.5f;
	for (int i = 0; i < octaves; i++, strong *= 0.55f, x *= 2.03f, y *= 2.03f) {
		sum += strong * (Grain(x, y) - 0.5f);
	}
	return sum;
}

// A sky at evening, two rows of hills and a meadow.
Rgb Scene(uint32_t px, uint32_t py) {
	const float x = static_cast<float>(px) / HEIGHT, y = static_cast<float>(py) / HEIGHT;
	const auto  mix = [](const Rgb& a, const Rgb& b, float t) { return Rgb {std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t), std::lerp(a[2], b[2], t)}; };
	Rgb         c   = mix({0.22f, 0.36f, 0.62f}, {0.95f, 0.66f, 0.42f}, std::clamp(y * 2 + Rough(x * 3, y * 9, 6) * 0.6f, 0.0f, 1.0f));
	const float sun = std::hypot(x - 1.25f, y - 0.36f);
	c               = mix(c, {1.0f, 0.95f, 0.8f}, std::clamp(1.2f - sun * 12, 0.0f, 1.0f));
	if (y > 0.46f + Rough(x * 4, 1, 7) * 0.3f) {
		c = mix({0.30f, 0.33f, 0.45f}, {0.46f, 0.42f, 0.44f}, std::clamp(0.5f + Rough(x * 22, y * 22, 6) * 1.6f, 0.0f, 1.0f));
	}
	if (y > 0.60f + Rough(x * 3 + 7, 2, 8) * 0.25f) {
		c = mix({0.10f, 0.16f, 0.09f}, {0.38f, 0.40f, 0.16f}, std::clamp(0.45f + Rough(x * 60, y * 60, 6) * 1.8f, 0.0f, 1.0f));
	}
	if (y > 0.80f + Rough(x * 5, 3, 6) * 0.1f) {
		c = mix({0.13f, 0.20f, 0.05f}, {0.55f, 0.52f, 0.20f}, std::clamp(0.4f + Rough(x * 180, y * 70, 6) * 2.0f, 0.0f, 1.0f));
	}
	return c;
}

// As a title in HDR has it: SDR's white at 300 nits, and BT.2020 in PQ.
void ToPq(Points& picture) {
	for (auto& c: picture) {
		Rgb light = c;
		for (float& one: light) {
			one = (one <= 0.04045f ? one / 12.92f : std::pow((one + 0.055f) / 1.055f, 2.4f)) * 300 / 10000;
		}
		const Rgb wide = {0.627404f * light[0] + 0.329283f * light[1] + 0.043313f * light[2], 0.069097f * light[0] + 0.919540f * light[1] + 0.011362f * light[2],
		                  0.016391f * light[0] + 0.088013f * light[1] + 0.895595f * light[2]};
		for (size_t k = 0; k < 3; k++) {
			const float p = std::pow(wide[k], 0.1593017578125f);
			c[k]          = std::round(std::pow((0.8359375f + 18.8515625f * p) / (1 + 18.6875f * p), 78.84375f) * 1023) / 1023;
		}
	}
}

// ---- There and back

struct Way { // of colour: red, green and blue's shares of brightness
	float r, g, b;
};
constexpr Way SDR {0.2126f, 0.7152f, 0.0722f}, HDR {0.2627f, 0.678f, 0.0593f};

Planes ToPlanes(const Points& picture, const Way& way) {
	Planes all;
	for (auto& plane: all) {
		plane.resize(POINTS);
	}
	const auto step = [](float x) { return static_cast<uint16_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * MOST)); };
	for (size_t i = 0; i < POINTS; i++) {
		const auto& c = picture[i];
		const float y = way.r * c[0] + way.g * c[1] + way.b * c[2];
		all[0][i]     = step(y);
		all[1][i]     = step((c[2] - y) / (2 - 2 * way.b) + 0.5f);
		all[2][i]     = step((c[0] - y) / (2 - 2 * way.r) + 0.5f);
	}
	return all;
}

std::vector<uint16_t> Halved(const std::vector<uint16_t>& plane) {
	std::vector<uint16_t> half(POINTS / 4);
	for (size_t y = 0; y < HEIGHT / 2; y++) {
		for (size_t x = 0; x < WIDTH / 2; x++) {
			const size_t at = (y * WIDTH + x) * 2;
			half[y * WIDTH / 2 + x] = static_cast<uint16_t>((uint32_t {plane[at]} + plane[at + 1] + plane[at + WIDTH] + plane[at + WIDTH + 1] + 2) / 4);
		}
	}
	return half;
}

// As the app's shader reads them (source.frag).
std::vector<uint16_t> Whole(const std::vector<uint16_t>& half) {
	std::vector<uint16_t> plane(POINTS);
	const auto            at = [&](int x, int y) {
		return static_cast<float>(half[static_cast<size_t>(std::clamp(y, 0, static_cast<int>(HEIGHT) / 2 - 1)) * WIDTH / 2 + static_cast<size_t>(std::clamp(x, 0, static_cast<int>(WIDTH) / 2 - 1))]);
	};
	for (int y = 0; y < static_cast<int>(HEIGHT); y++) {
		for (int x = 0; x < static_cast<int>(WIDTH); x++) {
			const int   left = (x + 1) / 2 - 1, top = (y + 1) / 2 - 1;
			const float u = x % 2 == 0 ? 0.75f : 0.25f, v = y % 2 == 0 ? 0.75f : 0.25f;
			plane[static_cast<size_t>(y) * WIDTH + static_cast<size_t>(x)] =
			    static_cast<uint16_t>(std::lround(std::lerp(std::lerp(at(left, top), at(left + 1, top), u), std::lerp(at(left, top + 1), at(left + 1, top + 1), u), v)));
		}
	}
	return plane;
}

class Coder {
public:
	~Coder() {
		for (size_t i = 0; i < 2; i++) {
			if (m_coders[i] != nullptr) {
				pyrowave_encoder_destroy(m_coders[i]);
			}
			if (m_decoders[i] != nullptr) {
				pyrowave_decoder_destroy(m_decoders[i]);
			}
		}
		if (m_device != nullptr) {
			pyrowave_device_destroy(m_device);
		}
	}
	bool Begin(bool processor = false) {
		m_processor = processor;
		bool ok = pyrowave_create_default_device(&m_device) == PYROWAVE_SUCCESS;
		for (size_t full = 0; ok && full < 2; full++) {
			const auto                         chroma = full != 0 ? PYROWAVE_CHROMA_SUBSAMPLING_444 : PYROWAVE_CHROMA_SUBSAMPLING_420;
			const pyrowave_encoder_create_info in {m_device, WIDTH, HEIGHT, chroma};
			const pyrowave_decoder_create_info out {m_device, WIDTH, HEIGHT, chroma, false};
			ok = (processor || pyrowave_encoder_create(&in, &m_coders[full]) == PYROWAVE_SUCCESS) && pyrowave_decoder_create(&out, &m_decoders[full]) == PYROWAVE_SUCCESS;
		}
		return ok;
	}
	// `bytes`: at most, and then what it took. Colour comes back with all pixels. Empty: it does not work here.
	Planes Through(const Planes& picture, bool full, size_t& bytes) {
		Planes from = picture;
		if (!full) {
			from[1] = Halved(picture[1]);
			from[2] = Halved(picture[2]);
		}
		pyrowave_cpu_buffer places {.width = WIDTH, .height = HEIGHT, .format = full ? PYROWAVE_CPU_BUFFER_FORMAT_YUV444P16 : PYROWAVE_CPU_BUFFER_FORMAT_YUV420P16};
		for (size_t i = 0; i < 3; i++) {
			places.data[i]                = from[i].data();
			places.row_stride_in_bytes[i] = (full || i == 0 ? WIDTH : WIDTH / 2) * 2;
			places.plane_size_in_bytes[i] = from[i].size() * 2;
		}
		const pyrowave_rate_control rate {bytes & ~size_t {3}};
		auto* const                 coder   = m_coders[full ? 1 : 0];
		auto* const                 decoder = m_decoders[full ? 1 : 0];
		size_t                      count   = 0;
		std::vector<uint8_t>        bits(bytes * 2);
		pyrowave_packet             packet {};
		pyrowave_decoder_clear(decoder);
		if (m_processor) {
			const auto packets = CodeOnProcessor(places, ++m_sequence, bytes, 1000);
			bytes              = 0;
			for (const auto& p: packets) {
				bytes += p.size();
				if (pyrowave_decoder_push_packet(decoder, p.data(), p.size()) != PYROWAVE_SUCCESS) {
					return {};
				}
			}
			if (packets.empty() || pyrowave_decoder_decode_cpu_buffer_synchronous(decoder, &places) != PYROWAVE_SUCCESS) {
				return {};
			}
			packet.size = bytes;
		} else if (pyrowave_encoder_encode_cpu(coder, &places, &rate) != PYROWAVE_SUCCESS || pyrowave_encoder_compute_num_packets(coder, bits.size(), &count) != PYROWAVE_SUCCESS || count != 1 ||
		    pyrowave_encoder_packetize(coder, &packet, bits.size(), &count, bits.data(), bits.size()) != PYROWAVE_SUCCESS ||
		    pyrowave_decoder_push_packet(decoder, bits.data() + packet.offset, packet.size) != PYROWAVE_SUCCESS ||
		    pyrowave_decoder_decode_cpu_buffer_synchronous(decoder, &places) != PYROWAVE_SUCCESS) {
			return {};
		}
		bytes = packet.size;
		if (!full) {
			from[1] = Whole(from[1]);
			from[2] = Whole(from[2]);
		}
		return from;
	}

private:
	pyrowave_device                 m_device   = nullptr;
	std::array<pyrowave_encoder, 2> m_coders   = {};
	std::array<pyrowave_decoder, 2> m_decoders = {};
	bool                            m_processor = false;
	uint32_t                        m_sequence  = 0;
};

double Decibel(const Planes& a, const Planes& b, size_t first, size_t last) {
	double sum = 0;
	for (size_t plane = first; plane <= last; plane++) {
		for (size_t i = 0; i < POINTS; i++) {
			const double off = (double {1} * a[plane][i] - b[plane][i]) / static_cast<double>(MOST);
			sum += off * off;
		}
	}
	return -10 * std::log10(std::max(sum / static_cast<double>(POINTS * (last - first + 1)), 1e-10));
}

// How alike the two are in brightness, as an eye sees it (SSIM), in each square of 16 pixels; the lowest first. 1: the same.
std::vector<double> Alike(const Planes& a, const Planes& b) {
	constexpr size_t    SIDE = 16;
	std::vector<double> all;
	for (size_t y = 0; y + SIDE <= HEIGHT; y += SIDE) {
		for (size_t x = 0; x + SIDE <= WIDTH; x += SIDE) {
			double sa = 0, sb = 0, aa = 0, bb = 0, ab = 0;
			for (size_t i = 0; i < SIDE * SIDE; i++) {
				const size_t at = (y + i / SIDE) * WIDTH + x + i % SIDE;
				const double p = a[0][at] / double {MOST}, q = b[0][at] / double {MOST};
				sa += p, sb += q, aa += p * p, bb += q * q, ab += p * q;
			}
			constexpr double N = SIDE * SIDE, C1 = 0.0001, C2 = 0.0009;
			sa /= N, sb /= N;
			const double va = aa / N - sa * sa, vb = bb / N - sb * sb, both = ab / N - sa * sb;
			all.push_back((2 * sa * sb + C1) * (2 * both + C2) / ((sa * sa + sb * sb + C1) * (va + vb + C2)));
		}
	}
	std::sort(all.begin(), all.end());
	return all;
}

// ---- For the eye

struct Part {
	uint32_t x, y;
};
constexpr uint32_t PART_WIDTH = 230, PART_HEIGHT = 130, TIMES = 4, SPACE = 12;

// The part of the picture as it was, in half and in full colour, from left to right.
bool Save(const std::string& file, const std::array<const Planes*, 3>& what, const Way& way, const std::vector<Part>& parts) {
	const uint32_t        width = (PART_WIDTH * TIMES + SPACE) * 3 - SPACE, height = (PART_HEIGHT * TIMES + SPACE) * static_cast<uint32_t>(parts.size()) - SPACE;
	std::vector<uint32_t> out(size_t {width} * height, IM_COL32(128, 128, 128, 255));
	for (size_t row = 0; row < parts.size(); row++) {
		for (size_t column = 0; column < what.size(); column++) {
			for (uint32_t y = 0; y < PART_HEIGHT * TIMES; y++) {
				for (uint32_t x = 0; x < PART_WIDTH * TIMES; x++) {
					const size_t at = size_t {parts[row].y + y / TIMES} * WIDTH + parts[row].x + x / TIMES;
					const auto&  p  = *what[column];
					const float  l = static_cast<float>(p[0][at]) / MOST, cb = static_cast<float>(p[1][at]) / MOST - 0.5f, cr = static_cast<float>(p[2][at]) / MOST - 0.5f;
					const float  r = l + (2 - 2 * way.r) * cr, b = l + (2 - 2 * way.b) * cb, g = (l - way.r * r - way.b * b) / way.g;
					const auto   byte = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
					out[(row * (PART_HEIGHT * TIMES + SPACE) + y) * width + column * (PART_WIDTH * TIMES + SPACE) + x] = IM_COL32(byte(r), byte(g), byte(b), 255);
				}
			}
		}
	}
	SDL_Surface* const surface = SDL_CreateSurfaceFrom(static_cast<int>(width), static_cast<int>(height), SDL_PIXELFORMAT_ABGR8888, out.data(), static_cast<int>(width) * 4);
	const bool         ok      = surface != nullptr && SDL_SavePNG(surface, file.c_str());
	SDL_DestroySurface(surface);
	return ok;
}

struct Picture {
	std::string       name;
	Points            points;
	std::vector<Part> parts;
};

// The middle of one that is a file. Empty: it cannot be read, or is too small.
Points FromFile(const char* file) {
	SDL_Surface* const read    = SDL_LoadPNG(file);
	SDL_Surface* const surface = read != nullptr ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_ABGR8888) : nullptr;
	Points             points;
	if (surface != nullptr && surface->w >= static_cast<int>(WIDTH) && surface->h >= static_cast<int>(HEIGHT)) {
		const auto left = (static_cast<size_t>(surface->w) - WIDTH) / 2, top = (static_cast<size_t>(surface->h) - HEIGHT) / 2;
		points.resize(POINTS);
		for (size_t i = 0; i < POINTS; i++) {
			const auto* p = static_cast<const uint8_t*>(surface->pixels) + (top + i / WIDTH) * static_cast<size_t>(surface->pitch) + (left + i % WIDTH) * 4;
			points[i]     = {static_cast<float>(p[0]) / 255, static_cast<float>(p[1]) / 255, static_cast<float>(p[2]) / 255};
		}
	}
	SDL_DestroySurface(surface);
	SDL_DestroySurface(read);
	return points;
}

// What is left with fewer and fewer bytes: brightness in dB, and SSIM in the middle and where it is worst, in one square of twenty.
int Coarse(std::vector<Picture>& pictures, const std::string& folder) {
	Coder coder;
	if (!coder.Begin(true)) {
		std::printf("no graphics card, and no driver for the processor\n");
		return 77;
	}
	constexpr std::array THOUSANDTHS = {1000, 700, 500, 400, 300, 250, 200, 150, 100, 60};
	const auto           table       = [&](const char* title, const Way& way, bool full) {
		std::printf("\n%s, 4:%s, at so many thousandths of a bit a pixel: dB, SSIM / of the worst twentieth\n%-22s", title, full ? "4:4" : "2:0", "");
		for (const int bits: THOUSANDTHS) {
			std::printf(" %8d         ", bits);
		}
		std::printf("\n");
		for (const auto& picture: pictures) {
			const Planes was = ToPlanes(picture.points, way);
			std::printf("%-22s", picture.name.c_str());
			std::vector<Planes> seen;
			for (const int bits: THOUSANDTHS) {
				size_t bytes = POINTS * static_cast<size_t>(bits) / 8000;
				seen.push_back(coder.Through(was, full, bytes));
				if (seen.back()[0].empty()) {
					std::printf(" it does not work here\n");
					return false;
				}
				const auto alike = Alike(was, seen.back());
				std::printf(" %4.1f %.3f/%.3f ", Decibel(was, seen.back(), 0, 0), alike[alike.size() / 2], alike[alike.size() / 20]);
			}
			std::printf("\n");
			for (size_t i = 0; i < seen.size() && !folder.empty() && !full; i++) {
				std::string file = picture.name + (&way == &HDR ? "-hdr-" : "-") + std::to_string(THOUSANDTHS[i]) + ".png";
				std::replace(file.begin(), file.end(), ' ', '-');
				if (!Save(folder + "/" + file, {&was, seen.data(), &seen[i]}, way, picture.parts)) {
					std::printf("no picture could be written there\n");
					return false;
				}
			}
		}
		return true;
	};
	if (!table("SDR", SDR, false) || !table("SDR", SDR, true)) {
		return 1;
	}
	for (auto& picture: pictures) {
		ToPq(picture.points);
	}
	return table("HDR", HDR, false) ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	const bool        coarse = argc > 1 && std::string(argv[1]) == "coarse";
	const std::string folder = argc > (coarse ? 2 : 1) ? argv[coarse ? 2 : 1] : "";
	Coder             coder;
	if (!coarse && !coder.Begin()) {
		std::printf("no graphics card can code\n");
		return 77;
	}
	Drawing    drawing;
	const auto plain = [](float r, float g, float b) { return [=](uint32_t, uint32_t) { return Rgb {r, g, b}; }; };
	std::vector<Picture> pictures;
	pictures.push_back({"text on dark", drawing.Over(plain(0.05f, 0.06f, 0.08f), Text), {{40, 20}, {40, 330}}});
	pictures.push_back({"text on bright", drawing.Over(plain(0.90f, 0.90f, 0.87f), Text), {{40, 20}, {40, 330}}});
	pictures.push_back({"thin lines", drawing.Over(plain(0.12f, 0.12f, 0.13f), Lines), {{300, 430}, {980, 440}}});
	pictures.push_back({"HUD over a scene", drawing.Over(Scene, Hud), {{1490, 34}, {1620, 830}, {50, 920}}});
	pictures.push_back({"red on blue", drawing.Over(plain(0.05f, 0.10f, 0.75f), RedOnBlue), {{25, 20}, {25, 740}}});
	pictures.push_back({"the scene alone", drawing.Over(Scene, [](ImDrawList&, ImFont*) {}), {}});
	if (coarse) {
		pictures.back().parts = {{900, 500}, {300, 900}};
		for (int i = 3; i < argc; i++) {
			const std::string file = argv[i];
			pictures.push_back({"file " + std::to_string(i - 2), FromFile(argv[i]), {{845, 475}, {400, 700}}});
			if (pictures.back().points.empty()) {
				std::printf("%s cannot be read, or is too small\n", file.c_str());
				return 1;
			}
		}
		return Coarse(pictures, folder);
	}

	constexpr std::array RATES = {1.0, 1.25, 1.5, 1.75, 2.0};
	for (const bool hdr: {false, true}) {
		const double usual = hdr ? 1.25 : 1.0;
		std::printf("\n%s: brightness / colour in dB. 4:2:0 at %.2f bits a pixel, then 4:4:4 at so many times that\n%-18s %15s", hdr ? "HDR" : "SDR", usual, "", "4:2:0");
		for (const double rate: RATES) {
			std::printf(" %10.2f     ", rate);
		}
		std::printf("\n");
		for (auto& picture: pictures) {
			if (hdr) {
				ToPq(picture.points);
			}
			const Way&          way   = hdr ? HDR : SDR;
			const Planes        was   = ToPlanes(picture.points, way);
			const auto          bytes = static_cast<size_t>(static_cast<double>(POINTS) / 8 * usual);
			std::vector<Planes> seen;
			std::printf("%-18s", picture.name.c_str());
			for (size_t i = 0; i <= RATES.size(); i++) {
				size_t took = i == 0 ? bytes : static_cast<size_t>(static_cast<double>(bytes) * RATES[i - 1]);
				seen.push_back(coder.Through(was, i != 0, took));
				if (seen.back()[0].empty()) {
					std::printf(" it does not work here\n");
					return 1;
				}
				std::printf(" %5.1f / %5.1f  ", Decibel(was, seen.back(), 0, 0), Decibel(was, seen.back(), 1, 2));
			}
			std::printf("\n");
			for (size_t rate = 1; rate < seen.size() && !folder.empty() && !hdr && !picture.parts.empty(); rate++) {
				std::string file = picture.name;
				std::replace(file.begin(), file.end(), ' ', '-');
				char times[16];
				std::snprintf(times, sizeof(times), "-%.2f.png", RATES[rate - 1]);
				if (!Save(folder + "/" + file + times, {&was, seen.data(), &seen[rate]}, way, picture.parts)) {
					std::printf("no picture could be written there\n");
					return 1;
				}
			}
		}
	}
	return 0;
}
