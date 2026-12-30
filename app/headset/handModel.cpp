#include "app/headset/handModel.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint32_t AROUND = 20; // sides

// Metres. The handle lies along the grip's z, whose far end is where the thumb is; the nose along the aim's.
constexpr float HANDLE_TOP_M = -0.045f;
constexpr float NOSE_END_M   = 0.06f;
constexpr float NECK_M       = 0.010f; // its radius

// So many turned about z: each ring has a radius and a place along it, from the one end of the shape to the other, forward last.
void Lathe(HandModel& model, uint32_t joint, uint32_t material, std::span<const std::pair<float, float>> rings) {
	const auto   first_index  = static_cast<uint32_t>(model.indices.size());
	const auto   first_vertex = static_cast<uint32_t>(model.vertices.size());
	for (const auto& [radius, z]: rings) {
		for (uint32_t i = 0; i < AROUND; i++) {
			const float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(AROUND);
			model.vertices.push_back({.at = {radius * std::cos(angle), radius * std::sin(angle), z}});
		}
	}
	for (uint32_t ring = 0; ring + 1 < rings.size(); ring++) {
		for (uint32_t i = 0; i < AROUND; i++) {
			const uint32_t a = first_vertex + ring * AROUND + i;
			const uint32_t b = first_vertex + ring * AROUND + (i + 1) % AROUND;
			for (const uint32_t corner: {a, a + AROUND, b, b, a + AROUND, b + AROUND}) { // (z falls from ring to ring: seen from outside, against the clock)
				model.indices.push_back(corner);
			}
		}
	}
	MakeNormals(model, first_vertex, first_index);
	model.parts.push_back({.joint = joint, .material = material, .first = first_index, .count = static_cast<uint32_t>(model.indices.size()) - first_index});
}

} // namespace

std::array<int8_t, 4> PackedNormal(const Vector3& v) {
	const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	const auto  packed = [&](float x) { return static_cast<int8_t>(std::lround(std::clamp(x / length, -1.0f, 1.0f) * 127)); };
	return length > 1e-20f && std::isfinite(length) ? std::array<int8_t, 4> {packed(v[0]), packed(v[1]), packed(v[2]), 0} : std::array<int8_t, 4> {0, 0, 127, 0};
}

void MakeNormals(HandModel& model, size_t first_vertex, size_t first_index) {
	std::vector<Vector3> sums(model.vertices.size() - first_vertex);
	for (size_t i = first_index; i + 2 < model.indices.size(); i += 3) {
		const auto& a = model.vertices[model.indices[i]].at;
		const auto& b = model.vertices[model.indices[i + 1]].at;
		const auto& c = model.vertices[model.indices[i + 2]].at;
		const Vector3 u = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
		const Vector3 v = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
		const Vector3 n = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]}; // (as long as the triangle is large: large ones count for more)
		for (size_t k = 0; k < 3; k++) {
			auto& sum = sums[model.indices[i + k] - first_vertex];
			sum       = {sum[0] + n[0], sum[1] + n[1], sum[2] + n[2]};
		}
	}
	for (size_t i = 0; i < sums.size(); i++) {
		model.vertices[first_vertex + i].normal = PackedNormal(sums[i]);
	}
}

void MeasureJoints(HandModel& model) {
	std::vector<uint8_t> begun(model.joints.size());
	for (const auto& part: model.parts) {
		auto& joint = model.joints[part.joint];
		for (uint32_t i = part.first; i < part.first + part.count; i++) {
			const auto& at = model.vertices[model.indices[i]].at;
			if (std::exchange(begun[part.joint], uint8_t {1}) == 0) {
				joint.least = joint.most = at;
			}
			for (size_t k = 0; k < 3; k++) {
				joint.least[k] = std::min(joint.least[k], at[k]);
				joint.most[k]  = std::max(joint.most[k], at[k]);
			}
		}
	}
}

void PlaceJoints(const HandModel& model, const Matrix& where, std::span<const Movement> moved, std::vector<Matrix>& places, std::vector<uint8_t>& hidden) {
	places.assign(model.joints.size(), where);
	hidden.assign(model.joints.size(), 0);
	for (size_t i = 1; i < model.joints.size(); i++) {
		const auto&     joint = model.joints[i];
		const Movement* now   = joint.moved >= 0 && static_cast<size_t>(joint.moved) < moved.size() ? &moved[static_cast<size_t>(joint.moved)] : nullptr;
		places[i]             = Times(Times(places[joint.above], joint.fixed), now != nullptr && !now->rests ? now->pose : joint.rest);
		hidden[i]             = hidden[joint.above] != 0 || (now != nullptr && now->hidden) ? 1 : 0;
	}
}

HandModel PlainHand() {
	enum : uint32_t { MODEL, HANDLE, NECK, NOSE, JOINTS };
	enum : uint32_t { BODY, TIP };
	HandModel model;
	model.joints.resize(JOINTS);
	model.materials = {{.colour = {0.16f, 0.17f, 0.20f, 1}}, {.colour = {0.42f, 0.45f, 0.52f, 1}}};
	constexpr std::array<std::pair<float, float>, 11> HANDLE_RINGS = {{{0.0f, 0.058f}, {0.008f, 0.057f}, {0.014f, 0.053f}, {0.0165f, 0.046f}, {0.0165f, 0.02f}, {0.0155f, 0.0f}, {0.0165f, -0.02f},
	                                                                    {0.0165f, -0.038f}, {0.014f, -0.045f}, {0.008f, -0.049f}, {0.0f, -0.050f}}};
	constexpr std::array<std::pair<float, float>, 2>  NECK_RINGS   = {{{NECK_M, 0.0f}, {NECK_M, -1.0f}}};
	constexpr std::array<std::pair<float, float>, 8>  NOSE_RINGS   = {{{0.0f, 0.074f}, {0.009f, 0.072f}, {0.0135f, 0.066f}, {0.0135f, 0.05f}, {0.010f, 0.022f}, {0.006f, 0.004f}, {0.0035f, 0.0008f}, {0.0f, 0.0f}}};
	Lathe(model, HANDLE, BODY, HANDLE_RINGS);
	Lathe(model, NECK, BODY, NECK_RINGS);
	Lathe(model, NOSE, TIP, NOSE_RINGS);
	MeasureJoints(model);
	return model;
}

void PlacePlainHand(const Pose& grip, const Pose& aim, std::vector<Matrix>& places, std::vector<uint8_t>& hidden) {
	const Vector3 top    = Joined(grip, {{0, 0, 0, 1}, {0, 0, HANDLE_TOP_M + 0.01f}}).position;
	const Vector3 end    = Joined(aim, {{0, 0, 0, 1}, {0, 0, NOSE_END_M}}).position;
	float         length = 0;
	const Pose    neck   = Along(top, end, {}, length); // its y goes from the one to the other,
	const Vector3 y      = Turned(neck.orientation, {0, 1, 0});
	const Vector3 x      = Turned(neck.orientation, {1, 0, 0});
	const Vector3 z      = Turned(neck.orientation, {0, 0, 1});
	// and the shape's -z has to: (x, z, -y) is turned as (x, y, z) is.
	const Matrix stretched = {x[0], z[0], -y[0] * length, top[0], x[1], z[1], -y[1] * length, top[1], x[2], z[2], -y[2] * length, top[2]};
	places = {Of(grip), Of(grip), stretched, Of(aim)};
	hidden = {0, 0, static_cast<uint8_t>(length > 0.001f ? 0 : 1), 0};
}

} // namespace KytyLink
