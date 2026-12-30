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
constexpr uint8_t  THERE        = 24;      // alpha from which on a pixel can be seen,
constexpr uint8_t  SOLID        = 200;     // and from which on it is of a logo: haze and soft shadows are none, however wide they lie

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

bool IsStripe(int width, int height) {
	return static_cast<float>(std::max(width, height)) > MOST_SHAPE * static_cast<float>(std::min(width, height));
}

// Whether it can be shown: of a stripe nothing would be left once it is made smaller.
bool IsUsable(const TitlePicture& p) {
	return IsRight(p, MOST_ON_SIDE) && !IsStripe(p.width, p.height);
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

// Where the cut runs through something that can be seen, that becomes clear towards it, over so many pixels.
void Soften(TitlePicture& p, int over) {
	const auto alpha = [&p](int x, int y) -> uint8_t& { return p.rgba[(static_cast<size_t>(y) * static_cast<size_t>(p.width) + static_cast<size_t>(x)) * 4 + 3]; };
	const auto side  = [&](int along, int across, const auto& at) { // `at`: the pixel so far along this side, and so far from it
		bool seen = false;
		for (int i = 0; i < along && !seen; i++) {
			seen = at(i, 0) >= THERE;
		}
		for (int d = 0; seen && d < std::min(over, across); d++) {
			const float t     = (static_cast<float>(d) + 0.5f) / static_cast<float>(over);
			const float share = t * t * (3 - 2 * t);
			for (int i = 0; i < along; i++) {
				at(i, d) = static_cast<uint8_t>(share * static_cast<float>(at(i, d)));
			}
		}
	};
	side(p.height, p.width, [&](int i, int d) -> uint8_t& { return alpha(d, i); });
	side(p.height, p.width, [&](int i, int d) -> uint8_t& { return alpha(p.width - 1 - d, i); });
	side(p.width, p.height, [&](int i, int d) -> uint8_t& { return alpha(i, d); });
	side(p.width, p.height, [&](int i, int d) -> uint8_t& { return alpha(i, p.height - 1 - d); });
}

// Cuts the logo out of its layer, with a little of what is around it: `at` is where that lies in the layer, `solid` the logo itself in the cut. False:
// nothing is on it, or a piece of the picture instead of a logo, or it is dark and could not be read over a background that was made dark too.
bool CutOut(TitlePicture& p, Rect& at, Rect& solid) {
	constexpr float  MOST_OF_BOTH = 0.6f;
	constexpr float  LEAST_WIDE   = 0.05f; // less is a speck, and says no title's name
	constexpr double LIGHT        = 0.19; // 3 to 1 against the lightest that can be behind the middle of it (Style::EDGES_SHARE, and more than that on a card)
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
			if (pixel[3] < SOLID) {
				continue;
			}
			x0 = std::min(x0, x);
			x1 = std::max(x1, x + 1);
			y0 = std::min(y0, y);
			y1 = y + 1;
			if ((x + y) % 4 == 0) { // some do
				there++;
				light += Luminance(pixel) >= LIGHT ? 1 : 0;
			}
		}
	}
	const int  w     = x1 - x0;
	const int  h     = y1 - y0;
	const auto share = [](int part, int all) { return static_cast<float>(part) / static_cast<float>(all); };
	if (w < 8 || h < 8 || share(w, p.width) < LEAST_WIDE || IsStripe(w, h) || (share(w, p.width) > MOST_OF_BOTH && share(h, p.height) > MOST_OF_BOTH) || light == 0 || light * LEAST_LIGHT < there) {
		return false;
	}
	const int around = std::max({w / 24, h / 8, 4});
	const int left   = std::max(x0 - around, 0);
	const int top    = std::max(y0 - around, 0);
	const int wide   = std::min(x1 + around, p.width) - left;
	const int high   = std::min(y1 + around, p.height) - top;
	at               = {share(left, p.width), share(top, p.height), share(wide, p.width), share(high, p.height)};
	solid            = {share(x0 - left, wide), share(y0 - top, high), share(w, wide), share(h, high)};
	for (int y = 0; y < high; y++) {
		std::memmove(p.rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(wide) * 4,
			p.rgba.data() + (static_cast<size_t>(top + y) * static_cast<size_t>(p.width) + static_cast<size_t>(left)) * 4, static_cast<size_t>(wide) * 4);
	}
	p.width  = wide;
	p.height = high;
	Soften(p, around);
	return true;
}

