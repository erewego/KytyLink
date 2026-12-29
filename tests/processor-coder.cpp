#include "processor-coder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace {

constexpr int      LEVELS  = 5;
constexpr uint32_t QUANTS  = 16;  // so many ways to code a block: with none of its planes left out, one, and so on
constexpr uint32_t BUCKETS = 128; // the ways of all blocks, by how much worse the picture gets for each word saved

struct Plane {
	uint32_t           width = 0, height = 0;
	std::vector<float> at;
};

// The CDF 9/7 wavelets in one direction: `count` numbers, `step` apart. The low half goes to the front.
void Transform(float* const from, size_t count, size_t step, std::vector<float>& line) {
	line.resize(count);
	for (size_t i = 0; i < count; i++) {
		line[i] = from[i * step];
	}
	const auto lift = [&](size_t first, float by) {
		for (size_t i = first; i < count; i += 2) {
			line[i] += by * (line[i == 0 ? 1 : i - 1] + line[i + 1 == count ? count - 2 : i + 1]); // (mirrored at the ends)
		}
	};
	lift(1, -1.586134342059924f);
	lift(0, -0.052980118572961f);
	lift(1, 0.882911075530934f);
	lift(0, 0.443506852043971f);
	constexpr float K = 1.230174104914001f;
	for (size_t i = 0; i < count / 2; i++) {
		from[i * step]               = line[i * 2] / K;
		from[(count / 2 + i) * step] = line[i * 2 + 1] * K;
	}
}

// Of the four bands LL, HL, LH, HH of a level.
float Resolution(int level, bool colour, int band) {
	return static_cast<float>(1 << (8 + (band == 0 ? 2 : band < 3 ? 1 : 0) + level - (colour ? 1 : 0)));
}
float DistortionScale(int level, bool colour, int band, bool half) {
	const float across = (band & 1) != 0 ? 0.75f : 0.25f, down = (band & 2) != 0 ? 0.75f : 0.25f;
	const float cycles = std::max(std::sqrt(across * across + down * down) * 0.34f * 96.0f * std::exp2(-static_cast<float>(level)), 8.0f);
	float       eye    = 2.6f * (0.0192f + 0.114f * cycles) * std::exp(-std::pow(0.114f * cycles, 1.1f));
	if (colour && level != LEVELS - 1 && half) {
		eye *= 0.6f;
	}
	const float weight = eye * Resolution(level, colour, band);
	return weight * weight / 256.0f;
}
uint8_t QuantCode(float scale) { // three bits behind the point, and the exponent from 2^4 down
	int         e = 0;
	const float m = std::frexp(scale, &e); // from 0.5 to 1
	return static_cast<uint8_t>((4 - (e - 1)) << 3 | static_cast<int>((m * 2 - 1) * 8));
}
float QuantScale(uint8_t code) {
	return std::ldexp(static_cast<float>(8 + (code & 7)) / 8.0f, 4 - (code >> 3));
}
int Bits(uint32_t value) {
	int bits = 0;
	for (; value != 0; value >>= 1u) {
		bits++;
	}
	return bits;
}

struct Small { // 8x8
	std::array<float, 64>    value {}; // in steps, in the order of the stream
	std::array<uint32_t, 64> size {};
	std::array<uint32_t, 8>  most {}; // of each eight
	uint32_t                 bits  = 0; // of the largest
	uint8_t                  scale = 6;
	float                    worth = 1; // of an error of one step, squared

	[[nodiscard]] int Low(uint32_t quant) const { return std::max(static_cast<int>(bits) - static_cast<int>(quant) - 3, 0); } // planes that all eights have
	[[nodiscard]] int Planes(uint32_t eight, uint32_t quant) const { return Low(quant) + Bits(most[eight] >> quant >> Low(quant)); }
	[[nodiscard]] uint32_t Cost(uint32_t quant) const { // bits
		if (quant >= bits) {
			return 0;
		}
		uint32_t cost = 24;
		for (uint32_t i = 0; i < 8; i++) {
			cost += static_cast<uint32_t>(Planes(i, quant)) * 8;
		}
		for (const uint32_t s: size) {
			cost += s >> quant != 0 ? 1 : 0;
		}
		return cost;
	}
	[[nodiscard]] float Error(uint32_t quant) const {
		if (quant == 0 || bits == 0) {
			return 0;
		}
		float sum = 0;
		for (const float v: value) {
			const float all  = std::abs(v);
			const float left = quant >= bits ? 0 : std::floor(std::ldexp(all, -static_cast<int>(quant)));
			const float off  = all - (left != 0 ? std::trunc(std::ldexp(left + 0.5f, static_cast<int>(quant))) : 0);
			sum += off * off;
		}
		return std::min(sum * worth, 60000.0f);
	}
};
struct Large { // 32x32
	std::array<Small, 16> small;
	uint8_t               code  = 0;
	uint32_t              quant = 0;

	[[nodiscard]] uint32_t Words(uint32_t with) const {
		uint32_t bits = 0;
		for (const auto& s: small) {
			bits += s.Cost(with);
		}
		return bits != 0 ? (bits + 64 + 31) / 32 : 0;
	}
};

