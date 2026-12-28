#include "made-up-video.h"

#include <volk.h>

#include <pyrowave.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr float    TURN         = 6.2831853f;
constexpr uint32_t NUMBER_BITS  = 16;
constexpr int      COARSE_BANDS = 3;

float Wave(float x) {
	return 0.5f + 0.4f * std::sin(TURN * x);
}

// Where an even place lies in a squeezed eye: twice as fine in the middle as at the edges.
float Squeezed(float at) {
	return at - 0.33f * std::sin(TURN * at) / TURN;
}
// And the other way round.
float Even(float squeezed) {
	float at = squeezed;
	for (int i = 0; i < 24; i++) {
		at = squeezed + 0.33f * std::sin(TURN * at) / TURN;
	}
	return at;
}

uint8_t Byte(float x) {
	return static_cast<uint8_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f));
}

} // namespace

std::array<float, 3> MadeUpColour(const MadeUpVideo& video, uint32_t frame, int eye, float across, float down) {
	const float t = static_cast<float>(frame % 600) / 120.0f;
	if (video.marks) {
		// The number: squares along the upper edge, white for 1, the first one always white, the last always black.
		const float square = 1.0f / 24;
		if (down < 0.06f && across < square * (NUMBER_BITS + 2)) {
			const auto  at = static_cast<uint32_t>(across / square);
			const float on = at == 0 || (at <= NUMBER_BITS && (frame >> (at - 1) & 1u) != 0) ? 1.0f : 0.0f;
			return {on, on, on};
		}
		const float x = 0.5f + 0.4f * std::sin(TURN * t / 3) - across;
		if (std::fabs(x) < 0.05f && std::fabs(down - 0.6f) < 0.08f) {
			return {1.0f, 0.55f, 0.1f};
		}
	}
	std::array c {Wave(1.5f * across + down + t), Wave(across - 1.5f * down + 0.3f - t), Wave(2.0f * down + 0.6f + 0.5f * across + t)};
	if (eye == 1) { // clearly another one
		c = {1 - c[0], c[2] * 0.5f, 1 - c[1]};
	}
	return c;
}

std::vector<uint8_t> MadeUpPixels(const MadeUpVideo& video, uint32_t frame) {
	const int            eyes = video.eyes ? 2 : 1;
	const uint32_t       all  = video.width * static_cast<uint32_t>(eyes);
	std::vector<uint8_t> rgba(size_t {all} * video.height * 4);
	std::vector<float>   across(video.width);
	for (uint32_t x = 0; x < video.width; x++) {
		const float at = (static_cast<float>(x) + 0.5f) / static_cast<float>(video.width);
		across[x]      = video.columns != 0 ? Even(at) : at;
	}
	for (uint32_t y = 0; y < video.height; y++) {
		const float at   = (static_cast<float>(y) + 0.5f) / static_cast<float>(video.height);
		const float down = video.rows != 0 ? Even(at) : at;
		for (uint32_t x = 0; x < all; x++) {
			const auto c  = MadeUpColour(video, frame, static_cast<int>(x / video.width), across[x % video.width], down);
			uint8_t*   to = &rgba[(size_t {y} * all + x) * 4];
			to[0]         = Byte(c[0]);
			to[1]         = Byte(c[1]);
			to[2]         = Byte(c[2]);
			to[3]         = 255;
		}
	}
	return rgba;
}

std::vector<uint16_t> MadeUpTables(const MadeUpVideo& video) {
	std::vector<uint16_t> places;
	for (int eye = 0; eye < 2 && video.columns != 0; eye++) {
		for (const uint32_t count: {video.columns, video.rows}) {
			for (uint32_t i = 0; i < count; i++) {
				places.push_back(static_cast<uint16_t>(std::lround(Squeezed((static_cast<float>(i) + 0.5f) / static_cast<float>(count)) * 65535.0f)));
			}
		}
	}
	return places;
}

uint32_t ReadMadeUpNumber(std::span<const uint8_t> rgba, uint32_t width, uint32_t height) {
	uint32_t number = 0;
	for (uint32_t bit = 0; bit < NUMBER_BITS; bit++) {
		const auto x = static_cast<size_t>((static_cast<float>(bit) + 1.5f) / 24 * static_cast<float>(width));
		const auto y = static_cast<size_t>(0.03f * static_cast<float>(height));
		number |= rgba[(y * width + x) * 4 + 1] >= 128 ? 1u << bit : 0u;
	}
	return number;
}

struct MadeUpCoder::Parts {
	pyrowave_device      device = nullptr;
	pyrowave_encoder     coder  = nullptr;
	int                  width  = 0;
	int                  height = 0;
	std::vector<uint8_t> planes;
	std::vector<uint8_t> bits;
};

MadeUpCoder::MadeUpCoder(): m(std::make_unique<Parts>()) {}

MadeUpCoder::~MadeUpCoder() {
	if (m->coder != nullptr) {
		pyrowave_encoder_destroy(m->coder);
	}
	if (m->device != nullptr) {
		pyrowave_device_destroy(m->device);
	}
}

bool MadeUpCoder::Begin() {
	if (m->device == nullptr && pyrowave_create_default_device(&m->device) != PYROWAVE_SUCCESS) {
		m->device = nullptr;
		return false;
	}
	MadeUpPicture small; // a card that can show pictures may still not be able to make them
	return Make({.width = 128, .height = 128}, 1, 100000, small);
}

