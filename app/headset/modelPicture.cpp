#include "app/headset/modelPicture.h"

#include "protocol/room.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_surface.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

namespace KytyLink {

namespace {

constexpr std::array<uint8_t, 8> PNG_BEGINS  = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
constexpr std::array<uint8_t, 8> KTX2_BEGINS = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB};

struct Size {
	uint32_t width  = 0;
	uint32_t height = 0;
	uint32_t parts  = 3; // colours, of a JPEG
};

uint32_t Big(std::span<const uint8_t> bytes, size_t at, size_t count) {
	uint32_t number = 0;
	for (size_t i = 0; i < count; i++) {
		number = number << 8u | bytes[at + i];
	}
	return number;
}

Size SizeOfPng(std::span<const uint8_t> bytes) {
	constexpr std::array<uint8_t, 8> HEAD = {0, 0, 0, 13, 'I', 'H', 'D', 'R'};
	return bytes.size() < 26 || !std::ranges::equal(bytes.subspan(8, 8), HEAD) ? Size {} : Size {Big(bytes, 16, 4), Big(bytes, 20, 4)};
}

// Its first frame says it. All before that are pieces with their length.
Size SizeOfJpeg(std::span<const uint8_t> bytes) {
	for (size_t at = 2; at + 4 <= bytes.size();) {
		if (bytes[at] != 0xFF) {
			return {};
		}
		const uint8_t kind = bytes[at + 1];
		if (kind == 0xFF) { // it may be stretched by these
			at++;
			continue;
		}
		if (kind >= 0xC0 && kind <= 0xCF && kind != 0xC4 && kind != 0xC8 && kind != 0xCC) {
			return at + 10 > bytes.size() ? Size {} : Size {Big(bytes, at + 7, 2), Big(bytes, at + 5, 2), bytes[at + 9]};
		}
		if (kind == 0xD9 || kind == 0xDA) {
			return {};
		}
		at += 2 + (kind == 0x01 || (kind >= 0xD0 && kind <= 0xD8) ? size_t {0} : size_t {Big(bytes, at + 2, 2)});
	}
	return {};
}

struct Curve {
	std::array<float, 256>    light {};
	std::array<uint8_t, 4096> number {};

	Curve() {
		for (size_t i = 0; i < light.size(); i++) {
			const float c = static_cast<float>(i) / 255;
			light[i]      = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
		}
		for (size_t i = 0; i < number.size(); i++) {
			const float l = static_cast<float>(i) / static_cast<float>(number.size() - 1);
			number[i]     = static_cast<uint8_t>(std::lround(255 * (l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1 / 2.4f) - 0.055f)));
		}
	}
	[[nodiscard]] uint8_t Number(float l) const { return number[static_cast<size_t>(std::clamp(l, 0.0f, 1.0f) * static_cast<float>(number.size() - 1) + 0.5f)]; }
};

// Of each two by two pixels one, as light. (Of an odd edge the last line is left out, but for a picture of one line.)
void Halve(const uint8_t* from, uint32_t width, uint32_t height, uint8_t* to) {
	static const Curve CURVE;
	const uint32_t     half_width  = std::max(width / 2, 1u);
	const uint32_t     half_height = std::max(height / 2, 1u);
	for (uint32_t y = 0; y < half_height; y++) {
		const uint8_t* const above = from + size_t {y} * 2 * width * 4;
		const uint8_t* const below = from + size_t {std::min(y * 2 + 1, height - 1)} * width * 4;
		for (uint32_t x = 0; x < half_width; x++, to += 4) {
			const size_t left  = size_t {x} * 8;
			const size_t right = size_t {std::min(x * 2 + 1, width - 1)} * 4;
			for (size_t k = 0; k < 3; k++) {
				to[k] = CURVE.Number((CURVE.light[above[left + k]] + CURVE.light[above[right + k]] + CURVE.light[below[left + k]] + CURVE.light[below[right + k]]) / 4);
			}
			to[3] = static_cast<uint8_t>((above[left + 3] + above[right + 3] + below[left + 3] + below[right + 3] + 2) / 4);
		}
	}
}