Small SmallAt(const Plane& band, uint32_t x, uint32_t y, float steps, float distortion) {
	Small s;
	float most = 0;
	for (uint32_t i = 0; i < 64; i++) {
		const uint32_t column = x + ((i >> 1u & 3u) | (i >> 5u & 1u) << 2u), row = y + ((i & 1u) | (i >> 3u & 3u) << 1u);
		s.value[i]            = column < band.width && row < band.height ? band.at[size_t {row} * band.width + column] * steps : 0;
		most                  = std::max(most, std::abs(s.value[i]));
	}
	float by = 1;
	if (most >= 1) { // so that the largest one uses all of its planes
		int e = 0;
		std::frexp(most - 0.25f, &e);
		s.scale = static_cast<uint8_t>(std::ceil((most / (std::ldexp(1.0f, e) - 0.25f) - 0.25f) * 8));
		by      = 1 / (static_cast<float>(s.scale) / 8 + 0.25f);
	}
	for (uint32_t i = 0; i < 64; i++) {
		s.value[i] *= by;
		s.size[i]     = static_cast<uint32_t>(std::abs(s.value[i]));
		s.most[i / 8] = std::max(s.most[i / 8], s.size[i]);
	}
	s.bits  = static_cast<uint32_t>(Bits(static_cast<uint32_t>(most * by)));
	s.worth = distortion / (steps * by * steps * by);
	return s;
}

// So many words have to go: those first whose loss does the least harm.
void Choose(std::vector<Large>& blocks, size_t most_words) {
	struct Way {
		uint32_t block = 0, quant = 0, saves = 0;
	};
	std::vector<std::vector<Way>> buckets(BUCKETS);
	size_t                        words = 0;
	for (uint32_t b = 0; b < blocks.size(); b++) {
		const uint32_t all    = blocks[b].Words(0);
		uint32_t       before = all, bucket = 0;
		words += all;
		for (uint32_t quant = 1; quant < QUANTS && before != 0; quant++) {
			const uint32_t cost  = blocks[b].Words(quant);
			float          error = 0;
			for (const auto& s: blocks[b].small) {
				error += s.Error(quant);
			}
			const float place = cost == all || error <= 0 ? 0 : std::max(60.5f + 2 * std::log2(error / static_cast<float>(all - cost)), 0.0f);
			bucket            = std::max(std::min(static_cast<uint32_t>(place), BUCKETS - QUANTS + quant), bucket + 1);
			if (cost != before) {
				buckets[bucket].push_back({b, quant, before - cost});
			}
			before = cost;
		}
	}
	size_t saved = 0;
	for (const auto& bucket: buckets) {
		for (const Way& way: bucket) {
			if (saved + most_words >= words) {
				return;
			}
			blocks[way.block].quant = std::max(blocks[way.block].quant, way.quant);
			saved += way.saves;
		}
	}
}

void Put(std::vector<uint8_t>& to, uint32_t value, uint32_t bytes) {
	for (uint32_t i = 0; i < bytes; i++) {
		to.push_back(static_cast<uint8_t>(value >> (8 * i)));
	}
}

std::vector<uint8_t> Pack(const Large& block, uint32_t index, uint32_t sequence) {
	std::vector<uint8_t> words, scales, planes, signs;
	uint32_t             ballot = 0, sign_count = 0;
	for (uint32_t n = 0; n < block.small.size(); n++) {
		const Small& s = block.small[n];
		if (s.Cost(block.quant) == 0) {
			continue;
		}
		ballot |= 1u << n;
		const auto low  = static_cast<uint32_t>(s.Low(block.quant));
		uint32_t   word = 0;
		for (uint32_t i = 0; i < 8; i++) {
			const auto count = static_cast<uint32_t>(s.Planes(i, block.quant));
			word |= (count - low) << (2 * i);
			for (uint32_t plane = count; plane-- > 0;) {
				uint32_t eight = 0;
				for (uint32_t k = 0; k < 8; k++) {
					eight |= (s.size[i * 8 + k] >> block.quant >> plane & 1u) << k;
				}
				planes.push_back(static_cast<uint8_t>(eight));
			}
			for (uint32_t k = i * 8; k < i * 8 + 8; k++) {
				if (s.size[k] >> block.quant != 0) {
					if (sign_count % 8 == 0) {
						signs.push_back(0);
					}
					signs.back() = static_cast<uint8_t>(signs.back() | (s.value[k] < 0 ? 1u : 0u) << (sign_count++ % 8));
				}
			}
		}
		Put(words, word, 2);
		scales.push_back(static_cast<uint8_t>(low | uint32_t {s.scale} << 4u));
	}
	std::vector<uint8_t> all;
	const uint32_t       count = block.Words(block.quant), exponent = block.code >> 3u;
	Put(all, ballot | count << 16u | sequence << 28u, 4);
	Put(all, ((exponent - std::min(exponent, block.quant)) << 3u | (block.code & 7u)) | index << 8u, 4);
	for (const auto* part: {&words, &scales, &planes, &signs}) {
		all.insert(all.end(), part->begin(), part->end());
	}
	all.resize(size_t {count} * 4);
	return all;
}

} // namespace

