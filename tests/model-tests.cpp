// What a headset's software hands out as the picture of its controllers: read as it should be, and refused when it is broken. No graphics here.
#include "app/headset/glbReader.h"
#include "app/headset/json.h"
#include "app/headset/modelPicture.h"
#include "made-up-model.h"
#include "pads-check.h"
#include "some-of-them.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <random>

using namespace KytyLink;
using MadeUpModel::Bytes;

namespace {

bool Near(float a, float b, float by = 1e-4f) {
	return std::abs(a - b) <= by;
}
bool Near(const Vector3& a, const Vector3& b, float by = 1e-4f) {
	return Near(a[0], b[0], by) && Near(a[1], b[1], by) && Near(a[2], b[2], by);
}

bool Reads(const std::string& text) {
	Json json;
	return json.Read(text);
}

bool Is(const Bytes& file, HandModel& model, std::string* reason = nullptr, std::span<const std::string> moved = {}) {
	std::string why;
	const bool  read = ReadGlb(file, moved, model, why);
	CHECK(read == why.empty());
	if (reason != nullptr) {
		*reason = why;
	}
	return read;
}
std::string Why(const Bytes& file) {
	HandModel   model;
	std::string why;
	CHECK(!Is(file, model, &why));
	CHECK(model.vertices.empty() && model.pictures.empty() && model.joints.empty());
	return why;
}

// One triangle of 10 cm, and all of the JSON around it that a test may want to have otherwise.
std::string Small(const std::string& more = R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}])", const std::string& accessor = R"("count":3,"type":"VEC3")",
                  const std::string& view = R"("byteOffset":0,"byteLength":36)", const std::string& piece = R"("attributes":{"POSITION":0})") {
	return R"({"asset":{"version":"2.0"},)" + more + R"(,"meshes":[{"primitives":[{)" + piece + R"(}]}],"accessors":[{"bufferView":0,"componentType":5126,)" + accessor + R"(},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)" +
	       R"("bufferViews":[{"buffer":0,)" + view + R"(},{"buffer":0,"byteOffset":36,"byteLength":6}],"buffers":[{"byteLength":42}]})";
}
Bytes SmallNumbers(const std::array<uint16_t, 3>& corners = {0, 1, 2}, float x = 0.1f) {
	const std::array<float, 9> places = {0, 0, 0, x, 0, 0, 0, 0.1f, 0};
	Bytes                      bytes(42);
	std::memcpy(bytes.data(), places.data(), 36);
	std::memcpy(bytes.data() + 36, corners.data(), 6);
	return bytes;
}
const std::string WITH_CORNERS = R"("attributes":{"POSITION":0},"indices":1)";
const std::string AS_SCENE     = R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":)";

void JsonIsRead() {
	Json json;
	const std::string text = R"( {"a": [1, -2.5, 3e2, 1.5E-3, 0], "b\u0041": "x\"\\\/\n\u00e9\ud83d\ude00", "c": {"d": true, "e": null, "f": false}, "g": {}, "h": []} )"; // (MSVC does not take it within CHECK)
	CHECK(json.Read(text));
	const auto root = json.Root();
	const auto list = root["a"].All();
	CHECK(list.size() == 5 && list[0].Number() == 1 && list[1].Number() == -2.5 && list[2].Number() == 300 && Near(static_cast<float>(*list[3].Number()), 0.0015f, 1e-9f) && list[4].Number() == 0);
	CHECK(root["bA"].Text() == "x\"\\/\n\xC3\xA9\xF0\x9F\x98\x80");
	CHECK(root["c"]["d"].True() && root["c"]["e"].Is() == Json::Kind::Null && !root["c"]["f"].True() && root["c"].Names() == (std::vector<std::string> {"d", "e", "f"}));
	CHECK(root["g"].IsThere() && root["g"].Count() == 0 && root["h"].All().empty());
	CHECK(!root["no"]["such"]["thing"].IsThere() && !root["a"]["x"].IsThere() && root["no"].Text().empty() && !root["no"].Number());
	CHECK(list[0].Whole(1) == 1u && !list[0].Whole(0) && !list[1].Whole(9) && list[2].Whole(300) == 300u && !root["c"].Whole(9) && json.Read("2.5") && !json.Root().Whole(9));
	CHECK(json.Read("1e400") && !json.Root().Whole(9) && json.Read("0.1") && json.Root().Number() == 0.1 && json.Read("12345678901234567890123") && *json.Root().Number() > 1.2e22);
}