bool UnpackPng(std::span<const uint8_t> bytes, Size size, uint8_t* rgba) {
	SDL_IOStream* const from     = SDL_IOFromConstMem(bytes.data(), bytes.size());
	SDL_Surface* const  unpacked = from != nullptr ? SDL_LoadPNG_IO(from, true) : nullptr;
	const int           width    = static_cast<int>(size.width);
	const int           height   = static_cast<int>(size.height);
	SDL_Surface* const  to       = unpacked != nullptr ? SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, rgba, width * 4) : nullptr;
	const bool          right    = to != nullptr && unpacked->w == width && unpacked->h == height && SDL_SetSurfaceBlendMode(unpacked, SDL_BLENDMODE_NONE) && SDL_BlitSurface(unpacked, nullptr, to, nullptr);
	SDL_DestroySurface(to);
	SDL_DestroySurface(unpacked);
	return right;
}

} // namespace

PictureKind KindOf(std::span<const uint8_t> bytes) {
	const auto begins = [&](std::span<const uint8_t> with) { return bytes.size() >= with.size() && std::ranges::equal(bytes.first(with.size()), with); };
	constexpr std::array<uint8_t, 3> JPEG_BEGINS = {0xFF, 0xD8, 0xFF};
	return begins(PNG_BEGINS) ? PictureKind::Png : begins(JPEG_BEGINS) ? PictureKind::Jpeg : begins(KTX2_BEGINS) ? PictureKind::Ktx2 : PictureKind::Other;
}

uint32_t LevelsOf(uint32_t width, uint32_t height) {
	uint32_t levels = 1;
	for (uint32_t size = std::max(width, height); size > 1; size /= 2) {
		levels++;
	}
	return levels;
}

bool ReadPicture(std::span<const uint8_t> bytes, uint32_t most, HandModel::Picture& picture) {
	const PictureKind kind = KindOf(bytes);
	const Size        size = kind == PictureKind::Png ? SizeOfPng(bytes) : kind == PictureKind::Jpeg ? SizeOfJpeg(bytes) : Size {};
	picture                = {};
	if (size.width == 0 || size.height == 0 || size.width > MOST_PICTURE_READ || size.height > MOST_PICTURE_READ || (size.parts != 1 && size.parts != 3) || bytes.size() > MOST_MODEL_BYTES) {
		return false;
	}
	Room<uint8_t> whole;
	if (!whole.AtLeast(size_t {size.width} * size.height * 4)) {
		return false;
	}
	const auto width  = static_cast<int>(size.width);
	const auto height = static_cast<int>(size.height);
	const bool read   = kind == PictureKind::Png ? UnpackPng(bytes, size, whole.Data())
	                                             : SDL_ConvertPixels(width, height, SDL_PIXELFORMAT_MJPG, bytes.data(), static_cast<int>(bytes.size()), SDL_PIXELFORMAT_RGBA32, whole.Data(), width * 4);
	if (!read) {
		return false;
	}
	uint32_t w = size.width;
	uint32_t h = size.height;
	for (; w > most || h > most; w = std::max(w / 2, 1u), h = std::max(h / 2, 1u)) {
		Halve(whole.Data(), w, h, whole.Data()); // (what is written lies before what is still read)
	}
	picture.width  = w;
	picture.height = h;
	size_t all     = 0;
	for (uint32_t level = 0, lw = w, lh = h; level < LevelsOf(w, h); level++, lw = std::max(lw / 2, 1u), lh = std::max(lh / 2, 1u)) {
		all += size_t {lw} * lh * 4;
	}
	picture.levels.resize(all);
	std::memcpy(picture.levels.data(), whole.Data(), size_t {w} * h * 4);
	uint8_t* at = picture.levels.data();
	while (w > 1 || h > 1) {
		uint8_t* const next = at + size_t {w} * h * 4;
		Halve(at, w, h, next);
		at = next;
		w  = std::max(w / 2, 1u);
		h  = std::max(h / 2, 1u);
	}
	return true;
}

} // namespace KytyLink
