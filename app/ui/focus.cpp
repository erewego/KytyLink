#include "app/ui/focus.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace KytyLink {

namespace {
constexpr float TOUCH = 4; // neighbours may overlap by so much

// How far apart two stretches are; 0: they overlap.
float Gap(float a, float a_end, float b, float b_end) {
	return std::max({0.0f, b - a_end, a - b_end});
}
} // namespace

int NextInDirection(std::span<const Element> elements, int from, Direction direction, Act but) {
	if (from < 0 || from >= static_cast<int>(elements.size())) {
		return -1;
	}
	const Rect& r          = elements[static_cast<size_t>(from)].rect;
	const bool  sideways   = direction == Direction::Left || direction == Direction::Right;
	float       best_score = std::numeric_limits<float>::max();
	int         best       = -1;
	for (int i = 0; i < static_cast<int>(elements.size()); i++) {
		const auto& e = elements[static_cast<size_t>(i)];
		if (i == from || !TakesFocus(e) || (but != Act::None && e.act == but)) {
			continue;
		}
		const Rect& c     = e.rect;
		float       ahead = 0;
		switch (direction) {
			case Direction::Left: ahead = r.x - c.Right(); break;
			case Direction::Right: ahead = c.x - r.Right(); break;
			case Direction::Up: ahead = r.y - c.Bottom(); break;
			case Direction::Down: ahead = c.y - r.Bottom(); break;
		}
		const float aside = sideways ? Gap(r.y, r.Bottom(), c.y, c.Bottom()) : Gap(r.x, r.Right(), c.x, c.Right());
		// Sideways only along the row. Up and down also askew, or a short last row and a lone button could not be reached.
		if (ahead < -TOUCH || (sideways && aside > 0)) {
			continue;
		}
		const float off   = sideways ? std::abs(c.CentreY() - r.CentreY()) : std::abs(c.CentreX() - r.CentreX());
		const float score = std::max(ahead, 0.0f) + 2 * aside + 0.1f * off;
		if (score < best_score) {
			best_score = score;
			best       = i;
		}
	}
	return best;
}

int NearestTo(std::span<const Element> elements, const Rect& place, const Rect& within) {
	float best_score = std::numeric_limits<float>::max();
	int   best       = -1;
	for (int i = 0; i < static_cast<int>(elements.size()); i++) {
		const auto& e = elements[static_cast<size_t>(i)];
		const Rect& c = e.rect;
		if (!TakesFocus(e) || c.Bottom() <= within.y || c.y >= within.Bottom()) {
			continue;
		}
		const float outside = std::max(0.0f, within.y - c.y) + std::max(0.0f, c.Bottom() - within.Bottom());
		const float score   = Gap(place.x, place.Right(), c.x, c.Right()) + Gap(place.y, place.Bottom(), c.y, c.Bottom()) + 10 * outside +
			0.1f * (std::abs(c.CentreX() - place.CentreX()) + std::abs(c.CentreY() - place.CentreY()));
		if (score < best_score) {
			best_score = score;
			best       = i;
		}
	}
	return best;
}

} // namespace KytyLink
