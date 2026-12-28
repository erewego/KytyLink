#include "app/ui/texture.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cstring>

namespace KytyLink {

bool IsRight(const TitlePicture& p, int most_on_side) {
	return p.width > 0 && p.height > 0 && p.width <= most_on_side && p.height <= most_on_side &&
		p.rgba.size() == static_cast<size_t>(p.width) * static_cast<size_t>(p.height) * 4;
}

void Shrink(TitlePicture& p, int by, bool clear) {
	const int      width  = p.width / by;
	const int      height = p.height / by;
	const size_t   pitch  = static_cast<size_t>(p.width) * 4;
	const uint32_t count  = static_cast<uint32_t>(by) * static_cast<uint32_t>(by);
	uint8_t*       to     = p.rgba.data();
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			uint32_t sum[4] = {};
			for (int dy = 0; dy < by; dy++) {
				const uint8_t* from = p.rgba.data() + static_cast<size_t>(y * by + dy) * pitch + static_cast<size_t>(x * by) * 4;
				for (int dx = 0; dx < by; dx++, from += 4) {
					const uint32_t weight = clear ? from[3] : 1;
					sum[0] += from[0] * weight;
					sum[1] += from[1] * weight;
					sum[2] += from[2] * weight;
					sum[3] += from[3];
				}
			}
			const uint32_t weights = clear ? std::max(sum[3], 1u) : count;
			for (size_t c = 0; c < 3; c++) {
				*to++ = static_cast<uint8_t>(sum[c] / weights);
			}
			*to++ = static_cast<uint8_t>(sum[3] / count);
		}
	}
	p.width  = width;
	p.height = height;
}

Texture NewTexture(const TitlePicture& p) {
	auto t = std::make_unique<ImTextureData>();
	t->Create(ImTextureFormat_RGBA32, p.width, p.height);
	t->UseColors = true;
	std::memcpy(t->GetPixels(), p.rgba.data(), static_cast<size_t>(t->GetSizeInBytes()));
	t->UsedRect = {0, 0, static_cast<unsigned short>(p.width), static_cast<unsigned short>(p.height)};
	ImGui::RegisterUserTexture(t.get());
	return t;
}

bool StepTexture(ImTextureData& t) {
	if (t.Status == ImTextureStatus_OK) {
		t.DestroyPixels(); // the graphics card has them now
	}
	// One that the renderer gave up itself, whose device was lost, ImGui would have made again from pixels that are gone.
	if (t.Status == ImTextureStatus_Destroyed || (t.Status == ImTextureStatus_WantCreate && t.Pixels == nullptr)) {
		EndTexture(t);
		return false;
	}
	return true;
}

void EndTexture(ImTextureData& t) {
	ImGui::UnregisterUserTexture(&t);
}

} // namespace KytyLink
