#include "ui-made-up-data.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

using namespace KytyLink;

namespace {
constexpr std::array NAMES = {
	"Harbour Lights", "The Long Way Home from the Island of Forgotten Lighthouses: Complete Edition", "Rook", "Midnight Tram", "Paper Kites", "Глибока вода",
	"Orchard", "Seven Bridges Racing", "Antidisestablishmentarianismus", "Copper Sky", "Nórdica", "Salt & Cedar", "Kestrel II: Return to the Valley", "Tin Parade", "Mosswood",
};

// Two colours that run into each other, a disc, and a line around it all: enough to see that it is whole and the right way up.
void DrawIcon(const std::string& title, int width, int height, TitlePicture& picture) {
	uint32_t hash = 7;
	for (const char c: title) {
		hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
	}
	hash ^= hash >> 13;
	const int line   = std::max(width / 64, 1);
	picture.width    = width;
	picture.height   = height;
	picture.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
	std::array<float, 3> above;
	std::array<float, 3> below;
	const auto           wave = [&](float phase) { return 0.5f + 0.5f * std::sin(static_cast<float>(hash % 628) / 100 + phase); };
	for (size_t c = 0; c < 3; c++) {
		above[c] = 0.15f + 0.6f * wave(static_cast<float>(c) * 2.1f);
		below[c] = 0.05f + 0.35f * wave(static_cast<float>(c) * 1.7f + 2);
	}
	uint8_t* to = picture.rgba.data();
	for (int y = 0; y < height; y++) {
		const float v = static_cast<float>(y) / static_cast<float>(height);
		for (int x = 0; x < width; x++) {
			const float dx    = static_cast<float>(x) / static_cast<float>(width) - 0.6f;
			const float dy    = static_cast<float>(y - height / 2) / static_cast<float>(width) + 0.08f;
			const bool  edge  = x < line || y < line || x >= width - line || y >= height - line;
			const float light = edge ? 0.25f : dx * dx + dy * dy < 0.05f ? 0.35f : 0.0f;
			for (size_t c = 0; c < 3; c++) {
				*to++ = static_cast<uint8_t>(255 * std::min(above[c] + (below[c] - above[c]) * v + light, 1.0f));
			}
			*to++ = 255;
		}
	}
}

struct Tint {
	float r, g, b;
};

Tint Mix(const Tint& a, const Tint& b, float t) {
	return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

uint32_t Mess(uint32_t x, uint32_t y) {
	uint32_t h = x * 374761393u + y * 668265263u;
	h          = (h ^ (h >> 13)) * 1274126177u;
	return h ^ (h >> 16);
}

// Nobody's place. 0: a white sky over snow; 1: a town at night; 2: a market, all colours at once.
void DrawScene(int kind, int width, TitlePicture& picture) {
	const int height = width * 9 / 16;
	picture.width    = width;
	picture.height   = height;
	picture.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
	uint8_t*   to    = picture.rgba.data();
	const auto ridge = [](float x, float base, float size, float phase) {
		return base + size * (0.6f * std::sin(x * 5 + phase) + 0.3f * std::sin(x * 13 + phase * 2) + 0.1f * std::sin(x * 37 + phase * 3));
	};
	for (int y = 0; y < height; y++) {
		const float v = static_cast<float>(y) / static_cast<float>(height);
		for (int x = 0; x < width; x++) {
			const float u = static_cast<float>(x) / static_cast<float>(width) * 16 / 9;
			Tint        c;
			if (kind == 0) {
				const float sun = std::hypot(u - 1.3f, v - 0.24f);
				c               = Mix({0.75f, 0.88f, 1}, {1, 0.97f, 0.9f}, std::min(v * 1.8f, 1.0f));
				c               = sun < 0.1f ? Tint {1, 1, 0.96f} : Mix({1, 1, 0.94f}, c, std::min((sun - 0.1f) * 2.5f, 1.0f));
				c               = v > ridge(u, 0.55f, 0.09f, 1) ? Tint {0.62f, 0.74f, 0.88f} : c;
				c               = v > ridge(u, 0.68f, 0.07f, 4) ? Tint {0.82f, 0.89f, 0.96f} : c;
				c               = v > ridge(u, 0.83f, 0.04f, 2) ? Tint {0.97f, 0.98f, 1} : c;
			} else if (kind == 1) {
				const auto  column = static_cast<uint32_t>(u * 14);
				const float roof   = 0.5f + 0.3f * static_cast<float>(Mess(column, 9) % 100) / 100;
				c                  = Mix({0.02f, 0.02f, 0.07f}, {0.16f, 0.08f, 0.2f}, v);
				c                  = std::hypot(u - 0.45f, v - 0.2f) < 0.06f ? Tint {0.75f, 0.78f, 0.85f} : c;
				if (v > roof) {
					const auto window = Mess(static_cast<uint32_t>(u * 84), static_cast<uint32_t>(v * 48));
					const bool frame  = std::fmod(u * 84, 1.0f) < 0.35f || std::fmod(v * 48, 1.0f) < 0.4f;
					c                 = !frame && window % 5 == 0 ? Tint {0.95f, 0.72f, 0.3f} : Tint {0.03f, 0.035f, 0.06f};
				}
			} else {
				const float a    = u * 11 + 0.6f * std::sin(v * 9);
				const float b    = v * 11 + 0.6f * std::sin(u * 7);
				const auto  mess = Mess(static_cast<uint32_t>(a + 8), static_cast<uint32_t>(b + 8));
				const float in   = std::hypot(std::fmod(a + 8, 1.0f) - 0.5f, std::fmod(b + 8, 1.0f) - 0.5f);
				const Tint  one  = {static_cast<float>(mess & 255) / 255, static_cast<float>(mess >> 8 & 255) / 255, static_cast<float>(mess >> 16 & 255) / 255};
				c                = in < 0.18f ? Tint {1, 1, 1} : in < 0.4f ? one : Mix(one, {0.1f, 0.05f, 0.1f}, 0.6f);
			}
			*to++ = static_cast<uint8_t>(255 * c.r);
			*to++ = static_cast<uint8_t>(255 * c.g);
			*to++ = static_cast<uint8_t>(255 * c.b);
			*to++ = 255;
		}
	}
}

// The first two have a logo: a ring and words of blocks, white with a dark edge, on the left of a layer that is clear. The others' layers have nothing.
bool DrawLogo(const std::string& title, int width, TitlePicture& picture) {
	constexpr std::array<std::string_view, 2> WORDS = {"HARBOUR", "LONG WAY"};
	const auto letter = [](char c) -> std::array<std::string_view, 5> {
		switch (c) {
			case 'H': return {"#..#", "#..#", "####", "#..#", "#..#"};
			case 'A': return {".##.", "#..#", "####", "#..#", "#..#"};
			case 'R': return {"###.", "#..#", "###.", "#.#.", "#..#"};
			case 'B': return {"###.", "#..#", "###.", "#..#", "###."};
			case 'O': return {".##.", "#..#", "#..#", "#..#", ".##."};
			case 'U': return {"#..#", "#..#", "#..#", "#..#", ".##."};
			case 'L': return {"#...", "#...", "#...", "#...", "####"};
			case 'N': return {"#..#", "##.#", "#.##", "#..#", "#..#"};
			case 'G': return {".##.", "#...", "#.##", "#..#", ".##."};
			case 'W': return {"#..#", "#..#", "#..#", "####", ".##."};
			case 'Y': return {"#..#", "#..#", ".##.", ".#..", ".#.."};
			default: return {"....", "....", "....", "....", "...."};
		}
	};
	const int height = width * 9 / 16;
	const int which  = title == "MADE10000" ? 0 : title == "MADE10001" ? 1 : -1;
	picture.width    = width;
	picture.height   = height;
	picture.rgba.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4, 0);
	if (which < 0) {
		return true;
	}
	const auto& word = WORDS[static_cast<size_t>(which)];
	const auto  ink  = [&](float u, float v) { // in blocks, from the word's upper left
		if (const float ring = std::hypot(u + 5, v - 2.5f); ring < 3 && ring > 2) {
			return true;
		}
		if (std::hypot(u + 5, v - 2.5f) < 1) {
			return true;
		}
		const auto column = static_cast<size_t>(std::max(u, 0.0f));
		return u >= 0 && v >= 0 && v < 5 && column < 5 * word.size() && column % 5 < 4 && letter(word[column / 5])[static_cast<size_t>(v)][column % 5] == '#';
	};
	const float block = static_cast<float>(width) / 90;
	for (int y = height / 2; y < height; y++) {
		for (int x = 0; x < width; x++) {
			const float u     = static_cast<float>(x) / block - 16;
			const float v     = (static_cast<float>(y) - 0.62f * static_cast<float>(height)) / block;
			const bool  white = ink(u, v);
			const bool  edge  = !white && (ink(u - 0.2f, v - 0.2f) || ink(u + 0.2f, v + 0.2f) || ink(u - 0.2f, v + 0.2f) || ink(u + 0.2f, v - 0.2f));
			uint8_t*    to    = picture.rgba.data() + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4;
			if (white || edge) {
				to[0] = to[1] = to[2] = white ? 250 : 20;
				to[3]                 = 255;
			}
		}
	}
	return true;
}
} // namespace

