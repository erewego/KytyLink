#ifndef KYTYLINK_TESTS_MADE_UP_TITLE_H_
#define KYTYLINK_TESTS_MADE_UP_TITLE_H_

#include "session/hostSession.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

// What a title and the emulator's menu would give, for a host without either.

// Pictures of made-up bytes: as large as was asked for, each one different, and it can be told whether one arrived as it was made. A decoder makes
// nothing of them.
class MadeUpPictures {
public:
	static constexpr uint32_t COARSE_PART = 12; // of the packets one in so many
	static constexpr uint32_t LARGE       = 5;  // of the first ones each other one is larger than was asked for, as PyroWave has it with those

	KytyLink::PictureFacts facts;

	// Until the next call.
	KytyLink::CoderOutput Next(const KytyLink::PictureWanted& wanted) {
		m_frame++;
		facts              = {};
		facts.frame        = m_frame;
		facts.codec        = wanted.codec;
		facts.colour       = wanted.colour;
		facts.coded_width  = (wanted.width + 63) & ~63u;
		facts.coded_height = (wanted.height + 63) & ~63u;
		facts.code_us      = 1000;
		if (wanted.eyes) {
			facts.eye_width  = wanted.width / 2;
			facts.eye_height = wanted.height;
		} else {
			facts.flat_width  = wanted.width;
			facts.flat_height = wanted.height;
		}
		m_bytes.resize(wanted.bytes);
		m_packets.clear();
		for (uint32_t at = 0; at < wanted.bytes;) {
			const auto     index = static_cast<uint32_t>(m_packets.size());
			const uint32_t most  = std::max(wanted.most_packet - (m_frame * 7 + index * 131) % 300, 16u); // a coder does not fill them evenly
			const uint32_t large = wanted.bytes > 20000 && index < LARGE && index % 2 == 0 ? wanted.most_packet * (index / 2 + 1) + 100 : 0;
			const uint32_t size  = std::min(std::max(most, large), wanted.bytes - at);
			std::memset(m_bytes.data() + at, static_cast<uint8_t>(m_frame + index), size);
			if (size >= 8) {
				std::memcpy(m_bytes.data() + at, &m_frame, 4);
				std::memcpy(m_bytes.data() + at + 4, &index, 4);
			}
			m_packets.push_back({at, size});
			at += size;
		}
		return {.bytes = m_bytes, .packets = m_packets, .coarse = static_cast<uint32_t>(m_packets.size()) / COARSE_PART};
	}

	// Whether every packet that is there is the one that was made for this place of this picture.
	static bool IsRight(uint64_t frame, std::span<const std::span<const uint8_t>> packets) {
		for (uint32_t i = 0; i < packets.size(); i++) {
			const auto p = packets[i];
			uint32_t   said[2];
			if (p.size() < 8) {
				continue; // missing, or the short end
			}
			std::memcpy(said, p.data(), 8);
			const auto fill = static_cast<uint8_t>(said[0] + i);
			if (said[0] != static_cast<uint32_t>(frame) || said[1] != i || std::any_of(p.begin() + 8, p.end(), [&](uint8_t b) { return b != fill; })) {
				return false;
			}
		}
		return true;
	}

private:
	uint32_t                           m_frame = 0;
	std::vector<uint8_t>               m_bytes;
	std::vector<KytyLink::PacketPlace> m_packets;
};

// A panel with a bar that moves: a part of it changes with each step.
class MadeUpMenu {
public:
	static constexpr uint32_t WIDTH = 480, HEIGHT = 270, BAR_Y = 200, BAR_HEIGHT = 12;

	MadeUpMenu(): m_rgba(size_t {WIDTH} * HEIGHT * 4) {
		for (uint32_t y = 0; y < HEIGHT; y++) {
			for (uint32_t x = 0; x < WIDTH; x++) {
				const bool line = y % 30 == 10 && x > 20 && x < 300; // as if there were text
				Set(x, y, line ? 0xffe0e0e0u : 0xc0281c10u);
			}
		}
		Step();
	}

	void Step() {
		m_step++;
		for (uint32_t y = BAR_Y; y < BAR_Y + BAR_HEIGHT; y++) {
			for (uint32_t x = 0; x < WIDTH; x++) {
				Set(x, y, x < m_step * 5 % WIDTH ? 0xff868f0fu : 0xc0281c10u);
			}
		}
	}
	[[nodiscard]] KytyLink::OverlayPicture Whole(bool wants_input) const {
		return {.rgba        = m_rgba.data(),
		        .stride      = size_t {WIDTH} * 4,
		        .width       = WIDTH,
		        .height      = HEIGHT,
		        .part_width  = WIDTH,
		        .part_height = HEIGHT,
		        .wants_input = wants_input};
	}
	[[nodiscard]] KytyLink::OverlayPicture Bar(bool wants_input) const {
		auto p        = Whole(wants_input);
		p.y           = BAR_Y;
		p.part_height = BAR_HEIGHT;
		return p;
	}
	[[nodiscard]] const std::vector<uint8_t>& Rgba() const { return m_rgba; }

private:
	void Set(uint32_t x, uint32_t y, uint32_t abgr) { std::memcpy(m_rgba.data() + (size_t {y} * WIDTH + x) * 4, &abgr, 4); }

	uint32_t             m_step = 0;
	std::vector<uint8_t> m_rgba;
};

#endif // KYTYLINK_TESTS_MADE_UP_TITLE_H_