bool MadeUpCoder::Make(const MadeUpVideo& video, uint32_t frame, size_t bytes, MadeUpPicture& picture, size_t most_packet) {
	KytyLink::PictureFacts facts;
	facts.frame = frame;
	(video.eyes ? facts.eye_width : facts.flat_width)   = video.width;
	(video.eyes ? facts.eye_height : facts.flat_height) = video.height;
	const uint32_t shown = video.width * (video.eyes ? 2 : 1);
	facts.coded_width    = shown + shown % 2;
	facts.coded_height   = video.height + video.height % 2;
	facts.columns        = video.columns;
	facts.rows           = video.rows;
	auto rgba            = MadeUpPixels(video, frame);
	if (facts.coded_width != shown || facts.coded_height != video.height) { // what is beyond the picture must not be seen: green
		std::vector<uint8_t> larger(size_t {facts.coded_width} * facts.coded_height * 4);
		for (size_t i = 1; i < larger.size(); i += 4) {
			larger[i] = 255;
		}
		for (uint32_t y = 0; y < video.height; y++) {
			std::memcpy(&larger[size_t {y} * facts.coded_width * 4], &rgba[size_t {y} * shown * 4], size_t {shown} * 4);
		}
		rgba = std::move(larger);
	}
	return Code(rgba, facts, MadeUpTables(video), bytes, picture, most_packet);
}

bool MadeUpCoder::Code(std::span<const uint8_t> rgba, const KytyLink::PictureFacts& facts, std::span<const uint16_t> tables, size_t bytes, MadeUpPicture& picture, size_t most_packet) {
	const auto   width  = static_cast<int>(facts.coded_width);
	const auto   height = static_cast<int>(facts.coded_height);
	const size_t count  = size_t {facts.coded_width} * facts.coded_height;
	if (m->device == nullptr || count == 0 || width % 2 != 0 || height % 2 != 0 || rgba.size() < count * 4) {
		return false;
	}
	if (m->coder == nullptr || m->width != width || m->height != height) {
		if (m->coder != nullptr) {
			pyrowave_encoder_destroy(m->coder);
			m->coder = nullptr;
		}
		const pyrowave_encoder_create_info info {m->device, width, height, PYROWAVE_CHROMA_SUBSAMPLING_420};
		if (pyrowave_encoder_create(&info, &m->coder) != PYROWAVE_SUCCESS) {
			m->coder = nullptr;
			return false;
		}
		m->width  = width;
		m->height = height;
	}

	// BT.709, all 256 steps; colour is the mean of each four pixels.
	m->planes.resize(count + count / 2);
	uint8_t* const y  = m->planes.data();
	uint8_t* const cb = y + count;
	uint8_t* const cr = cb + count / 4;
	for (size_t row = 0; row < facts.coded_height; row += 2) {
		for (size_t column = 0; column < facts.coded_width; column += 2) {
			float sum_cb = 0;
			float sum_cr = 0;
			for (size_t k = 0; k < 4; k++) {
				const size_t at = (row + k / 2) * facts.coded_width + column + k % 2;
				const auto   r  = static_cast<float>(rgba[at * 4]);
				const auto   g  = static_cast<float>(rgba[at * 4 + 1]);
				const auto   b  = static_cast<float>(rgba[at * 4 + 2]);
				const float  l  = 0.2126f * r + 0.7152f * g + 0.0722f * b;
				y[at]           = static_cast<uint8_t>(l + 0.5f);
				sum_cb += (b - l) / 1.8556f;
				sum_cr += (r - l) / 1.5748f;
			}
			const size_t at = row / 2 * (facts.coded_width / 2) + column / 2;
			// The middle is a half, and not one of the 256 steps.
			cb[at] = static_cast<uint8_t>(std::clamp(sum_cb / 4 + 128.0f, 0.0f, 255.0f));
			cr[at] = static_cast<uint8_t>(std::clamp(sum_cr / 4 + 128.0f, 0.0f, 255.0f));
		}
	}
	pyrowave_cpu_buffer from {};
	const size_t        half = facts.coded_width / 2;
	from.data[0]             = y;
	from.data[1]             = cb;
	from.data[2]             = cr;
	for (size_t i = 0; i < 3; i++) {
		from.row_stride_in_bytes[i] = i == 0 ? facts.coded_width : half;
		from.plane_size_in_bytes[i] = i == 0 ? count : count / 4;
	}
	from.width  = width;
	from.height = height;
	from.format = PYROWAVE_CPU_BUFFER_FORMAT_YUV420P;

	const pyrowave_rate_control rate {bytes};
	size_t                      packets = 0;
	size_t                      coarse  = 0;
	if (pyrowave_encoder_encode_cpu(m->coder, &from, &rate) != PYROWAVE_SUCCESS ||
	    pyrowave_encoder_compute_num_packets(m->coder, most_packet, &packets) != PYROWAVE_SUCCESS ||
	    pyrowave_encoder_compute_num_critical_packets(m->coder, COARSE_BANDS, most_packet, 0, &coarse) != PYROWAVE_SUCCESS) {
		return false;
	}
	std::vector<pyrowave_packet> list(packets);
	m->bits.resize(packets * most_packet + bytes); // (some packets are larger)
	if (pyrowave_encoder_packetize(m->coder, list.data(), most_packet, &packets, m->bits.data(), m->bits.size()) != PYROWAVE_SUCCESS) {
		return false;
	}
	picture        = {};
	picture.facts  = facts;
	picture.coarse = static_cast<uint32_t>(std::min(coarse, packets));
	for (const uint16_t place: tables) {
		picture.tables.push_back(static_cast<uint8_t>(place));
		picture.tables.push_back(static_cast<uint8_t>(place >> 8u));
	}
	for (size_t i = 0; i < packets; i++) {
		picture.packets.emplace_back(m->bits.begin() + static_cast<std::ptrdiff_t>(list[i].offset), m->bits.begin() + static_cast<std::ptrdiff_t>(list[i].offset + list[i].size));
	}
	return true;
}