// Lays the layer over the picture, as large as that and whole.
void Lay(TitlePicture& under, const TitlePicture& layer) {
	struct Step { // from a pixel to those of the layer that it lies between
		size_t   first, second;
		uint32_t share; // of the second, of 256
	};
	const auto steps = [](int to, int from) {
		std::vector<Step> all(static_cast<size_t>(to));
		for (size_t i = 0; i < all.size(); i++) {
			const float at = std::clamp((static_cast<float>(i) + 0.5f) * static_cast<float>(from) / static_cast<float>(to) - 0.5f, 0.0f, static_cast<float>(from - 1));
			const auto  a  = static_cast<size_t>(at);
			all[i]         = {a, std::min(a + 1, static_cast<size_t>(from - 1)), static_cast<uint32_t>(std::lround((at - static_cast<float>(a)) * 256))};
		}
		return all;
	};
	const auto   columns = steps(under.width, layer.width);
	const auto   rows    = steps(under.height, layer.height);
	const size_t line    = static_cast<size_t>(layer.width) * 4;
	uint8_t*     to      = under.rgba.data();
	for (const auto& y: rows) {
		const uint8_t* const upper = layer.rgba.data() + y.first * line;
		const uint8_t* const lower = layer.rgba.data() + y.second * line;
		for (const auto& x: columns) {
			if (x.share == 0 && y.share == 0) { // the two are of one size, as they nearly always are: the same, and much quicker
				const uint8_t* const one = upper + x.first * 4;
				for (size_t c = 0; one[3] != 0 && c < 3; c++) {
					to[c] = static_cast<uint8_t>((uint32_t {one[3]} * one[c] + (255u - one[3]) * to[c] + 127) / 255);
				}
				to += 4;
				continue;
			}
			const std::array<const uint8_t*, 4> from  = {upper + x.first * 4, upper + x.second * 4, lower + x.first * 4, lower + x.second * 4};
			const std::array<uint32_t, 4>       share = {(256 - x.share) * (256 - y.share), x.share * (256 - y.share), (256 - x.share) * y.share, x.share * y.share};
			std::array<uint32_t, 4>             part  = {}; // how much of each covers: what is clear has no colour
			uint32_t                            covers = 0; // of 255 * 65536
			for (size_t i = 0; i < from.size(); i++) {
				part[i] = share[i] * from[i][3];
				covers += part[i];
			}
			if (covers != 0) {
				constexpr uint64_t ALL = uint64_t {255} << 16u;
				for (size_t c = 0; c < 3; c++) {
					uint64_t sum = (ALL - covers) * to[c];
					for (size_t i = 0; i < from.size(); i++) {
						sum += uint64_t {part[i]} * from[i][c];
					}
					to[c] = static_cast<uint8_t>((sum + ALL / 2) / ALL);
				}
			}
			to += 4;
		}
	}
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
			side->logo_seen   = 0;
			side->layer_asked = 0;
		}
		if (side->started != nullptr && !StepTexture(*side->started)) {
			side->started.reset();
			side->start_seen = 0;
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
	LetGo(side.started, true);
	side = {};
}

void Backdrop::LetStartGo(Side& side) {
	LetGo(side.started, true);
	side.start_seen = 0;
}

void Backdrop::LetAllGo() {
	LetGo(m_here);
	LetGo(m_before);
	m_wanted.clear();
	m_turn = 1;
}

void Backdrop::Rest() {
	LetGo(m_before);
	LetStartGo(m_here);
	m_turn      = 1;
	m_here.seen = m_here.picture != nullptr ? 1.0f : 0.0f;
}

size_t Backdrop::Count() const {
	const auto leaving = std::count_if(m_leaving.begin(), m_leaving.end(), [](const Leaving& l) { return l.background; });
	return static_cast<size_t>(leaving) + (m_here.picture != nullptr ? 1 : 0) + (m_here.started != nullptr ? 1 : 0) + (m_before.picture != nullptr ? 1 : 0);
}

