// Every page as a PNG at the sizes that matter, drawn without a window: ui_pictures <folder> [part of a name] [folder with pictures of one's own]
// The last: what is there of <title>-icon.png, -background, -logo and -start, and <title>-name.txt, is taken instead of what is made up for MADE10000
// and so on; of a title with any such file, what is missing is nowhere.
#include "app/ui/installPage.h"
#include "app/ui/pages.h"

#include "ui-made-up-data.h"
#include "ui-no-windows.h"
#include "ui-raster.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_surface.h>

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace KytyLink;

namespace {
struct OwnPictures: MadeUpData {
	std::filesystem::path folder; // empty: none

	static const char* EndOf(Art kind) { return kind == Art::Icon ? "-icon.png" : kind == Art::Background ? "-background.png" : kind == Art::Logo ? "-logo.png" : "-start.png"; }
	bool Picture(const std::string& title, Art kind, int width, int height, TitlePicture& picture) override {
		if (folder.empty() || !std::filesystem::exists(folder / (title + "-name.txt"))) {
			return MadeUpData::Picture(title, kind, width, height, picture);
		}
		SDL_Surface* const file  = SDL_LoadPNG((folder / (title + EndOf(kind))).string().c_str());
		SDL_Surface* const plain = file != nullptr ? SDL_ConvertSurface(file, SDL_PIXELFORMAT_RGBA32) : nullptr;
		if (plain != nullptr) {
			const auto* const from = static_cast<const uint8_t*>(plain->pixels);
			picture                = {.width = plain->w, .height = plain->h, .rgba = {}};
			for (int y = 0; y < plain->h; y++) {
				picture.rgba.insert(picture.rgba.end(), from + static_cast<ptrdiff_t>(y) * plain->pitch, from + static_cast<ptrdiff_t>(y) * plain->pitch + static_cast<ptrdiff_t>(plain->w) * 4);
			}
		}
		SDL_DestroySurface(plain);
		SDL_DestroySurface(file);
		return plain != nullptr;
	}
	bool Lacks(const std::string& title, Art kind, int width, int height) override {
		if (folder.empty() || !std::filesystem::exists(folder / (title + "-name.txt"))) {
			return MadeUpData::Lacks(title, kind, width, height);
		}
		return !std::filesystem::exists(folder / (title + EndOf(kind)));
	}
	void Names() {
		for (auto& t: state.titles) {
			if (std::ifstream file(folder / (t.id + "-name.txt")); !folder.empty() && file) {
				std::getline(file, t.name);
			}
		}
	}
};

class Player {
public:
	Player(MadeUpData& data, int width, int height): m_data(data), m_pages(data), m_width(width), m_height(height) {
		ImGui::SetCurrentContext(m_pages.Context());
		m_raster = std::make_unique<Raster>();
	}
	~Player() {
		ImGui::SetCurrentContext(m_pages.Context());
		m_raster.reset();
	}

	By      by  = By::Pad;
	PadLook pad = PadLook::Xbox;