void BrokenJsonIsNot() {
	for (const char* text: {"", " ", "{", "}", "[1,]", "[1 2]", "{\"a\"}", "{\"a\":}", "{a:1}", "{\"a\":1,}", "01", "1.", ".5", "-", "1e", "+1", "tru", "nul", "\"", "\"\\", "\"\\x\"", "\"\\u12g4\"", "\"\\u12", "\"\n\"", "1 1", "[1]]", "NaN", "Infinity"}) {
		CHECK(!Reads(text));
	}
	CHECK(Reads(std::string(Json::MOST_DEPTH, '[') + std::string(Json::MOST_DEPTH, ']')));
	CHECK(!Reads(std::string(Json::MOST_DEPTH + 2, '[') + std::string(Json::MOST_DEPTH + 2, ']')));
	CHECK(!Reads(std::string(1000000, '['))); // (no stack for each of them)
	std::string many = "[0";
	for (size_t i = 0; i < Json::MOST_VALUES; i++) {
		many += ",0";
	}
	CHECK(!Reads(many + "]"));
	CHECK(!Reads("\"" + std::string(Json::MOST_BYTES, 'a') + "\""));
}

void AModelIsRead() {
	HandModel model;
	for (const bool by_text: {false, true}) {
		CHECK(Is(MadeUpModel::Controller({.by_text = by_text}), model, nullptr, MadeUpModel::MOVED));
		CHECK(model.joints.size() == 3 && model.joints[0].moved == -1); // what does not move hangs on the first
		CHECK(model.notes.empty() && model.pictures.size() == 1 && model.pictures[0].width == 64);
		CHECK(model.parts.size() == 5); // the dark, the coloured and the pale ones, and the two that move
		CHECK(model.Triangles() > 1000 && model.Triangles() < 3000);
	}
	const auto button = std::ranges::find(model.joints, 0, &HandModel::Joint::moved);
	CHECK(button != model.joints.end() && button->above == 0);
	std::vector<Matrix>  places;
	std::vector<uint8_t> hidden;
	PlaceJoints(model, SAME, {}, places, hidden);
	const auto at = static_cast<size_t>(button - model.joints.begin());
	CHECK(Near(Moved(places[at], {}), MadeUpModel::BUTTON_AT) && hidden[at] == 0);
	// What is said of it takes the place of its rest; it is not added to it.
	std::array<Movement, 2> moved;
	moved[0] = {.pose = Of(std::array<float, 4> {0, 0, 0, 1}, {0.001f, 0.002f, 0.003f}), .rests = false};
	moved[1] = {.hidden = true};
	PlaceJoints(model, Of(Pose {{0, 0, 0, 1}, {1, 0, 0}}), moved, places, hidden);
	CHECK(Near(Moved(places[at], {}), {1.001f, 0.002f, 0.003f}));
	CHECK(std::ranges::count(hidden, 1) == 1 && hidden[at] == 0);
	// Each triangle belongs to one part.
	size_t end = 0;
	for (const auto& part: model.parts) {
		CHECK(part.first == end && part.count != 0 && part.material < model.materials.size() && part.joint < model.joints.size());
		end += part.count;
	}
	CHECK(end == model.indices.size());
}

