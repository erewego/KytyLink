#ifndef KYTYLINK_TESTS_MADE_UP_MODEL_H_
#define KYTYLINK_TESTS_MADE_UP_MODEL_H_

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Controllers of nobody's make, as a headset would hand them out: binary glTF, written here number by number. No maker's file is in this repository.
namespace MadeUpModel {

using Bytes = std::vector<uint8_t>;

struct Wishes {
	bool                 left     = false; // the left one is blue, the right one orange; each has its buttons on the thumb's side
	bool                 picture  = true;  // of the body, as PNG
	bool                 ktx2     = false; // the picture is one that is not read here
	bool                 by_text  = false; // the numbers are in the JSON, in base64
	bool                 as_marks = false; // three small cubes in place of a controller: red at the origin, green 5 cm along x, blue 5 cm along -z
	std::vector<std::string> needs;        // extensionsRequired
	uint32_t             picture_size = 64;
};
Bytes Controller(const Wishes& wishes);
// The nodes of it that can be moved: a button that goes in, and a trigger that turns.
inline const std::vector<std::string> MOVED = {"button", "trigger"};
// Where they are at rest, relative to the body; a quarter of a turn or a push is given in their place. (glTF: x, y, z, then x, y, z, w.)
inline constexpr std::array<float, 3> BUTTON_AT  = {0.008f, 0.012f, -0.062f};
inline constexpr std::array<float, 3> TRIGGER_AT = {0, -0.02f, -0.045f};

// A GLB file of these two.
Bytes Glb(const std::string& json, const Bytes& numbers);
Bytes Png(uint32_t width, uint32_t height, bool clear_half = false);
// Of 8x8 pixels for each of `shades`, side by side; `coloured`: with the two colours of a JPEG, both of them in the middle.
Bytes Jpeg(const std::vector<int>& shades, bool coloured);

} // namespace MadeUpModel

#endif // KYTYLINK_TESTS_MADE_UP_MODEL_H_