	void Wait(int frames = 80) {
		for (int i = 0; i < frames; i++) {
			m_now += 16'000;
			m_data.now_us = m_now;
			m_raster->Textures(m_pages.Frame(m_width, m_height, m_now));
		}
	}
	void Do(PageEvent e) {
		e.by  = by;
		e.pad = pad;
		m_pages.Take(e);
		if (e.kind == PageEvent::Kind::Move) {
			e.down = false;
			m_pages.Take(e);
		}
		Wait();
	}
	void Move(Direction d, int times = 1) {
		for (int i = 0; i < times; i++) {
			PageEvent e;
			e.kind      = PageEvent::Kind::Move;
			e.direction = d;
			e.down      = true;
			Do(e);
		}
	}
	void Glance(Direction d) { // the next background is half there
		PageEvent e;
		e.kind      = PageEvent::Kind::Move;
		e.by        = by;
		e.pad       = pad;
		e.direction = d;
		e.down      = true;
		m_pages.Take(e);
		e.down = false;
		m_pages.Take(e);
		Wait(31);
	}
	void Press() { Kind(PageEvent::Kind::Press); }
	void Tab() { Kind(PageEvent::Kind::Tab); }
	void Kind(PageEvent::Kind kind) {
		PageEvent e;
		e.kind = kind;
		e.down = true;
		Do(e);
	}
	void Type(const char* text) {
		for (; *text != 0; text++) {
			PageEvent e;
			e.kind      = *text >= '0' && *text <= '9' ? PageEvent::Kind::Digit : PageEvent::Kind::Text;
			e.character = *text;
			Do(e);
		}
	}
	void Wrong(PairingStep step) {
		m_data.state.pairing = step;
		Wait();
	}
	void Lose() {
		m_data.state.systems.erase(m_data.state.systems.begin() + 1);
		Wait(400);
	}
	void Point(float x, float y) {
		for (const float off: {0.1f, 0.0f}) {
			PageEvent e;
			e.kind = PageEvent::Kind::Point;
			e.x    = x + off;
			e.y    = y;
			e.dot  = true;
			Do(e);
		}
	}
	bool Save(const std::string& file) {
		m_now += 16'000;
		std::vector<uint32_t> picture;
		const bool            over = m_data.state.show != Show::Pages; // on something bright, as a title may be
		m_raster->Draw(m_pages.Frame(m_width, m_height, m_now), m_width, m_height, over ? 0xFFB0A080 : 0xFF000000, picture);
		SDL_Surface* surface = SDL_CreateSurfaceFrom(m_width, m_height, SDL_PIXELFORMAT_ABGR8888, picture.data(), m_width * 4);
		const bool   saved   = surface != nullptr && SDL_SavePNG(surface, file.c_str());
		SDL_DestroySurface(surface);
		return saved;
	}

private:
	MadeUpData&             m_data;
	Pages                   m_pages;
	std::unique_ptr<Raster> m_raster;
	int                     m_width;
	int                     m_height;
	uint64_t                m_now = 1'000'000;
};

struct Scene {
	const char*                      name;
	std::function<void(MadeUpData&)> before;
	std::function<void(Player&)>     then; // may be empty
	By                               by  = By::Pad;
	PadLook                          pad = PadLook::Xbox;
};

// Names that our font has no letters for, and one that is empty.
void OtherLetters(MadeUpData& d) {
	d.state.titles[1].name = "\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x83\x8A\xE3\x83\xAB";
	d.state.titles[2].name = "\xD8\xA7\xD9\x84\xD9\x84\xD8\xB9\xD8\xA8\xD8\xA9";
	d.state.titles[3].name = "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4";
	d.state.titles[4].name = "";
	d.state.titles[5].name = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t \xE2\x84\xA2";
}

void TwoOfOneName(MadeUpData& d) {
	d.Boxes();
	d.state.systems[0].name    = d.state.systems[3].name = "steamdeck";
	d.state.systems[0].address = "192.0.2.7";
	d.state.systems[3].address = "192.0.2.8";
}

const auto START_VR = [](Player& p) {
	p.Move(Direction::Right, 2);
	p.Press();
};

const std::vector<Scene> SCENES = {
	{"systems", [](MadeUpData& d) { d.Boxes(); }, {}},
	{"systems-none", [](MadeUpData&) {}, {}, By::Keys},
	{"systems-searching", [](MadeUpData& d) { d.state.searching = true; }, {}},
	{"systems-connected", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Kind(PageEvent::Kind::Back); }, By::Pad, PadLook::PlayStation},
	{"systems-busy", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Move(Direction::Down); }, By::Keys},
	{"systems-not-found", [](MadeUpData& d) { d.Boxes(); d.state.searching = false; }, [](Player& p) { p.Move(Direction::Down, 2); }, By::Pad, PadLook::PlayStation},
	{"systems-new", [](MadeUpData& d) { d.Boxes(); d.state.systems.erase(d.state.systems.begin()); d.state.systems.resize(1); }, {}},
	{"systems-not-paired", [](MadeUpData& d) { d.Boxes(); d.state.systems[0].unpaired_there = true; }, {}},
	{"systems-pointer", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Point(0.5f + 0.31f, 0.27f); }, By::Pointer},
	{"systems-same-name", TwoOfOneName, {}},
	{"unpair-same-name", TwoOfOneName, [](Player& p) { p.Type("\b"); }},
	{"quit", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Kind(PageEvent::Kind::Back); }, By::Pad, PadLook::PlayStation},
	{"unpair", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Kind(PageEvent::Kind::Back); p.Type("\b"); }, By::Pad, PadLook::PlayStation},
	{"unpaired", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Type("\x7f"); p.Move(Direction::Right); p.Press(); }, By::Keys},
	{"connecting", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Press(); }},
	{"code", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Move(Direction::Down, 3); p.Press(); p.Press(); p.Move(Direction::Up); p.Press(); }, By::Pad, PadLook::PlayStation},
	{"code-ready-keys", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Move(Direction::Down, 3); p.Press(); p.Type("482915"); }, By::Keys},
	{"code-checking", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Move(Direction::Down, 3); p.Press(); p.Type("482915"); p.Press(); }, By::Keys},
	{"code-wrong", [](MadeUpData& d) { d.Boxes(); d.follows = false; }, [](Player& p) { p.Move(Direction::Down, 3); p.Press(); p.Wrong(PairingStep::WrongCode); }},
	{"code-wait", [](MadeUpData& d) { d.Boxes(); d.follows = false; }, [](Player& p) { p.Move(Direction::Down, 3); p.Press(); p.Wrong(PairingStep::Wait); }},
	{"code-shut", [](MadeUpData& d) { d.Boxes(); d.follows = false; }, [](Player& p) { p.Move(Direction::Down, 3); p.Press(); p.Wrong(PairingStep::TooManyTries); }, By::Pad, PadLook::Nintendo},
	{"address", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Move(Direction::Down, 4); p.Press(); p.Type("192.0.2.20"); }, By::Keys},
	{"address-long", [](MadeUpData& d) { d.Boxes(); }, [](Player& p) { p.Move(Direction::Down, 4); p.Press(); p.Type("the-machine-under-the-tv.living-room.home.arpa"); }, By::Keys},
	{"library", [](MadeUpData& d) { d.Connected(15); }, {}},
	{"library-long-name", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Move(Direction::Right); }, By::Pad, PadLook::PlayStation},
	{"library-busy", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Move(Direction::Right, 2); }},
	{"library-no-background", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Move(Direction::Right, 3); }},
	{"library-fading", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Glance(Direction::Right); }},
	{"library-other-shapes", [](MadeUpData& d) { d.Connected(15); d.icon_height = 768; }, {}},
	{"library-other-letters", [](MadeUpData& d) { d.Connected(15); OtherLetters(d); }, {}},
	{"library-two", [](MadeUpData& d) { d.Connected(3); d.Run(TitleStep::Running); }, [](Player& p) { p.Move(Direction::Down); }},
	{"library-running", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); }, {}},
	{"library-running-press", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); }, [](Player& p) { p.Press(); }},
	{"library-running-press-two", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.second = SecondPlace::Free; }, [](Player& p) { p.Press(); p.Move(Direction::Down); }},
	{"library-running-press-watch", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.second = SecondPlace::Free; d.state.watch = true; }, [](Player& p) { p.Press(); }},
	{"library-running-press-watch-vr", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.second = SecondPlace::VrGame; d.state.watch = true; }, [](Player& p) { p.Press(); }},
	{"library-running-press-watched", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.second = SecondPlace::Taken; d.state.watch = d.state.title_seen = true; d.state.player = 0; d.state.told_player = uint8_t {0}; }, [](Player& p) { p.Press(); }},
	{"library-running-press-player", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.second = SecondPlace::Taken; d.state.watch = d.state.title_seen = d.state.second_is_ours = true; d.state.player = 2; d.state.told_player = uint8_t {2}; }, [](Player& p) { p.Press(); }},
	{"library-running-press-guest", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.second = SecondPlace::Free; d.state.may_start = false; }, [](Player& p) { p.Press(); }},
	{"library-running-press-long", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.titles[0].name = "The Long Way Home from the Island of Forgotten Lighthouses: Complete Edition with the Diary of the Keeper's Daughter"; d.pictures = false; }, [](Player& p) { p.Press(); }},
	{"library-running-press-taken", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.second = SecondPlace::Taken; }, [](Player& p) { p.Press(); }},
	{"library-running-press-vr", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.headset = true; d.state.second = SecondPlace::VrGame; }, [](Player& p) { p.Press(); }},
	{"library-running-press-tv", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.tv_only = true; }, [](Player& p) { p.Press(); }},
	{"library-running-press-seen", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.title_seen = true; }, [](Player& p) { p.Press(); }, By::Pointer},
	{"library-loading-press", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Loading); }, [](Player& p) { p.Press(); }, By::Keys},
	{"library-running-long", [](MadeUpData& d) { d.Connected(15); d.state.step = TitleStep::Running; d.state.title = "MADE10001"; }, {}, By::Keys},
	{"library-loading", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Loading); }, {}},
	{"library-300", [](MadeUpData& d) { d.Connected(300); }, [](Player& p) { p.Move(Direction::Down, 9); p.Move(Direction::Right, 3); }},
	{"library-300-end", [](MadeUpData& d) { d.Connected(300); }, [](Player& p) { p.Move(Direction::Down, 50); }, By::Keys},
	{"library-one", [](MadeUpData& d) { d.Connected(1); }, {}},
	{"library-none", [](MadeUpData& d) { d.Connected(0); }, {}},
	{"library-list-late", [](MadeUpData& d) { d.Connected(0); d.state.titles_known = false; }, {}},
	{"library-pictures-late", [](MadeUpData& d) { d.Connected(15); d.pictures = false; }, {}},
	{"library-no-service", [](MadeUpData& d) { d.Connected(1); d.state.title_seen = true; d.Run(TitleStep::Running); d.state.may_start = d.state.has_service = false; }, {}},
	{"library-watch-only", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.may_start = false; }, {}},
	{"library-missing", [](MadeUpData& d) { d.Connected(15); d.state.titles[1].away = d.state.titles[4].away = true; }, [](Player& p) { p.Move(Direction::Right); }},
	{"library-service-lost", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.service_away = true; }, {}},
	{"library-closing", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Closing); }, {}, By::Pad, PadLook::PlayStation},
	{"library-pointer", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); }, [](Player& p) { p.Point(0.4f, 0.7f); }, By::Pointer},
	{"start-how", [](MadeUpData& d) { d.Connected(15); d.state.headset = true; }, START_VR},
	{"starting", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Press(); }},
	{"starting-no-start", [](MadeUpData& d) { d.Connected(15); d.start = false; }, [](Player& p) { p.Press(); }},
	{"starting-no-layer", [](MadeUpData& d) { d.Connected(15); d.layer = MadeUpData::Layer::None; }, [](Player& p) { p.Press(); }},
	{"starting-whole-layer", [](MadeUpData& d) { d.Connected(15); d.layer = MadeUpData::Layer::Whole; }, [](Player& p) { p.Press(); }},
	{"starting-dark", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Move(Direction::Right); p.Press(); }, By::Keys},
	{"starting-busy", [](MadeUpData& d) { d.Connected(15); d.state.titles[2].vr = false; }, [](Player& p) { p.Move(Direction::Right, 2); p.Press(); }, By::Pad, PadLook::PlayStation},
	{"starting-no-background", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Move(Direction::Right, 3); p.Press(); }},
	{"close-first", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); }, [](Player& p) { p.Move(Direction::Down); p.Press(); }},
	{"close", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); }, [](Player& p) { p.Press(); p.Move(Direction::Right); p.Press(); }, By::Pad, PadLook::PlayStation},
	{"no-answer", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::NoAnswer); }, {}},
	{"settings", [](MadeUpData& d) { d.Connected(15); }, [](Player& p) { p.Tab(); }},
	{"settings-swapped", [](MadeUpData& d) { d.Connected(15); d.state.settings.swaps_buttons = true; }, [](Player& p) { p.Tab(); p.Move(Direction::Down); }, By::Pad, PadLook::PlayStation},
	{"settings-picture", [](MadeUpData& d) { d.Connected(15); d.state.settings.brightness = -3; d.state.settings.tone = ToneStyle::Contrast; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 9); }},
	{"settings-end", [](MadeUpData& d) { d.Connected(15); d.state.steam = SteamEntry::There; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 30); }},
	{"settings-tv", [](MadeUpData& d) { d.Connected(15); d.state.headset = d.state.follows_eyes = d.state.tv_row = d.state.tv_known = true; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 9); }},
	{"settings-end-headset", [](MadeUpData& d) { d.Connected(15); d.state.headset = d.state.follows_eyes = true; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 30); }},
	{"settings-update", [](MadeUpData& d) { d.Connected(15); d.state.update = {.step = UpdateStep::Offered, .version = "0.2.0", .installs = true}; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 30); }},
	{"settings-update-busy", [](MadeUpData& d) { d.Connected(15); d.state.update = {.step = UpdateStep::Offered, .version = "0.2.0", .installs = true, .may = false}; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 30); }, By::Keys},
	{"settings-update-loads", [](MadeUpData& d) { d.Connected(15); d.state.update = {.step = UpdateStep::Downloading, .percent = 47, .version = "0.2.0", .installs = true}; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 30); }},
	{"settings-update-wrong", [](MadeUpData& d) { d.Connected(15); d.state.update = {.step = UpdateStep::Failed, .fault = UpdateFault::WrongFile, .version = "0.2.0", .installs = true}; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 30); }, By::Pad, PadLook::PlayStation},
	{"settings-update-notice", [](MadeUpData& d) { d.Connected(15); d.state.headset = true; d.state.update = {.step = UpdateStep::Offered, .version = "0.2.0"}; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 30); }},
	{"settings-steam", [](MadeUpData& d) { d.Connected(15); d.state.steam = SteamEntry::Missing; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 13); }},
	{"settings-steam-close", [](MadeUpData& d) { d.Connected(15); d.state.steam = SteamEntry::Missing; d.state.steam_step = SteamStep::CloseFirst; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 13); }},
	{"settings-steam-in", [](MadeUpData& d) { d.Connected(15); d.state.steam = SteamEntry::There; }, [](Player& p) { p.Tab(); }},
	{"settings-steam-input", [](MadeUpData& d) { d.Connected(15); d.state.settings.picture = {3840, 2160}; }, [](Player& p) { p.Tab(); p.Move(Direction::Right); }, By::Keys},
	{"settings-steam-too", [](MadeUpData& d) { d.Connected(15); d.state.pad_trouble = PadTrouble::SteamToo; }, [](Player& p) { p.Tab(); }, By::Pad, PadLook::Steam},
	{"settings-steam-pad-no-access", [](MadeUpData& d) { d.Connected(15); d.state.pad_trouble = PadTrouble::NoRight; }, [](Player& p) { p.Tab(); }, By::Keys},
	{"settings-trackpads", [](MadeUpData& d) { d.Connected(15); d.state.trackpads = d.state.clicks = true; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 4); }, By::Pad, PadLook::Steam},
	{"settings-no-service", [](MadeUpData& d) { d.Connected(1); d.state.sound_moves = false; }, [](Player& p) { p.Tab(); p.Move(Direction::Down, 2); }},
	{"panel", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Panel; }, {}, By::Pad, PadLook::PlayStation},
	{"panel-picture", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.screen_hdr = false; d.state.settings.most_mbit = 100; d.state.settings.brightness = 2; d.state.settings.tone = ToneStyle::Highlights; }, [](Player& p) { p.Move(Direction::Down); p.Press(); p.Move(Direction::Down, 3); }, By::Pad, PadLook::PlayStation},
	{"panel-picture-pacing", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.screen_hdr = true; d.state.settings.pacing = FramePacing::Even; d.state.figures.even_fits = false; }, [](Player& p) { p.Move(Direction::Down); p.Press(); p.Move(Direction::Down); }, By::Pad, PadLook::PlayStation},
	{"panel-picture-hdr", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.screen_hdr = true; d.state.makes_sdr = false; d.state.figures.hdr = true; }, [](Player& p) { p.Move(Direction::Down); p.Press(); p.Move(Direction::Down, 3); }, By::Keys},
	{"panel-full-colour", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.figures.hdr = d.state.figures.full_colour = true; }, {}, By::Pad, PadLook::PlayStation},
	{"title-weak-network", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.weak_network = true; }, {}},
	{"title-hint", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.weak_network = true; d.state.to_panel = {PanelWay::By::Shoulders, PadLook::Steam}; }, {}, By::Pad, PadLook::Steam},
	{"title-hint-playstation", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.to_panel = {PanelWay::By::Shoulders, PadLook::PlayStation}; }, {}, By::Pad, PadLook::PlayStation},
	{"title-hint-keys", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Nothing; }, {}, By::Keys},
	{"title-hint-grips", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.to_panel = {PanelWay::By::Grips}; }, {}},
	{"title-hint-sticks", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.to_panel = {PanelWay::By::Sticks}; }, {}},
	{"settings-pads-steam", [](MadeUpData& d) { d.Connected(15); d.state.to_panel = {PanelWay::By::Shoulders, PadLook::Steam}; }, [](Player& p) { p.Tab(); }, By::Pad, PadLook::Steam},
	{"title-no-picture", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.no_picture = true; }, {}},
	{"panel-weak", [](MadeUpData& d) { d.Connected(15); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.figures = {Quality::Weak, {3840, 2160}, {1920, 1080}, 47, 61, 85, 23}; }, {}, By::Keys},
	{"error-not-found", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::NotFound; }, {}},
	{"error-other-key", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::OtherKey; }, {}},
	{"error-busy", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::Busy; }, {}},
	{"error-no-memory", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::NoMemory; d.state.settings.picture = {2560, 1440}; }, {}},
	{"error-not-paired", [](MadeUpData& d) { d.Boxes(); d.state.systems[0].unpaired_there = true; d.state.system = "living"; d.state.problem = Problem::Unpaired; }, {}},
	{"error-system-gone", [](MadeUpData& d) { d.Boxes(); d.follows = false; }, [](Player& p) { p.Move(Direction::Down, 3); p.Press(); p.Lose(); }},
	{"error-lost", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::Lost; }, {}},
	{"error-ended", [](MadeUpData& d) { d.Connected(15); d.state.problem = Problem::Ended; d.state.problem_title = "Harbour Lights"; d.state.problem_note = "Out of memory"; }, {}},
	{"outside-steam", [](MadeUpData& d) { d.Boxes(); d.state.problem = Problem::OutsideSteam; }, {}},
	{"error-game-crashed", [](MadeUpData& d) { d.Connected(15); d.state.problem = Problem::TitleCrashed; d.state.problem_title = "Harbour Lights"; }, {}},
	{"error-game-closed", [](MadeUpData& d) { d.Connected(15); d.state.problem = Problem::TitleClosed; d.state.problem_title = "Harbour Lights"; }, {}, By::Keys},
	{"error-not-started", [](MadeUpData& d) { d.Connected(15); d.state.problem = Problem::NotStarted; d.state.problem_title = "Rook"; d.state.problem_note = "Another game runs"; }, {}},
};