void NodesArePlaced() {
	HandModel model;
	// A matrix is given column by column; what hangs on it moves with it.
	const std::string nodes = R"([{"matrix":[0,1,0,0, -1,0,0,0, 0,0,1,0, 0.1,0.2,0.3,1],"children":[1]},{"translation":[0.01,0,0],"scale":[2,1,1],"mesh":0}])";
	CHECK(Is(MadeUpModel::Glb(Small(AS_SCENE + nodes), SmallNumbers()), model));
	CHECK(model.vertices.size() == 3 && Near(model.vertices[0].at, {0.1f, 0.21f, 0.3f}) && Near(model.vertices[1].at, {0.1f, 0.41f, 0.3f}) && Near(model.vertices[2].at, {0, 0.21f, 0.3f}));
	CHECK(model.vertices[0].normal[2] == 127);
	// A mirror turns the triangles round, so that they are still seen from the same side.
	CHECK(Is(MadeUpModel::Glb(Small(AS_SCENE + R"([{"scale":[-1,1,1],"mesh":0}])", R"("count":3,"type":"VEC3")", R"("byteOffset":0,"byteLength":36)", WITH_CORNERS), SmallNumbers()), model));
	CHECK(model.indices == (std::vector<uint32_t> {0, 2, 1}) && model.vertices[0].normal[2] == 127);
	// And so does it with directions that are in the file: here they are the places.
	CHECK(Is(MadeUpModel::Glb(Small(AS_SCENE + R"([{"scale":[-1,1,1],"mesh":0}])", R"("count":3,"type":"VEC3")", R"("byteOffset":0,"byteLength":36)", R"("attributes":{"POSITION":0,"NORMAL":0})"), SmallNumbers()), model));
	CHECK(model.vertices.size() == 3 && model.vertices[1].normal[0] == -127 && model.vertices[2].normal[1] == 127);
	// Metres: a file that thinks in millimetres and says so with a scale.
	CHECK(Is(MadeUpModel::Glb(Small(AS_SCENE + R"([{"scale":[0.001,0.001,0.001],"mesh":0}])"), SmallNumbers({0, 1, 2}, 100)), model) && Near(model.vertices[1].at, {0.1f, 0, 0}));
}

