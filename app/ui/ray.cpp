#include "app/ui/ray.h"

#include <cmath>

namespace KytyLink {

namespace {
using Vector = std::array<float, 3>;

constexpr float STICK_REST   = 0.2f;
constexpr float STICK_SPEED  = 1.5f; // pages in a second
constexpr float LEAST_FACING = 0.02f; // a ray almost along the plane jumps about on it

float Dot(const Vector& a, const Vector& b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vector Turned(const std::array<float, 4>& q, const Vector& v) {
	const Vector t = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
	return {v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1], v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2], v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0]};
}
} // namespace

bool RayOnPlane(const Pose& aim, const Plane& plane, float& x, float& y) {
	if (!IsRight(aim) || !IsRight(plane.centre) || !IsWithin(plane.width, 0.001f, 1000) || !IsWithin(plane.height, 0.001f, 1000)) {
		return false;
	}
	const Vector direction = Turned(aim.orientation, {0, 0, -1});
	const Vector normal    = Turned(plane.centre.orientation, {0, 0, 1});
	const Vector from      = {aim.position[0] - plane.centre.position[0], aim.position[1] - plane.centre.position[1], aim.position[2] - plane.centre.position[2]};
	const float  facing    = -Dot(direction, normal);
	const float  distance  = Dot(from, normal);
	if (facing < LEAST_FACING || distance <= 0) {
		return false;
	}
	const float  far = distance / facing;
	const Vector hit = {from[0] + far * direction[0], from[1] + far * direction[1], from[2] + far * direction[2]};
	x                = 0.5f + Dot(hit, Turned(plane.centre.orientation, {1, 0, 0})) / plane.width;
	y                = 0.5f - Dot(hit, Turned(plane.centre.orientation, {0, 1, 0})) / plane.height;
	return IsWithin(x, -1e6f, 1e6f) && IsWithin(y, -1e6f, 1e6f);
}

void RayPointer::Take(const std::array<Hand, 2>& hands, const Plane& plane, std::vector<PageEvent>& out) {
	const auto event = [&out](PageEvent::Kind kind) -> PageEvent& {
		auto& e = out.emplace_back();
		e.kind  = kind;
		e.by    = By::Pointer;
		e.dot   = true;
		return e;
	};
	const auto on_page = [&](size_t hand, float& x, float& y) {
		return hands[hand].there && RayOnPlane(hands[hand].aim, plane, x, y) && x >= 0 && x < 1 && y >= 0 && y < 1;
	};
	std::array<bool, 2> pressed = {};
	bool                back    = false;
	for (size_t i = 0; i < hands.size(); i++) {
		const bool stayed = hands[i].there && m_before[i].there; // what a hand holds when it is found again was pressed at some other time
		pressed[i]        = stayed && hands[i].trigger && !m_before[i].trigger;
		back              = back || (stayed && hands[i].back && !m_before[i].back);
	}
	float        x   = 0;
	float        y   = 0;
	const size_t had = m_hand;
	// A press past the page is not meant for it, and takes nothing over.
	if (const size_t other = 1 - m_hand; (pressed[other] && !pressed[m_hand] && on_page(other, x, y)) || (!hands[m_hand].there && hands[other].there)) {
		m_hand = other;
	}
	const bool on = on_page(m_hand, x, y);
	if (on) {
		auto& e = event(pressed[m_hand] && m_hand == had ? PageEvent::Kind::PointerPress : PageEvent::Kind::Point);
		e.x     = x;
		e.y     = y;
	} else if (m_on) {
		event(PageEvent::Kind::PointerGone);
	}
	m_on              = on;
	const float stick = hands[m_hand].there && IsWithin(hands[m_hand].stick, -1.01f, 1.01f) && std::abs(hands[m_hand].stick) > STICK_REST ? hands[m_hand].stick : 0;
	const float speed = -stick * STICK_SPEED;
	if (speed != m_speed) {
		m_speed = speed;
		event(PageEvent::Kind::ScrollSpeed).y = speed;
	}
	if (back) {
		event(PageEvent::Kind::Back);
	}
	m_before = hands;
}

} // namespace KytyLink
