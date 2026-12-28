#include "app/ui/backdrop.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

namespace KytyLink {

namespace {
constexpr uint64_t STAYS_US     = 300'000; // longer than the steps of a direction that is held
constexpr float    FADE         = 0.35f;   // seconds
constexpr int      MOST_ON_SIDE = 4096;    // of what comes
constexpr float    MOST_SHAPE   = 16;      // the longer side by the shorter one
constexpr uint8_t  THERE        = 24;      // alpha from which on a pixel of a logo counts,
constexpr uint8_t  SOLID        = 128;     // and from which on its colour does: a soft shadow is no dark logo

double Luminance(const uint8_t* rgb) {
	static const auto LINEAR = [] { // (a layer has half a million pixels to look at)
		std::array<double, 256> table = {};
		for (size_t i = 0; i < table.size(); i++) {
			const double c = static_cast<double>(i) / 255;
			table[i]       = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
		}
		return table;
	}();
	return 0.2126 * LINEAR[rgb[0]] + 0.7152 * LINEAR[rgb[1]] + 0.0722 * LINEAR[rgb[2]];
}

// Whether it can be shown: of a stripe nothing would be left once it is made smaller.
bool IsUsable(const TitlePicture& p) {
	return IsRight(p, MOST_ON_SIDE) && static_cast<float>(std::max(p.width, p.height)) <= MOST_SHAPE * static_cast<float>(std::min(p.width, p.height));
}

// Makes it no larger than asked for, as far as whole steps go, and never larger than is kept.
void Fit(TitlePicture& p, PictureSize size, bool clear) {
	const int by    = std::min(p.width / static_cast<int>(size.width), p.height / static_cast<int>(size.height));
	const auto over = [](int have, uint32_t most) { return (have + static_cast<int>(most) - 1) / static_cast<int>(most); };
	const int least = std::max(over(p.width, Backdrop::LARGE.width), over(p.height, Backdrop::LARGE.height));
	if (const int most = std::max(by, least); most >= 2) {
		Shrink(p, most, clear);
	}
}

// Cuts the logo out of its layer. False: nothing is on it, or a piece of the picture instead of a logo, or it is dark and could not be read over a
// background that was made dark too.
bool CutOut(TitlePicture& p, Rect& at) {
	constexpr float  MOST_OF_BOTH = 0.6f;
	constexpr double LIGHT        = 0.19; // 3 to 1 against the lightest that can be behind it (Style::EDGES_SHARE)
	constexpr size_t LEAST_LIGHT  = 4;    // one in so many

	int    x0    = p.width;
	int    x1    = 0;
	int    y0    = p.height;
	int    y1    = 0;
	size_t there = 0;
	size_t light = 0;
	for (int y = 0; y < p.height; y++) {
		const uint8_t* pixel = p.rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(p.width) * 4;
		for (int x = 0; x < p.width; x++, pixel += 4) {
			if (pixel[3] < THERE) {
				continue;
			}
			x0 = std::min(x0, x);
			x1 = std::max(x1, x + 1);
			y0 = std::min(y0, y);
			y1 = y + 1;
			if ((x + y) % 4 == 0 && pixel[3] >= SOLID) { // some do
				there++;
				light += Luminance(pixel) >= LIGHT ? 1 : 0;
			}
		}
	}
	const int  w     = x1 - x0;
	const int  h     = y1 - y0;
	const auto share = [](int part, int all) { return static_cast<float>(part) / static_cast<float>(all); };
	if (w < 8 || h < 8 || (share(w, p.width) > MOST_OF_BOTH && share(h, p.height) > MOST_OF_BOTH) || light == 0 || light * LEAST_LIGHT < there) {
		return false;
	}
	at = {share(x0, p.width), share(y0, p.height), share(w, p.width), share(h, p.height)};
	for (int y = 0; y < h; y++) {
		std::memmove(p.rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4,
			p.rgba.data() + (static_cast<size_t>(y0 + y) * static_cast<size_t>(p.width) + static_cast<size_t>(x0)) * 4, static_cast<size_t>(w) * 4);
	}
	p.width  = w;
	p.height = h;
	return true;
}
} // namespace

PictureSize Backdrop::SizeFor(int width, int height) {
	const float needed = std::max(static_cast<float>(width), static_cast<float>(height) * 16 / 9);
	return needed <= 1.25f * static_cast<float>(SMALL.width) ? SMALL : LARGE;
}

void Backdrop::Clear() {
	LetAllGo();
	for (auto& l: m_leaving) {
		EndTexture(*l.texture);
	}
	m_leaving.clear();
}

void Backdrop::BeginFrame() {
	std::erase_if(m_leaving, [](const Leaving& l) { return !StepTexture(*l.texture); });
	for (auto* side: {&m_here, &m_before}) { // (when the graphics card was lost, they are asked for anew)
		if (side->picture != nullptr && !StepTexture(*side->picture)) {
			side->picture.reset();
			side->seen  = 0;
			side->asked = 0;
		}
		if (side->logo != nullptr && !StepTexture(*side->logo)) {
			side->logo.reset();
			side->logo_seen = 0;
		}
	}
}

void Backdrop::LetGo(Texture& texture, bool background) {
	if (texture != nullptr) {
		texture->WantDestroyNextFrame = true;
		m_leaving.push_back({std::move(texture), background});
	}
}

void Backdrop::LetGo(Side& side) {
	LetGo(side.picture, true);
	LetGo(side.logo, false);
	side = {};
}

void Backdrop::LetAllGo() {
	LetGo(m_here);
	LetGo(m_before);
	m_wanted.clear();
	m_turn = 1;
}

void Backdrop::Rest() {
	LetGo(m_before);
	m_turn       = 1;
	m_here.seen  = m_here.picture != nullptr ? 1.0f : 0.0f;
	m_here.words = 1;
}

size_t Backdrop::Count() const {
	const auto leaving = std::count_if(m_leaving.begin(), m_leaving.end(), [](const Leaving& l) { return l.background; });
	return static_cast<size_t>(leaving) + (m_here.picture != nullptr ? 1 : 0) + (m_before.picture != nullptr ? 1 : 0);
}

void Backdrop::Ask(AppData& data, PictureSize size) {
	const auto width  = static_cast<int>(size.width);
	const auto height = static_cast<int>(size.height);
	// (Until a larger one is there, the smaller one serves.)
	if (m_here.asked < width && Count() < MOST) {
		if (TitlePicture p; data.Picture(m_here.title, Art::Background, width, height, p) && IsUsable(p)) {
			Fit(p, size, false);
			LetGo(m_here.picture, true);
			m_here.picture = NewTexture(p);
			m_here.asked   = width;
		}
	}
	if (m_here.logo == nullptr && !m_here.has_none) {
		if (TitlePicture p; data.Picture(m_here.title, Art::Logo, width, height, p) && IsUsable(p)) {
			Fit(p, size, true);
			m_here.layer_shape = static_cast<float>(p.width) / static_cast<float>(p.height);
			if (CutOut(p, m_here.logo_at)) {
				m_here.logo      = NewTexture(p);
				m_here.logo_seen = m_here.words > 0 ? 0.0f : 1.0f; // the name was not to be seen yet
			} else {
				m_here.has_none = true;
			}
		}
	}
}

void Backdrop::Follow(AppData& data, const std::string& title, bool at_once, PictureSize size, uint64_t now_us, float seconds) {
	if (title != m_wanted) {
		m_wanted = title;
		m_since  = now_us;
	}
	// (One change at a time, so there are never more than two.)
	const bool stays = at_once || m_here.title.empty() || now_us - m_since >= STAYS_US;
	if (stays && m_wanted != m_here.title && m_before.title.empty()) {
		m_before     = std::move(m_here);
		m_here       = {};
		m_here.title = m_wanted;
		m_turn       = m_before.title.empty() ? 1.0f : 0.0f;
	}
	if (!m_here.title.empty()) {
		Ask(data, size);
	}
	const float step = seconds / FADE;
	m_turn           = std::min(m_turn + step, 1.0f);
	// The words of the one go before those of the other come: two names over each other can be read by nobody.
	m_before.words = std::min(m_before.words, std::max(1 - 2 * m_turn, 0.0f));
	m_here.words   = std::max(m_here.words, std::max(2 * m_turn - 1, 0.0f));
	if (m_here.picture != nullptr) {
		m_here.seen = std::min(m_here.seen + step, 1.0f);
	} else if (m_turn >= 1) { // it is late, or there is none: the plain ground
		m_before.seen = std::max(m_before.seen - step, 0.0f);
	}
	if (m_here.logo != nullptr) {
		m_here.logo_seen = std::min(m_here.logo_seen + step, 1.0f);
	}
	if (m_turn >= 1 && (m_here.seen >= 1 || m_before.seen <= 0)) {
		LetGo(m_before);
	}
}

} // namespace KytyLink
