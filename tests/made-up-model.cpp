#include "made-up-model.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_surface.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <utility>

namespace MadeUpModel {

namespace {

using Three = std::array<float, 3>;

struct Shape {
	std::vector<Three>                at;
	std::vector<std::array<float, 2>> uv;
	std::vector<uint16_t>             corners;
};

// Rings of a radius (wide, high) and a place along z, from the end that is nearer to the wrist to the far one.
Shape Tube(const std::vector<std::array<float, 3>>& rings, uint32_t around = 32) {
	Shape shape;
	for (const auto& [wide, high, z]: rings) {
		for (uint32_t i = 0; i <= around; i++) {
			const float share = static_cast<float>(i) / static_cast<float>(around);
			shape.at.push_back({wide * std::cos(share * 6.2831853f), high * std::sin(share * 6.2831853f), z});
			shape.uv.push_back({share * 4, z * 40});
		}
	}
	const uint32_t row = around + 1;
	for (uint32_t ring = 0; ring + 1 < rings.size(); ring++) {
		for (uint32_t i = 0; i < around; i++) {
			const uint32_t a = ring * row + i;
			for (const uint32_t corner: {a, a + row, a + 1, a + 1, a + row, a + row + 1}) {
				shape.corners.push_back(static_cast<uint16_t>(corner));
			}
		}
	}
	return shape;
}

Shape Box(const Three& half, const Three& middle) {
	Shape shape;
	for (size_t axis = 0; axis < 3; axis++) {
		for (const float side: {-1.0f, 1.0f}) {
			const size_t u     = (axis + 1) % 3;
			const size_t v     = (axis + 2) % 3;
			const auto   first = static_cast<uint16_t>(shape.at.size());
			for (const auto& [s, t]: {std::pair {-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}}) {
				Three at = middle;
				at[axis] += side * half[axis];
				at[u] += s * half[u];
				at[v] += t * half[v];
				shape.at.push_back(at);
				shape.uv.push_back({s, t});
			}
			for (const int corner: side > 0 ? std::array {0, 1, 2, 0, 2, 3} : std::array {0, 2, 1, 0, 3, 2}) {
				shape.corners.push_back(static_cast<uint16_t>(first + corner));
			}
		}
	}
	return shape;
}

std::string Listed(const std::vector<std::string>& all) {
	std::string text = "[";
	for (const auto& one: all) {
		text += (text.size() > 1 ? "," : "") + one;
	}
	return text + "]";
}

std::string Listed(const float* numbers, size_t count) {
	std::vector<std::string> all;
	for (size_t i = 0; i < count; i++) {
		all.push_back(std::to_string(numbers[i]));
	}
	return Listed(all);
}

class Maker {
public:
	template <typename T>
	uint32_t View(const std::vector<T>& numbers) {
		m_numbers.resize((m_numbers.size() + 3) / 4 * 4);
		const size_t from = m_numbers.size();
		m_numbers.resize(from + numbers.size() * sizeof(T));
		std::memcpy(m_numbers.data() + from, numbers.data(), numbers.size() * sizeof(T));
		m_views.push_back(R"({"buffer":0,"byteOffset":)" + std::to_string(from) + R"(,"byteLength":)" + std::to_string(numbers.size() * sizeof(T)) + "}");
		return static_cast<uint32_t>(m_views.size() - 1);
	}
	template <typename T>
	std::string Accessor(const std::vector<T>& numbers, int kind, const char* type) {
		m_accessors.push_back(R"({"bufferView":)" + std::to_string(View(numbers)) + R"(,"componentType":)" + std::to_string(kind) + R"(,"count":)" + std::to_string(numbers.size()) + R"(,"type":")" + type + "\"}");
		return std::to_string(m_accessors.size() - 1);
	}
	std::string Material(const std::array<float, 4>& colour, int texture = -1) {
		m_materials.push_back(R"({"pbrMetallicRoughness":{"baseColorFactor":)" + Listed(colour.data(), 4) + (texture < 0 ? "" : R"(,"baseColorTexture":{"index":)" + std::to_string(texture) + "}") + "}}");
		return std::to_string(m_materials.size() - 1);
	}
	std::string Mesh(const Shape& shape, const std::string& material) {
		m_meshes.push_back(R"({"primitives":[{"attributes":{"POSITION":)" + Accessor(shape.at, 5126, "VEC3") + R"(,"TEXCOORD_0":)" + Accessor(shape.uv, 5126, "VEC2") + R"(},"indices":)" +
		                   Accessor(shape.corners, 5123, "SCALAR") + R"(,"material":)" + material + "}]}");
		return std::to_string(m_meshes.size() - 1);
	}
	void Node(const std::string& text) { m_nodes.push_back(text); }
	void Image(const std::string& text, const std::string& texture) {
		m_images.push_back(text);
		m_textures.push_back(texture);
	}
	[[nodiscard]] Bytes Whole(const Wishes& wishes) const {
		std::string address;
		if (wishes.by_text) {
			constexpr const char* DIGITS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			address                      = R"("uri":"data:application/octet-stream;base64,)";
			for (size_t i = 0; i < m_numbers.size(); i += 3) {
				const uint32_t three = static_cast<uint32_t>(m_numbers[i]) << 16u | (i + 1 < m_numbers.size() ? static_cast<uint32_t>(m_numbers[i + 1]) << 8u : 0) | (i + 2 < m_numbers.size() ? m_numbers[i + 2] : 0u);
				for (uint32_t k = 0; k < 4; k++) {
					address += i + k > m_numbers.size() ? '=' : DIGITS[three >> (18 - 6 * k) & 63u];
				}
			}
			address += "\",";
		}
		std::vector<std::string> needs;
		for (const auto& need: wishes.needs) {
			needs.push_back("\"" + need + "\"");
		}
		const std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":)" + Listed(m_nodes) + R"(,"meshes":)" + Listed(m_meshes) + R"(,"materials":)" + Listed(m_materials) +
		                         R"(,"accessors":)" + Listed(m_accessors) + R"(,"bufferViews":)" + Listed(m_views) + (m_images.empty() ? "" : R"(,"images":)" + Listed(m_images) + R"(,"textures":)" + Listed(m_textures)) +
		                         (needs.empty() ? "" : R"(,"extensionsUsed":)" + Listed(needs) + R"(,"extensionsRequired":)" + Listed(needs)) + R"(,"buffers":[{)" + address + R"("byteLength":)" +
		                         std::to_string(m_numbers.size()) + "}]}";
		return Glb(json, wishes.by_text ? Bytes() : m_numbers);
	}

private:
	Bytes                    m_numbers;
	std::vector<std::string> m_views, m_accessors, m_materials, m_meshes, m_nodes, m_images, m_textures;
};

} // namespace