SystemInfo* MadeUpData::Box(const std::string& id) {
	const auto at = std::find_if(state.systems.begin(), state.systems.end(), [&](const SystemInfo& b) { return b.id == id; });
	return at != state.systems.end() ? &*at : nullptr;
}

void MadeUpData::Boxes() {
	state.systems = {
		{"living", "Living room", true, true, ""},
		{"study", "Study", false, true, ""},
		{"kids", "Children's room", true, true, "Steam Deck"},
		{"cabin", "The old machine in the cabin by the lake, second shelf from the top", true, false, "", false, 12},
	};
	state.searching = true;
}

void MadeUpData::Connected(size_t titles) {
	if (state.systems.empty()) {
		Boxes();
	}
	state.searching    = false;
	state.system       = "living";
	state.link         = LinkStep::Connected;
	state.titles_known = true;
	state.titles.clear();
	for (size_t i = 0; i < titles; i++) {
		TitleInfo t;
		t.id   = "MADE" + std::to_string(10000 + i);
		t.name = NAMES[i % NAMES.size()];
		if (i >= NAMES.size()) {
			t.name += " " + std::to_string(i / NAMES.size() + 1);
		}
		t.last_played = i < 10 ? 1000 - i : 0;
		t.vr          = i % 5 == 2;
		state.titles.push_back(t);
	}
	state.figures = {Quality::Good, {2560, 1440}, {2560, 1440}, 60, 24, 310, 2};
}