std::vector<std::vector<uint8_t>> CodeOnProcessor(const pyrowave_cpu_buffer& from, uint32_t sequence, size_t bytes, size_t most_packet) {
	const bool full = from.format == PYROWAVE_CPU_BUFFER_FORMAT_YUV444P || from.format == PYROWAVE_CPU_BUFFER_FORMAT_YUV444P16;
	const bool wide = from.format == PYROWAVE_CPU_BUFFER_FORMAT_YUV420P16 || from.format == PYROWAVE_CPU_BUFFER_FORMAT_YUV444P16;
	const auto width = static_cast<uint32_t>(from.width), height = static_cast<uint32_t>(from.height);
	const auto aligned = [](uint32_t size) { return std::max((size + 31) / 32 * 32, 128u); };
	// Each level of each of the three parts, as four bands.
	std::array<std::array<std::array<Plane, 4>, LEVELS>, 3> bands;
	std::vector<float>                                      line;
	for (uint32_t part = 0; part < 3; part++) {
		const uint32_t less = part != 0 && !full ? 2 : 1;
		Plane          p {.width = aligned(width) / less, .height = aligned(height) / less, .at = {}};
		p.at.resize(size_t {p.width} * p.height);
		for (uint32_t y = 0; y < p.height; y++) {
			const auto* const row = static_cast<const uint8_t*>(from.data[part]) + std::min(y, height / less - 1) * from.row_stride_in_bytes[part];
			for (uint32_t x = 0; x < p.width; x++) {
				const uint32_t column = std::min(x, width / less - 1);
				uint16_t       value  = row[column * (wide ? 2 : 1)];
				if (wide) {
					std::memcpy(&value, row + size_t {column} * 2, 2);
				}
				p.at[size_t {y} * p.width + x] = static_cast<float>(value) / (wide ? 65535.0f : 255.0f) - 0.5f;
			}
		}
		for (int level = less == 2 ? 1 : 0; level < LEVELS; level++) {
			for (uint32_t y = 0; y < p.height; y++) {
				Transform(&p.at[size_t {y} * p.width], p.width, 1, line);
			}
			for (uint32_t x = 0; x < p.width; x++) {
				Transform(&p.at[x], p.height, p.width, line);
			}
			const uint32_t w = p.width / 2, h = p.height / 2;
			for (uint32_t band = 0; band < 4; band++) {
				auto& to = bands[part][static_cast<size_t>(level)][band];
				to       = {.width = w, .height = h, .at = std::vector<float>(size_t {w} * h)};
				for (uint32_t y = 0; y < h; y++) {
					std::copy_n(p.at.begin() + static_cast<std::ptrdiff_t>(size_t {y + (band / 2) * h} * p.width + band % 2 * w), w, to.at.begin() + static_cast<std::ptrdiff_t>(size_t {y} * w));
				}
			}
			p = bands[part][static_cast<size_t>(level)][0];
		}
	}
	std::vector<Large> blocks;
	for (int level = LEVELS - 1; level >= 0; level--) {
		for (uint32_t part = 0; part < 3; part++) {
			for (int band = level == LEVELS - 1 ? 0 : 1; band < 4; band++) {
				const auto& b = bands[part][static_cast<size_t>(level)][static_cast<size_t>(band)];
				if (b.at.empty()) {
					continue;
				}
				const uint8_t code  = QuantCode(1 / std::min(4096.0f, Resolution(level, part != 0, band)));
				const float   harm  = DistortionScale(level, part != 0, band, !full), steps = 1 / QuantScale(code);
				for (uint32_t y = 0; y < b.height; y += 32) {
					for (uint32_t x = 0; x < b.width; x += 32) {
						auto& block = blocks.emplace_back();
						block.code  = code;
						for (uint32_t i = 0; i < 16; i++) {
							block.small[i] = SmallAt(b, x + i % 4 * 8, y + i / 4 * 8, steps, harm);
						}
					}
				}
			}
		}
	}
	constexpr size_t HEADER = 8;
	Choose(blocks, (bytes - std::min(bytes, HEADER)) / 4);
	std::vector<std::vector<uint8_t>> packets(1);
	uint32_t                          count = 0;
	for (const auto& b: blocks) {
		count += b.Words(b.quant) != 0 ? 1 : 0;
	}
	sequence &= 7u;
	Put(packets[0], (width - 1) | (height - 1) << 14u | sequence << 28u | 1u << 31u, 4);
	Put(packets[0], count | (full ? 1u : 0u) << 26u, 4);
	for (uint32_t i = 0; i < blocks.size(); i++) {
		if (blocks[i].Words(blocks[i].quant) == 0) {
			continue;
		}
		const auto packed = Pack(blocks[i], i, sequence);
		if (packets.back().size() + packed.size() > most_packet) {
			packets.emplace_back();
		}
		packets.back().insert(packets.back().end(), packed.begin(), packed.end());
	}
	return packets;
}