Bytes Glb(const std::string& json, const Bytes& numbers) {
	Bytes      file;
	const auto number = [&](uint32_t n) {
		for (uint32_t i = 0; i < 4; i++) {
			file.push_back(static_cast<uint8_t>(n >> (8 * i)));
		}
	};
	const auto text_bytes   = static_cast<uint32_t>((json.size() + 3) / 4 * 4);
	const auto number_bytes = static_cast<uint32_t>((numbers.size() + 3) / 4 * 4);
	number(0x46546C67);
	number(2);
	number(20 + text_bytes + (numbers.empty() ? 0 : 8 + number_bytes));
	number(text_bytes);
	number(0x4E4F534A);
	file.insert(file.end(), json.begin(), json.end());
	file.resize(20 + text_bytes, ' ');
	if (!numbers.empty()) {
		number(number_bytes);
		number(0x004E4942);
		file.insert(file.end(), numbers.begin(), numbers.end());
		file.resize(28 + text_bytes + number_bytes);
	}
	return file;
}

Bytes Png(uint32_t width, uint32_t height, bool clear_half) {
	SDL_Surface* const picture = SDL_CreateSurface(static_cast<int>(width), static_cast<int>(height), SDL_PIXELFORMAT_RGBA32);
	for (uint32_t y = 0; y < height; y++) {
		for (uint32_t x = 0; x < width; x++) {
			uint8_t* const at    = static_cast<uint8_t*>(picture->pixels) + y * static_cast<uint32_t>(picture->pitch) + x * 4;
			const uint8_t  shade = ((x * 8 / width) ^ (y * 8 / height)) % 2 == 0 ? 255 : 205;
			at[0] = at[1] = at[2] = shade;
			at[3]                 = clear_half && x < width / 2 ? 0 : 255;
		}
	}
	SDL_IOStream* const to = SDL_IOFromDynamicMem();
	SDL_SavePNG_IO(picture, to, false);
	Bytes file(static_cast<size_t>(SDL_TellIO(to)));
	SDL_SeekIO(to, 0, SDL_IO_SEEK_SET);
	SDL_ReadIO(to, file.data(), file.size());
	SDL_CloseIO(to);
	SDL_DestroySurface(picture);
	return file;
}