void BrokenModelsAreRefused() {
	HandModel model;
	CHECK(Is(MadeUpModel::Glb(Small(), SmallNumbers()), model));
	const auto refused = [](const std::string& json, const Bytes& numbers, const char* why) {
		const auto said = Why(MadeUpModel::Glb(json, numbers));
		if (said.find(why) == std::string::npos) {
			std::printf("said \"%s\", not \"%s\"\n", said.c_str(), why);
			CHECK(false);
		}
	};
	const std::string scene = R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}])";
	const std::string three = R"("count":3,"type":"VEC3")";
	const std::string view  = R"("byteOffset":0,"byteLength":36)";
	CHECK(Why({}) == "no GLB file");
	refused("{", {}, "JSON");
	refused("[]", {}, "JSON");
	refused("{}", {}, "not glTF 2");
	refused(Small(), Bytes(20), "cut off");
	refused(Small(scene + R"(,"extensionsRequired":["KHR_draco_mesh_compression"])"), SmallNumbers(), "KHR_draco_mesh_compression");
	refused(Small(scene + R"(,"extensionsRequired":["x\n\u001b[31m y"])"), SmallNumbers(), "it needs x31my"); // (nothing that a log would obey)
	// Numbers that are not there: more of them than bytes, a beginning behind the end, sums that go round 32 bits.
	refused(Small(scene, R"("count":4,"type":"VEC3")"), SmallNumbers(), "corners");
	refused(Small(scene, R"("count":0,"type":"VEC3")"), SmallNumbers(), "corners");
	refused(Small(scene, R"("count":4294967295,"type":"VEC3")"), SmallNumbers(), "corners");
	refused(Small(scene, R"("count":357913942,"type":"VEC3")"), SmallNumbers(), "corners");
	refused(Small(scene, R"("count":-3,"type":"VEC3")"), SmallNumbers(), "corners");
	refused(Small(scene, R"("count":3,"type":"VEC3","byteOffset":4)"), SmallNumbers(), "corners");
	refused(Small(scene, R"("count":3,"type":"VEC3","byteOffset":4294967292)"), SmallNumbers(), "corners");
	refused(Small(scene, R"("count":3,"type":"VEC4")"), SmallNumbers(), "corners");
	refused(Small(scene, three, R"("byteOffset":8,"byteLength":36)"), SmallNumbers(), "corners");
	refused(Small(scene, three, R"("byteOffset":43,"byteLength":36)"), SmallNumbers(), "corners");
	refused(Small(scene, three, R"("byteOffset":0,"byteLength":36,"byteStride":1)"), SmallNumbers(), "corners");
	refused(Small(scene, three, R"("byteOffset":0,"byteLength":36,"byteStride":16)"), SmallNumbers(), "corners");
	refused(Small(scene, three, view, R"("attributes":{"POSITION":7})"), SmallNumbers(), "corners");
	refused(Small(scene, three, view, WITH_CORNERS), SmallNumbers({0, 1, 3}), "a corner that is not there");
	refused(Small(scene, three, view, R"("attributes":{"POSITION":0},"indices":0)"), SmallNumbers(), "triangles");
	refused(Small(scene, three, view, R"("attributes":{"POSITION":0},"material":3)"), SmallNumbers(), "material");
	refused(Small(scene), SmallNumbers({0, 1, 2}, std::nanf("")), "nowhere");
	refused(Small(scene), SmallNumbers({0, 1, 2}, HUGE_VALF), "nowhere");
	refused(Small(scene), SmallNumbers({0, 1, 2}, 50), "size");
	refused(Small(AS_SCENE + R"([{"mesh":0,"scale":[0.0001,0.0001,0.0001]}])"), SmallNumbers(), "size");
	// Nodes: a ring, one below two others, one that is not there, one that is nowhere.
	refused(Small(AS_SCENE + R"([{"mesh":0,"children":[1]},{"children":[0]}])"), SmallNumbers(), "tree");
	refused(Small(AS_SCENE + R"([{"mesh":0,"children":[1,2]},{"children":[2]},{}])"), SmallNumbers(), "tree");
	refused(Small(AS_SCENE + R"([{"mesh":0,"children":[9]}])"), SmallNumbers(), "tree");
	refused(Small(AS_SCENE + R"([{"mesh":0,"translation":[1e39,0,0]}])"), SmallNumbers(), "nowhere");
	refused(Small(AS_SCENE + R"([{"mesh":0,"rotation":[0,0,0,0]}])"), SmallNumbers(), "nowhere");
	refused(Small(AS_SCENE + R"([{"mesh":0,"scale":[1,1]}])"), SmallNumbers(), "nowhere");
	refused(Small(AS_SCENE + R"([{"mesh":5}])"), SmallNumbers(), "mesh");
	refused(Small(R"("scene":3,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}])"), SmallNumbers(), "scene");
	refused(Small(AS_SCENE + "[{}]"), SmallNumbers(), "nothing to be seen");
	refused(Small(scene, three, view, R"("attributes":{"POSITION":0},"mode":1)"), SmallNumbers(), "nothing to be seen");
	std::string chain = "[";
	for (uint32_t i = 0; i < MOST_MODEL_NODES; i++) { // as deep as it is long
		chain += R"({"children":[)" + std::to_string(i + 1) + "]},";
	}
	refused(Small(AS_SCENE + chain + R"({"mesh":0}])"), SmallNumbers(), "too many nodes");
	std::string deep = "[";
	for (uint32_t i = 0; i + 1 < MOST_MODEL_NODES; i++) {
		deep += R"({"children":[)" + std::to_string(i + 1) + "]},";
	}
	CHECK(Is(MadeUpModel::Glb(Small(AS_SCENE + deep + R"({"mesh":0}])"), SmallNumbers()), model));
}

