#ifndef KYTYLINK_APP_HEADSET_HANDMODEL_H_
#define KYTYLINK_APP_HEADSET_HANDMODEL_H_

#include "app/headset/matrix.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace KytyLink {

// A controller as it is drawn: triangles that hang on a few joints, each in one colour or picture. The headset's own (glbReader.h), or the plain one of the app.
struct HandModel {
	struct Vertex {
		Vector3               at     = {};
		std::array<int8_t, 4> normal = {}; // 127: 1
		std::array<float, 2>  uv     = {};
	};
	struct Material {
		std::array<float, 4> colour     = {1, 1, 1, 1}; // as light
		int                  picture    = -1;           // over it; -1: none
		float                cut        = 0;            // what is clearer than this is not drawn; 0: all is
		bool                 both_sides = false;
	};
	struct Part {
		uint32_t joint    = 0;
		uint32_t material = 0;
		uint32_t first    = 0; // of the indices
		uint32_t count    = 0;
	};
	struct Joint {
		uint32_t above = 0;    // the joint that it hangs on; it comes before this one. The first is the model itself, and hangs on nothing
		Matrix   fixed = SAME; // from there to where this one is moved,
		Matrix   rest  = SAME; // and how it is moved when nobody says anything
		int      moved = -1;   // by which of the names that were asked for; -1: by none
		Vector3  least = {};   // a box around all that hangs on it itself; least = most: nothing does
		Vector3  most  = {};
	};
	// RGBA of sRGB's numbers, all levels one after another: each half as large as the one before, down to 1x1.
	struct Picture {
		uint32_t             width  = 0;
		uint32_t             height = 0;
		std::vector<uint8_t> levels;
	};

	std::vector<Vertex>   vertices;
	std::vector<uint32_t> indices;
	std::vector<Part>     parts;
	std::vector<Material> materials;
	std::vector<Joint>    joints;
	std::vector<Picture>  pictures;
	std::string           notes; // what of it is not shown, for the report; empty: nothing

	[[nodiscard]] size_t Triangles() const { return indices.size() / 3; }
	[[nodiscard]] size_t Bytes() const { // on the graphics card
		size_t all = vertices.size() * sizeof(Vertex) + indices.size() * sizeof(uint32_t);
		for (const auto& picture: pictures) {
			all += picture.levels.size();
		}
		return all;
	}
};

// How large a model may be that comes from a headset. Those that are known have 5 000 to 30 000 triangles.
inline constexpr size_t   MOST_MODEL_BYTES     = size_t {32} << 20u; // of the file
inline constexpr uint32_t MOST_MODEL_NODES     = 1024;
inline constexpr uint32_t MOST_MODEL_VERTICES  = 150000;
inline constexpr uint32_t MOST_MODEL_INDICES   = 300000;
inline constexpr uint32_t MOST_MODEL_PARTS     = 64; // draws for one eye
inline constexpr uint32_t MOST_MODEL_JOINTS    = 64;
inline constexpr uint32_t MOST_MODEL_PICTURES  = 4;
inline constexpr uint32_t MOST_PICTURE_READ    = 4096; // wide or high, in the file,
inline constexpr uint32_t MOST_PICTURE_KEPT    = 512;  // and as it is drawn: a controller is seen some 500 pixels large
inline constexpr float    MOST_MODEL_M         = 1.0f; // from its middle; what is larger would stand before the pages
inline constexpr float    LEAST_MODEL_M        = 0.005f;

// Where each joint is, in whatever `where` is given. `moved`: by the names that the model was asked for; one that is missing there rests.
struct Movement {
	Matrix pose   = SAME;
	bool   rests  = true;
	bool   hidden = false; // and all that hangs on it
};
void PlaceJoints(const HandModel& model, const Matrix& where, std::span<const Movement> moved, std::vector<Matrix>& places, std::vector<uint8_t>& hidden);

// The app's own: a handle at the grip, a neck, and a nose whose tip is where the beam begins. Its joints are placed by PlacePlainHand.
HandModel PlainHand();
void      PlacePlainHand(const Pose& grip, const Pose& aim, std::vector<Matrix>& places, std::vector<uint8_t>& hidden);

// Smooth all over, from the triangles; for those of the vertices whose normal is 0.
void MakeNormals(HandModel& model, size_t first_vertex, size_t first_index);
// Around what hangs on each joint.
void MeasureJoints(HandModel& model);
std::array<int8_t, 4> PackedNormal(const Vector3& v);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDMODEL_H_