// The smallest kind: each block has one shade, so there is one number for it and "no more".
Bytes Jpeg(const std::vector<int>& shades, bool coloured) {
	Bytes file;
	file.reserve(1024);
	const auto add = [&](std::initializer_list<int> bytes) {
		for (const int b: bytes) {
			file.push_back(static_cast<uint8_t>(b));
		}
	};
	const int wide = static_cast<int>(shades.size()) * 8;
	add({0xFF, 0xD8, 0xFF, 0xDB, 0, 67, 0});
	file.insert(file.end(), 64, 8); // what the numbers were divided by: a shade is one step then
	if (coloured) {
		add({0xFF, 0xC0, 0, 17, 8, 0, 8, wide >> 8, wide & 255, 3, 1, 0x11, 0, 2, 0x11, 0, 3, 0x11, 0});
	} else {
		add({0xFF, 0xC0, 0, 11, 8, 0, 8, wide >> 8, wide & 255, 1, 1, 0x11, 0});
	}
	add({0xFF, 0xC4, 0, 19 + 2, 0x00, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8}); // "00": no change; "01": eight bits of it follow
	add({0xFF, 0xC4, 0, 19 + 1, 0x10, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});    // "0": no more
	if (coloured) {
		add({0xFF, 0xDA, 0, 12, 3, 1, 0, 2, 0, 3, 0, 0, 63, 0});
	} else {
		add({0xFF, 0xDA, 0, 8, 1, 1, 0, 0, 63, 0});
	}
	uint32_t   held = 0;
	uint32_t   bits = 0;
	const auto put  = [&](uint32_t value, uint32_t count) {
		for (uint32_t i = count; i-- > 0;) {
			held = held << 1u | (value >> i & 1u);
			if (++bits == 8) {
				file.push_back(static_cast<uint8_t>(held));
				if ((held & 255u) == 255) {
					file.push_back(0);
				}
				held = bits = 0;
			}
		}
	};
	int before = 128;
	for (const int shade: shades) {
		const int change = shade - before;
		before           = shade;
		if (std::abs(change) >= 128 && std::abs(change) < 256) {
			put(1, 2);
			put(static_cast<uint32_t>(change > 0 ? change : change + 255), 8);
		} else { // (of a smaller one only 0 is written here)
			before -= change;
			put(0, 2);
		}
		put(0, 1);
		for (int i = 0; coloured && i < 2; i++) {
			put(0, 3);
		}
	}
	while (bits != 0) {
		put(1, 1);
	}
	add({0xFF, 0xD9});
	return file;
}