// The same three corners again and again: small in the file, large on the card.
void TooMuchIsRefused() {
	const auto with = [](uint32_t pieces, uint32_t materials) {
		std::string mesh, material;
		for (uint32_t i = 0; i < pieces; i++) {
			mesh += (i == 0 ? "" : ",") + std::string(R"({"attributes":{"POSITION":0},"material":)") + std::to_string(i % materials) + "}";
		}
		for (uint32_t i = 0; i < materials; i++) {
			material += i == 0 ? "{}" : ",{}";
		}
		return MadeUpModel::Glb(R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15]}],"nodes":[{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},)"
		                        R"({"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0},{"mesh":0}],"meshes":[{"primitives":[)" + mesh + R"(]}],"materials":[)" + material +
		                            R"(],"accessors":[{"bufferView":0,"componentType":5126,"count":3000,"type":"VEC3"}],"bufferViews":[{"buffer":0,"byteLength":36000}],"buffers":[{"byteLength":36000}]})",
		                        Bytes(36000));
	};
	CHECK(Why(with(4, 1)).find("corners") != std::string::npos); // 192 000 of them
	CHECK(Why(with(200, 1)).find("corners") != std::string::npos);
	CHECK(Why(with(300, 200)) == "too many pieces");
	std::string many;
	for (uint32_t i = 0; i <= MOST_MODEL_PARTS; i++) {
		many += (i == 0 ? "" : ",") + std::string(R"({"attributes":{"POSITION":0},"material":)") + std::to_string(i) + "}";
	}
	std::string materials = "{}";
	for (uint32_t i = 0; i < MOST_MODEL_PARTS; i++) {
		materials += ",{}";
	}
	const std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[)" + many + R"(]}],"materials":[)" + materials +
	                         R"(],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}],"bufferViews":[{"buffer":0,"byteLength":36}],"buffers":[{"byteLength":42}]})";
	CHECK(Why(MadeUpModel::Glb(json, SmallNumbers())).find("parts") != std::string::npos);
	Bytes large = MadeUpModel::Controller({});
	large.resize(MOST_MODEL_BYTES + 1);
	CHECK(Why(large) == "no GLB file");
}

void PicturesAreRead() {
	HandModel::Picture picture;
	CHECK(ReadPicture(MadeUpModel::Png(64, 32), 512, picture));
	CHECK(picture.width == 64 && picture.height == 32 && LevelsOf(64, 32) == 7);
	CHECK(picture.levels.size() == 4 * (64 * 32 + 32 * 16 + 16 * 8 + 8 * 4 + 4 * 2 + 2 * 1 + 1));
	CHECK(picture.levels[0] == 255 && picture.levels[3] == 255 && picture.levels[4 * 8] == 205);
	// Made smaller as light: between black and white lies 188, not 128. (255 and 205 are too near to each other to tell: 231 or 230.)
	const auto last = [&] { return static_cast<float>(picture.levels[picture.levels.size() - 4]); };
	CHECK(Near(last(), 231.5f, 1.5f));
	CHECK(ReadPicture(MadeUpModel::Jpeg({0, 255}, false), 512, picture) && Near(last(), 188, 2));
	CHECK(ReadPicture(MadeUpModel::Png(1024, 256), 512, picture) && picture.width == 512 && picture.height == 128);
	CHECK(ReadPicture(MadeUpModel::Png(2048, 3), 256, picture) && picture.width == 256 && picture.height == 1);
	CHECK(ReadPicture(MadeUpModel::Png(1, 1), 512, picture) && picture.levels.size() == 4);
	CHECK(!ReadPicture(MadeUpModel::Png(MOST_PICTURE_READ + 1, 1), 512, picture) && picture.levels.empty());
	// JPEG, in grey and in colour.
	for (const bool coloured: {false, true}) {
		const Bytes jpeg = MadeUpModel::Jpeg({128, 128, 0, 200, 40}, coloured);
		CHECK(KindOf(jpeg) == PictureKind::Jpeg && ReadPicture(jpeg, 512, picture) && picture.width == 40 && picture.height == 8);
		if (picture.width == 40) {
			CHECK(Near(picture.levels[4 * 4], 128, 2) && Near(picture.levels[4 * 20], 0, 2) && Near(picture.levels[4 * 28], 200, 2) && Near(picture.levels[4 * 36 + 2], 40, 2) && picture.levels[4 * 36 + 3] == 255);
		}
	}
	CHECK(!ReadPicture(Bytes(100), 512, picture) && !ReadPicture({}, 512, picture));
	// A head that promises more than there is: no memory is taken for it beyond the bound.
	Bytes promised = MadeUpModel::Png(16, 16);
	promised[16]   = 0x7F;
	CHECK(!ReadPicture(promised, 512, picture));
}