// In this order they are asked for: a start may come at any time, and what the host has begun by then it still sends.
void Backdrop::Ask(AppData& data, For use, const Page& page) {
	const auto size   = page.size;
	const auto width  = static_cast<int>(size.width);
	const auto height = static_cast<int>(size.height);
	// (Until a larger one is there, the smaller one serves.)
	if (m_here.asked < width && Count() < MOST) {
		if (TitlePicture p; data.Picture(m_here.title, Art::Background, width, height, p)) {
			m_here.asked = width;
			if (IsUsable(p)) {
				Fit(p, size, false);
				LetGo(m_here.picture, true);
				m_here.picture = NewTexture(p);
			}
		}
	}
	const auto wants = [&](int asked) { return asked == 0 || (asked < width && use != For::Start); }; // (nothing changes in the middle of a start)
	if (wants(m_here.layer_asked)) {
		AskForLayer(data, page);
	}
	const bool none = data.Lacks(m_here.title, Art::Logo, width, height);
	// A larger one takes the place of one that is whole, so not before its layer is there; and if that has none, the smaller one with its layer stays.
	if (wants(m_here.start_asked) && (m_here.start_asked == 0 || m_here.layer_asked >= width || (none && m_here.layer_shape <= 0))) {
		AskForStart(data, size);
	}
	const bool settled = none || m_here.layer_asked >= m_here.start_asked || (use == For::Start && m_here.layer_asked != 0); // (no larger one is asked for any more)
	if (!m_here.start_whole && !m_here.start.rgba.empty() && settled) {
		if (!m_here.layer.rgba.empty() && !m_here.logo_low) {
			Lay(m_here.start, m_here.layer);
		}
		m_here.layer       = {};
		m_here.start_whole = true;
	}
}

void Backdrop::AskForLayer(AppData& data, const Page& page) {
	const auto   size   = page.size;
	const auto   width  = static_cast<int>(size.width);
	const auto   height = static_cast<int>(size.height);
	TitlePicture p;
	if (!data.Picture(m_here.title, Art::Logo, width, height, p)) {
		return;
	}
	m_here.layer_asked = width;
	if (!IsUsable(p)) {
		return;
	}
	Fit(p, size, true);
	const bool lies_there = m_here.start_whole && m_here.start_asked >= width; // (only the logo was lost)
	m_here.layer          = lies_there || data.Lacks(m_here.title, Art::Start, width, height) ? TitlePicture {} : p;
	m_here.layer_shape    = static_cast<float>(p.width) / static_cast<float>(p.height);
	LetGo(m_here.logo, false);
	const bool found = CutOut(p, m_here.logo_at, m_here.logo_solid);
	if (found) {
		m_here.logo = NewTexture(p);
	}
	if (!lies_there) {
		const float high   = std::max(1.0f, page.shape / m_here.layer_shape); // the layer covers the page, which is 1 high
		const float bottom = m_here.logo_at.y + m_here.logo_solid.Bottom() * m_here.logo_at.h;
		m_here.logo_low    = found && 0.5f + (bottom - 0.5f) * high > page.clear;
	}
}

void Backdrop::AskForStart(AppData& data, PictureSize size) {
	const auto   width  = static_cast<int>(size.width);
	const auto   height = static_cast<int>(size.height);
	TitlePicture p;
	if (data.Picture(m_here.title, Art::Start, width, height, p)) {
		m_here.start_asked = width;
		if (IsUsable(p)) {
			Fit(p, size, false);
			m_here.start       = std::move(p);
			m_here.start_whole = false;
			if (m_here.layer.rgba.empty() && m_here.layer_shape > 0) { // it had one, which was let go while there was nothing to lay it on
				m_here.layer_asked = 0;
			}
			return;
		}
	} else if (!data.Lacks(m_here.title, Art::Start, width, height)) {
		return; // it may come
	}
	m_here.layer = {};
}

void Backdrop::Follow(AppData& data, const std::string& title, For use, const Page& page, uint64_t now_us, float seconds) {
	if (title != m_wanted) {
		m_wanted = title;
		m_since  = now_us;
	}
	// (One change at a time, so there are never more than two.)
	const bool stays = use != For::Library || m_here.title.empty() || now_us - m_since >= STAYS_US;
	if (stays && m_wanted != m_here.title && m_before.title.empty()) {
		LetStartGo(m_here);
		m_before       = std::move(m_here);
		m_before.start = {};
		m_before.layer = {};
		m_here         = {};
		m_here.title   = m_wanted;
		m_turn         = m_before.title.empty() ? 1.0f : 0.0f;
	}
	if (!m_here.title.empty()) {
		Ask(data, use, page);
	}
	const float step = seconds / FADE;
	m_turn           = std::min(m_turn + step, 1.0f);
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
	if (use == For::Start && m_here.start_whole && m_here.started == nullptr && Count() < MOST) {
		m_here.started = NewTexture(m_here.start);
	}
	m_here.logo_alone = std::clamp(m_here.logo_alone + (use == For::Start && !m_here.start_whole ? step : -step), 0.0f, 1.0f);
	m_here.start_seen = std::clamp(m_here.start_seen + (use == For::Start && m_here.started != nullptr ? step : -step), 0.0f, 1.0f);
	if (use != For::Start && m_here.start_seen <= 0) {
		LetStartGo(m_here);
	}
}

} // namespace KytyLink