Bytes Controller(const Wishes& wishes) {
	Maker maker;
	if (wishes.as_marks) {
		constexpr Three HALF = {0.006f, 0.006f, 0.006f};
		maker.Node(R"({"children":[1,2,3]})");
		maker.Node(R"({"mesh":)" + maker.Mesh(Box(HALF, {}), maker.Material({1, 0, 0, 1})) + "}");
		maker.Node(R"({"translation":[0.05,0,0],"mesh":)" + maker.Mesh(Box(HALF, {}), maker.Material({0, 1, 0, 1})) + "}");
		maker.Node(R"({"translation":[0,0,-0.05],"mesh":)" + maker.Mesh(Box(HALF, {}), maker.Material({0, 0, 1, 1})) + "}");
		return maker.Whole(wishes);
	}
	int texture = -1;
	if (wishes.picture) {
		Bytes picture = wishes.ktx2 ? Bytes {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'} : Png(wishes.picture_size, wishes.picture_size);
		maker.Image(R"({"bufferView":)" + std::to_string(maker.View(picture)) + R"(,"mimeType":")" + (wishes.ktx2 ? "image/ktx2" : "image/png") + "\"}",
		            wishes.ktx2 ? R"({"extensions":{"KHR_texture_basisu":{"source":0}}})" : R"({"source":0})");
		texture = 0;
	}
	const std::array<float, 4> own  = wishes.left ? std::array<float, 4> {0.05f, 0.20f, 0.75f, 1} : std::array<float, 4> {0.80f, 0.22f, 0.03f, 1};
	const auto                 body = maker.Material(own, texture);
	const auto                 dark = maker.Material({0.03f, 0.03f, 0.035f, 1});
	const auto                 pale = maker.Material({0.75f, 0.75f, 0.78f, 1});
	const float                side = wishes.left ? 1.0f : -1.0f;
	maker.Node(R"({"name":"controller","children":[1,2,3,4,5],"mesh":)" +
	           maker.Mesh(Tube({{0, 0, 0.075f}, {0.010f, 0.012f, 0.073f}, {0.015f, 0.018f, 0.066f}, {0.016f, 0.020f, 0.04f}, {0.015f, 0.018f, 0}, {0.017f, 0.020f, -0.025f}}), dark) + "}");
	maker.Node(R"({"name":"head","translation":[0,0.002,-0.045],"mesh":)" +
	           maker.Mesh(Tube({{0.017f, 0.020f, 0.021f}, {0.026f, 0.028f, 0.012f}, {0.029f, 0.032f, 0.002f}, {0.029f, 0.032f, -0.008f}, {0.026f, 0.029f, -0.013f}, {0, 0, -0.015f}}), body) + "}");
	maker.Node(R"({"name":"stick","translation":)" + Listed(Three {side * -0.010f, -0.006f, -0.060f}.data(), 3) + R"(,"mesh":)" +
	           maker.Mesh(Tube({{0.004f, 0.004f, 0}, {0.004f, 0.004f, -0.007f}, {0.009f, 0.009f, -0.008f}, {0.009f, 0.009f, -0.011f}, {0, 0, -0.010f}}), dark) + "}");
	maker.Node(R"({"name":"button","translation":)" + Listed(BUTTON_AT.data(), 3) + R"(,"mesh":)" + maker.Mesh(Tube({{0.005f, 0.005f, 0.004f}, {0.005f, 0.005f, -0.003f}, {0, 0, -0.0035f}}), pale) + "}");
	maker.Node(R"({"name":"trigger","translation":)" + Listed(TRIGGER_AT.data(), 3) + R"(,"mesh":)" + maker.Mesh(Box({0.007f, 0.011f, 0.005f}, {0, -0.015f, 0.004f}), pale) + "}");
	maker.Node(R"({"name":"second","translation":)" + Listed(Three {side * 0.014f, -0.002f, -0.060f}.data(), 3) + R"(,"mesh":)" + maker.Mesh(Tube({{0.004f, 0.004f, 0.004f}, {0.004f, 0.004f, -0.002f}, {0, 0, -0.0025f}}), pale) + "}");
	return maker.Whole(wishes);
}

} // namespace MadeUpModel