void PicturesThatCannotBeRead() {
	HandModel model;
	CHECK(Is(MadeUpModel::Controller({.ktx2 = true, .needs = {"KHR_texture_basisu"}}), model));
	CHECK(model.pictures.empty() && model.notes.find("KTX2") != std::string::npos);
	const auto grey = std::ranges::find_if(model.materials, [](const auto& m) { return Near(m.colour[0], 0.80f * 0.30f, 1e-3f); });
	CHECK(grey != model.materials.end() && grey->picture == -1);
	CHECK(Is(MadeUpModel::Controller({.picture_size = 2048}), model) && model.pictures.size() == 1 && model.pictures[0].width == MOST_PICTURE_KEPT);
	CHECK(model.Bytes() < size_t {2} << 20u);
	// The largest one, and one that is a little larger; one that only says that it is.
	HandModel::Picture picture;
	CHECK(ReadPicture(MadeUpModel::Png(MOST_PICTURE_READ, 4), 512, picture) && picture.width == 512);
	CHECK(!ReadPicture(MadeUpModel::Png(MOST_PICTURE_READ + 1, 4), 512, picture) && !ReadPicture(MadeUpModel::Png(4, MOST_PICTURE_READ + 1), 512, picture) && picture.levels.empty());
	Bytes says = MadeUpModel::Png(8, 8);
	std::fill_n(says.begin() + 16, 8, uint8_t {0x7F});
	CHECK(!ReadPicture(says, 512, picture) && picture.levels.empty());
}

// Whatever is wrong with a file: it is refused or read, soon, and what is read keeps to the bounds.
void AnyBrokenByte() {
	const auto holds = [](const Bytes& file) {
		HandModel   model;
		std::string why;
		if (!ReadGlb(file, MadeUpModel::MOVED, model, why)) {
			return !why.empty();
		}
		bool ok = model.vertices.size() <= MOST_MODEL_VERTICES && model.indices.size() <= MOST_MODEL_INDICES && model.parts.size() <= MOST_MODEL_PARTS && model.joints.size() <= MOST_MODEL_JOINTS && model.pictures.size() <= MOST_MODEL_PICTURES;
		ok      = ok && std::ranges::all_of(model.indices, [&](uint32_t i) { return i < model.vertices.size(); });
		ok      = ok && std::ranges::all_of(model.parts, [&](const auto& p) { return p.first + p.count <= model.indices.size() && p.joint < model.joints.size() && p.material < model.materials.size(); });
		ok      = ok && std::ranges::all_of(model.materials, [&](const auto& m) { return m.picture < static_cast<int>(model.pictures.size()); });
		ok      = ok && std::ranges::all_of(model.vertices, [](const auto& v) { return std::isfinite(v.at[0]) && std::isfinite(v.at[1]) && std::isfinite(v.at[2]) && std::isfinite(v.uv[0]) && std::isfinite(v.uv[1]); });
		return ok;
	};
	const Bytes  little = MadeUpModel::Glb(Small(AS_SCENE + R"([{"mesh":0,"name":"button","translation":[0,0.01,0]}])", R"("count":3,"type":"VEC3")", R"("byteOffset":0,"byteLength":36)", WITH_CORNERS), SmallNumbers());
	const Bytes  whole = MadeUpModel::Controller({.picture_size = 16});
	std::mt19937 dice(1); // NOLINT: the same each time
	int          bad = 0;
	for (size_t length = 0; length < little.size(); length++) {
		HandModel   model;
		std::string why;
		bad += ReadGlb(std::span(little).first(length), {}, model, why) ? 1 : 0;
	}
	CHECK(bad == 0);
	for (uint32_t i = 0; i < 40000; i++) {
		Bytes file = little;
		for (uint32_t k = dice() % 3 + 1; k > 0; k--) {
			file[12 + dice() % (file.size() - 12)] = static_cast<uint8_t>(dice() % 2 == 0 ? "0123456789-,:[]{}\"e."[dice() % 20] : dice());
		}
		bad += holds(file) ? 0 : 1;
	}
	for (uint32_t i = 0; i < 1500; i++) {
		Bytes file = whole;
		for (uint32_t k = dice() % 6 + 1; k > 0; k--) {
			file[dice() % file.size()] = static_cast<uint8_t>(dice());
		}
		bad += holds(file) ? 0 : 1;
	}
	const std::array pictures = {MadeUpModel::Png(24, 24, true), MadeUpModel::Jpeg({128, 0, 200, 40}, true)};
	for (uint32_t i = 0; i < 6000; i++) {
		Bytes file = pictures[i % 2];
		for (uint32_t k = dice() % 4 + 1; k > 0; k--) {
			file[dice() % file.size()] = static_cast<uint8_t>(dice());
		}
		file.resize(dice() % 4 == 0 ? dice() % file.size() : file.size());
		HandModel::Picture picture;
		const bool         read = ReadPicture(file, 512, picture);
		bad += read ? (picture.width >= 1 && picture.width <= 512 && picture.height >= 1 && picture.height <= 512 ? 0 : 1) : (picture.levels.empty() ? 0 : 1);
	}
	CHECK(bad == 0);
}

