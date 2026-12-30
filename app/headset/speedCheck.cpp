#include "app/headset/speedCheck.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KytyLink {

namespace {

constexpr float FITS   = 0.9f;
constexpr float BETTER = 0.05f; // by so much another way has to fit better than the right one

float Times(const Vector3& a, const Vector3& b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// From one to the other, as a turn about these axes, in radians.
Vector3 TurnBetween(const Pose& from, const Pose& to) {
	const auto  q      = Joined({to.orientation, {}}, Inverse({from.orientation, {}})).orientation;
	const float sine   = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
	const float side   = q[3] < 0 ? -1.0f : 1.0f; // the shorter way round
	const float length = sine > 1e-6f ? 2 * std::atan2(sine, side * q[3]) / sine * side : 0;
	return {q[0] * length, q[1] * length, q[2] * length};
}

} // namespace

bool SpeedCheck::Sums::Add(const Vector3& went, const Vector3& given_now, const Vector3& given_own) {
	const float square = Times(went, went);
	for (size_t i = 0; i < 3; i++) {
		for (size_t k = 0; k < 3; k++) {
			both[i][k] += went[i] * given_now[k] / square;
		}
	}
	own += Times(went, given_own) / square;
	given += Times(given_now, given_now) / square;
	count++;
	along[static_cast<size_t>(std::ranges::max_element(went, {}, [](float x) { return std::abs(x); }) - went.begin())]++;
	const float as_it_is = Fits(both[0][0] + both[1][1] + both[2][2]);
	const bool  told     = std::max(std::abs(as_it_is), std::abs(Fits(own))) < FITS || std::abs(as_it_is - Fits(own)) > 2 * BETTER;
	done                 = count >= MOST || (told && std::ranges::all_of(along, [](uint32_t n) { return n >= EACH; }));
	return done;
}

float SpeedCheck::Sums::Fits(float sum) const {
	return sum / std::sqrt(std::max(given * static_cast<float>(count), 1e-12f));
}

std::string SpeedCheck::Sums::Verdict() const {
	constexpr const char*                    AXES = "xyz";
	std::array<char, 160>                    text;
	const float                              size = std::sqrt(given / static_cast<float>(std::max(count, 1u)));
	const float                              as_it_is = Fits(both[0][0] + both[1][1] + both[2][2]);
	const float                              in_own   = Fits(own);
	std::array<size_t, 3>                    order    = {0, 1, 2};
	std::array<size_t, 3>                    from     = order;
	float                                    best     = 0;
	do { // each axis by another one, on whichever side
		const float fits = Fits(std::abs(both[0][order[0]]) + std::abs(both[1][order[1]]) + std::abs(both[2][order[2]]));
		if (fits > best + 1e-4f) {
			best = fits;
			from = order;
		}
	} while (std::next_permutation(order.begin(), order.end()));
	std::string says;
	if (size < 0.1f) {
		says = "is valid but zero";
	} else if (as_it_is >= FITS && as_it_is + BETTER >= std::max(best, in_own)) {
		std::snprintf(text.data(), text.size(), size > 0.7f && size < 1.4f ? "agrees with the change of place, %.2f of it" : "has the right way, and is %.2f times as much", static_cast<double>(size));
		says = text.data();
		says += std::abs(as_it_is - in_own) <= 2 * BETTER ? "; its own axes were nearly the same all the time" : "";
	} else if (std::abs(in_own) >= FITS && std::abs(in_own) + BETTER >= best) {
		says = in_own > 0 ? "is in its own axes" : "is in its own axes, with the wrong sign";
	} else if (as_it_is <= -FITS) {
		says = "has the wrong sign";
	} else if (best >= FITS) {
		says = "has wrong axes:";
		for (size_t i = 0; i < 3; i++) {
			std::snprintf(text.data(), text.size(), "%s %c is given as %s%c", i == 0 ? "" : ",", AXES[i], both[i][from[i]] < 0 ? "-" : "", AXES[from[i]]);
			says += text.data();
		}
	} else {
		std::snprintf(text.data(), text.size(), "does not agree: %.2f as it is, %.2f in its own axes, %.2f with other axes, where 1 fits", static_cast<double>(as_it_is), static_cast<double>(in_own),
		              static_cast<double>(best));
		says = text.data();
	}
	std::snprintf(text.data(), text.size(), " (seen %u times, along x %u, y %u, z %u)", count, along[0], along[1], along[2]);
	return says + text.data();
}

std::array<std::string, 2> SpeedCheck::See(const Now& now) {
	const double apart = now.at_s - m_before.at_s;
	if (m_knows && apart >= 0 && apart < APART_S) {
		return {};
	}
	const Now before = m_before;
	const bool knew  = m_knows && apart > 0 && apart < TOO_LONG_S;
	m_before         = now;
	m_knows          = true;
	if (!knew) {
		return {};
	}
	const auto look = [&](Sums& sums, bool counts, const Vector3& change, const Vector3& given_before, const Vector3& given_now, float least, const char* what) -> std::string {
		if (sums.done || !counts) {
			return {};
		}
		Vector3 went;
		Vector3 given;
		for (size_t i = 0; i < 3; i++) {
			went[i]  = change[i] / static_cast<float>(apart);
			given[i] = (given_before[i] + given_now[i]) / 2;
		}
		const float all = Times(went, went) + Times(given, given);
		const bool  told = std::isfinite(all) && Times(went, went) >= least * least && sums.Add(went, given, Turned(now.pose.orientation, given));
		return told ? what + sums.Verdict() : std::string();
	};
	const auto& p = now.pose.position;
	const auto& b = before.pose.position;
	return {look(m_place, now.placed && before.placed, {p[0] - b[0], p[1] - b[1], p[2] - b[2]}, before.speed, now.speed, MOVES, "the speed "),
	        look(m_turn, now.turned && before.turned, TurnBetween(before.pose, now.pose), before.turning, now.turning, TURNS, "the turning speed ")};
}

} // namespace KytyLink
