#ifndef KYTYLINK_APP_UI_TEXTURE_H_
#define KYTYLINK_APP_UI_TEXTURE_H_

#include "app/ui/data.h"

#include <imgui.h>

#include <memory>

namespace KytyLink {

// A title's picture on its way to the graphics card and back, for ImGui's current context. It must not move, and goes only by EndTexture, or after
// StepTexture has said that it is gone.
using Texture = std::unique_ptr<ImTextureData>;

[[nodiscard]] bool IsRight(const TitlePicture& p, int most_on_side);

// Each `by` * `by` pixels to one: the graphics card looks at four only. `clear`: some of them are, and their colour does not count.
void Shrink(TitlePicture& p, int by, bool clear);

[[nodiscard]] Texture NewTexture(const TitlePicture& p);

// Once a frame. False: it is gone, let go as asked (ImGui waits until no picture on its way to the screen uses it) or lost with the graphics card.
bool StepTexture(ImTextureData& t);

// At once: the renderer has let go of all textures.
void EndTexture(ImTextureData& t);

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_TEXTURE_H_