void ThePlainHand() {
	const HandModel model = PlainHand();
	CHECK(model.Triangles() > 300 && model.Triangles() < 1500 && model.pictures.empty() && model.joints.size() == 4);
	for (const auto& index: model.indices) {
		CHECK(index < model.vertices.size());
	}
	// Its triangles are seen from outside: their direction and that of their corners are the same.
	for (size_t i = 0; i < model.indices.size(); i += 3) {
		const auto& a = model.vertices[model.indices[i]];
		const auto& b = model.vertices[model.indices[i + 1]];
		const auto& c = model.vertices[model.indices[i + 2]];
		const float n = (a.at[0] + b.at[0] + c.at[0]) * ((b.at[1] - a.at[1]) * (c.at[2] - a.at[2]) - (b.at[2] - a.at[2]) * (c.at[1] - a.at[1])) +
		                (a.at[1] + b.at[1] + c.at[1]) * ((b.at[2] - a.at[2]) * (c.at[0] - a.at[0]) - (b.at[0] - a.at[0]) * (c.at[2] - a.at[2]));
		CHECK(n > -1e-9f);
	}
	// The nose ends where the beam begins, and the neck goes from the one to the other.
	const Pose           grip = {{0, 0, 0, 1}, {0.2f, 1.0f, -0.3f}};
	const Pose           aim  = {{0.38268343f, 0, 0, 0.92387953f}, {0.2f, 1.05f, -0.38f}};
	std::vector<Matrix>  places;
	std::vector<uint8_t> hidden;
	PlacePlainHand(grip, aim, places, hidden);
	CHECK(places.size() == 4 && hidden == (std::vector<uint8_t> {0, 0, 0, 0}));
	CHECK(Near(Moved(places[3], {}), aim.position) && Near(Moved(places[1], {}), grip.position));
	const auto end = Joined(aim, {{0, 0, 0, 1}, {0, 0, 0.06f}}).position;
	CHECK(Near(Moved(places[2], {0, 0, -1}), end) && Near(Moved(places[2], {}), {0.2f, 1.0f, -0.335f}));
	const auto  side  = Moved(places[2], {0.01f, 0, 0});
	const float thick = std::hypot(side[0] - 0.2f, side[1] - 1.0f, side[2] + 0.335f);
	CHECK(Near(thick, 0.01f, 1e-4f) && Volume(places[2]) > 0);
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	SomeOfThem some(argc, argv);
	const std::pair<const char*, void (*)()> ALL[] = {{"json", JsonIsRead}, {"broken-json", BrokenJsonIsNot}, {"model", AModelIsRead}, {"nodes", NodesArePlaced}, {"broken", BrokenModelsAreRefused}, {"too-much", TooMuchIsRefused},
	                                                  {"pictures", PicturesAreRead}, {"no-pictures", PicturesThatCannotBeRead}, {"any-byte", AnyBrokenByte}, {"plain-hand", ThePlainHand}};
	for (const auto& [name, test]: ALL) {
		if (some.Next(name)) {
			const auto from = std::chrono::steady_clock::now();
			test();
			std::printf("%s: %d ms\n", name, static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count()));
		}
	}
	return Result();
}
