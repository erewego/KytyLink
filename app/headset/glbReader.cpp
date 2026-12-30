#include "app/headset/glbReader.h"

#include "app/headset/json.h"
#include "app/headset/modelPicture.h"
#include "protocol/pose.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <optional>
#include <string_view>
#include <vector>

namespace KytyLink {

namespace {

constexpr uint32_t GLB_MAGIC    = 0x46546C67; // "glTF"
constexpr uint32_t JSON_CHUNK   = 0x4E4F534A;
constexpr uint32_t BINARY_CHUNK = 0x004E4942;
constexpr uint32_t MOST_LIST    = 4096; // accessors, views, meshes, materials ... each
constexpr uint32_t MOST_BUFFERS = 8;
constexpr uint32_t TRIANGLES    = 4;
constexpr float    MOST_STRETCH = 10000;
constexpr float    GREY         = 0.30f; // of light, for what should have a picture

// These may be asked for and cost nothing but looks when they are left out.
constexpr std::array<std::string_view, 3> HARMLESS_GLTF = {"KHR_texture_basisu", "KHR_materials_unlit", "KHR_texturebasisu"}; // (the last as OpenXR's text has it)

uint32_t Little(std::span<const uint8_t> bytes, size_t at) {
	return static_cast<uint32_t>(bytes[at]) | static_cast<uint32_t>(bytes[at + 1]) << 8u | static_cast<uint32_t>(bytes[at + 2]) << 16u | static_cast<uint32_t>(bytes[at + 3]) << 24u;
}

// Of a "data:" address, which has it in base64.
std::optional<std::vector<uint8_t>> FromAddress(const std::string& address) {
	const auto comma = address.find(";base64,");
	if (!address.starts_with("data:") || comma == std::string::npos) {
		return std::nullopt;
	}
	std::vector<uint8_t> bytes;
	bytes.reserve(address.size() * 3 / 4);
	uint32_t held = 0;
	uint32_t bits = 0;
	for (size_t i = comma + 8; i < address.size() && address[i] != '='; i++) {
		const char    c     = address[i];
		const int32_t digit = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
		if (digit < 0) {
			return std::nullopt;
		}
		held = held << 6u | static_cast<uint32_t>(digit);
		if ((bits += 6) >= 8) {
			bits -= 8;
			bytes.push_back(static_cast<uint8_t>(held >> bits));
		}
	}
	return bytes;
}

// Numbers as an accessor has them: each place was looked at before.
struct Numbers {
	std::span<const uint8_t> bytes; // from the first one on
	uint32_t                 count    = 0;
	uint32_t                 each     = 0; // from one to the next, in bytes
	uint32_t                 kind     = 0; // glTF's componentType
	uint32_t                 parts    = 0; // numbers in one
	bool                     as_share = false;

	[[nodiscard]] float At(uint32_t i, uint32_t part) const {
		const size_t from = size_t {i} * each;
		const auto   read = [&]<typename T>(T) {
			T value;
			std::memcpy(&value, bytes.data() + from + part * sizeof(T), sizeof(T));
			return value;
		};
		switch (kind) {
			case 5120: return Shared(read(int8_t {}), 127);
			case 5121: return Shared(read(uint8_t {}), 255);
			case 5122: return Shared(read(int16_t {}), 32767);
			case 5123: return Shared(read(uint16_t {}), 65535);
			default: return read(float {});
		}
	}
	[[nodiscard]] uint32_t Index(uint32_t i) const {
		const uint8_t* const at = bytes.data() + size_t {i} * each;
		uint16_t             two;
		uint32_t             four;
		switch (kind) {
			case 5121: return *at;
			case 5123: std::memcpy(&two, at, sizeof(two)); return two;
			default: std::memcpy(&four, at, sizeof(four)); return four;
		}
	}

private:
	template <typename T>
	[[nodiscard]] float Shared(T value, float most) const {
		return as_share ? std::max(static_cast<float>(value) / most, -1.0f) : static_cast<float>(value);
	}
};

class Reader {
public:
	Reader(std::span<const uint8_t> file, std::span<const std::string> moved, HandModel& model): m_file(file), m_moved(moved), m_model(model) {}

