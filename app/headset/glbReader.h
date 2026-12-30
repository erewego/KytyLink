#ifndef KYTYLINK_APP_HEADSET_GLBREADER_H_
#define KYTYLINK_APP_HEADSET_GLBREADER_H_

#include "app/headset/handModel.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace KytyLink {

// The extensions of glTF without which a file cannot be shown, and that are understood here. A runtime may be told of them (XrRenderModelCreateInfoEXT).
inline constexpr std::array<const char*, 1> KNOWN_GLTF = {"KHR_mesh_quantization"};

// Reads a binary glTF 2.0 file (GLB; registry.khronos.org/glTF/specs/2.0) as far as a controller needs it: the triangles of its scene in their basic colours and pictures. What light does to its materials,
// skins, shapes that change and movements of its own are left out; all that does not move by a name of `moved` becomes one with what it hangs on.
//
// It comes from the headset's software and is trusted in nothing: whatever is in it, this ends soon and stays within handModel.h's limits. False: it cannot be shown, and `why` says it in a few words. A picture
// that cannot be read is no reason: what has it is grey then (HandModel::notes).
bool ReadGlb(std::span<const uint8_t> file, std::span<const std::string> moved, HandModel& model, std::string& why);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_GLBREADER_H_