void MadeUpData::Run(TitleStep step) {
	state.step  = step;
	state.title = !state.titles.empty() ? state.titles[0].id : "";
}

void MadeUpData::Go() {
	if (state.pairing == PairingStep::Checking) {
		state.pairing = m_code == CODE ? PairingStep::None : PairingStep::WrongCode;
		state.wrong_codes += m_code == CODE ? 0 : 1;
		if (auto* box = Box(m_pairs_with); box != nullptr && m_code == CODE) {
			box->paired         = true;
			box->unpaired_there = false; // (it is for the pages to connect it, as with the real session)
		}
	} else if (state.link == LinkStep::Connecting) {
		const auto box = state.system;
		if (const auto* b = Box(box); b == nullptr || !b->here) {
			state.link    = LinkStep::None;
			state.problem = Problem::NotFound;
			return;
		}
		Connected(state.titles.empty() ? 15 : state.titles.size());
		state.system = box;
	} else if (state.step == TitleStep::Starting) {
		state.step = TitleStep::Loading;
	} else if (state.step == TitleStep::Loading) {
		state.step = TitleStep::Running;
	} else if (state.step == TitleStep::Closing) {
		state.step = TitleStep::None;
		state.title.clear();
	}
}

int MadeUpData::Kind(const std::string& title) const {
	return title.empty() ? 3 : (title.back() - '0' + 40) % 4;
}

bool MadeUpData::Picture(const std::string& title, Art kind, int width, int, TitlePicture& picture) {
	if (!pictures) {
		return false;
	}
	auto at = std::find_if(m_asked.begin(), m_asked.end(), [&](const Asked& a) { return a.title == title && a.kind == kind; });
	if (at == m_asked.end()) {
		m_asked.push_back({title, kind, now_us});
		at = m_asked.end() - 1;
	}
	if (kind != Art::Icon) {
		asked_for.push_back(title + (kind == Art::Logo ? " logo " : kind == Art::Start ? " start " : " background ") + std::to_string(width));
	}
	if (now_us - at->at_us < static_cast<uint64_t>(kind == Art::Icon ? picture_ms : background_ms) * 1000 || Lacks(title, kind, width, 0)) {
		return false;
	}
	if (kind == Art::Logo && layer == Layer::Own) {
		return DrawLogo(title, background, picture);
	}
	if (kind != Art::Icon) {
		DrawScene(kind == Art::Start ? 1 - Kind(title) : kind == Art::Logo ? 2 : Kind(title), background, picture);
		return true;
	}
	DrawIcon(title, icon, icon_height != 0 ? icon_height : icon, picture);
	return true;
}