	bool Read();
	[[nodiscard]] const std::string& Why() const { return m_why; }

private:
	struct Piece { // of a mesh, where the scene has it
		uint32_t    joint    = 0;
		uint32_t    material = 0; // of the file; their count: none
		Matrix      place    = SAME;
		Json::Value what;
	};

	bool No(const std::string& why) {
		m_why = m_why.empty() ? why : m_why;
		return false;
	}
	bool Open();
	bool Lists();
	bool Buffers();
	bool Walk();
	bool TakePiece(const Piece& piece);
	bool TakeIndices(const Piece& piece, uint32_t vertices);
	bool Finish();
	void Note();

	[[nodiscard]] std::optional<std::span<const uint8_t>> View(std::optional<uint32_t> number, uint32_t* stride = nullptr) const;
	[[nodiscard]] std::optional<Numbers>                  Accessor(Json::Value number, uint32_t parts, std::span<const uint32_t> kinds) const;
	[[nodiscard]] static std::optional<Matrix>            PlaceOf(const Json::Value& node);
	uint32_t                                              Material(uint32_t number);
	int                                                   Picture(const Json::Value& texture);

	std::span<const uint8_t>              m_file;
	std::span<const std::string>          m_moved;
	HandModel&                            m_model;
	std::string                           m_why;
	Json                                  m_json;
	std::optional<std::span<const uint8_t>> m_binary;
	std::vector<std::vector<uint8_t>>     m_unpacked; // buffers that were text
	std::vector<std::span<const uint8_t>> m_buffers;
	std::vector<Json::Value>              m_views, m_accessors, m_nodes, m_meshes, m_materials, m_textures, m_images;
	std::vector<Piece>                    m_pieces;
	std::vector<int>                      m_material_as; // where it is in the model; -1: not yet
	std::vector<int>                      m_image_as;    // the same; -2: it cannot be read
	uint32_t                              m_ktx2 = 0, m_unread = 0, m_too_many = 0, m_no_triangles = 0, m_skins = 0, m_not_moved = 0;
};

bool Reader::Open() {
	if (m_file.size() < 20 || m_file.size() > MOST_MODEL_BYTES || Little(m_file, 0) != GLB_MAGIC) {
		return No("no GLB file");
	}
	const uint32_t length = Little(m_file, 8);
	if (Little(m_file, 4) != 2 || length < 20 || length > m_file.size()) {
		return No("a GLB file that is cut off, or no version 2");
	}
	std::optional<std::string_view> text;
	for (size_t at = 12; at + 8 <= length;) {
		const size_t   size = Little(m_file, at);
		const uint32_t kind = Little(m_file, at + 4);
		if (size > length - at - 8) {
			return No("a chunk that is longer than the file");
		}
		const auto chunk = m_file.subspan(at + 8, size);
		if (!text && kind != JSON_CHUNK) {
			return No("a GLB file that does not begin with its JSON");
		}
		if (!text) {
			text = {reinterpret_cast<const char*>(chunk.data()), chunk.size()};
		} else if (kind == BINARY_CHUNK && !m_binary) {
			m_binary = chunk;
		}
		at += 8 + (size + 3) / 4 * 4;
	}
	return (text && m_json.Read(*text) && m_json.Root().Is() == Json::Kind::Object) || No("JSON that cannot be read");
}

bool Reader::Lists() {
	const auto root = m_json.Root();
	if (!root["asset"]["version"].Text().starts_with("2.")) {
		return No("not glTF 2");
	}
	for (const auto& extension: root["extensionsRequired"].All()) {
		const auto name = extension.Text();
		if (std::ranges::find(KNOWN_GLTF, name) == KNOWN_GLTF.end() && std::ranges::find(HARMLESS_GLTF, name) == HARMLESS_GLTF.end()) {
			std::string plain;
			std::ranges::copy_if(std::string_view(name).substr(0, 48), std::back_inserter(plain), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; });
			return No("it needs " + (plain.empty() ? std::string("an extension of glTF without a name") : plain));
		}
	}
	for (const auto& [to, name]: {std::pair {&m_views, "bufferViews"}, {&m_accessors, "accessors"}, {&m_nodes, "nodes"}, {&m_meshes, "meshes"}, {&m_materials, "materials"}, {&m_textures, "textures"}, {&m_images, "images"}}) {
		const auto list = root[name];
		if (list.Count() > (to == &m_nodes ? MOST_MODEL_NODES : MOST_LIST)) {
			return No(std::string("too many ") + name);
		}
		*to = list.All();
	}
	m_material_as.assign(m_materials.size() + 1, -1);
	m_image_as.assign(m_images.size(), -1);
	return true;
}

bool Reader::Buffers() {
	const auto list = m_json.Root()["buffers"];
	if (list.Count() > MOST_BUFFERS) {
		return No("too many buffers");
	}
	m_unpacked.reserve(MOST_BUFFERS);
	for (const auto& buffer: list.All()) {
		const auto               length = buffer["byteLength"].Whole(MOST_MODEL_BYTES);
		std::span<const uint8_t> bytes;
		if (buffer["uri"].IsThere()) {
			auto unpacked = FromAddress(buffer["uri"].Text());
			if (!unpacked) {
				return No("a buffer outside of the file");
			}
			bytes = m_unpacked.emplace_back(std::move(*unpacked));
		} else if (m_buffers.empty() && m_binary) {
			bytes = *m_binary;
		} else {
			return No("a buffer that is not there");
		}
		if (!length || *length > bytes.size()) {
			return No("a buffer that is cut off");
		}
		m_buffers.push_back(bytes.first(*length));
	}
	return true;
}

std::optional<std::span<const uint8_t>> Reader::View(std::optional<uint32_t> number, uint32_t* stride) const {
	if (!number || *number >= m_views.size()) {
		return std::nullopt;
	}
	const auto& view   = m_views[*number];
	const auto  buffer = view["buffer"].Whole(MOST_BUFFERS);
	const auto  from   = view["byteOffset"].IsThere() ? view["byteOffset"].Whole(MOST_MODEL_BYTES) : 0u;
	const auto  length = view["byteLength"].Whole(MOST_MODEL_BYTES);
	if (!buffer || *buffer >= m_buffers.size() || !from || !length || *from > m_buffers[*buffer].size() || *length > m_buffers[*buffer].size() - *from) {
		return std::nullopt;
	}
	if (stride != nullptr && view["byteStride"].IsThere()) {
		const auto each = view["byteStride"].Whole(252);
		if (!each || *each < 4) {
			return std::nullopt;
		}
		*stride = *each;
	}
	return m_buffers[*buffer].subspan(*from, *length);
}

std::optional<Numbers> Reader::Accessor(Json::Value number, uint32_t parts, std::span<const uint32_t> kinds) const {
	const auto at = number.Whole(MOST_LIST);
	if (!at || *at >= m_accessors.size()) {
		return std::nullopt;
	}
	const auto&                       a      = m_accessors[*at];
	constexpr std::array<const char*, 5> TYPES = {"", "SCALAR", "VEC2", "VEC3", "VEC4"};
	const auto                        kind   = a["componentType"].Whole(5126);
	const auto                        count  = a["count"].Whole(std::max(MOST_MODEL_INDICES, MOST_MODEL_VERTICES));
	const auto                        from   = a["byteOffset"].IsThere() ? a["byteOffset"].Whole(MOST_MODEL_BYTES) : 0u;
	if (!kind || std::ranges::find(kinds, *kind) == kinds.end() || !count || *count == 0 || !from || a["type"].Text() != TYPES[parts] || a["sparse"].IsThere()) {
		return std::nullopt;
	}
	const uint32_t one    = (*kind <= 5121 ? 1u : *kind <= 5123 ? 2u : 4u) * parts;
	uint32_t       stride = one;
	const auto     view   = View(a["bufferView"].Whole(MOST_LIST), &stride);
	if (!view || stride < one || *from > view->size() || (uint64_t {*count} - 1) * stride + one > view->size() - *from) {
		return std::nullopt;
	}
	return Numbers {view->subspan(*from), *count, stride, *kind, parts, a["normalized"].True()};
}

std::optional<Matrix> Reader::PlaceOf(const Json::Value& node) {
	const auto numbers = [&](const char* name, auto& to) {
		const auto list = node[name];
		if (!list.IsThere()) {
			return true;
		}
		const auto all = list.All();
		if (all.size() != to.size()) {
			return false;
		}
		for (size_t i = 0; i < to.size(); i++) {
			const auto  number = all[i].Number();
			const float value  = number ? static_cast<float>(std::clamp(*number, -1e6, 1e6)) : 1e6f;
			if (!IsWithin(value, -MOST_STRETCH, MOST_STRETCH)) {
				return false;
			}
			to[i] = value;
		}
		return true;
	};
	if (node["matrix"].IsThere()) { // column by column
		std::array<float, 16> m = {};
		if (!numbers("matrix", m)) {
			return std::nullopt;
		}
		return Matrix {m[0], m[4], m[8], m[12], m[1], m[5], m[9], m[13], m[2], m[6], m[10], m[14]};
	}
	Vector3              moved     = {};
	Vector3              stretched = {1, 1, 1};
	std::array<float, 4> turned    = {0, 0, 0, 1};
	if (!numbers("translation", moved) || !numbers("scale", stretched) || !numbers("rotation", turned)) {
		return std::nullopt;
	}
	const float length = std::sqrt(turned[0] * turned[0] + turned[1] * turned[1] + turned[2] * turned[2] + turned[3] * turned[3]);
	if (!IsWithin(length, 0.5f, 2)) {
		return std::nullopt;
	}
	for (float& x: turned) {
		x /= length;
	}
	return Of(turned, moved, stretched);
}

// From the scene's roots down. Each node may be there once: so a ring, or a node with two above it, ends it.
bool Reader::Walk() {
	const auto root   = m_json.Root();
	const auto scenes = root["scenes"].All();
	const auto which  = root["scene"].IsThere() ? root["scene"].Whole(MOST_LIST) : 0u;
	if (!which || *which >= scenes.size()) {
		return No("no scene");
	}
	struct Next {
		uint32_t node  = 0;
		uint32_t joint = 0;
		Matrix   place = SAME; // of what it hangs on, as the joint has it
	};
	std::vector<uint8_t> seen(m_nodes.size());
	std::vector<int>     names(m_nodes.size(), -1);
	std::vector<Next>    todo;
	const auto           push = [&](const Json::Value& list, uint32_t joint, const Matrix& place) {
		for (const auto& child: list.All()) {
			const auto number = child.Whole(MOST_MODEL_NODES);
			if (!number || *number >= m_nodes.size() || seen[*number] != 0) {
				return false;
			}
			seen[*number] = 1;
			todo.push_back({*number, joint, place});
		}
		return true;
	};
	for (size_t i = 0; i < m_moved.size(); i++) { // each name is to be that of one node
		int found = -1;
		int count = 0;
		for (size_t node = 0; node < m_nodes.size(); node++) {
			if (m_nodes[node]["name"].Text() == m_moved[i]) {
				found = static_cast<int>(node);
				count++;
			}
		}
		if (count == 1 && names[static_cast<size_t>(found)] < 0) {
			names[static_cast<size_t>(found)] = static_cast<int>(i);
		} else {
			m_not_moved++;
		}
	}
	m_model.joints.emplace_back();
	bool ok = push(scenes[*which]["nodes"], 0, SAME);
	while (ok && !todo.empty()) {
		const Next next = todo.back();
		todo.pop_back();
		const auto& node  = m_nodes[next.node];
		const auto  place = PlaceOf(node);
		if (!place) {
			return No("a node that is nowhere");
		}
		uint32_t joint = next.joint;
		Matrix   here  = Times(next.place, *place);
		if (names[next.node] >= 0) {
			if (m_model.joints.size() >= MOST_MODEL_JOINTS) {
				return No("too many parts that move");
			}
			joint = static_cast<uint32_t>(m_model.joints.size());
			m_model.joints.push_back({.above = next.joint, .fixed = next.place, .rest = *place, .moved = names[next.node]});
			here = SAME;
		}
		if (const auto mesh = node["mesh"]; mesh.IsThere()) {
			const auto number = mesh.Whole(MOST_LIST);
			if (!number || *number >= m_meshes.size()) {
				return No("a mesh that is not there");
			}
			const bool skin = node["skin"].IsThere(); // it stands where its bones have it at rest, which is as it was drawn
			m_skins += skin ? 1 : 0;
			for (const auto& piece: m_meshes[*number]["primitives"].All()) {
				const auto material = piece["material"].IsThere() ? piece["material"].Whole(MOST_LIST) : static_cast<uint32_t>(m_materials.size());
				if (!material || *material > m_materials.size()) {
					return No("a material that is not there");
				}
				if (m_pieces.size() >= MOST_LIST) {
					return No("too many pieces");
				}
				if (piece["mode"].IsThere() && piece["mode"].Whole(6) != TRIANGLES) {
					m_no_triangles++;
					continue;
				}
				m_pieces.push_back({skin ? 0 : joint, *material, skin ? SAME : here, piece});
			}
		}
		ok = push(node["children"], joint, here);
	}
	return ok || No("nodes that do not make a tree");
}

int Reader::Picture(const Json::Value& texture) {
	const auto number = texture["index"].Whole(MOST_LIST);
	if (!number || *number >= m_textures.size()) {
		m_unread++;
		return -1;
	}
	const auto& which = m_textures[*number];
	const auto  image = which["source"].Whole(MOST_LIST);
	if (!image || *image >= m_images.size()) {
		(which["extensions"]["KHR_texture_basisu"].IsThere() ? m_ktx2 : m_unread)++;
		return -1;
	}
	int& as = m_image_as[*image];
	if (as != -1) {
		return std::max(as, -1);
	}
	as = -2;
	if (m_model.pictures.size() >= MOST_MODEL_PICTURES) {
		m_too_many++;
		return -1;
	}
	std::optional<std::vector<uint8_t>>     unpacked;
	std::optional<std::span<const uint8_t>> bytes;
	if (const auto address = m_images[*image]["uri"]; address.IsThere()) {
		unpacked = FromAddress(address.Text());
		bytes    = unpacked ? std::optional(std::span<const uint8_t>(*unpacked)) : std::nullopt;
	} else {
		bytes = View(m_images[*image]["bufferView"].Whole(MOST_LIST));
	}
	HandModel::Picture picture;
	if (!bytes || !ReadPicture(*bytes, MOST_PICTURE_KEPT, picture)) {
		(bytes && KindOf(*bytes) == PictureKind::Ktx2 ? m_ktx2 : m_unread)++;
		return -1;
	}
	as = static_cast<int>(m_model.pictures.size());
	m_model.pictures.push_back(std::move(picture));
	return as;
}

uint32_t Reader::Material(uint32_t number) {
	int& as = m_material_as[number];
	if (as >= 0) {
		return static_cast<uint32_t>(as);
	}
	HandModel::Material made;
	if (number < m_materials.size()) {
		const auto& from   = m_materials[number];
		const auto  basic  = from["pbrMetallicRoughness"];
		const auto  colour = basic["baseColorFactor"].All();
		for (size_t i = 0; colour.size() == 4 && i < 4; i++) {
			made.colour[i] = static_cast<float>(std::clamp(colour[i].Number().value_or(1), 0.0, 1.0));
		}
		made.both_sides = from["doubleSided"].True();
		const auto mode = from["alphaMode"].Text();
		if (mode == "MASK") {
			made.cut = static_cast<float>(std::clamp(from["alphaCutoff"].Number().value_or(0.5), 0.0, 1.0));
		} else if (mode == "BLEND") { // nothing is mixed here: most of it, or nothing
			made.cut = 0.5f;
		}
		if (const auto texture = basic["baseColorTexture"]; texture.IsThere()) {
			made.picture = Picture(texture);
			if (made.picture < 0) {
				for (size_t i = 0; i < 3; i++) {
					made.colour[i] *= GREY;
				}
			}
		}
	}
	as = static_cast<int>(m_model.materials.size());
	m_model.materials.push_back(made);
	return static_cast<uint32_t>(as);
}

bool Reader::TakeIndices(const Piece& piece, uint32_t vertices) {
	const auto   first = static_cast<uint32_t>(m_model.vertices.size()) - vertices;
	const size_t begin = m_model.indices.size();
	if (const auto which = piece.what["indices"]; which.IsThere()) {
		constexpr std::array<uint32_t, 3> KINDS = {5121, 5123, 5125};
		const auto                        from  = Accessor(which, 1, KINDS);
		if (!from || from->count % 3 != 0) {
			return No("triangles that cannot be read");
		}
		if (m_model.indices.size() + from->count > MOST_MODEL_INDICES) {
			return No("more than " + std::to_string(MOST_MODEL_INDICES / 3) + " triangles");
		}
		for (uint32_t i = 0; i < from->count; i++) {
			const uint32_t index = from->Index(i);
			if (index >= vertices) {
				return No("a corner that is not there");
			}
			m_model.indices.push_back(first + index);
		}
	} else {
		if (vertices % 3 != 0 || m_model.indices.size() + vertices > MOST_MODEL_INDICES) {
			return No("triangles that cannot be read");
		}
		for (uint32_t i = 0; i < vertices; i++) {
			m_model.indices.push_back(first + i);
		}
	}
	for (size_t i = begin; Volume(piece.place) < 0 && i < m_model.indices.size(); i += 3) { // a mirror turns them round
		std::swap(m_model.indices[i + 1], m_model.indices[i + 2]);
	}
	return true;
}

bool Reader::TakePiece(const Piece& piece) {
	constexpr std::array<uint32_t, 5> ANY = {5126, 5120, 5121, 5122, 5123};
	const auto                        at  = piece.what["attributes"];
	const auto                        places = Accessor(at["POSITION"], 3, ANY);
	if (!places) {
		return No("corners that cannot be read");
	}
	if (m_model.vertices.size() + places->count > MOST_MODEL_VERTICES) {
		return No("more than " + std::to_string(MOST_MODEL_VERTICES) + " corners");
	}
	const auto     normals  = Accessor(at["NORMAL"], 3, ANY);
	const uint32_t material = Material(piece.material);
	const auto&    made     = m_model.materials[material];
	const auto     texture  = piece.material < m_materials.size() ? m_materials[piece.material]["pbrMetallicRoughness"]["baseColorTexture"] : Json::Value {};
	const auto     uvs      = made.picture >= 0 ? Accessor(at[texture["texCoord"].Whole(1).value_or(0) == 1 ? "TEXCOORD_1" : "TEXCOORD_0"], 2, ANY) : std::nullopt;
	const bool     smooth   = !normals || normals->count != places->count;
	const auto     first    = static_cast<uint32_t>(m_model.indices.size());
	const size_t   begin    = m_model.vertices.size();
	const float    sign     = Volume(piece.place) < 0 ? -1.0f : 1.0f;
	for (uint32_t i = 0; i < places->count; i++) {
		HandModel::Vertex vertex;
		vertex.at = Moved(piece.place, {places->At(i, 0), places->At(i, 1), places->At(i, 2)});
		for (const float& x: vertex.at) {
			if (!IsWithin(x, -MOST_STRETCH, MOST_STRETCH)) {
				return No("a corner that is nowhere");
			}
		}
		if (!smooth) {
			const Vector3 n = Leaning(piece.place, {normals->At(i, 0) * sign, normals->At(i, 1) * sign, normals->At(i, 2) * sign});
			vertex.normal   = PackedNormal(n);
		}
		if (uvs && i < uvs->count) {
			const float u = uvs->At(i, 0);
			const float v = uvs->At(i, 1);
			vertex.uv     = {IsWithin(u, -1000, 1000) ? u : 0, IsWithin(v, -1000, 1000) ? v : 0};
		}
		m_model.vertices.push_back(vertex);
	}
	if (!TakeIndices(piece, places->count)) {
		return false;
	}
	if (smooth) {
		MakeNormals(m_model, begin, first);
	}
	const auto count = static_cast<uint32_t>(m_model.indices.size()) - first;
	if (auto& parts = m_model.parts; !parts.empty() && parts.back().joint == piece.joint && parts.back().material == material) {
		parts.back().count += count;
	} else if (parts.size() < MOST_MODEL_PARTS) {
		parts.push_back({piece.joint, material, first, count});
	} else {
		return No("more than " + std::to_string(MOST_MODEL_PARTS) + " parts");
	}
	return true;
}

// Whether what came out of it can be held in a hand.
bool Reader::Finish() {
	if (m_model.indices.empty()) {
		return No("nothing to be seen");
	}
	MeasureJoints(m_model);
	std::vector<Matrix>  places;
	std::vector<uint8_t> hidden;
	PlaceJoints(m_model, SAME, {}, places, hidden);
	float farthest = 0;
	for (size_t i = 0; i < places.size(); i++) {
		for (const auto& corner: {m_model.joints[i].least, m_model.joints[i].most}) {
			for (const float x: corner == Vector3 {} ? corner : Moved(places[i], corner)) {
				farthest = std::max(farthest, std::isfinite(x) ? std::abs(x) : MOST_STRETCH);
			}
		}
	}
	return (farthest >= LEAST_MODEL_M && farthest <= MOST_MODEL_M) || No("not of a controller's size");
}

void Reader::Note() {
	const auto note = [&](uint32_t count, const char* what) {
		if (count != 0) {
			m_model.notes += (m_model.notes.empty() ? "" : ", ") + std::to_string(count) + " " + what;
		}
	};
	note(m_ktx2, "pictures in KTX2 (Basis), which are not read here");
	note(m_unread, "pictures that cannot be read");
	note(m_too_many, "pictures too many");
	note(m_no_triangles, "pieces that are no triangles");
	note(m_skins, "skins, which stay at rest");
	note(m_not_moved, "parts that should move and are not found");
}

bool Reader::Read() {
	m_model = {};
	if (!Open() || !Lists() || !Buffers() || !Walk()) {
		return false;
	}
	// What hangs on the same joint and has the same material becomes one draw.
	std::ranges::stable_sort(m_pieces, [](const Piece& a, const Piece& b) { return a.joint != b.joint ? a.joint < b.joint : a.material < b.material; });
	for (const auto& piece: m_pieces) {
		if (!TakePiece(piece)) {
			return false;
		}
	}
	Note();
	return Finish();
}

} // namespace

bool ReadGlb(std::span<const uint8_t> file, std::span<const std::string> moved, HandModel& model, std::string& why) {
	Reader     reader(file, moved, model);
	const bool read = reader.Read();
	why             = reader.Why();
	if (!read) {
		model = {};
	}
	return read;
}

} // namespace KytyLink
