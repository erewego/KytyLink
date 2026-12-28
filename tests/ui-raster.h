#ifndef KYTYLINK_TESTS_UI_RASTER_H_
#define KYTYLINK_TESTS_UI_RASTER_H_

#include <imgui.h>

#include <cstdint>
#include <memory>
#include <vector>

// Draws ImGui's triangles with the processor, and keeps its textures as a renderer on a graphics card would: a copy of its own, made when asked.
class Raster {
public:
	Raster();  // for ImGui's current context
	~Raster(); // the same

	void Textures(ImDrawData* data); // what every frame needs, also when nobody looks at it
	// `ground`: what the picture has before, RGBA.
	void Draw(ImDrawData* data, int width, int height, uint32_t ground, std::vector<uint32_t>& picture);

	[[nodiscard]] size_t Bytes() const; // of all textures

private:
	struct Texture {
		int                   width  = 0;
		int                   height = 0;
		std::vector<uint32_t> pixels;
	};
	static void Copy(ImTextureData* from, Texture& to);

	std::vector<std::unique_ptr<Texture>> m_textures;
};

#endif // KYTYLINK_TESTS_UI_RASTER_H_