bool MadeUpData::Lacks(const std::string& title, Art kind, int, int) {
	return !pictures || (kind != Art::Icon && (background == 0 || Kind(title) == 3)) || (kind == Art::Start && (!start || Kind(title) > 1)) || (kind == Art::Logo && layer == Layer::None);
}

void MadeUpData::FindAt(const std::string& address) {
	wishes.push_back("find " + address);
	if (follows && address == "192.0.2.20") {
		state.systems.push_back({"attic", "Attic", false, true, ""});
	} else if (follows) {
		state.problem = Problem::NotFound;
	}
}

void MadeUpData::AskForCode(const std::string& box) {
	wishes.push_back("ask for code " + box);
	m_pairs_with      = box;
	state.pairing     = PairingStep::None;
	state.wrong_codes = 0;
}

void MadeUpData::SendCode(const std::string& code) {
	wishes.push_back("code " + code);
	m_code        = code;
	state.pairing = follows ? PairingStep::Checking : state.pairing;
}

void MadeUpData::StopPairing() {
	wishes.push_back("stop pairing");
	state.pairing = PairingStep::None;
}

void MadeUpData::Connect(const std::string& box) {
	wishes.push_back("connect " + box);
	if (follows) {
		state.system = box;
		state.link   = LinkStep::Connecting;
	}
}

void MadeUpData::TryAgain(const std::string& box) {
	Connect(box);
	wishes.back() = "try again " + box;
}

void MadeUpData::Disconnect() {
	wishes.push_back("disconnect");
	if (follows) {
		state.link = LinkStep::None;
		state.step = TitleStep::None;
		state.show = Show::Pages;
		state.title.clear();
	}
}

void MadeUpData::Unpair(const std::string& box) {
	wishes.push_back("unpair " + box);
	if (follows) {
		if (state.system == box && state.link != LinkStep::None) {
			state.link = LinkStep::None;
			state.step = TitleStep::None;
			state.title.clear();
		}
		if (auto* b = Box(box); b != nullptr) {
			b->paired = b->unpaired_there = false;
		}
		std::erase_if(state.systems, [](const SystemInfo& b) { return !b.paired && !b.here; });
	}
}

void MadeUpData::DismissProblem() {
	wishes.push_back("dismiss");
	state.problem = Problem::None;
	state.problem_note.clear();
	state.problem_title.clear();
}

void MadeUpData::Start(const std::string& title, bool in_vr, const std::string& running) {
	wishes.push_back("start " + title + (in_vr ? " in VR" : "") + (running.empty() ? "" : " instead of " + running));
	if (follows) {
		state.title = title;
		state.step  = TitleStep::Starting;
	}
}

void MadeUpData::Continue() {
	wishes.push_back("continue");
	state.show = follows ? Show::Nothing : state.show;
}

void MadeUpData::Play(int player) {
	Continue();
	wishes.back() += player == 0 ? " to watch" : player == 2 ? " as 2" : " as 1";
	state.player = player;
}

void MadeUpData::ShowPages() {
	wishes.push_back("show pages");
	state.show = follows ? Show::Pages : state.show;
}

void MadeUpData::CloseTitle(const std::string& running) {
	wishes.push_back("close " + running);
	state.step = follows ? TitleStep::Closing : state.step;
}

void MadeUpData::WaitLonger() {
	wishes.push_back("wait");
	state.step = follows ? TitleStep::Closing : state.step;
}

void MadeUpData::EndTitle(const std::string& running) {
	wishes.push_back("end " + running);
	state.step = follows ? TitleStep::Closing : state.step;
}

void MadeUpData::Set(const Settings& settings) {
	wishes.push_back("set " + std::to_string(static_cast<int>(settings.controllers)) + " " + std::to_string(settings.picture.width) + " " + std::to_string(static_cast<int>(settings.sound)) + " " + std::to_string(settings.most_mbit) + " " + std::to_string(static_cast<int>(settings.hdr)) + " " +
	                 std::to_string(settings.brightness) + " " + std::to_string(static_cast<int>(settings.tone)));
	state.settings = settings;
}

void MadeUpData::Quit() {
	wishes.push_back("quit");
}