// The page of "--install" and "--remove", in its own window's size.
bool SaveInstall(const std::string& folder, const std::string& name, const InstallPage::Shown& shown) {
	InstallPage page;
	ImGui::SetCurrentContext(page.Context());
	Raster                raster;
	std::vector<uint32_t> picture;
	for (uint64_t now = 16'000; now < 1'600'000; now += 16'000) {
		raster.Textures(page.Frame(InstallPage::WIDTH, InstallPage::HEIGHT, now, shown));
	}
	raster.Draw(page.Frame(InstallPage::WIDTH, InstallPage::HEIGHT, 1'600'000, shown), InstallPage::WIDTH, InstallPage::HEIGHT, 0xFF000000, picture);
	SDL_Surface* surface = SDL_CreateSurfaceFrom(InstallPage::WIDTH, InstallPage::HEIGHT, SDL_PIXELFORMAT_RGBA32, picture.data(), InstallPage::WIDTH * 4);
	const bool   saved   = SDL_SavePNG(surface, (folder + "/" + name + ".png").c_str());
	SDL_DestroySurface(surface);
	return saved;
}
} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	SDL_SetHintWithPriority(SDL_HINT_ASSERT, "abort", SDL_HINT_OVERRIDE); // SDL has a window of its own for that
	if (argc < 2) {
		std::fprintf(stderr, "ui_pictures <folder> [part of a name] [folder with pictures of one's own]\n");
		return 2;
	}
	int failed = 0;
	for (const auto [width, height, all]: {std::tuple {1280, 800, true}, {1920, 1080, true}, {3840, 2160, false}, {1920, 1200, false}}) {
		for (const auto& s: SCENES) {
			const std::string name = s.name;
			if ((argc > 2 && name.find(argv[2]) == std::string::npos) || (!all && name != "library-running" && name != "code" && name != "library-pointer" && name != "library" && name != "starting" && !name.starts_with("settings-end"))) {
				continue;
			}
			OwnPictures data;
			data.folder = argc > 3 ? argv[3] : "";
			data.state.to_panel = s.by == By::Pad ? PanelWay {PanelWay::By::Shoulders, s.pad} : PanelWay {};
			s.before(data);
			data.Names();
			Player player(data, width, height);
			player.by  = s.by;
			player.pad = s.pad;
			player.Wait();
			if (s.by != By::Pointer) { // the line of help names the buttons of what was used last
				PageEvent nothing;
				nothing.kind = PageEvent::Kind::Digit;
				player.Do(nothing);
			}
			if (s.then) {
				s.then(player);
			}
			const std::string file = std::string(argv[1]) + "/" + name + "-" + std::to_string(width) + "x" + std::to_string(height) + ".png";
			if (!player.Save(file)) {
				std::fprintf(stderr, "%s: %s\n", file.c_str(), SDL_GetError());
				failed++;
			}
		}
	}
	using Mark = InstallPage::Mark;
	for (const auto& [name, shown]: std::initializer_list<std::pair<const char*, InstallPage::Shown>> {
	         {"install-asks", {"Install KytyLink 0.1.0?", {}, "It goes into your home folder and into Steam.", {"Cancel", "Install"}}},
	         {"install-update", {"Update KytyLink?", {}, "0.1.0 is installed, this is 0.2.0. It goes into your home folder and into Steam.", {"Cancel", "Update"}}},
	         {"install-again", {"Install again?", {}, "KytyLink 0.1.0 is installed. It goes into your home folder and into Steam.", {"Cancel", "Install"}}},
	         {"install-begins", {"KytyLink 0.1.0", {{Mark::Tick, "Installed"}, {Mark::Turns, "Asking Steam"}}, "", {}}},
	         {"install-done", {"KytyLink 0.1.0", {{Mark::Tick, "Installed"}, {Mark::Tick, "In Steam"}}, "Start KytyLink from Steam. Its pictures show after the headset restarts.", {"Close"}}},
	         {"install-silent", {"KytyLink 0.1.0", {{Mark::Tick, "Installed"}, {Mark::Fault, "No answer"}}, "Look in Steam. If KytyLink is not there: Add a Non-Steam Game.", {"Close"}}},
	         {"install-led", {"KytyLink 0.1.0", {{Mark::Tick, "Installed"}, {Mark::Tick, "In Steam"}}, "Start it from Steam. Keep the folder ~/kytylink-0.1.0-frame. Its pictures show after the headset restarts.", {"Close"}}},
	         {"install-older", {"KytyLink 0.1.0", {{Mark::Fault, "0.2.0 installed"}}, "This file has the older 0.1.0.", {"Cancel", "Install older"}}},
	         {"install-failed", {"KytyLink 0.1.0", {{Mark::Fault, "Not installed"}}, "Make some room, then open the file again.", {"Close"}}},
	         {"install-remove", {"Remove KytyLink?", {}, "Pairing and settings can stay for a later install.", {"Cancel", "Keep pairing", "Remove all"}}},
	         {"install-removed", {"KytyLink", {{Mark::Tick, "Removed"}, {Mark::Tick, "Pairing kept"}}, "In Steam, remove it by hand: KytyLink, Manage.", {"Close"}}}}) {
		if ((argc <= 2 || std::string(name).find(argv[2]) != std::string::npos) && !SaveInstall(argv[1], name, shown)) {
			failed++;
		}
	}
	return failed == 0 ? 0 : 1;
}
