// The app's pages without a window: everything is reached with a pad, with the keys and with a pointer, each alone; the focus is never lost;
// nothing is cut off or lies over something else; and events in any order do no harm.
#include "app/ui/focus.h"
#include "app/ui/installPage.h"
#include "app/ui/look.h"
#include "app/ui/pages.h"
#include "app/ui/ray.h"
#include "app/ui/sizes.h"

#include "some-of-them.h"
#include "ui-made-up-data.h"
#include "ui-no-windows.h"
#include "ui-raster.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <compare>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

extern const unsigned char ROBOTO[];
extern const size_t        ROBOTO_BYTES;

using namespace KytyLink;

namespace {
std::string g_where; // for a failure's message

void Check(bool right, const char* what, int line) {
	if (!right) {
		std::fprintf(stderr, "ui-tests.cpp:%d: %s [%s]\n", line, what, g_where.c_str());
		std::exit(1);
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

using Kind = PageEvent::Kind;

constexpr Direction ALL_DIRECTIONS[] = {Direction::Left, Direction::Right, Direction::Up, Direction::Down};

bool Near(float a, float b) {
	return std::abs(a - b) < 1e-3f;
}

const char* NameOf(By by) {
	return by == By::Pad ? "pad" : by == By::Keys ? "keys" : "pointer";
}

// Pages with a made-up box behind them, and a player who has one way of input only.
class Player {
public:
	explicit Player(By way, const std::function<void(MadeUpData&)>& before = {}, int width = 1280, int height = 800): m_way(way), m_width(width), m_height(height) {
		data.icon       = 64; // (hundreds of these are made)
		data.background = 64;
		if (before) {
			before(data);
		}
		pages = std::make_unique<Pages>(data);
		ImGui::SetCurrentContext(pages->Context());
		raster = std::make_unique<Raster>();
		Settle();
	}
	~Player() {
		ImGui::SetCurrentContext(pages->Context());
		raster.reset();
	}

	MadeUpData              data;
	std::unique_ptr<Pages>  pages;
	std::unique_ptr<Raster> raster;

	ImDrawData* Frame(uint64_t later_us = 16'000) {
		m_now += later_us;
		data.now_us = m_now;
		auto* drawn = pages->Frame(m_width, m_height, m_now);
		raster->Textures(drawn);
		CheckFocus();
		return drawn;
	}
	// A page that stands still is made seldom. `said`: as the window does it.
	void Rest(uint64_t us, bool said) {
		m_now += us;
		said ? pages->Rested(m_now + 16'000) : void();
	}
	std::vector<uint32_t> Drawn() {
		std::vector<uint32_t> picture;
		m_now += 16'000;
		raster->Draw(pages->Frame(m_width, m_height, m_now), m_width, m_height, 0xFF000000, picture);
		return picture;
	}
	uint32_t At(const std::vector<uint32_t>& drawn, float x, float y) const {
		const float s = pages->Scale();
		return drawn[static_cast<size_t>(y * s) * static_cast<size_t>(m_width) + static_cast<size_t>(x * s)];
	}
	// Until presses count again and nothing moves.
	// The first seconds of a title's picture, with the hint.
	void PassHint() {
		for (int i = 0; i < 52; i++) {
			Frame(100'000);
		}
	}
	void Settle() {
		Frame(300'000);
		for (int i = 0; i < 200 && pages->Moving(); i++) {
			Frame(100'000);
		}
		CHECK(!pages->Moving());
	}
	void Size(int width, int height) {
		m_width  = width;
		m_height = height;
	}

	void Send(PageEvent e) {
		e.by = m_way;
		pages->Take(e);
		Settle();
	}
	void Send(Kind kind, bool down = true) {
		PageEvent e;
		e.kind = kind;
		e.down = down;
		Send(e);
	}
	void Move(Direction direction) {
		PageEvent e;
		e.kind      = Kind::Move;
		e.by        = m_way;
		e.direction = direction;
		e.down      = true;
		pages->Take(e);
		e.down = false;
		Send(e);
	}
	void Type(const char* text) {
		for (; *text != 0; text++) {
			PageEvent e;
			e.kind      = *text >= '0' && *text <= '9' ? Kind::Digit : Kind::Text;
			e.character = *text;
			Send(e);
		}
	}
	void At(Kind kind, float x, float y) {
		PageEvent e;
		e.kind = kind;
		e.x    = x * pages->Scale() / static_cast<float>(m_width);
		e.y    = y * pages->Scale() / static_cast<float>(m_height);
		Send(e);
	}

	const Element* Focused() const {
		const int f = pages->Focus();
		return f >= 0 ? &pages->Elements()[static_cast<size_t>(f)] : nullptr;
	}
	uint64_t       FocusKey() const { return Focused() != nullptr ? Focused()->key : 0; }
	const Element* Find(uint64_t key, bool arrow = false) const { // `arrow`: what only a pointer needs, the one back or the cross
		for (const auto& e: pages->Elements()) {
			if (e.key == key && e.top && e.by_pointer == arrow && (!arrow || e.act != Act::Change)) {
				return &e;
			}
		}
		return nullptr;
	}
	const Element* Find(Act act, int which = -1) const {
		for (const auto& e: pages->Elements()) {
			if (e.act == act && e.top && !e.by_pointer && (which < 0 || e.which == which)) {
				return &e;
			}
		}
		return nullptr;
	}
	bool Says(const std::string& text, bool in_front = false) const {
		for (const auto& e: pages->Elements()) {
			if ((e.text == text || e.value == text || (e.look == Look::Choice && e.note == text)) && (!in_front || e.top)) {
				return true;
			}
		}
		return false;
	}
	const Element* FindId(const char* id) const {
		for (const auto& e: pages->Elements()) {
			if (e.key != 0 && e.top && e.id == id) {
				return &e;
			}
		}
		return nullptr;
	}

	// Puts the focus on it with this way of input alone.
	bool Reach(uint64_t key) { return m_way == By::Pointer ? PointAt(key, false) : FocusKey() == key || Walk(key, nullptr); }

	// Reaches it and presses.
	void Press(uint64_t key) {
		CHECK(Reach(key));
		CHECK(FocusKey() == key);
		if (m_way == By::Pointer) {
			const Rect r = pages->Shown(*Find(key));
			At(Kind::PointerPress, r.CentreX(), r.CentreY());
		} else {
			Send(Kind::Press);
		}
	}
	void Press(const Element* e) {
		CHECK(e != nullptr);
		Press(e->key);
	}
	const Element* Choice(const char* text) const { // of the question
		for (const auto& e: pages->Elements()) {
			if (e.act == Act::Answer && e.text == text) {
				return &e;
			}
		}
		return nullptr;
	}
	// Away from a question about a title: it has no button for that. A pointer presses beside it.
	void LeaveCard() {
		CHECK(Choice("Cancel") == nullptr);
		if (m_way == By::Pointer) {
			At(Kind::PointerPress, 20, static_cast<float>(m_height) / pages->Scale() / 2);
		} else {
			Send(Kind::Back);
		}
	}
	// Has the question asked whether to close the title that runs.
	void AskClose() {
		Press(Find(Act::PickRunning));
		CHECK(pages->Asked() == Question::PlayOrClose);
		Press(Choice("Close game"));
	}
	// Has the question asked whether to unpair it: with the cross, with the button that erases, or with "Delete".
	void AskUnpair(uint64_t key) {
		CHECK(Reach(key));
		if (m_way == By::Pointer) {
			const auto* cross = Find(key, true);
			CHECK(cross != nullptr);
			const Rect r = pages->Shown(*cross);
			At(Kind::PointerPress, r.CentreX(), r.CentreY());
		} else {
			PageEvent e;
			e.kind      = Kind::Text;
			e.character = m_way == By::Pad ? '\b' : DELETE_KEY;
			Send(e);
		}
	}
	// The value before, of a setting.
	void ChangeBack(uint64_t key) {
		CHECK(Reach(key));
		if (m_way == By::Pointer) {
			const auto* arrow = Find(key, true);
			CHECK(arrow != nullptr);
			const Rect r = pages->Shown(*arrow);
			At(Kind::PointerPress, r.CentreX(), r.CentreY());
		} else {
			Move(Direction::Left);
		}
	}

	// All that can be reached from here.
	std::set<uint64_t> Reachable() {
		std::set<uint64_t> seen;
		if (m_way == By::Pointer) {
			for (const auto& e: std::vector<Element>(pages->Elements())) {
				if (TakesFocus(e) && PointAt(e.key, false)) {
					seen.insert(e.key);
				}
			}
		} else {
			Walk(0, &seen);
		}
		return seen;
	}
	std::set<uint64_t> Focusable() const {
		std::set<uint64_t> keys;
		for (const auto& e: pages->Elements()) {
			if (TakesFocus(e)) {
				keys.insert(e.key);
			}
		}
		return keys;
	}

	std::string Typed() const {
		std::string typed;
		for (const auto& e: pages->Elements()) {
			typed += e.look == Look::Cell ? e.text : "";
		}
		return typed;
	}

	// The state that a step starts from. Of an address only whether something is there: it can be long.
	std::string Signature() const {
		const auto&  s     = data.state;
		const size_t typed = std::min<size_t>(Typed().size(), pages->Where() == Page::Address ? 2 : 6);
		std::string text;
		for (const int part: {static_cast<int>(pages->Where()), static_cast<int>(pages->Asked()), static_cast<int>(s.show), static_cast<int>(s.link), static_cast<int>(s.pairing),
				static_cast<int>(s.problem), static_cast<int>(s.step), static_cast<int>(typed),
				static_cast<int>(s.systems.empty()) + 2 * static_cast<int>(s.titles.empty()) + 4 * static_cast<int>(s.headset) + 8 * static_cast<int>(s.may_start) +
					16 * static_cast<int>(s.has_service)}) {
			text += std::to_string(part) + "/";
		}
		return text;
	}

private:
	void CheckFocus() const {
		if (pages->Alone()) {
			return;
		}
		const auto* e = Focused();
		CHECK(e != nullptr);
		const Rect r    = pages->Shown(*e);
		const Rect view = pages->View();
		if (e->scrolls && pages->Asked() == Question::None && !pages->Moving()) {
			CHECK(r.y < view.Bottom() && r.Bottom() > view.y);
			if (m_way != By::Pointer) {
				CHECK(r.h > view.h || (r.y >= view.y && r.Bottom() <= view.Bottom()));
			}
		}
	}

	bool PointAt(uint64_t key, bool arrow) {
		for (int i = 0; i < 400; i++) {
			const auto* e = Find(key, arrow);
			if (e == nullptr) {
				return false;
			}
			const Rect  r    = pages->Shown(*e);
			const Rect  view = pages->View();
			const float x    = r.CentreX();
			const float y    = r.CentreY();
			if (!e->scrolls || (y > view.y + 1 && y < view.Bottom() - 1)) {
				At(Kind::Point, x + 9, y);
				At(Kind::Point, x, y);
				return FocusKey() == key;
			}
			PageEvent wheel;
			wheel.kind = Kind::Scroll;
			wheel.y    = y <= view.y + 1 ? -0.15f : 0.15f;
			Send(wheel);
		}
		return false;
	}

	// The way a player would take; false: it leads nowhere.
	bool StepTowards(uint64_t to) {
		const auto* here  = Focused();
		const auto* there = Find(to);
		if (there == nullptr) {
			return false;
		}
		const Rect      a        = here->rect;
		const Rect      b        = there->rect;
		const bool      beside   = b.y < a.Bottom() && a.y < b.Bottom();
		const Direction next     = beside ? (b.x > a.x ? Direction::Right : Direction::Left) : (b.y > a.y ? Direction::Down : Direction::Up);
		const uint64_t  before   = here->key;
		if (beside && here->act == Act::Change) {
			return false;
		}
		Move(next);
		return FocusKey() != before;
	}

	// Learns where each direction leads from each place, always going on at the nearest one that has not been tried.
	bool Walk(uint64_t to, std::set<uint64_t>* seen) {
		for (int step = 0; step < 60 && to != 0 && StepTowards(to); step++) {
			if (FocusKey() == to) {
				return true;
			}
		}
		std::map<uint64_t, std::map<Direction, uint64_t>> known;
		for (int step = 0; step < 20'000; step++) {
			const uint64_t here = FocusKey();
			if (seen != nullptr) {
				seen->insert(here);
			}
			if (here == to) {
				return true;
			}
			std::map<uint64_t, std::pair<uint64_t, Direction>> from; // the way back to here
			std::vector<uint64_t>                              queue = {here};
			from[here]                                               = {0, Direction::Left};
			uint64_t  target = 0;
			Direction last   = Direction::Left;
			for (size_t i = 0; i < queue.size() && target == 0; i++) {
				const uint64_t at = queue[i];
				if (at == to) {
					target = at;
					break;
				}
				for (const auto d: ALL_DIRECTIONS) {
					const auto found = known[at].find(d);
					if (found == known[at].end()) {
						if (const auto* e = Find(at); e != nullptr && e->act == Act::Change && (d == Direction::Left || d == Direction::Right)) {
							known[at][d] = at; // it would change the setting
							continue;
						}
						target = at;
						last   = d;
						break;
					}
					if (from.emplace(found->second, std::pair {at, d}).second) {
						queue.push_back(found->second);
					}
				}
			}
			if (target == 0) {
				return false; // everything was tried
			}
			Direction next = last;
			for (uint64_t at = target; at != here; at = from[at].first) {
				next = from[at].second;
			}
			Move(next);
			known[here][next] = FocusKey();
		}
		return false;
	}

	By       m_way;
	int      m_width;
	int      m_height;
	uint64_t m_now = 1'000'000;
};

using Before = std::function<void(MadeUpData&)>;

const std::vector<std::pair<const char*, Before>> STARTS = {
	{"systems", [](MadeUpData& d) { d.Boxes(); d.state.steam = SteamEntry::Missing; d.state.update = {.step = UpdateStep::Offered, .version = "9.9.9", .installs = true}; }},
	{"no systems", [](MadeUpData&) {}},
	{"library", [](MadeUpData& d) { d.Connected(9); }},
	{"headset", [](MadeUpData& d) { d.Connected(3); d.state.headset = true; }},
	{"headset, running", [](MadeUpData& d) { d.Connected(3); d.Run(TitleStep::Running); d.state.headset = true; }},
	{"nothing in it", [](MadeUpData& d) { d.Connected(0); }},
	{"running", [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); }},
	{"watch only", [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); d.state.may_start = false; }},
	{"no service", [](MadeUpData& d) { d.Connected(1); d.Run(TitleStep::Running); d.state.may_start = d.state.has_service = d.state.sound_moves = false; }},
	{"no answer", [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::NoAnswer); }},
	{"panel", [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); d.state.show = Show::Panel; }},
	{"panel, weak", [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.figures = {Quality::Lost, {3840, 2160}, {1920, 1080}, 4, 1234, 85, 999}; }},
	{"not found", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::NotFound; }},
	{"other key", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::OtherKey; }},
	{"busy", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::Busy; }},
	{"no memory", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::NoMemory; d.state.settings.picture = {2560, 1440}; }},
	{"no memory, smallest", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::NoMemory; d.state.settings.picture = {1280, 800}; }},
	{"unpaired there", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.systems[0].unpaired_there = true; d.state.problem = Problem::Unpaired; }},
	{"lost", [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::Lost; }},
	{"not started", [](MadeUpData& d) { d.Connected(9); d.state.problem = Problem::NotStarted; }},
	{"crashed", [](MadeUpData& d) { d.Boxes(); d.state.problem = Problem::Crashed; d.state.problem_note = "Android/data/kytylink.app/files/report-before.txt"; }},
	{"outside Steam", [](MadeUpData& d) { d.Boxes(); d.state.problem = Problem::OutsideSteam; }},
	{"ended", [](MadeUpData& d) { d.Connected(9); d.state.problem = Problem::Ended; d.state.problem_note = "Out of memory"; }},
	{"ended, and which", [](MadeUpData& d) { d.Connected(9); d.state.problem = Problem::TitleCrashed; d.state.problem_title = "Harbour Lights"; d.state.problem_note = "Out of memory"; }},
	{"files that are away", [](MadeUpData& d) { d.Connected(9); d.state.titles[0].away = d.state.titles[2].away = true; }},
	{"service away", [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); d.state.service_away = true; }},
};

struct Step {
	enum class What : uint8_t { Press, ChangeBack, Unpair, Go } what = What::Press;
	uint64_t key                                            = 0;

	auto operator<=>(const Step&) const = default;
};

void Play(Player& player, const Step& step) {
	switch (step.what) {
		case Step::What::Press: player.Press(step.key); break;
		case Step::What::ChangeBack: player.ChangeBack(step.key); break;
		case Step::What::Unpair: player.AskUnpair(step.key); break;
		case Step::What::Go:
			player.data.Go();
			player.Settle();
			break;
	}
}

struct Crawled {
	std::map<std::pair<std::string, Step>, std::string> results; // state and step, and what came of it
	std::set<Page>                                      pages;
	std::set<Question>                                  questions;
	std::set<Act>                                       acts;
};

// Every state that can be got to from a start, and every action in it. `seen`: those that an earlier start has led to already.
Crawled Crawl(By way, const char* name, const Before& before, std::set<std::string>& seen) {
	const size_t                   deepest = seen.empty() ? 14 : 2; // the first start leads nearly everywhere
	Crawled                        all;
	std::vector<std::vector<Step>> paths = {{}};
	for (size_t i = 0; i < paths.size(); i++) {
		const auto        path = paths[i]; // (a copy: more are added)
		std::vector<Step> steps;
		std::string       signature;
		{
			g_where = std::string(NameOf(way)) + ", " + name + ", state " + std::to_string(i);
			Player player(way, before);
			for (const auto& s: path) {
				Play(player, s);
			}
			signature = player.Signature();
			if (!seen.insert(signature).second) {
				continue;
			}
			all.pages.insert(player.pages->Where());
			all.questions.insert(player.pages->Asked());
			steps.push_back({Step::What::Go, 0});
			if (player.pages->Alone()) {
				continue;
			}
			CHECK(player.Reachable() == player.Focusable());
			const size_t typed  = player.Typed().size();
			int          titles = 0;
			for (const auto& e: player.pages->Elements()) {
				if (TakesFocus(e) && e.unpairs) { // also one that is busy
					steps.push_back({Step::What::Unpair, e.key});
					all.acts.insert(Act::AskUnpair);
				}
				if (!TakesFocus(e) || !e.enabled) {
					continue;
				}
				// One digit does for all here, and three titles: one of them can be played in a headset.
				if ((e.act == Act::Type && e.which != '4' && e.which != '.' && e.which != '\b') || (e.act == Act::PickTitle && titles++ >= 3)) {
					continue;
				}
				if (e.act == Act::GoTo && e.marked) { // the open page: it only brings the focus back into it
					continue;
				}
				if (player.pages->Where() == Page::Code && typed > 1 && typed < 6 && e.act != Act::Type) { // as with one digit
					continue;
				}
				steps.push_back({Step::What::Press, e.key});
				if (e.act == Act::Change) {
					steps.push_back({Step::What::ChangeBack, e.key});
				}
				all.acts.insert(e.act);
			}
		}
		for (const auto& s: steps) {
			g_where = std::string(NameOf(way)) + ", " + name + ", state " + std::to_string(i) + " " + signature + ", step " + std::to_string(s.key);
			Player player(way, before);
			for (const auto& p: path) {
				Play(player, p);
			}
			const size_t      wishes = player.data.wishes.size();
			const std::string typed  = player.Typed();
			Play(player, s);
			std::string result = player.Signature();
			for (size_t w = wishes; w < player.data.wishes.size(); w++) {
				result += " " + player.data.wishes[w];
			}
			// A press that does nothing would be a dead button.
			CHECK(s.what == Step::What::Go || result != signature || typed != player.Typed() || player.data.wishes.size() > wishes);
			all.results[{signature, s}] = result;
			if (seen.count(player.Signature()) == 0 && path.size() < deepest) {
				paths.push_back(path);
				paths.back().push_back(s);
			}
		}
	}
	return all;
}

void EverythingWithEachAlone() {
	std::set<Page>     pages;
	std::set<Question> questions;
	std::set<Act>      acts;
	size_t             results = 0;
	std::array<std::set<std::string>, 3> seen;
	for (const auto& [name, before]: STARTS) {
		const auto pad     = Crawl(By::Pad, name, before, seen[0]);
		const auto keys    = Crawl(By::Keys, name, before, seen[1]);
		const auto pointer = Crawl(By::Pointer, name, before, seen[2]);
		g_where            = name;
		CHECK(pad.results == keys.results);
		CHECK(pad.results == pointer.results);
		pages.insert(pad.pages.begin(), pad.pages.end());
		questions.insert(pad.questions.begin(), pad.questions.end());
		acts.insert(pad.acts.begin(), pad.acts.end());
		results += pad.results.size();
		std::printf("  %s: %zu\n", name, pad.results.size());
		std::fflush(stdout);
	}
	g_where = "all of it was seen";
	CHECK(pages.size() == static_cast<size_t>(Page::Count));
	CHECK(questions.size() == static_cast<size_t>(Question::Disconnect) - 1); // all but SystemGone, which takes one that goes, and Quit, which "Back" brings
	CHECK(acts.size() == static_cast<size_t>(Act::Answer) - 1); // all but None and ChangeBack, which is the arrow's
	std::printf("  %zu actions in all states, the same with each way of input\n", results);
}

// "Back" on the first page asks whether to quit: only "Quit" does, and "Back" once more does not.
void BackOnTheFirstPage() {
	for (const By way: {By::Pad, By::Keys}) {
		g_where = NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Boxes(); });
		CHECK(p.pages->Where() == Page::Systems);
		const auto wishes = p.data.wishes.size();
		p.Send(PageEvent::Kind::Back);
		CHECK(p.pages->Asked() == Question::Quit && p.Says("Quit?", true) && p.data.wishes.size() == wishes);
		p.Settle();
		p.Send(PageEvent::Kind::Press); // the focus is on "Cancel"
		CHECK(p.pages->Asked() == Question::None && p.data.wishes.size() == wishes);
		p.Settle();
		p.Send(PageEvent::Kind::Back);
		p.Settle();
		p.Send(PageEvent::Kind::Back);
		CHECK(p.pages->Asked() == Question::None && p.data.wishes.size() == wishes);
		p.Settle();
		p.Send(PageEvent::Kind::Back);
		p.Settle();
		for (const auto& e: p.pages->Elements()) {
			if (e.top && e.act == Act::Answer && e.text == "Quit") {
				p.Press(e.key);
				break;
			}
		}
		CHECK(p.data.wishes.size() == wishes + 1 && p.data.wishes.back() == "quit" && p.pages->Asked() == Question::None);
	}
}

void TheButtonsOfPadAndKeys() {
	for (const By way: {By::Pad, By::Keys}) {
		g_where = NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Connected(9); });
		CHECK(p.pages->Where() == Page::Library);
		p.Send(Kind::Tab, true);
		CHECK(p.pages->Where() == Page::Settings);
		p.Send(Kind::Tab, true);
		CHECK(p.pages->Where() == Page::Systems);
		p.Send(Kind::Tab, false);
		CHECK(p.pages->Where() == Page::Settings);
		p.Send(Kind::Back);
		CHECK(p.pages->Where() == Page::Library);
		p.Send(Kind::Back);
		CHECK(p.pages->Where() == Page::Systems);
		p.data.state.link = LinkStep::None; // no library without a box
		p.Settle();
		p.Send(Kind::Tab, true);
		CHECK(p.pages->Where() == Page::Settings);

		// Every question: back is the answer that changes nothing.
		Player q(way, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); });
		q.AskClose();
		CHECK(q.pages->Asked() == Question::CloseGame);
		q.Send(Kind::Back);
		CHECK(q.pages->Asked() == Question::None && q.data.wishes.empty());
		CHECK(q.Focused()->act == Act::PickRunning); // and the focus is where it was
		q.Press(q.Find(Act::PickTitle));
		CHECK(q.pages->Asked() == Question::CloseFirst);
		q.Send(Kind::Back);
		CHECK(q.pages->Asked() == Question::None && q.data.wishes.empty());
		q.data.state.step = TitleStep::NoAnswer;
		q.Settle();
		q.Send(Kind::Back);
		CHECK(q.data.wishes.back() == "wait");
	}
}

void TheCode() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		g_where = NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Boxes(); });
		p.Press(p.FindId("study"));
		CHECK(p.pages->Where() == Page::Code);
		CHECK(p.data.wishes.back() == "ask for code study");
		// A wrong one first, picked on the page.
		for (const char c: {'1', '2', '3', '4', '5', '6'}) {
			p.Press(p.Find(Act::Type, c));
		}
		p.Press(p.Find(Act::Type, '\b'));
		p.Press(p.Find(Act::Type, '0'));
		p.Press(p.Find(Act::Enter));
		CHECK(p.data.wishes.back() == "code 123450");
		CHECK(p.data.state.pairing == PairingStep::Checking);
		p.data.Go();
		p.Settle();
		CHECK(p.data.state.pairing == PairingStep::WrongCode);
		CHECK(p.Find(Act::Enter) != nullptr && !p.Find(Act::Enter)->enabled); // all to be entered again
		// The right one, typed where that is possible. "Enter" then sends it and types no digit.
		if (way == By::Keys) {
			p.Type("4829159\b5"); // (a seventh is not taken)
			CHECK(p.Focused()->act == Act::Enter);
			p.Type("\b5");
			p.Send(Kind::Press);
		} else {
			for (const char* c = MadeUpData::CODE; *c != 0; c++) {
				p.Press(p.Find(Act::Type, *c));
			}
			CHECK(way == By::Pointer || p.Focused()->act == Act::Enter);
			p.Press(p.Find(Act::Enter));
		}
		CHECK(p.data.wishes.back() == std::string("code ") + MadeUpData::CODE);
		p.data.Go();
		p.Settle();
		CHECK(p.pages->Asked() == Question::Connecting);
		p.data.Go();
		p.Settle();
		CHECK(p.pages->Where() == Page::Library && p.data.state.system == "study");
		CHECK(std::find(p.data.wishes.begin(), p.data.wishes.end(), "stop pairing") == p.data.wishes.end());

		// Whoever leaves the page has the box stop.
		Player q(way, [](MadeUpData& d) { d.Boxes(); d.state.systems.resize(2); });
		q.Press(q.FindId("study"));
		q.Press(q.Find(Act::Leave));
		CHECK(q.pages->Where() == Page::Systems && q.data.wishes.back() == "stop pairing");
	}
}

// Something else than a wrong code ends the pairing.
void ThePairingBreaks() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		const auto breaks = [](Player& p, Problem problem, const char* note) { // as PagesData has it: still Checking
			p.data.state.pairing      = PairingStep::Checking;
			p.data.state.problem      = problem;
			p.data.state.problem_note = note;
			p.Settle();
		};
		g_where = std::string("a system that is paired and to be paired again, ") + NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::OtherKey; });
		p.Press(p.Find(Act::Answer, 1));
		CHECK(p.pages->Where() == Page::Code);
		breaks(p, Problem::NotFound, "");
		CHECK(p.pages->Asked() == Question::Problem && p.Says("Not found", true) && p.Says("Living room", true) && p.Find(Act::Answer, 0)->text == "Try again");
		p.Press(p.Find(Act::Answer, 0)); // a new code, and not a connection by the old keys
		CHECK(p.data.wishes.back() == "ask for code living" && p.pages->Where() == Page::Code && p.pages->Asked() == Question::None);
		p.Settle();
		CHECK(p.pages->Where() == Page::Code && p.Typed().empty());
		breaks(p, Problem::NotStarted, "Turned away");
		CHECK(p.Says("Not paired", true) && p.Says("Turned away", true) && !p.Says("Not started", true) && p.Find(Act::Answer, 1) == nullptr);
		p.Send(Kind::Back);
		CHECK(p.pages->Where() == Page::Systems && p.pages->Asked() == Question::None && p.data.wishes.back() == "stop pairing" && p.data.state.systems[0].paired);

		g_where = std::string("one while another is connected, ") + NameOf(way);
		Player q(way, [](MadeUpData& d) { d.Connected(3); });
		q.Send(Kind::Tab, false);
		q.Press(q.FindId("study"));
		CHECK(q.pages->Where() == Page::Code);
		breaks(q, Problem::Busy, "");
		CHECK(q.Says("Busy", true) && q.Says("Study", true) && !q.Says("Living room", true));
		q.Press(q.Find(Act::Answer, 0));
		CHECK(q.data.wishes.back() == "ask for code study" && q.data.state.link == LinkStep::Connected);

		g_where = std::string("a code that comes later, ") + NameOf(way);
		q.data.state.pairing = PairingStep::Wait;
		q.Settle();
		CHECK(q.Says("Wait a minute") && !q.Says("Locked") && q.Focused()->act == Act::Leave);
		q.Type("1");
		CHECK(q.Typed().empty());
		q.data.state.pairing = PairingStep::None;
		q.Settle();
		CHECK(!q.Says("Wait a minute") && q.pages->Where() == Page::Code);
		q.Type("1");
		CHECK(q.Typed() == "1");
		q.data.state.pairing = PairingStep::TooManyTries;
		q.Settle();
		CHECK(q.Says("Locked") && !q.Says("Wait a minute"));

		g_where = std::string("a device that is locked for two minutes, ") + NameOf(way);
		const auto step = [&](PairingStep pairing, uint32_t wait_s) {
			q.data.state.pairing = pairing;
			q.data.state.wait_s  = wait_s;
			q.Settle();
		};
		step(PairingStep::None, 0);
		step(PairingStep::TooManyTries, 120);
		CHECK(q.Says("Locked \xC2\xB7 2 min") && q.Focused()->act == Act::Leave);
		q.Frame(61'000'000);
		CHECK(q.Says("Locked \xC2\xB7 1 min"));
		q.Frame(70'000'000); // the system has not answered yet
		CHECK(q.Says("Locked \xC2\xB7 1 min"));

		g_where = std::string("a wrong code, and the next one comes later, ") + NameOf(way);
		step(PairingStep::Checking, 0);
		CHECK(!q.Says("Wrong code"));
		q.data.state.wrong_codes++;
		step(PairingStep::Wait, 60); // (both between two frames)
		CHECK(q.Says("Wrong code \xC2\xB7 1 min") && !q.Says("Wait a minute") && q.Focused()->act == Act::Leave);
		step(PairingStep::Wait, 10);
		CHECK(q.Says("Wrong code \xC2\xB7 1 min"));
		step(PairingStep::None, 0);
		CHECK(q.Says("Wrong code"));
		q.Type("1");
		CHECK(q.Typed() == "1" && !q.Says("Wrong code"));
		step(PairingStep::Checking, 0);
		step(PairingStep::Wait, 60);
		CHECK(q.Says("Wait a minute") && !q.Says("Wrong code \xC2\xB7 1 min"));
	}
}

void TheCodeByTwoHands() {
	g_where = "the last digit with a pointer, and then a pad";
	Player p(By::Pointer, [](MadeUpData& d) { d.Boxes(); });
	p.Press(p.FindId("study"));
	for (int i = 0; i < 6; i++) {
		p.Press(p.Find(Act::Type, '4'));
	}
	PageEvent press;
	press.kind = Kind::Press;
	press.by   = By::Pad;
	p.pages->Take(press);
	p.Frame();
	CHECK(p.Focused()->act == Act::Enter && p.data.wishes.back() == "ask for code study");
	p.Settle();
	p.pages->Take(press);
	p.Frame();
	CHECK(p.data.wishes.back() == "code 444444");
}

void TheAddress() {
	g_where = "address";
	Player p(By::Keys, [](MadeUpData& d) { d.Boxes(); });
	p.Press(p.Find(Act::TypeAddress));
	p.Type("192.0.2.2/ 0"); // (what no address has is not taken)
	p.Send(Kind::Press);
	CHECK(p.data.wishes.back() == "find 192.0.2.20");
	CHECK(p.pages->Where() == Page::Systems && p.data.state.systems.size() == 5);
	p.Press(p.Find(Act::TypeAddress));
	p.Type("10.0.0.1");
	p.Send(Kind::Press);
	CHECK(p.pages->Asked() == Question::Problem);
	p.Send(Kind::Back);
	CHECK(p.pages->Asked() == Question::None);
	p.Press(p.Find(Act::TypeAddress));
	p.Type(std::string(200, 'a').c_str());
	p.Send(Kind::Press);
	CHECK(p.data.wishes.back().size() == 5 + 64);
}

void ManyTitles() {
	for (const By way: {By::Pad, By::Pointer}) { // (to the focus a pad and the keys are the same)
		g_where = std::string("300 titles, ") + NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Connected(300); d.Run(TitleStep::Running); });
		CHECK(p.Focused()->act == Act::PickRunning);
		CHECK(p.Focusable().size() == 4 + 1 + 299);
		CHECK(p.Reachable() == p.Focusable());
		CHECK(p.pages->TitlePictures().Count() <= Pictures::MOST);
		CHECK(p.raster->Bytes() < 40u << 20);
	}
	g_where = "last played first";
	Player p(By::Pad, [](MadeUpData& d) {
		d.Connected(0);
		d.state.titles = {{"a", "Part 10", 0, false}, {"b", "part 2", 0, false}, {"c", "Zed", 5, false}, {"d", "Aid", 7, false}, {"e", "Part 2", 0, false}, {"f", "Part 02b", 0, false}};
	});
	std::string order;
	for (const auto& e: p.pages->Elements()) {
		order += e.look == Look::Tile ? e.id : "";
	}
	CHECK(order == "dcbefa");
	CHECK(p.Focused()->id == "d");
}

void HoldingRepeats() {
	g_where = "repeat";
	Player    p(By::Pad, [](MadeUpData& d) { d.Connected(300); });
	PageEvent e;
	e.kind      = Kind::Move;
	e.by        = By::Pad;
	e.direction = Direction::Down;
	e.down      = true;
	CHECK(!p.pages->Holds());
	p.pages->Take(e);
	const auto first = p.FocusKey();
	p.Frame();
	CHECK(p.pages->Holds());
	const auto second = p.FocusKey();
	CHECK(second != first);
	for (int i = 0; i < 20; i++) { // 320 ms: a short press is one step
		p.Frame();
	}
	CHECK(p.FocusKey() == second);
	std::set<uint64_t> steps;
	for (int i = 0; i < 70; i++) {
		p.Frame();
		steps.insert(p.FocusKey());
	}
	CHECK(steps.size() >= 8 && steps.size() <= 12);
	PageEvent gone; // the pad was pulled out
	p.pages->Take(gone);
	p.Frame();
	CHECK(!p.pages->Holds());
	const auto stopped = p.FocusKey();
	for (int i = 0; i < 100; i++) {
		p.Frame();
	}
	CHECK(p.FocusKey() == stopped);
	// Up again: it stops at the first row, and one more press goes to the tabs.
	e.direction = Direction::Up;
	p.pages->Take(e);
	for (int i = 0; i < 300; i++) {
		p.Frame();
	}
	CHECK(p.FocusKey() == first);
	p.pages->Take(gone);
	p.Move(Direction::Up);
	CHECK(p.Focused()->act == Act::GoTo && p.Focused()->marked);
	p.Move(Direction::Down);
	CHECK(p.FocusKey() == first);
	// The other stick scrolls, and the focus goes along.
	PageEvent stick;
	stick.kind = Kind::ScrollSpeed;
	stick.by   = By::Pad;
	stick.y    = 1.5f;
	p.pages->Take(stick);
	for (int i = 0; i < 60; i++) {
		p.Frame();
		CHECK(p.pages->Holds());
	}
	stick.y = 0;
	p.Send(stick);
	CHECK(p.FocusKey() != first && p.Focused()->act == Act::PickTitle && !p.pages->Holds());
	// After a while in which the page was made seldom it begins as it does at any time, and not with a leap.
	std::array<std::vector<uint32_t>, 3> drawn;
	for (size_t i = 0; i < drawn.size(); i++) {
		Player again(By::Pad, [](MadeUpData& d) { d.Connected(300); });
		if (i != 0) {
			again.Rest(50'000, i == 1);
		}
		stick.y = 1.5f;
		again.pages->Take(stick);
		drawn[i] = again.Drawn();
	}
	CHECK(drawn[1] == drawn[0] && drawn[2] != drawn[0]);
}

void WhatComesInBetween() {
	g_where = "a second press at once";
	Player    p(By::Pad, [](MadeUpData& d) { d.Boxes(); });
	PageEvent press;
	press.kind = Kind::Press;
	press.by   = By::Pad;
	p.pages->Take(press);
	p.pages->Take(press);
	p.Frame();
	p.pages->Take(press);
	p.Frame();
	CHECK(p.pages->Asked() == Question::Connecting && p.data.wishes.size() == 1); // and not "Cancel"

	g_where = "the list comes late";
	Player late(By::Pad, [](MadeUpData& d) { d.Connected(0); d.state.titles_known = false; });
	CHECK(late.Focused()->act == Act::GoTo && late.Focused()->marked);
	late.data.Connected(20);
	late.Settle();
	CHECK(late.Focused()->act == Act::PickTitle);

	g_where = "titles that move and go";
	late.Move(Direction::Down);
	const std::string id = late.Focused()->id;
	for (auto& t: late.data.state.titles) {
		t.last_played = t.id == id ? 5000 : t.last_played;
	}
	late.Settle();
	CHECK(late.Focused()->id == id);
	std::erase_if(late.data.state.titles, [&](const TitleInfo& t) { return t.id == id; });
	late.Settle();
	CHECK(late.Focused()->act == Act::PickTitle && late.Focused()->rect.y < 340); // the one that lies there now

	g_where = "the question's reason goes";
	Player q(By::Pad, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); });
	q.AskClose();
	q.data.state.step = TitleStep::None;
	q.data.state.title.clear();
	q.Settle();
	CHECK(q.pages->Asked() == Question::None && q.Focused()->act == Act::PickTitle);
	q.data.state.link    = LinkStep::None;
	q.data.state.problem = Problem::Lost;
	q.Settle();
	CHECK(q.pages->Asked() == Question::Problem && q.pages->Where() == Page::Systems);

	g_where = "a start that is watched";
	Player s(By::Pad, [](MadeUpData& d) { d.Connected(1); });
	s.Send(Kind::Press);
	CHECK(s.pages->Asked() == Question::Starting);
	s.Send(Kind::Press);
	CHECK(s.pages->Asked() == Question::None && s.data.state.step == TitleStep::Starting); // it goes on without being watched
	s.data.Go();
	s.data.Go();
	s.Settle();
	CHECK(s.Focused()->act == Act::PickRunning);
	s.Send(Kind::Press);
	CHECK(s.pages->Asked() == Question::PlayOrClose && s.Focused()->text == "Play");
	s.Send(Kind::Press);
	CHECK(s.data.state.show == Show::Nothing);
	CHECK(s.Frame()->TotalVtxCount > 0 && s.pages->Hint().w > 0); // the page before the start was left early
	s.PassHint();
	CHECK(s.Frame()->TotalVtxCount == 0);

	g_where = "a hand that trembles";
	Player    t(By::Pad, [](MadeUpData& d) { d.Connected(20); });
	PageEvent point;
	point.kind = Kind::Point;
	point.by   = By::Pointer;
	point.x    = 0.5f;
	point.y    = 0.5f;
	const auto before = t.FocusKey();
	for (int i = 0; i < 50; i++) {
		point.x = 0.5f + 0.002f * static_cast<float>(i % 2);
		t.pages->Take(point);
		t.Frame();
	}
	CHECK(t.FocusKey() == before);
	point.x = 0.55f;
	t.pages->Take(point);
	t.Frame();
	CHECK(t.FocusKey() != before);

	g_where = "a hand that sinks";
	Player u(By::Pad, [](MadeUpData& d) { d.Connected(20); });
	point.y = 0.4f;
	u.Move(Direction::Right);
	const auto there = u.FocusKey();
	for (int i = 0; i < 180; i++) { // 18 units in 3 seconds
		point.x = 0.6f + 0.1f * static_cast<float>(i) / 1280;
		u.pages->Take(point);
		u.Frame();
	}
	CHECK(u.FocusKey() == there);

	g_where = "a press beside everything";
	const size_t wishes = t.data.wishes.size();
	point.kind          = Kind::PointerPress;
	point.x             = 0.999f;
	point.y             = 0.02f;
	t.pages->Take(point);
	t.Settle();
	CHECK(t.data.wishes.size() == wishes && t.pages->Asked() == Question::None);
}

void PicturesOfTitles() {
	g_where = "pictures come late";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(300); d.picture_ms = 300; });
	for (int i = 0; i < 60; i++) {
		p.Frame();
	}
	CHECK(p.pages->TitlePictures().Count() >= 14);
	g_where = "scrolling through all";
	PageEvent down;
	down.kind = Kind::Scroll;
	down.by   = By::Pad;
	down.y    = 0.5f;
	size_t most = 0;
	for (int i = 0; i < 400; i++) {
		if (i % 3 == 0) {
			p.pages->Take(down);
		}
		p.Frame();
		most = std::max(most, p.pages->TitlePictures().Count());
		CHECK(p.pages->TitlePictures().Count() <= Pictures::MOST);
	}
	CHECK(most > Pictures::KEPT);
	g_where = "the graphics card was lost";
	const size_t had = p.pages->TitlePictures().Count();
	p.raster.reset();
	p.raster = std::make_unique<Raster>();
	p.Frame();
	p.Frame();
	for (int i = 0; i < 60; i++) {
		p.Frame();
	}
	CHECK(had > 0 && p.pages->TitlePictures().Count() >= 14);
	g_where = "their memory while a title is shown";
	p.data.Run(TitleStep::Running);
	p.data.state.show = Show::Nothing;
	for (int i = 0; i < 10; i++) {
		p.Frame();
	}
	CHECK(p.pages->TitlePictures().Count() == 0);
	g_where = "one that is not what it says";
	struct Wrong: MadeUpData {
		bool Picture(const std::string&, Art, int, int, TitlePicture& picture) override {
			picture = {1 << 20, 1 << 20, std::vector<uint8_t>(16)};
			return true;
		}
	} wrong;
	wrong.Connected(5);
	Pages pages(wrong);
	ImGui::SetCurrentContext(pages.Context());
	Raster raster;
	raster.Textures(pages.Frame(1280, 800, 1'000'000));
	CHECK(pages.TitlePictures().Count() == 0);
	ImGui::SetCurrentContext(pages.Context());
}

bool Over(const Rect& a, const Rect& b) {
	return a.x + 0.5f < b.Right() && b.x + 0.5f < a.Right() && a.y + 0.5f < b.Bottom() && b.y + 0.5f < a.Bottom();
}

// Longer than any language should be: every text half as long again.
void SayLonger(std::vector<std::string>& store, std::vector<const char*>& texts) {
	SetTexts({});
	for (size_t i = 0; i < static_cast<size_t>(Text::Count); i++) {
		const std::string text = Say(static_cast<Text>(i));
		store.push_back(text + text.substr(0, (text.size() + 1) / 2));
	}
	for (const auto& s: store) {
		texts.push_back(s.c_str());
	}
}

void NothingIsCutOff() {
	std::vector<std::string> store;
	std::vector<const char*> longer;
	SayLonger(store, longer);
	for (const bool translated: {false, true}) {
		SetTexts(translated ? std::span<const char* const>(longer) : std::span<const char* const>());
		for (const auto [width, height]: {std::pair {1280, 800}, {1920, 1080}, {3840, 2160}, {1920, 1200}, {1024, 768}, {800, 1280}, {3440, 1440}}) {
			for (const auto& [name, before]: STARTS) {
				for (const int page: {0, 1, 2}) {
					Player p(By::Pad, before, width, height);
					for (int i = 0; i < page; i++) {
						p.Send(Kind::Tab);
					}
					g_where = std::string(name) + (translated ? ", translated, " : ", ") + std::to_string(width) + "x" + std::to_string(height) + ", page " + std::to_string(page);
					const float w = static_cast<float>(width) / p.pages->Scale();
					const float h = static_cast<float>(height) / p.pages->Scale();
					std::set<std::string> names = {""};
					for (const auto& t: p.data.state.titles) {
						names.insert(t.name);
					}
					for (const auto& b: p.data.state.systems) {
						names.insert(b.name);
					}
					const auto& all = p.pages->Elements();
					for (const auto& e: all) {
						CHECK(e.rect.x >= 0 && e.rect.Right() <= w + 0.5f && e.rect.y >= 0 && (e.scrolls || e.rect.Bottom() <= h + 0.5f));
						if (e.look == Look::Shade || e.look == Look::Panel || e.by_pointer) {
							continue;
						}
						for (const auto& other: all) {
							if (&e != &other && other.top == e.top && other.scrolls == e.scrolls && !other.by_pointer && other.look != Look::Shade && other.look != Look::Panel && Over(e.rect, other.rect)) {
								std::fprintf(stderr, "\"%s\" and \"%s\"\n", e.text.c_str(), other.text.c_str());
								CHECK(!"two things in one place");
							}
						}
					}
					for (const auto& cut: p.pages->Cut()) {
						if (!translated && names.count(cut) == 0) {
							std::fprintf(stderr, "\"%s\"\n", cut.c_str());
							CHECK(!"cut off");
						}
					}
				}
			}
		}
	}
	SetTexts({});
}

void MoreFonts() {
	g_where = "more fonts";
	MadeUpData data;
	Pages      pages(data);
	const std::vector<uint8_t> rubbish(1000, 7);
	CHECK(!pages.AddFont({}) && !pages.AddFont(rubbish));
	CHECK(pages.AddFont({ROBOTO, ROBOTO_BYTES}));
	ImGui::SetCurrentContext(pages.Context());
	Raster raster;
	for (uint64_t i = 1; i < 4; i++) {
		raster.Textures(pages.Frame(1280, 800, i * 16'000));
	}
	ImGui::SetCurrentContext(pages.Context());
}

void OnlyAText() {
	g_where = "only a text";
	MadeUpData data;
	Pages      pages(data);
	ImGui::SetCurrentContext(pages.Context());
	Raster raster;
	for (uint64_t i = 1; i < 4; i++) { // between two frames as they always are
		const auto* const whole    = pages.Frame(1280, 800, i * 32'000);
		const int         vertices = whole->TotalVtxCount;
		raster.Textures(pages.Frame(1280, 800, i * 32'000 + 1));
		const auto* const only = pages.Only(Text::InTheHeadset, 1280, 800, i * 32'000 + 16'000);
		CHECK(only->TotalVtxCount >= 4 * 12 && only->TotalVtxCount < vertices / 2);
		ImVec2 low(1280, 800), high(0, 0);
		for (const auto* const list: only->CmdLists) {
			for (const auto& v: list->VtxBuffer) {
				low  = ImVec2(std::min(low.x, v.pos.x), std::min(low.y, v.pos.y));
				high = ImVec2(std::max(high.x, v.pos.x), std::max(high.y, v.pos.y));
			}
		}
		CHECK(std::abs(low.x + high.x - 1280) < 12 && std::abs(low.y + high.y - 800) < 24); // in the middle
	}
	ImGui::SetCurrentContext(pages.Context());
}

void ShortTexts() {
	g_where = "texts";
	for (size_t i = 1; i < static_cast<size_t>(Text::Count); i++) {
		const std::string text = Say(static_cast<Text>(i));
		g_where                = text;
		CHECK(!text.empty() && text.size() <= 18);
		const bool three = static_cast<Text>(i) == Text::WaitAMinute || static_cast<Text>(i) == Text::AddToSteam || static_cast<Text>(i) == Text::UpdateInSteam || static_cast<Text>(i) == Text::MuteBehind || static_cast<Text>(i) == Text::SwapButtons || static_cast<Text>(i) == Text::PadsBehind ||
		                   static_cast<Text>(i) == Text::InVr || static_cast<Text>(i) == Text::OnScreen || static_cast<Text>(i) == Text::RunningInVr || static_cast<Text>(i) == Text::InTheHeadset;
		CHECK(std::count(text.begin(), text.end(), ' ') <= (three ? 2 : 1)); // a word or two; "Wait" alone is also an answer
		CHECK((" " + text).find(" box") == std::string::npos && (" " + text).find(" Box") == std::string::npos); // a "system", everywhere
	}
	// PRIVACY.md calls the settings by their names.
	g_where = "PRIVACY.md";
	std::ifstream     in(PRIVACY_FILE, std::ios::binary);
	const std::string privacy(std::istreambuf_iterator<char>(in), {});
	size_t            names = 0;
	for (size_t i = 0; (i = privacy.find("Settings, **", i)) != std::string::npos; names++) {
		i += 12;
		const std::string name = privacy.substr(i, privacy.find("**", i) - i);
		CHECK(name == Say(Text::UpdateCheck) || name == Say(Text::EyeTracking));
	}
	CHECK(names == 2);
	const std::vector<const char*> some = {"", nullptr, "Bibliothek"};
	SetTexts(some);
	CHECK(std::string(Say(Text::Systems)) == "Systems" && std::string(Say(Text::Library)) == "Bibliothek" && std::string(Say(Text::Settings)) == "Settings");
	SetTexts({});
	CHECK(std::string(Say(static_cast<Text>(250))).empty());
}

std::array<float, 4> Turn(float x, float y, float z, float degrees) {
	const float half = degrees * 3.14159265f / 360;
	return {x * std::sin(half), y * std::sin(half), z * std::sin(half), std::cos(half)};
}

void TheRay() {
	g_where = "ray";
	Plane plane;
	plane.centre.position = {0, 1.5f, -2};
	plane.width           = 1.6f;
	plane.height          = 1;
	Pose aim;
	aim.position = {0, 1.5f, 0};
	float x      = 0;
	float y      = 0;
	CHECK(RayOnPlane(aim, plane, x, y) && Near(x, 0.5f) && Near(y, 0.5f));
	aim.position = {-0.8f, 2, 0};
	CHECK(RayOnPlane(aim, plane, x, y) && Near(x, 0) && Near(y, 0));
	aim.position    = {0, 1.5f, 0};
	aim.orientation = Turn(0, 1, 0, -10); // to the right
	CHECK(RayOnPlane(aim, plane, x, y) && Near(x, 0.5f + 2 * std::tan(10 * 3.14159265f / 180) / 1.6f) && Near(y, 0.5f));
	aim.orientation = Turn(1, 0, 0, 10); // up
	CHECK(RayOnPlane(aim, plane, x, y) && Near(x, 0.5f) && Near(y, 0.5f - 2 * std::tan(10 * 3.14159265f / 180)));
	aim.orientation = Turn(0, 1, 0, 180);
	CHECK(!RayOnPlane(aim, plane, x, y)); // away
	aim.orientation = Turn(0, 1, 0, 90);
	CHECK(!RayOnPlane(aim, plane, x, y)); // along it
	aim.position = {0, 1.5f, -4};
	aim.orientation = Turn(0, 1, 0, 180);
	CHECK(!RayOnPlane(aim, plane, x, y)); // at its back
	// A plane at the player's left, turned to them, and one that is turned about its own middle.
	plane.centre.position    = {-2, 1, 0};
	plane.centre.orientation = Turn(0, 1, 0, 90);
	aim.position             = {0, 1.25f, -0.4f};
	aim.orientation          = Turn(0, 1, 0, 90);
	CHECK(RayOnPlane(aim, plane, x, y) && Near(x, 0.75f) && Near(y, 0.25f));
	plane.centre.position    = {0, 0, -1};
	plane.centre.orientation = Turn(0, 0, 1, 90);
	aim.position             = {0, 0.4f, 0};
	aim.orientation          = {0, 0, 0, 1};
	CHECK(RayOnPlane(aim, plane, x, y) && Near(x, 0.75f) && Near(y, 0.5f));
	const float nan = std::numeric_limits<float>::quiet_NaN();
	aim.position[1] = nan;
	CHECK(!RayOnPlane(aim, plane, x, y));
	aim.position[1] = 0;
	plane.width     = 0;
	CHECK(!RayOnPlane(aim, plane, x, y));

	g_where         = "two hands";
	plane           = {};
	plane.width     = 1.6f;
	plane.height    = 1;
	std::array<Hand, 2> hands;
	for (auto& h: hands) {
		h.there           = true;
		h.aim.position[2] = 1;
	}
	hands[0].aim.position[0] = -0.4f;
	hands[1].aim.position[0] = 0.4f;
	RayPointer             pointer;
	std::vector<PageEvent> out;
	const auto             take = [&]() {
		out.clear();
		pointer.Take(hands, plane, out);
	};
	take();
	CHECK(out.size() == 1 && out[0].kind == Kind::Point && !out[0].dot && Near(out[0].x, 0.75f));
	hands[0].trigger = true;
	take();
	CHECK(out.size() == 1 && out[0].kind == Kind::Point && Near(out[0].x, 0.25f)); // the left has it now, and that is all
	hands[0].trigger = false;
	take();
	hands[0].trigger = true;
	take();
	CHECK(out.size() == 1 && out[0].kind == Kind::PointerPress && Near(out[0].x, 0.25f));
	take();
	CHECK(out.size() == 1 && out[0].kind == Kind::Point && Near(out[0].x, 0.25f)); // and one press is one
	hands[0].there = false; // both are lost for a moment, and found again with the trigger and the button held
	hands[1].there = false;
	hands[0].trigger = false;
	take();
	CHECK(out.size() == 1 && out[0].kind == Kind::PointerGone);
	hands[0].there   = true;
	hands[0].trigger = true;
	hands[0].back    = true;
	hands[1].there   = true;
	take();
	CHECK(out.size() == 1 && out[0].kind == Kind::Point);
	hands[0].back = false;
	hands[0].trigger         = false;
	hands[1].aim.position[0] = 5;
	hands[1].trigger         = true;
	take();
	CHECK(pointer.Pointing() == 0); // a press past the page takes nothing over
	hands[1].trigger = false;
	hands[0].stick   = 1;
	take();
	CHECK(out.size() == 2 && out[1].kind == Kind::ScrollSpeed && out[1].y < 0);
	hands[0].stick = 0;
	hands[1].back  = true;
	take();
	CHECK(out.size() == 3 && out[1].kind == Kind::ScrollSpeed && out[1].y == 0 && out[2].kind == Kind::Back);
	hands[0].there = false; // laid down: the other one goes on
	take();
	CHECK(pointer.Pointing() == 1 && out.size() == 1 && out[0].kind == Kind::PointerGone);
	take();
	CHECK(out.empty());

	g_where = "a whole way with a ray";
	Player p(By::Pointer, [](MadeUpData& d) { d.Boxes(); });
	hands[1]                 = {};
	hands[1].there           = true;
	hands[1].aim.position[2] = 1;
	const auto press_on = [&](const Element* e) {
		CHECK(e != nullptr);
		const Rect  r      = p.pages->Shown(*e);
		const float height = 800 / p.pages->Scale();
		hands[1].aim.position[0] = (r.CentreX() / 1280 - 0.5f) * plane.width;
		hands[1].aim.position[1] = (0.5f - r.CentreY() / height) * plane.height;
		for (const bool down: {false, true, false}) {
			hands[1].trigger = down;
			take();
			for (const auto& e2: out) {
				p.pages->Take(e2);
			}
			p.Settle();
		}
	};
	press_on(p.Find(p.FindId("cabin")->key, true));
	CHECK(p.pages->Asked() == Question::Unpair);
	press_on(p.Find(Act::Answer, 1));
	CHECK(p.data.wishes.back() == "unpair cabin" && p.FindId("cabin") == nullptr);
	press_on(p.Find(Act::PickBox));
	CHECK(p.pages->Asked() == Question::Connecting);
	p.data.Go();
	p.Settle();
	press_on(p.Find(Act::PickTitle));
	CHECK(p.data.state.step == TitleStep::Starting);
}

// The same over the running title: from the panel there and back, and what is set there is set at once.
void PictureOverTitle() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		for (const auto [width, height]: {std::pair {1280, 800}, {1920, 1080}, {1024, 768}, {800, 1280}}) {
			g_where = std::string("picture over the title, ") + NameOf(way) + " at " + std::to_string(width);
			Player p(way, [](MadeUpData& d) { d.Connected(3); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.screen_hdr = true; d.state.figures.even_fits = false; }, width, height);
			p.Press(p.Find(Act::GoTo, static_cast<int>(Page::PicturePanel)));
			CHECK(p.Find(Act::Change, SETTING_PACING)->note == "Now Automatic" && p.pages->Cut().empty()); // the longest that stands there
			p.data.state.settings.pacing = FramePacing::Off;
			p.Settle();
			CHECK(p.Find(Act::Change, SETTING_PACING)->note == "Even: slow screen" && p.pages->Cut().empty());
			p.data.state.settings.pacing   = FramePacing::Off;
			p.data.state.figures.even_fits = true;
			p.Send(Kind::Back);
			p.Settle();
			CHECK(p.pages->Where() == Page::Panel);
			p.Press(p.Find(Act::GoTo, static_cast<int>(Page::PicturePanel)));
			CHECK(p.pages->Where() == Page::PicturePanel && p.data.state.show == Show::Panel && p.pages->Cut().empty());
			const auto panel = std::ranges::find(p.pages->Elements(), Look::Panel, &Element::look)->rect;
			for (const int which: {SETTING_FRAME_RATE, SETTING_PACING, SETTING_BITRATE, SETTING_HDR, SETTING_FULL_COLOUR, SETTING_BRIGHTNESS, SETTING_TONE}) {
				const auto* e = p.Find(Act::Change, which);
				CHECK(e != nullptr && e->rect.Bottom() < panel.Bottom() - 40 && panel.Bottom() < static_cast<float>(height) / p.pages->Scale()); // the line of help is under them
				CHECK(e != nullptr && p.pages->Shown(*e).x >= 0 && p.pages->Shown(*e).Bottom() <= static_cast<float>(height) / p.pages->Scale());
				p.Press(e);
			}
			const auto& set = p.data.state.settings;
			CHECK(set.frame_rate == 30 && set.pacing == FramePacing::Automatic && set.most_mbit == 50 && set.mbit_chosen && !set.hdr && !set.full_colour && set.brightness == 1 && set.tone == ToneStyle::Highlights);
			p.Send(Kind::Back);
			p.Settle();
			CHECK(p.pages->Where() == Page::Panel && p.data.state.show == Show::Panel);
			p.Send(Kind::Back);
			p.Settle();
			CHECK(p.data.state.show == Show::Nothing);
		}
	}
}

// SDR is said to one whose screen has HDR and who has not switched it off; to all others it is nothing new.
void WhatThePictureIs() {
	Player     p(By::Pad, [](MadeUpData& d) { d.Connected(3); d.Run(TitleStep::Running); d.state.show = Show::Panel; d.state.figures.shown = {1920, 1080}; d.state.settings.full_colour = false; });
	auto&      s  = p.data.state;
	const auto is = [&](bool screen, bool wanted, bool hdr) {
		s.screen_hdr = screen, s.settings.hdr = wanted, s.figures.hdr = hdr;
		p.Settle();
		return p.Says("1920x1080 SDR") ? 1 : p.Says("1920x1080 HDR") ? 2 : p.Says("1920x1080") ? 0 : -1;
	};
	CHECK(is(true, true, false) == 1 && is(true, true, true) == 2 && is(true, false, false) == 0 && is(false, true, false) == 0);
}

// The sign for a weak network: over the title when it is alone, within its picture, and nowhere else. It takes nothing from the title.
void SignOverTitle() {
	for (const auto [width, height]: {std::pair {1280, 800}, {1920, 1080}, {3840, 2160}, {800, 1280}, {640, 360}}) {
		for (const PictureSize shown: {PictureSize {1920, 1080}, PictureSize {1440, 1080}, PictureSize {2560, 1080}, PictureSize {}}) {
			g_where = "sign at " + std::to_string(width) + " over " + std::to_string(shown.width);
			Player p(By::Pad, [&](MadeUpData& d) { d.Connected(3); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.figures.shown = shown; }, width, height);
			const auto drawn = [&] {
				ImGui::SetCurrentContext(p.pages->Context());
				return ImGui::GetDrawData()->TotalVtxCount;
			};
			p.PassHint();
			CHECK(p.pages->Alone() && p.pages->Sign().w == 0 && drawn() == 0);
			p.data.state.weak_network = true;
			p.Settle();
			const Rect  sign  = p.pages->Sign();
			const float wide  = static_cast<float>(width) / p.pages->Scale();
			const float high  = static_cast<float>(height) / p.pages->Scale();
			const float shape = shown.width != 0 ? static_cast<float>(shown.width) / static_cast<float>(shown.height) : wide / high;
			const float w     = std::min(wide, high * shape);
			const float h     = std::min(high, wide / shape);
			CHECK(p.pages->Alone() && drawn() > 0 && p.pages->Cut().empty() && sign.w > 100 && sign.w < 220 && sign.h < 40);
			CHECK(sign.x >= (wide - w) / 2 && sign.Right() <= (wide + w) / 2 && sign.y >= (high - h) / 2 && sign.Bottom() <= (high + h) / 2);
			CHECK((wide + w) / 2 - sign.Right() < 20 && sign.y - (high - h) / 2 < 20); // at the edge
			p.data.state.show = Show::Panel; // which says it itself
			p.Settle();
			CHECK(p.pages->Where() == Page::Panel && p.pages->Sign().w == 0);
			p.data.state.show = Show::Pages;
			p.Settle();
			CHECK(p.pages->Sign().w == 0);
			p.data.state.show = Show::Nothing;
			p.Settle();
			CHECK(p.pages->Sign().w > 0);
			// Worse: pictures come and none can be shown. That goes before it, in a headset too, and the panel does not say "Good".
			p.data.state.no_picture = p.data.state.headset = true;
			p.Settle();
			const float none = p.pages->Sign().w;
			CHECK(p.pages->Alone() && none > 0 && none < sign.w && p.pages->Cut().empty());
			p.data.state.weak_network = false;
			p.Settle();
			CHECK(p.pages->Sign().w == none);
			p.data.state.show = Show::Panel;
			p.Settle();
			CHECK(p.Says("No picture") && !p.Says("Good") && p.pages->Sign().w == 0);
			p.data.state.show       = Show::Nothing;
			p.data.state.no_picture = p.data.state.headset = false;
			p.Settle();
			p.PassHint(); // (it is said again where the title goes)
			CHECK(p.pages->Alone() && p.pages->Sign().w == 0 && drawn() == 0);
		}
	}
}

// A and B, X and Y swapped: the row, in a headset too, and the signs in the line of help say what then does it.
void SwappedSigns() {
	for (const auto look: {PadLook::Xbox, PadLook::PlayStation, PadLook::Steam, PadLook::Nintendo}) {
		g_where = "swapped, on the pad " + std::to_string(static_cast<int>(look));
		Player    p(By::Pad, [](MadeUpData& d) { d.Connected(1); });
		PageEvent of_it; // (it does nothing there)
		of_it.kind      = Kind::Digit;
		of_it.character = '1';
		of_it.pad       = look;
		p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
		const auto row = [&] { return p.Find(Act::Change, SETTING_SWAP); };
		CHECK(row() != nullptr && row()->value == "Off" && p.Says("Swap A/B, X/Y"));
		CHECK(p.Reach(row()->key));
		p.Send(of_it);
		const auto signs = [&] { // all of the line of help, whose words stay the same
			const auto            all  = p.Drawn();
			const size_t          from = all.size() * 74 / 80;
			return std::vector<uint32_t>(all.begin() + static_cast<std::ptrdiff_t>(from), all.end());
		};
		const auto before                  = signs();
		p.data.state.settings.swaps_buttons = true;
		p.Settle();
		CHECK(row()->value == "On" && (signs() == before) == (look == PadLook::Nintendo)); // (what presses there is "A" either way)
		p.data.state.headset = true;
		p.Settle();
		CHECK(row() != nullptr && row()->enabled);
		p.Press(row());
		CHECK(!p.data.state.settings.swaps_buttons);
	}
}

void SettingsValues() {
	g_where = "settings";
	CHECK(NextSize({0, 0}, -1) == PICTURE_SIZES.back() && NextSize(PICTURE_SIZES.back(), 1) == PICTURE_SIZES[0]);
	CHECK(NextSize({123, 45}, 1) == PICTURE_SIZES[0]);
	CHECK(SmallerThan({0, 0}) == PICTURE_SIZES[1] && SmallerThan({3840, 2160}) == PICTURE_SIZES[3] && SmallerThan({1280, 800}) == PICTURE_SIZES[1]);
	CHECK(SmallerThan({640, 400}) == (PictureSize {640, 400}));
	// Whether the title may know where the player looks: only in a headset that knows it.
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		Player p(way, [](MadeUpData& d) { d.Connected(1); });
		p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
		CHECK(p.Find(Act::Change, SETTING_EYES) == nullptr);
		p.data.state.headset = p.data.state.follows_eyes = true;
		p.Settle();
		CHECK(p.Says("Eye tracking") && p.Says("On"));
		p.Press(p.Find(Act::Change, SETTING_EYES));
		CHECK(!p.data.state.settings.eyes && p.Says("Off"));
		// HDR: grey as long as the screen has none, and then nothing changes it.
		CHECK(!p.Find(Act::Change, SETTING_HDR)->enabled && p.Find(Act::Change, SETTING_HDR)->value == "Automatic");
		p.Press(p.Find(Act::Change, SETTING_HDR)->key);
		CHECK(p.data.state.settings.hdr);
		p.data.state.screen_hdr = true;
		p.Settle();
		CHECK(p.Find(Act::Change, SETTING_HDR)->enabled);
		p.Press(p.Find(Act::Change, SETTING_HDR));
		CHECK(!p.data.state.settings.hdr && p.Find(Act::Change, SETTING_HDR)->value == "Off");
		p.Press(p.Find(Act::Change, SETTING_HDR));
		CHECK(p.data.state.settings.hdr);
		// Full colour: on at first, and what runs is said when it is not what was set. In a headset there is no such row.
		CHECK(p.Find(Act::Change, SETTING_FULL_COLOUR) == nullptr);
		p.data.state.headset = p.data.state.follows_eyes = false;
		p.data.state.figures.shown = {1920, 1080};
		p.Settle();
		const auto full = [&] { return p.Find(Act::Change, SETTING_FULL_COLOUR); };
		CHECK(full() != nullptr && full()->value == "On" && p.Says("Full colour"));
		CHECK(p.data.state.settings.full_colour && full()->value == "On" && full()->note == "Now 4:2:0" && full()->warns);
		p.data.state.figures.full_colour = true;
		p.Settle();
		CHECK(full()->value == "On" && full()->note.empty());
		p.Press(full());
		CHECK(!p.data.state.settings.full_colour && full()->note.empty());
		// Frame pacing: Even at first. Even is left out, and that is said before anybody looks for it, where the screen has too few refreshes; one that was set elsewhere stays, and what runs is said.
		const auto pacing = [&] { return p.Find(Act::Change, SETTING_PACING); };
		CHECK(pacing() != nullptr && p.Says("Frame pacing") && pacing()->value == "Even" && !p.data.state.settings.pacing_chosen && pacing()->note.empty() && pacing()->enabled);
		for (const char* const next: {"Off", "Automatic", "Even", "Off", "Automatic"}) {
			p.Press(pacing());
			CHECK(pacing()->value == next && pacing()->note.empty() && p.data.state.settings.pacing_chosen);
		}
		p.data.state.figures.even_fits = false;
		p.Settle();
		CHECK(pacing()->note == "Even: slow screen" && !pacing()->warns && pacing()->enabled);
		p.Press(pacing());
		CHECK(pacing()->value == "Off" && pacing()->note == "Even: slow screen");
		p.Press(pacing());
		CHECK(pacing()->value == "Automatic");
		p.ChangeBack(pacing()->key);
		p.ChangeBack(pacing()->key);
		CHECK(pacing()->value == "Automatic");
		p.data.state.settings.pacing = FramePacing::Even;
		p.Settle();
		CHECK(pacing()->value == "Even" && pacing()->note == "Now Automatic" && pacing()->warns && pacing()->enabled);
		p.Press(pacing());
		CHECK(pacing()->value == "Off");
		// Nothing to choose with a system that does not say when its pictures are due, and the row says so before anybody chooses.
		p.data.state.figures.says_due = false;
		p.Settle();
		CHECK(!pacing()->enabled && pacing()->value == "Off" && pacing()->note == "No times");
		p.data.state.settings.pacing = FramePacing::Even; // as it is at first
		p.Settle();
		CHECK(!pacing()->enabled && pacing()->value == "Even" && pacing()->note == "No times" && !pacing()->warns);
		p.data.state.settings.pacing = FramePacing::Off;
		p.data.state.figures.says_due = true;
		p.Settle();
		CHECK(pacing()->enabled && pacing()->note == "Even: slow screen");
		p.data.state.figures.says_due = false;
		p.data.state.settings.pacing  = FramePacing::Automatic;
		p.Settle();
		CHECK(!pacing()->enabled && pacing()->value == "Automatic" && pacing()->note == "No times");
		// What was said at the start is not the setting: then what runs stands beside it.
		p.data.state.figures     = {};
		p.data.state.pacing_said = FramePacing::Off;
		p.Settle();
		CHECK(pacing()->enabled && pacing()->value == "Automatic" && pacing()->note == "Now Off" && pacing()->warns);
		p.data.state.pacing_said       = FramePacing::Even;
		p.data.state.figures.even_fits = false;
		p.Settle();
		CHECK(pacing()->note == "Even: slow screen" && !pacing()->warns); // Automatic runs, as it was set
		p.data.state.pacing_said.reset();
		p.data.state.pacing_compares = true;
		p.Settle();
		CHECK(pacing()->note == "Comparing" && pacing()->warns);
		p.data.state.pacing_compares = false;
		p.data.state.figures = {};
		p.data.state.headset = p.data.state.follows_eyes = true;
		p.Settle();
		CHECK(pacing() == nullptr);
		// The frame rate: what the screen can show, round and round, both ways. In a headset there is no such row.
		CHECK(p.Find(Act::Change, SETTING_FRAME_RATE) == nullptr && !p.Says("Frame rate"));
		p.data.state.headset = p.data.state.follows_eyes = false;
		struct Rates {
			uint32_t                 screen;
			std::vector<const char*> all; // after Automatic
		};
		for (const Rates& r: {Rates {60000, {"30/s", "40/s", "60/s"}}, Rates {59940, {"30/s", "40/s", "60/s"}}, Rates {50000, {"30/s", "40/s"}}, Rates {90000, {"30/s", "40/s", "60/s", "90/s"}},
		                      Rates {119880, {"30/s", "40/s", "60/s", "90/s", "120/s"}}, Rates {120000, {"30/s", "40/s", "60/s", "90/s", "120/s"}},
		                      Rates {144000, {"30/s", "40/s", "60/s", "90/s", "120/s"}}, Rates {280000, {"30/s", "40/s", "60/s", "90/s", "120/s"}}}) {
			p.data.state.screen_rate = r.screen;
			p.Settle();
			const auto row = [&] { return p.Find(Act::Change, SETTING_FRAME_RATE); };
			CHECK(row() != nullptr && row()->enabled && row()->value == "Automatic" && row()->note.empty());
			for (const char* next: r.all) {
				p.Press(row());
				CHECK(row()->value == next && row()->note.empty());
			}
			p.Press(row());
			CHECK(row()->value == "Automatic" && p.data.state.settings.frame_rate == 0);
			p.ChangeBack(row()->key);
			CHECK(row()->value == r.all.back());
			p.Press(row());
		}
		// The window goes to a screen that shows fewer: what was set stays, and what counts is said.
		p.data.state.settings.frame_rate = 120;
		p.data.state.screen_rate         = 59940;
		p.Settle();
		CHECK(p.Find(Act::Change, SETTING_FRAME_RATE)->value == "120/s" && p.Find(Act::Change, SETTING_FRAME_RATE)->note == "Now 60/s");
		p.ChangeBack(p.Find(Act::Change, SETTING_FRAME_RATE)->key);
		CHECK(p.data.state.settings.frame_rate == 60 && p.Find(Act::Change, SETTING_FRAME_RATE)->note.empty());
		// The system's own screen is heard there as well, whatever was set: grey, and it says so.
		const auto sound = [&] { return p.Find(Act::Change, SETTING_SOUND); };
		CHECK(sound()->enabled && sound()->value == "Here" && sound()->note.empty());
		p.data.state.plays_on = true;
		p.Settle();
		CHECK(!sound()->enabled && sound()->value == "Here" && sound()->note == "Now Both");
		p.Press(sound()->key);
		CHECK(p.data.state.settings.sound == SoundAt::Here);
		p.data.state.plays_on = false;
		p.Settle();
		CHECK(sound()->enabled && sound()->note.empty());
		CHECK(!p.data.state.settings.fullscreen_chosen);
		// On or off, and not there in a headset: how the window opens, and what is heard while it is not in front, and the sign.
		for (const auto& [which, name]: {std::pair {SETTING_FULLSCREEN, "Full screen"}, {SETTING_MUTE_BEHIND, "Mute in background"}, {SETTING_PADS_BEHIND, "Pads in background"}, {SETTING_WARNS, "Connection warning"}}) {
			const auto value = [&, which = which] { return p.Find(Act::Change, which)->value; };
			const auto first = value();
			CHECK(p.Says(name) && p.Find(Act::Change, which)->enabled);
			p.Press(p.Find(Act::Change, which));
			CHECK(value() != first && (value() == "On" || value() == "Off"));
			p.ChangeBack(p.Find(Act::Change, which)->key);
			CHECK(value() == first);
			p.data.state.headset = true;
			p.Settle();
			CHECK(p.Find(Act::Change, which) == nullptr && !p.Says(name));
			p.data.state.headset = false;
			p.Settle();
		}
		CHECK(p.data.state.settings.fullscreen_chosen);
		CHECK(!p.data.state.settings.fullscreen && !p.data.state.settings.mute_behind && !p.data.state.settings.pads_behind && p.data.state.settings.warns);
		p.Press(p.Find(Act::Change, SETTING_FULLSCREEN));
		CHECK(p.data.state.settings.fullscreen && !p.data.state.settings.mute_behind);
		// The window is another way than was set, by F11 or a word at the start: the row says how it is, and one press makes it the other.
		p.data.state.fullscreen = false;
		p.Settle();
		CHECK(p.Find(Act::Change, SETTING_FULLSCREEN)->value == "Off" && p.data.state.settings.fullscreen);
		const uint32_t presses = p.data.state.settings.fullscreen_presses;
		p.Press(p.Find(Act::Change, SETTING_FULLSCREEN));
		CHECK(p.data.state.settings.fullscreen && p.data.state.settings.fullscreen_presses == presses + 1);
		p.data.state.fullscreen.reset();
		p.Settle();
		p.Press(p.Find(Act::Change, SETTING_MUTE_BEHIND));
		CHECK(p.data.state.settings.fullscreen && p.data.state.settings.mute_behind && p.data.state.settings.warns);
		p.Press(p.Find(Act::Change, SETTING_WARNS));
		CHECK(p.data.state.settings.fullscreen && p.data.state.settings.mute_behind && !p.data.state.settings.warns);
		// The most that the pictures may take: round and round.
		for (const char* next: {"50 Mbit/s", "100 Mbit/s", "200 Mbit/s", "300 Mbit/s", "400 Mbit/s", "600 Mbit/s", "800 Mbit/s", "Automatic", "50 Mbit/s"}) {
			p.Press(p.Find(Act::Change, SETTING_BITRATE));
			CHECK(p.Find(Act::Change, SETTING_BITRATE)->value == next);
		}
		CHECK(p.data.state.settings.most_mbit == 50);
		// Brightness: a line with two ends.
		CHECK(p.Find(Act::Change, SETTING_BRIGHTNESS)->steps == BRIGHTNESS_STEPS && p.Find(Act::Change, SETTING_BRIGHTNESS)->step == 0);
		const uint64_t bright = p.Find(Act::Change, SETTING_BRIGHTNESS)->key;
		for (int i = 0; i < BRIGHTNESS_STEPS + 2; i++) {
			p.Press(bright);
		}
		CHECK(p.data.state.settings.brightness == BRIGHTNESS_STEPS && p.Find(Act::Change, SETTING_BRIGHTNESS)->step == BRIGHTNESS_STEPS);
		for (int i = 0; i < 2 * BRIGHTNESS_STEPS + 2; i++) {
			p.ChangeBack(bright);
		}
		CHECK(p.data.state.settings.brightness == -BRIGHTNESS_STEPS && p.Find(Act::Change, SETTING_BRIGHTNESS)->value == "-5");
		for (const char* next: {"Highlights", "Contrast", "Natural"}) {
			p.Press(p.Find(Act::Change, SETTING_TONE));
			CHECK(p.Find(Act::Change, SETTING_TONE)->value == next);
		}
		// A headset without HDR: grey, and the row says why. One that has it says nothing.
		p.data.state.headset    = true;
		p.data.state.screen_hdr = false;
		p.Settle();
		CHECK(!p.Find(Act::Change, SETTING_HDR)->enabled && p.Find(Act::Change, SETTING_HDR)->note == "SDR headset");
		p.data.state.figures.hdr_refused = true;
		p.Settle();
		CHECK(!p.Find(Act::Change, SETTING_HDR)->enabled && p.Find(Act::Change, SETTING_HDR)->note == "Headset refuses");
		p.data.state.figures.hdr_refused = false;
		p.data.state.screen_hdr = true;
		p.Settle();
		CHECK(p.Find(Act::Change, SETTING_HDR)->enabled && p.Find(Act::Change, SETTING_HDR)->note.empty());
		p.data.state.headset = false;
		p.Settle();
		// Nothing is made SDR now: grey, and nothing changes. The bitrate stays.
		p.data.state.makes_sdr = false;
		p.Settle();
		CHECK(!p.Find(Act::Change, SETTING_BRIGHTNESS)->enabled && !p.Find(Act::Change, SETTING_TONE)->enabled && p.Find(Act::Change, SETTING_BITRATE)->enabled);
		p.Press(p.Find(Act::Change, SETTING_TONE)->key);
		CHECK(p.data.state.settings.tone == ToneStyle::Natural);
		// But a VR title in a headset is made brighter there: that row counts, and tone mapping does not.
		p.data.state.brightens_here = true;
		p.Settle();
		CHECK(p.Find(Act::Change, SETTING_BRIGHTNESS)->enabled && !p.Find(Act::Change, SETTING_TONE)->enabled);
		// It has its own value: 0 at first, whatever the other is.
		CHECK(p.data.state.settings.brightness == -BRIGHTNESS_STEPS && p.Find(Act::Change, SETTING_BRIGHTNESS)->value == "0" && p.Find(Act::Change, SETTING_BRIGHTNESS)->step == 0);
		p.Press(bright);
		CHECK(p.data.state.settings.vr_brightness == 1 && p.data.state.settings.brightness == -BRIGHTNESS_STEPS && p.Find(Act::Change, SETTING_BRIGHTNESS)->value == "+1");
		p.data.state.brightens_here = false;
		p.data.state.whitens_here   = true; // nor for what is made SDR here
		p.Settle();
		CHECK(p.Find(Act::Change, SETTING_BRIGHTNESS)->enabled && !p.Find(Act::Change, SETTING_TONE)->enabled && p.Find(Act::Change, SETTING_BRIGHTNESS)->value == "-5");
		p.data.state.whitens_here = false;
		p.data.state.makes_sdr = true;
		p.Settle();
		// Steam's library: no row where there is none, and grey where nothing is to be done.
		CHECK(p.Find(Act::AddToSteam) == nullptr);
		struct Row {
			SteamEntry  entry;
			SteamStep   step;
			const char* name;
			const char* note;
			bool        enabled;
		};
		for (const auto& row: {Row {SteamEntry::NoSteam, SteamStep::None, "No Steam", "", false}, {SteamEntry::Missing, SteamStep::None, "Add to Steam", "", true},
		                       {SteamEntry::Moved, SteamStep::None, "Update in Steam", "", true}, {SteamEntry::There, SteamStep::None, "In Steam", "", false},
		                       {SteamEntry::Missing, SteamStep::CloseFirst, "Add to Steam", "Close Steam", true}, {SteamEntry::Missing, SteamStep::Asked, "Add to Steam", "Steam asked", false},
		                       {SteamEntry::Moved, SteamStep::Failed, "Update in Steam", "Not written", true}}) {
			p.data.state.steam      = row.entry;
			p.data.state.steam_step = row.step;
			p.Settle();
			CHECK(p.Find(Act::AddToSteam)->text == row.name && p.Find(Act::AddToSteam)->note == row.note && p.Find(Act::AddToSteam)->enabled == row.enabled);
			const auto wished = std::ranges::count(p.data.wishes, "steam");
			p.Press(p.Find(Act::AddToSteam)->key);
			CHECK(std::ranges::count(p.data.wishes, "steam") == wished + (row.enabled ? 1 : 0));
		}
		// Where the report is, and a new one.
		p.data.state.report.clear();
		p.Settle();
		CHECK(p.Find(Act::MakeReport) == nullptr);
		p.data.state.report = "~/report.txt";
		p.Settle();
		CHECK(p.Says("Report") && p.Find(Act::MakeReport)->note == "~/report.txt");
		p.Press(p.Find(Act::MakeReport));
		CHECK(!p.data.wishes.empty() && p.data.wishes.back() == "report");
		p.data.state.reporting = true;
		p.Settle();
		CHECK(p.Find(Act::MakeReport)->note == "Checking" && !p.Find(Act::MakeReport)->enabled);
	}
}

// ---- Faults that were there once

const std::vector<std::pair<int, int>> SIZES = {{1280, 800}, {1920, 1080}, {3840, 2160}, {1920, 1200}, {1024, 768}, {800, 1280}, {3440, 1440}};

// Which version of the app it is: the last line of the settings, under all rows. It is seen whole once the last row has the focus or the page was turned to its end; nothing can
// be done with it, and without it every row lies where it lies with it.
void TheVersionAtTheEnd() {
	auto sizes = SIZES;
	sizes.emplace_back(640, 480);
	for (const auto [width, height]: sizes) {
		for (const By by: {By::Pad, By::Keys, By::Pointer}) {
			for (const bool headset: {false, true}) {
				g_where        = std::string(NameOf(by)) + ", " + std::to_string(width) + "x" + std::to_string(height) + (headset ? ", headset" : "");
				const auto page = [&](const char* version, const std::function<void(Player&)>& look) {
					Player p(by, [&](MadeUpData& d) {
						d.Connected(5);
						d.state.version = version;
						d.state.headset = headset;
						d.state.steam   = headset ? SteamEntry::NotHere : SteamEntry::There;
					}, width, height);
					p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
					look(p);
				};
				std::vector<std::pair<uint64_t, Rect>> rows;
				page("", [&](Player& p) {
					CHECK(!p.Says("KytyLink 1.2.3") && !p.Says("KytyLink "));
					for (const auto& e: p.pages->Elements()) {
						if (e.key != 0) rows.emplace_back(e.key, e.rect);
					}
				});
				page("1.2.3", [&](Player& p) {
					size_t         at   = 0;
					const Element* line = nullptr;
					for (const auto& e: p.pages->Elements()) {
						if (e.key != 0) {
							CHECK(at < rows.size() && rows[at].first == e.key && Near(rows[at].second.x, e.rect.x) && Near(rows[at].second.y, e.rect.y) && Near(rows[at].second.Bottom(), e.rect.Bottom()));
							at++;
						} else if (e.text == "KytyLink 1.2.3") {
							CHECK(line == nullptr);
							line = &e;
						}
					}
					CHECK(at == rows.size() && line != nullptr && line->act == Act::None && line->look == Look::Note && line->scrolls);
					for (const auto& e: p.pages->Elements()) {
						CHECK(!e.scrolls || &e == line || e.rect.Bottom() <= line->rect.y);
					}
					if (by == By::Pointer) {
						PageEvent e;
						e.kind = Kind::Scroll;
						e.y    = -1;
						for (int i = 0; i < 60; i++) p.Send(e);
						e.y = 1;
						for (int i = 0; i < 60; i++) p.Send(e);
					} else {
						CHECK(p.Reach(p.Find(Act::Quit)->key));
					}
					const auto  all  = p.pages->Elements();
					const auto  last = std::ranges::find(all, "KytyLink 1.2.3", &Element::text);
					const auto  quit = std::ranges::find(all, Act::Quit, &Element::act);
					const auto& view = p.pages->View();
					CHECK(last != all.end() && p.pages->Shown(*last).y >= view.y && p.pages->Shown(*last).Bottom() <= view.Bottom());
					CHECK(p.pages->Shown(*quit).y >= view.y && p.pages->Shown(*quit).Bottom() <= view.Bottom());
				});
			}
		}
	}
}

// What the settings say of a newer version, with each way to work them and on each screen.
void ANewerVersion() {
	struct Case {
		UpdateState state;
		const char* says;
		const char* button; // nullptr: none
		bool        enabled;
	};
	const auto at = [](UpdateStep step, UpdateFault fault = UpdateFault::None, int percent = 0, bool installs = true, bool may = true) { return UpdateState {step, fault, percent, "10.20.30", installs, may}; };
	const Case CASES[] = {
		{at(UpdateStep::Offered), "New 10.20.30", "Update", true},
		{at(UpdateStep::Offered, UpdateFault::None, 0, false), "New 10.20.30", nullptr, false},
		{at(UpdateStep::Offered, UpdateFault::None, 0, false, false), "New 10.20.30", nullptr, false},
		{at(UpdateStep::Offered, UpdateFault::None, 0, true, false), "Disconnect first", "Update", false},
		{at(UpdateStep::Downloading, UpdateFault::None, 100), "Downloading 100%", "Update", false},
		{at(UpdateStep::Installing), "Installing", "Update", false},
		{at(UpdateStep::Ready), "Ready", "Restart", true},
		{at(UpdateStep::Ready, UpdateFault::None, 0, true, false), "Disconnect first", "Restart", false},
		{at(UpdateStep::Failed, UpdateFault::NoConnection), "No connection", "Update", true},
		{at(UpdateStep::Failed, UpdateFault::NotThere), "Not found", "Update", true},
		{at(UpdateStep::Failed, UpdateFault::WrongFile), "Wrong file", "Update", true},
		{at(UpdateStep::Failed, UpdateFault::DiskFull), "Disk full", "Update", true},
		{at(UpdateStep::Failed, UpdateFault::NotWritable), "Not writable", "Update", true},
		{at(UpdateStep::Failed, UpdateFault::Busy), "Busy", "Update", true},
		{at(UpdateStep::Failed, UpdateFault::NotInstalled), "Not installed", "Update", true},
	};
	auto sizes = SIZES;
	sizes.emplace_back(640, 480);
	for (const auto [width, height]: sizes) {
		for (const By by: {By::Pad, By::Keys, By::Pointer}) {
			for (const bool headset: {false, true}) {
				g_where = std::string(NameOf(by)) + ", " + std::to_string(width) + "x" + std::to_string(height) + (headset ? ", headset" : "");
				Player p(by, [&](MadeUpData& d) {
					d.Connected(5);
					d.state.version = "10.10.10";
					d.state.headset = headset;
				}, width, height);
				p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
				// A build without the owner's keys, or a system without a way out: nothing of it.
				CHECK(p.Find(Act::Change, SETTING_UPDATES) == nullptr && p.Find(Act::Update) == nullptr);
				p.data.state.update.step = UpdateStep::None;
				p.Settle();
				CHECK(p.Find(Act::Change, SETTING_UPDATES) != nullptr && p.Find(Act::Change, SETTING_UPDATES)->value == "On" && p.Says("Update check") && p.Find(Act::Update) == nullptr);
				p.Press(p.Find(Act::Change, SETTING_UPDATES)->key);
				CHECK(!p.data.state.settings.looks_for_updates && p.Find(Act::Change, SETTING_UPDATES)->value == "Off");
				p.Press(p.Find(Act::Change, SETTING_UPDATES)->key);
				CHECK(p.data.state.settings.looks_for_updates);
				for (const auto& c: CASES) {
					g_where                += std::string(", ") + c.says;
					p.data.state.update    = c.state;
					p.Settle();
					const Element* button = p.Find(Act::Update);
					CHECK(p.Says(c.says) && p.Says("KytyLink 10.10.10") && (button != nullptr) == (c.button != nullptr));
					if (button == nullptr) {
						continue;
					}
					CHECK(button->text == c.button && button->enabled == c.enabled);
					// The version, the words and the button are beside each other and not over each other.
					const Element* version = nullptr;
					const Element* words   = nullptr;
					for (const auto& e: p.pages->Elements()) {
						version = e.text == "KytyLink 10.10.10" ? &e : version;
						words   = e.text == c.says && e.act == Act::None ? &e : words;
					}
					CHECK(version != nullptr && words != nullptr && version->rect.Right() <= words->rect.x && words->rect.Right() < button->rect.x && Near(version->rect.y, button->rect.y) && Near(words->rect.y, button->rect.y));
					CHECK(words != nullptr && words->warns == (c.state.step == UpdateStep::Failed));
					if (c.enabled) {
						const auto wished = std::ranges::count(p.data.wishes, "update");
						CHECK(p.Reach(button->key));
						p.Press(p.Find(Act::Update)->key);
						CHECK(std::ranges::count(p.data.wishes, "update") == wished + 1);
						const auto& view = p.pages->View();
						const auto  seen = p.pages->Shown(*p.Find(Act::Update));
						CHECK(by == By::Pointer || (seen.y >= view.y && seen.Bottom() <= view.Bottom())); // (a pointer turns the page no further than it has to)
					}
				}
			}
		}
	}
}

// From every place the running title can be got to again, and every place from there: with few titles, no tile lies under them.
void FewTitlesWhileOneRuns() {
	for (const By way: {By::Pad, By::Keys}) {
		for (const auto [width, height]: SIZES) {
			for (size_t titles = 1; titles <= 11; titles++) {
				for (const int kind: {0, 1, 2}) { // running, loading, watch only
					g_where = std::string(NameOf(way)) + ", " + std::to_string(titles) + " titles at " + std::to_string(width) + "x" + std::to_string(height) + ", " + std::to_string(kind);
					Player p(
						way,
						[&](MadeUpData& d) {
							d.Connected(titles);
							d.Run(kind == 1 ? TitleStep::Loading : TitleStep::Running);
							d.state.may_start = kind != 2;
						},
						width, height);
					const auto all = p.Focusable();
					CHECK(all.size() == 4 + 1 + titles - 1);
					const uint64_t card = p.Find(Act::PickRunning)->key;
					for (const uint64_t key: all) {
						CHECK(p.Reach(key));
						CHECK(p.Reach(card));
					}
				}
			}
		}
		// And with many: up from any of the first row, the left ones too, comes to the running title.
		g_where = "up from the first row";
		Player p(way, [](MadeUpData& d) { d.Connected(60); d.Run(TitleStep::Running); });
		const auto first = p.Find(Act::PickTitle)->rect.y;
		for (const auto& e: std::vector<Element>(p.pages->Elements())) {
			if (e.act == Act::PickTitle && e.rect.y == first) {
				CHECK(p.Reach(e.key));
				p.Move(Direction::Up);
				CHECK(p.Focused()->act == Act::PickRunning);
			}
		}
	}
}

void WatchOnlyEndsNothing() {
	g_where = "watch only";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::NoAnswer); d.state.may_start = false; });
	CHECK(p.pages->Asked() == Question::None);
	CHECK(!p.Find(Act::PickRunning)->enabled && p.Says("Watch only") && p.Says("No answer"));
	p.data.state.may_start = true;
	p.Settle();
	CHECK(p.pages->Asked() == Question::NoAnswer && p.Says("Harbour Lights"));
}

// Without a service nobody may start anything: it is not this device that may only watch. And a setting that would do nothing is grey.
void WithoutAService() {
	const auto without = [](MadeUpData& d) { d.state.may_start = d.state.has_service = d.state.sound_moves = false; d.state.title_seen = true; };
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		for (const bool runs: {false, true}) {
			g_where = std::string("without a service, ") + NameOf(way) + (runs ? ", running" : "");
			Player p(way, [&](MadeUpData& d) { d.Connected(1); runs ? d.Run(TitleStep::Running) : void(); without(d); });
			CHECK(!p.Says("Watch only") && (p.Find(Act::PickRunning) != nullptr) == runs);
			if (runs) { // there is nothing to choose
				p.Press(p.Find(Act::PickRunning));
				CHECK(p.data.wishes.size() == 1 && p.data.wishes[0] == "continue" && p.pages->Alone());
				p.data.state.show = Show::Pages;
				p.Settle();
			}
			p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
			const auto* sound = p.Find(Act::Change, SETTING_SOUND);
			CHECK(sound != nullptr && !sound->enabled && p.Find(Act::Change, SETTING_PICTURE)->enabled);
			const uint64_t key    = sound->key;
			const size_t   wishes = p.data.wishes.size();
			p.Press(key);
			p.ChangeBack(key);
			CHECK(p.data.state.settings.sound == SoundAt::Here && p.data.wishes.size() == wishes);
		}
		g_where = std::string("another key and no codes, ") + NameOf(way);
		Player q(way, [&](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::OtherKey; without(d); d.state.may_pair = false; });
		CHECK(q.Says("System changed", true) && !q.Says("Pair again", true) && q.Find(Act::Answer, 1) == nullptr && q.Focused()->text == "Back");
		q.Press(q.Find(Act::Answer, 0));
		CHECK(q.data.wishes.size() == 1 && q.data.wishes[0] == "dismiss" && q.pages->Where() == Page::Systems && q.data.state.systems.size() > 1);
	}
}

// What was meant for something that is gone starts nothing.
void ThePressThatComesLate() {
	const auto end = [](Player& p) {
		p.data.state.step = TitleStep::None;
		p.data.state.title.clear();
	};
	PageEvent press;
	press.kind = Kind::Press;
	for (const By way: {By::Pad, By::Keys}) {
		press.by = way;
		for (const bool asked: {false, true}) {
			g_where = std::string("the title ends, ") + NameOf(way) + (asked ? ", and is asked about" : "");
			Player p(way, [](MadeUpData& d) { d.Connected(15); d.state.step = TitleStep::Running; d.state.title = "MADE10006"; });
			asked ? p.Press(p.Find(Act::PickRunning)) : CHECK(p.Reach(p.Find(Act::PickRunning)->key));
			end(p);
			p.pages->Take(press);
			p.Frame();
			p.pages->Take(press);
			p.Frame();
			CHECK(p.data.wishes.empty() && p.pages->Asked() == Question::None);
			CHECK(p.Focused()->id == "MADE10006"); // and not on whichever lies there
			p.Frame(1'000'000);
			p.Send(Kind::Press);
			CHECK(p.data.wishes.size() == 1 && p.data.wishes[0] == "start MADE10006");
		}
	}
	g_where = "the title was never focused, and ends";
	Player d(By::Pad, [](MadeUpData& m) { m.Connected(15); m.state.step = TitleStep::Running; m.state.title = "MADE10006"; });
	end(d);
	d.pages->Take(press);
	d.Frame();
	CHECK(d.data.wishes.empty() && d.Focused()->id == "MADE10006");

	g_where = "a box is found as another button is pressed";
	Player f(By::Pad, [](MadeUpData&) {});
	CHECK(f.Focused()->act == Act::TypeAddress);
	f.data.Boxes();
	f.pages->Take(press);
	f.Frame();
	CHECK(f.data.wishes.empty() && f.pages->Where() == Page::Systems && f.Focused()->id == "living");

	g_where = "a title that was closed";
	Player c(By::Pad, [](MadeUpData& m) { m.Connected(15); m.state.step = TitleStep::Running; m.state.title = "MADE10006"; });
	c.AskClose();
	c.Press(c.Find(Act::Answer, 1));
	CHECK(c.data.wishes.back() == "close MADE10006");
	c.data.Go();
	c.Settle();
	CHECK(c.Focused()->id == "MADE10006");
	g_where = "it is started again";
	c.Send(Kind::Press);
	c.data.Go();
	c.data.Go();
	c.Settle();
	CHECK(c.data.state.step == TitleStep::Running && c.Focused()->act == Act::PickRunning);

	g_where = "under a pointer";
	Player    m(By::Pointer, [](MadeUpData& x) { x.Connected(15); x.Run(TitleStep::Running); });
	const Rect r = m.pages->Shown(*m.Find(Act::PickRunning));
	m.At(Kind::Point, r.CentreX() + 9, r.CentreY() + 60);
	m.At(Kind::Point, r.CentreX(), r.CentreY() + 60 + 40); // on a tile, which moves up
	CHECK(m.Focused()->act == Act::PickTitle);
	end(m);
	press.kind = Kind::PointerPress;
	press.by   = By::Pointer;
	press.x    = r.CentreX() / 1280;
	press.y    = (r.CentreY() + 100) / 800;
	m.pages->Take(press);
	m.Frame();
	CHECK(m.data.wishes.empty());
	m.Frame(1'000'000);
	m.pages->Take(press);
	m.Settle();
	CHECK(m.data.wishes.size() == 1 || m.pages->Asked() == Question::HowToPlay);

	g_where = "the pages come back as a button is pressed";
	Player b(By::Pad, [](MadeUpData& x) { x.Connected(5); x.Run(TitleStep::Running); });
	b.data.state.show = Show::Nothing;
	b.Settle();
	b.data.state.show = Show::Pages;
	press.kind        = Kind::Press;
	press.by          = By::Pad;
	b.pages->Take(press);
	b.Frame();
	CHECK(b.data.wishes.empty());
}

// The system's own screen in the list: the first, whatever was played last; nothing is lost when it is closed, so nobody is asked.
void TheScreenInTheList() {
	const auto with = [](MadeUpData& d, bool runs, bool away = false) {
		d.Connected(9);
		d.state.titles.push_back({.id = "SCREEN", .name = "Steam", .away = away, .screen = true});
		if (runs) {
			d.Run(TitleStep::Running);
			d.state.title = "SCREEN";
		}
	};
	g_where = "the first";
	Player p(By::Pad, [&](MadeUpData& d) { with(d, false); });
	CHECK(p.Find(Act::PickTitle)->id == "SCREEN" && p.Find(Act::PickTitle)->enabled);
	p.Press(p.FindId("SCREEN"));
	CHECK(p.pages->Asked() == Question::Starting && p.data.wishes.size() == 1 && p.data.wishes[0] == "start SCREEN"); // at once, and not asked how
	g_where = "desktop mode";
	Player a(By::Pad, [&](MadeUpData& d) { with(d, false, true); });
	CHECK(!a.FindId("SCREEN")->enabled && a.FindId("SCREEN")->note == "Desktop mode");
	g_where = "a device that may not start titles";
	Player w(By::Pad, [&](MadeUpData& d) { with(d, false); d.state.may_start = false; });
	CHECK(w.FindId("SCREEN") != nullptr && !w.FindId("SCREEN")->enabled && w.Says("Watch only", true));

	g_where = "it runs, and is closed";
	Player c(By::Pad, [&](MadeUpData& d) { with(d, true); });
	c.Press(c.Find(Act::PickRunning));
	CHECK(c.pages->Asked() == Question::PlayOrClose && c.Find(Act::Answer, 1)->text == "Close" && !c.Says("Close game", true));
	c.Press(c.Find(Act::Answer, 1));
	CHECK(c.pages->Asked() == Question::None && c.data.wishes.back() == "close SCREEN");
	g_where = "it runs, and a title is picked";
	Player o(By::Pad, [&](MadeUpData& d) { with(d, true); });
	o.Press(o.FindId("MADE10003"));
	CHECK(o.pages->Asked() == Question::Starting && o.data.wishes.size() == 1 && o.data.wishes[0] == "start MADE10003 instead of SCREEN");
	g_where = "a title runs, and it is picked";
	Player t(By::Pad, [&](MadeUpData& d) { with(d, false); d.Run(TitleStep::Running); });
	t.Press(t.FindId("SCREEN"));
	CHECK(t.pages->Asked() == Question::CloseFirst && t.Says(" \xC2\xB7 Save first", true));
}

void WhichGameIsClosed() {
	const auto runs = [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); };
	g_where         = "close";
	Player p(By::Pad, runs);
	p.AskClose();
	CHECK(p.pages->Asked() == Question::CloseGame && p.Says("Harbour Lights", true) && p.Says("Save first", true));
	p.data.state.title = "MADE10004";
	p.Settle();
	CHECK(p.pages->Asked() == Question::None);

	g_where = "the connection goes and comes back";
	p.AskClose();
	p.data.state.link    = LinkStep::None;
	p.data.state.problem = Problem::Lost;
	p.Settle();
	p.data.state.link    = LinkStep::Connected;
	p.data.state.problem = Problem::None;
	p.Settle();
	CHECK(p.pages->Asked() == Question::None);

	g_where = "another is picked";
	Player q(By::Pad, runs);
	q.Press(q.FindId("MADE10003"));
	CHECK(q.pages->Asked() == Question::CloseFirst && q.Says("Closes Harbour Lights", true) && q.Says(" \xC2\xB7 Save first", true));
	CHECK(q.Find(Act::Answer, 0)->text == "Cancel" && q.Find(Act::Answer, 1)->text == "Switch" && q.Find(Act::Answer, 2) == nullptr);
	q.Press(q.Find(Act::Answer, 0));
	CHECK(q.pages->Asked() == Question::None && q.data.wishes.empty());
	q.Press(q.FindId("MADE10003"));
	q.Press(q.Find(Act::Answer, 1));
	CHECK(q.data.wishes.size() == 1 && q.data.wishes[0].find("MADE10003") != std::string::npos);
	q.data.wishes.clear();
	q.data.Run(TitleStep::Running);
	q.Settle();
	q.Press(q.FindId("MADE10004"));
	CHECK(q.pages->Asked() == Question::CloseFirst);
	q.data.state.title = "MADE10004";
	q.Settle();
	CHECK(q.pages->Asked() == Question::None && q.data.wishes.empty());

	g_where = "the TV starts one while the question is how to play";
	Player h(By::Pad, [](MadeUpData& d) { d.Connected(9); });
	h.Press(h.FindId("MADE10002"));
	CHECK(h.pages->Asked() == Question::HowToPlay);
	h.data.Run(TitleStep::Running);
	h.Settle();
	CHECK(h.pages->Asked() == Question::None);

	g_where = "no answer, and then another";
	Player n(By::Pad, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::NoAnswer); });
	n.Move(Direction::Right);
	CHECK(n.Focused()->text == "End game" && n.Says("Harbour Lights", true));
	n.data.state.title = "MADE10002";
	PageEvent press;
	press.kind = Kind::Press;
	press.by   = By::Pad;
	n.pages->Take(press);
	n.Frame();
	CHECK(n.data.wishes.empty() && n.Focused()->text == "Wait" && n.Says("Rook", true));
}

void WrongCodesInARow() {
	g_where = "wrong codes that are answered within the frame that sends them";
	struct Quick: MadeUpData {
		void SendCode(const std::string& code) override {
			wishes.push_back("code " + code);
			state.pairing = PairingStep::WrongCode;
			state.wrong_codes++;
		}
	} quick;
	quick.Boxes();
	Pages pages(quick);
	ImGui::SetCurrentContext(pages.Context());
	auto       raster = std::make_unique<Raster>();
	uint64_t   now    = 1'000'000;
	const auto send   = [&](Kind kind, char c, Direction d) {
		PageEvent e;
		e.kind      = kind;
		e.by        = By::Keys;
		e.down      = true;
		e.character = c;
		e.direction = d;
		pages.Take(e);
		now += 300'000;
		raster->Textures(pages.Frame(1280, 800, now));
	};
	raster->Textures(pages.Frame(1280, 800, now));
	for (int i = 0; i < 3; i++) {
		send(Kind::Move, 0, Direction::Down);
		send(Kind::LetGo, 0, Direction::Down);
	}
	send(Kind::Press, 0, Direction::Down);
	CHECK(pages.Where() == Page::Code);
	for (int i = 0; i < 2; i++) {
		for (int digit = 0; digit < 6; digit++) {
			send(Kind::Digit, '7', Direction::Down);
		}
		send(Kind::Press, 0, Direction::Down);
		CHECK(quick.state.wrong_codes == static_cast<uint32_t>(i + 1));
		bool said = false;
		for (const auto& e: pages.Elements()) {
			said = said || e.text == "Wrong code";
		}
		CHECK(said);
	}
	raster.reset();
	ImGui::SetCurrentContext(pages.Context());
}

// How the panel is opened: said when a title's picture comes, for five seconds, below in it, by the buttons of what the player has.
void HintOverTitle() {
	using Way = PanelWay::By;
	const std::initializer_list<PanelWay> ways = {{Way::Key}, {Way::Shoulders, PadLook::Xbox}, {Way::Shoulders, PadLook::PlayStation}, {Way::Shoulders, PadLook::Nintendo}, {Way::Shoulders, PadLook::Steam}, {Way::Grips}, {Way::Sticks}};
	const auto shows = [](const PanelWay& way, const PictureSize& shown) {
		return [way, shown](MadeUpData& d) { d.Connected(3); d.Run(TitleStep::Running); d.state.show = Show::Nothing; d.state.figures.shown = shown; d.state.to_panel = way; };
	};
	for (const auto [width, height]: {std::pair {1280, 800}, {3840, 2160}, {800, 1280}, {640, 360}}) {
		for (const PictureSize shown: {PictureSize {1920, 1080}, PictureSize {1440, 1080}, PictureSize {2560, 1080}, PictureSize {}}) {
			for (const PanelWay& way: ways) {
				g_where = "hint " + std::to_string(static_cast<int>(way.by)) + "." + std::to_string(static_cast<int>(way.pad)) + " at " + std::to_string(width) + " over " + std::to_string(shown.width);
				Player      p(By::Pad, shows(way, shown), width, height);
				p.data.state.weak_network = true;
				p.Frame();
				const Rect  hint  = p.pages->Hint();
				const Rect  sign  = p.pages->Sign();
				const float wide  = static_cast<float>(width) / p.pages->Scale();
				const float high  = static_cast<float>(height) / p.pages->Scale();
				const float shape = shown.width != 0 ? static_cast<float>(shown.width) / static_cast<float>(shown.height) : wide / high;
				const float w     = std::min(wide, high * shape);
				const float h     = std::min(high, wide / shape);
				CHECK(p.pages->Alone() && hint.w > 150 && hint.w < 420 && hint.h < 50 && p.pages->Cut().empty());
				CHECK(hint.x >= (wide - w) / 2 && hint.Right() <= (wide + w) / 2 && std::abs(hint.CentreX() - wide / 2) < 1);
				CHECK((high + h) / 2 - hint.Bottom() > 0 && (high + h) / 2 - hint.Bottom() < 30 && hint.y > sign.Bottom());
			}
		}
	}
	g_where = "when it is there";
	Player     p(By::Pad, shows({Way::Shoulders, PadLook::Steam}, {}));
	const auto there = [&] { return p.pages->Hint().w > 0; };
	const auto alone = [&](bool is) { p.data.state.show = is ? Show::Nothing : Show::Panel; p.Settle(); };
	CHECK(there());
	const float pads = p.pages->Hint().w;
	p.PassHint();
	CHECK(!there());
	alone(false);
	CHECK(!there());
	alone(true);
	CHECK(!there()); // whoever has been there knows the way
	p.data.state.link = LinkStep::Connecting;
	p.data.state.step = TitleStep::None;
	p.Settle();
	p.data.state.link = LinkStep::Connected;
	p.data.state.step = TitleStep::Running;
	p.Settle();
	CHECK(p.pages->Alone() && there()); // the network was gone: nobody knows who sits there now
	p.PassHint();
	CHECK(!there());
	p.data.state.step = TitleStep::None;
	p.Settle();
	CHECK(!there());
	p.data.state.step = TitleStep::Running;
	p.Settle();
	CHECK(p.pages->Alone() && there()); // started anew
	alone(false);
	alone(true);
	CHECK(!there()); // the panel was opened meanwhile
	p.data.state.title += "2";
	p.Settle();
	CHECK(p.pages->Alone() && there()); // another one

	// Where the page before a start is seen it stands there, and the picture is left alone; when that was too short, for the rest of the time.
	for (const int seen: {1, 30, 60}) { // tenths of a second
		g_where = "after the page before a start, seen for " + std::to_string(seen);
		Player     t(By::Pad, [](MadeUpData& d) { d.Connected(3); d.state.to_panel = {Way::Shoulders, PadLook::Steam}; });
		const auto stands = [&] { return std::ranges::count_if(t.pages->Elements(), [](const Element& e) { return e.look == Look::PanelWay && e.top; }) == 1; };
		t.Send(PageEvent::Kind::Press);
		CHECK(t.pages->Asked() == Question::Starting && stands() && t.pages->Cut().empty());
		t.data.Run(TitleStep::Starting);
		for (int i = 0; i < seen; i++) {
			t.Frame(100'000);
		}
		CHECK(t.pages->Asked() == Question::Starting && t.pages->Hint().w == 0);
		t.data.Run(TitleStep::Running);
		t.data.state.show = Show::Nothing;
		t.Frame();
		CHECK(t.pages->Alone() && (t.pages->Hint().w > 0) == (seen < 50));
		for (int i = seen; i < 52; i++) {
			t.Frame(100'000);
		}
		CHECK(t.pages->Alone() && t.pages->Hint().w == 0);
		t.data.state.headset  = true; // the title goes there, where it is another way
		t.data.state.to_panel = {Way::Grips};
		t.Frame();
		CHECK(t.pages->Alone() && t.pages->Hint().w > 0);
	}

	g_where = "whose buttons";
	Player k(By::Keys, [](MadeUpData& d) { d.Connected(3); d.Run(TitleStep::Running); d.state.to_panel = {Way::Shoulders, PadLook::Steam}; });
	k.Send(PageEvent::Kind::Move, true);
	k.data.state.show = Show::Nothing;
	k.Settle();
	CHECK(k.pages->Hint().w > 0 && k.pages->Hint().w < pads - 30); // "Esc": a pad lies there, but the keyboard was used
	for (const PanelWay& way: ways) {
		Player     s(By::Pad, [&](MadeUpData& d) { d.Connected(3); d.state.to_panel = way; });
		s.Send(PageEvent::Kind::Tab, true);
		const auto& all = s.pages->Elements();
		CHECK(std::ranges::count_if(all, [](const Element& e) { return e.look == Look::PanelWay && e.key == 0; }) == 1 && s.pages->Cut().empty());
	}
}

void ProblemsOverTheTitle() {
	g_where = "a title is shown";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Running); d.state.show = Show::Nothing; });
	p.PassHint();
	CHECK(p.pages->Alone() && p.Frame()->TotalVtxCount == 0);
	g_where              = "the connection is lost";
	p.data.state.link    = LinkStep::None;
	p.data.state.step    = TitleStep::None;
	p.data.state.problem = Problem::Lost;
	p.Settle();
	CHECK(!p.pages->Alone() && p.Frame()->TotalVtxCount > 0 && p.pages->Asked() == Question::Problem && p.Says("Connection lost", true));
	p.Send(Kind::Back);
	CHECK(p.pages->Asked() == Question::None && p.pages->Where() == Page::Systems && p.Frame()->TotalVtxCount > 0);
	g_where = "it does not answer";
	Player q(By::Pad, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::NoAnswer); d.state.show = Show::Nothing; });
	CHECK(!q.pages->Alone() && q.pages->Asked() == Question::NoAnswer);
	q.data.state.may_start = false; // nothing can be done about it here
	q.Settle();
	CHECK(q.pages->Alone());
	g_where = "the panel of a connection that is gone";
	Player r(By::Pad, [](MadeUpData& d) { d.Connected(5); d.state.show = Show::Panel; });
	CHECK(r.pages->Where() == Page::Panel);
	r.data.state.link = LinkStep::None;
	r.Settle();
	CHECK(r.pages->Where() == Page::Systems);
}

void BoxesThatAreNotThere() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		g_where = std::string("a known one that was not found, ") + NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Boxes(); d.state.systems.push_back({"new", "New one", false, false, ""}); });
		CHECK(p.FindId("new") == nullptr && !p.FindId("kids")->enabled);
		CHECK(p.FindId("cabin")->faint && !p.FindId("living")->faint);
		p.Press(p.FindId("cabin"));
		CHECK(!p.data.wishes.empty() && p.data.wishes.back() == "connect cabin" && p.pages->Asked() == Question::Connecting);
		p.data.Go();
		p.Settle();
		CHECK(p.pages->Asked() == Question::Problem && p.Says("Not found", true));
		p.Press(p.Find(Act::Answer, 2));
		CHECK(p.pages->Asked() == Question::Unpair && p.data.wishes.back() == "dismiss");
		p.Press(p.Find(Act::Answer, 1));
		CHECK(p.data.wishes.back() == "unpair cabin");

		g_where = std::string("one that was set up anew, ") + NameOf(way);
		Player q(way, [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::OtherKey; });
		CHECK(q.Says("System changed", true) && q.Focused()->text == "Back");
		q.Press(q.Find(Act::Answer, 1));
		CHECK(q.data.wishes.size() == 2 && q.data.wishes[0] == "dismiss" && q.data.wishes[1] == "ask for code living");
		CHECK(q.pages->Where() == Page::Code && q.Says("Living room"));
		g_where = std::string("whoever leaves then has the old pairing still, ") + NameOf(way);
		q.Press(q.Find(Act::Leave));
		CHECK(q.data.wishes.back() == "stop pairing" && q.pages->Where() == Page::Systems && q.data.state.systems[0].paired && q.FindId("living")->unpairs);
	}
	for (const bool says: {false, true}) { // whether the list says that the old pairing is no good
		g_where = std::string("its code was wrong, and then right, ") + (says ? "not paired" : "paired");
		Player s(By::Keys, [&](MadeUpData& d) { d.Boxes(); d.state.systems[0].unpaired_there = says; d.state.system = "living"; d.state.problem = Problem::OtherKey; });
		s.Press(s.Find(Act::Answer, 1));
		s.Type("111111");
		s.Press(s.Find(Act::Enter));
		CHECK(s.data.state.pairing == PairingStep::Checking && s.pages->Where() == Page::Code);
		s.data.Go();
		s.Settle();
		CHECK(s.pages->Where() == Page::Code && s.Says("Wrong code") && s.data.state.systems[0].paired);
		s.Type(MadeUpData::CODE);
		s.Press(s.Find(Act::Enter));
		s.data.Go();
		s.Settle();
		CHECK(s.pages->Where() == Page::Systems && s.data.state.systems[0].paired);
		CHECK(s.data.wishes.size() >= 2 && s.data.wishes.back() == "connect living" && s.data.wishes[s.data.wishes.size() - 2] == std::string("code ") + MadeUpData::CODE); // at once, and it is not stopped
	}
	g_where = "the list knows of the new pairing a moment later";
	Player l(By::Keys, [](MadeUpData& d) { d.Boxes(); d.state.systems[0].unpaired_there = true; d.follows = false; });
	l.Press(l.FindId("living"));
	l.data.state.pairing = PairingStep::Checking;
	l.Settle();
	l.data.state.pairing = PairingStep::None;
	l.Settle();
	CHECK(l.pages->Where() == Page::Code);
	l.data.state.systems[0].unpaired_there = false;
	l.Settle();
	CHECK(l.pages->Where() == Page::Systems && l.data.wishes.size() == 2 && l.data.wishes.back() == "connect living");

	for (const bool listed: {false, true}) {
		g_where = std::string("it is gone while its code is typed, ") + (listed ? "listed" : "off the list");
		Player p(By::Keys, [](MadeUpData& d) { d.Boxes(); });
		p.Press(p.FindId("study"));
		p.Type("482");
		const auto boxes = p.data.state.systems;
		if (listed) {
			p.data.state.systems[1].here = false;
		} else {
			p.data.state.systems.erase(p.data.state.systems.begin() + 1);
		}
		p.Frame();
		CHECK(p.pages->Where() == Page::Code && p.Says("Searching") && p.Says("Study"));
		for (int i = 0; i < 4; i++) {
			p.Frame(1'000'000);
		}
		p.data.state.systems = boxes;
		p.Settle();
		CHECK(p.pages->Where() == Page::Code && p.Typed() == "482" && !p.Says("Searching"));
		p.data.state.systems[1].here = false;
		for (int i = 0; i < 7; i++) {
			p.Frame(1'000'000);
		}
		CHECK(p.pages->Where() == Page::Systems && p.pages->Asked() == Question::SystemGone && p.Says("Not found", true) && p.Says("Study", true));
		CHECK(p.data.wishes.back() == "stop pairing");
		p.Settle();
		p.Send(Kind::Press);
		CHECK(p.pages->Asked() == Question::None);
	}
}

void PairedOnesFirst() {
	g_where = "the list";
	Player p(By::Pad, [](MadeUpData& d) { d.Boxes(); });
	const auto cards = [&]() {
		std::vector<Element> all;
		for (const auto& e: p.pages->Elements()) {
			if (e.look == Look::Card) {
				all.push_back(e);
			}
		}
		return all;
	};
	const auto        all    = cards();
	const char*       ids[]  = {"living", "kids", "cabin", "study"};
	const char*       says[] = {"Ready", "Busy", "Not found", "New"};
	const char*       note[] = {"", "Steam Deck", "12 days ago", ""};
	CHECK(all.size() == 4);
	for (size_t i = 0; i < all.size(); i++) {
		g_where = ids[i];
		CHECK(all[i].id == ids[i] && all[i].value == says[i] && all[i].note == note[i] && all[i].unpairs == (i < 3));
	}
	g_where = "the two kinds are apart";
	const auto gap = [&](size_t i) { return all[i + 1].rect.y - all[i].rect.Bottom(); };
	CHECK(Near(gap(0), gap(1)) && gap(2) > 2 * gap(1));
	g_where = "only paired ones have a cross";
	CHECK(std::count_if(p.pages->Elements().begin(), p.pages->Elements().end(), [](const Element& e) { return e.look == Look::Cross; }) == 3);
	g_where = "when it was seen";
	for (const auto& [days, text]: {std::pair {-1, ""}, {0, "Today"}, {1, "Yesterday"}, {2, "2 days ago"}, {100'000, "100000 days ago"}}) {
		p.data.state.systems[3].last_seen_days = days;
		p.Settle();
		CHECK(p.FindId("cabin")->note == text);
	}
	g_where = "only new ones, or none";
	p.data.state.systems = {{"study", "Study", false, true, ""}};
	p.Settle();
	CHECK(cards().size() == 1 && Near(cards()[0].rect.y, all[0].rect.y));
	p.data.state.systems[0].here = false;
	p.Settle();
	CHECK(cards().empty() && p.Says("No systems") == !p.data.state.searching && p.Says("Searching") == p.data.state.searching && Near(p.Find(Act::TypeAddress)->rect.CentreX(), 640));
	g_where = "connected";
	Player q(By::Pad, [](MadeUpData& d) { d.Connected(9); });
	q.Send(Kind::Back);
	CHECK(q.FindId("living")->value == "Connected" && q.FindId("living")->unpairs);
}

void TwoOfOneName() {
	const auto two = [](MadeUpData& d) {
		d.state.systems = {
			{"a", "steamdeck", true, true, "Tablet", false, -1, "192.0.2.7"},
			{"b", "steamdeck", true, false, "", false, 12, "192.0.2.8"},
			{"c", "Study", false, true, "", false, -1, "192.0.2.9"},
			{"d", "steam\tdeck", false, true, "", false, -1, "192.0.2.10"},
		};
	};
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		g_where = std::string("two of one name, ") + NameOf(way);
		Player     p(way, two);
		const auto note = [&](const char* id) { return p.FindId(id)->note; };
		CHECK(note("a") == "192.0.2.7 \xC2\xB7 Tablet" && note("b") == (p.data.state.searching ? "192.0.2.8 \xC2\xB7 12 days ago" : "192.0.2.8 \xC2\xB7 KytyLink off? \xC2\xB7 12 days ago") && note("c").empty() && note("d").empty());
		for (const char* id: {"a", "b"}) {
			const char* own   = id[0] == 'a' ? "192.0.2.7" : "192.0.2.8";
			const char* other = id[0] == 'a' ? "192.0.2.8" : "192.0.2.7";
			p.AskUnpair(p.FindId(id)->key);
			CHECK(p.pages->Asked() == Question::Unpair && p.Says("steamdeck", true) && p.Says(own, true) && !p.Says(other, true));
			p.Press(p.Find(Act::Answer, 0));
		}
		g_where = std::string("one of them is a new one, ") + NameOf(way);
		p.data.state.systems[1].paired = false;
		p.data.state.systems[1].here   = true;
		p.Settle();
		CHECK(note("a") == "192.0.2.7 \xC2\xB7 Tablet" && note("b") == "192.0.2.8");
		g_where = std::string("and it goes, ") + NameOf(way);
		p.data.state.systems[1].here = false;
		p.Settle();
		CHECK(note("a") == "Tablet" && p.FindId("b") == nullptr);
		p.AskUnpair(p.FindId("a")->key);
		CHECK(p.Says("steamdeck", true) && !p.Says("192.0.2.7", true));
	}
	g_where = "nobody knows the address";
	Player q(By::Pad, [&](MadeUpData& d) { two(d); d.state.systems[0].address.clear(); });
	CHECK(q.FindId("a")->note == "Tablet");
	g_where = "the names look the same, though they are not";
	q.data.state.systems[2].name = "steam deck";
	q.Settle();
	CHECK(q.FindId("c")->note == "192.0.2.9" && q.FindId("d")->note == "192.0.2.10");
	g_where = "the same one twice";
	q.data.state.systems = {{"a", "steamdeck", true, true, "", false, -1, "192.0.2.7"}, {"a", "steamdeck", true, true, "", false, -1, "192.0.2.7"}};
	q.Settle();
	CHECK(q.FindId("a")->note.empty());
	g_where = "nothing is cut off or lies over something else";
	for (const auto [width, height]: SIZES) {
		Player r(By::Pad, two, width, height);
		r.AskUnpair(r.FindId("a")->key);
		const auto& all = r.pages->Elements();
		CHECK(r.pages->Cut().empty());
		for (const auto& e: all) {
			for (const auto& f: all) {
				CHECK(&e == &f || !e.top || !f.top || e.text.empty() || f.text.empty() || !Over(e.rect, f.rect));
			}
		}
	}
}

void Unpairing() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		for (const char* id: {"living", "kids", "cabin"}) { // ready, busy, not found
			g_where = std::string(id) + ", " + NameOf(way);
			Player         p(way, [](MadeUpData& d) { d.Boxes(); });
			const uint64_t key  = p.FindId(id)->key;
			const float    y    = p.FindId(id)->rect.y;
			const std::string name = p.FindId(id)->text;
			p.AskUnpair(key);
			CHECK(p.pages->Asked() == Question::Unpair && p.data.wishes.empty() && p.Says("Unpair?", true) && p.Says(name, true));
			CHECK(p.Find(Act::Answer, 0)->text == "Cancel" && p.Find(Act::Answer, 1)->text == "Unpair" && p.Find(Act::Answer, 2) == nullptr);
			CHECK(way == By::Pointer || p.Focused()->text == "Cancel");
			p.Press(p.Find(Act::Answer, 0));
			CHECK(p.pages->Asked() == Question::None && p.data.wishes.empty() && (way == By::Pointer || p.FocusKey() == key));
			p.AskUnpair(key);
			p.Send(Kind::Back);
			CHECK(p.pages->Asked() == Question::None && p.data.wishes.empty());
			p.AskUnpair(key);
			p.Press(p.Find(Act::Answer, 1));
			CHECK(p.pages->Asked() == Question::None && p.data.wishes.size() == 1 && p.data.wishes[0] == std::string("unpair ") + id);
			const auto* row = p.FindId(id);
			if (std::string(id) == "cabin") {
				CHECK(row == nullptr);
				CHECK(way == By::Pointer || (p.Focused()->act == Act::PickBox && std::abs(p.Focused()->rect.y - y) < 120)); // what lies in its place
			} else {
				CHECK(row != nullptr && !row->unpairs && row->rect.y > p.FindId("cabin")->rect.y && (way == By::Pointer || p.FocusKey() == key));
			}
			CHECK(p.Reachable() == p.Focusable());
		}
		g_where = std::string("the one that is connected, ") + NameOf(way);
		Player c(way, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); });
		c.Press(c.Find(Act::GoTo, static_cast<int>(Page::Systems)));
		c.AskUnpair(c.FindId("living")->key);
		CHECK(c.pages->Asked() == Question::Unpair);
		c.Press(c.Find(Act::Answer, 1));
		CHECK(c.data.wishes.size() == 1 && c.data.wishes[0] == "unpair living" && c.pages->Asked() == Question::None);
		CHECK(c.pages->Where() == Page::Systems && c.FindId("living")->value == "New" && !c.Find(Act::GoTo, static_cast<int>(Page::Library))->enabled);

		g_where = std::string("one that is not paired, ") + NameOf(way);
		Player n(way, [](MadeUpData& d) { d.Boxes(); });
		CHECK(n.Reach(n.FindId("study")->key) && n.Find(n.FindId("study")->key, true) == nullptr);
		n.Type("\b\x7f");
		CHECK(n.pages->Asked() == Question::None && n.pages->Where() == Page::Systems && n.data.wishes.empty());
	}
	g_where = "the next one lies in its place";
	for (const size_t row: {0, 2, 6}) {
		Player l(By::Pad, [](MadeUpData& d) {
			for (int i = 0; i < 8; i++) {
				d.state.systems.push_back({std::to_string(i), "System " + std::to_string(i), true, false, ""});
			}
		});
		for (size_t i = 0; i < row; i++) {
			l.Move(Direction::Down);
		}
		CHECK(l.Focused()->id == std::to_string(row));
		l.AskUnpair(l.FocusKey());
		l.Press(l.Find(Act::Answer, 1));
		CHECK(l.data.state.systems.size() == 7 && l.Focused()->id == std::to_string(row + 1));
	}
	for (const By way: {By::Pad, By::Keys}) {
		g_where = std::string("the list changes just as it is pressed, ") + NameOf(way);
		Player    c(way, [](MadeUpData& d) { d.Boxes(); });
		PageEvent text;
		text.kind      = Kind::Text;
		text.by        = way;
		text.character = way == By::Pad ? '\b' : DELETE_KEY;
		CHECK(c.Focused()->id == "living");
		c.data.state.systems.erase(c.data.state.systems.begin());
		for (int i = 0; i < 2; i++) {
			c.pages->Take(text);
			c.Frame();
			CHECK(c.pages->Asked() == Question::None && c.Focused()->id != "living" && c.Focused()->unpairs);
		}
		c.Settle();
		c.Send(text);
		CHECK(c.pages->Asked() == Question::Unpair);
	}
	g_where = "other buttons and keys";
	for (const By way: {By::Pad, By::Keys}) {
		Player o(way, [](MadeUpData& d) { d.Boxes(); });
		o.Type("4a.");
		CHECK(o.pages->Asked() == Question::None && o.data.wishes.empty());
	}
	g_where = "the key that goes back";
	Player b(By::Keys, [](MadeUpData& d) { d.Connected(9); });
	b.Type("\b\b");
	CHECK(b.pages->Where() == Page::Systems && b.pages->Asked() == Question::None);
	g_where = "a key that is held";
	b.Type("\x7f\x7f\x7f");
	CHECK(b.pages->Asked() == Question::Unpair && b.data.wishes.empty());

	g_where = "a press that comes twice";
	Player    d(By::Pad, [](MadeUpData& m) { m.Boxes(); });
	PageEvent e;
	e.by        = By::Pad;
	e.kind      = Kind::Text;
	e.character = '\b';
	d.pages->Take(e);
	e.kind      = Kind::Press;
	d.pages->Take(e);
	d.Frame();
	CHECK(d.pages->Asked() == Question::Unpair && d.data.wishes.empty());

	g_where = "it is unpaired elsewhere while the question is there";
	d.data.state.systems[0].paired = false;
	d.Settle();
	CHECK(d.pages->Asked() == Question::None && d.data.wishes.empty());

	const auto brightest = [](Player& in, const char* id) { // in the middle of its cross
		const auto* cross = in.Find(in.FindId(id)->key, true);
		const Rect  r     = in.pages->Shown(*cross);
		const auto  drawn = in.Drawn();
		int         most  = 0;
		for (float at = -4; at <= 4; at += 1) {
			most = std::max(most, static_cast<int>(in.At(drawn, r.CentreX() + at, r.CentreY() + at) & 0xFF));
		}
		return most;
	};
	Player    h(By::Pad, [](MadeUpData& x) { x.Boxes(); });
	PageEvent digit; // (it does nothing here)
	digit.kind      = Kind::Digit;
	digit.character = '1';
	for (const auto look: {PadLook::PlayStation, PadLook::Xbox, PadLook::Nintendo, PadLook::Steam}) {
		g_where   = "the cross is no button of the pad " + std::to_string(static_cast<int>(look));
		digit.pad = look;
		h.Send(digit);
		for (const char* id: {"living", "kids"}) { // with the focus and without
			CHECK((brightest(h, id) >= 150) == (look != PadLook::PlayStation));
		}
	}
	g_where   = "a hand takes over from the pad";
	digit.pad = PadLook::PlayStation;
	h.Send(digit);
	h.At(Kind::Point, 300, 300);
	h.At(Kind::Point, 340, 300);
	CHECK(brightest(h, "living") >= 150);

	for (const bool seen: {true, false}) { // whether there is a frame while it connects
		g_where = std::string("a connection begins by itself while the question is there, ") + (seen ? "seen" : "at once");
		Player c(By::Pad, [](MadeUpData& x) { x.Boxes(); });
		c.AskUnpair(c.FindId("living")->key);
		CHECK(c.pages->Asked() == Question::Unpair);
		if (seen) {
			c.data.state.system = "living";
			c.data.state.link   = LinkStep::Connecting;
			c.Settle();
			CHECK(c.pages->Asked() == Question::Connecting);
		}
		c.data.Connected(5);
		c.Settle();
		CHECK(c.pages->Where() == Page::Library && c.pages->Asked() == Question::None && c.data.wishes.empty());
	}

	g_where = "the cross under a pointer";
	Player m(By::Pointer, [](MadeUpData& x) { x.Boxes(); });
	const int  before = brightest(m, "living");
	const Rect cross  = m.pages->Shown(*m.Find(m.FindId("living")->key, true));
	m.At(Kind::Point, cross.CentreX() - 90, cross.CentreY());
	m.At(Kind::Point, cross.CentreX(), cross.CentreY());
	CHECK(before >= 150 && brightest(m, "living") >= 230 && brightest(m, "kids") <= before + 5);
	g_where = "beside the cross";
	m.At(Kind::PointerPress, cross.x - 10, cross.CentreY());
	CHECK(m.pages->Asked() == Question::Connecting && m.data.wishes.back() == "connect living");
}

void UnpairedByTheOtherEnd() {
	const auto end = [](MadeUpData& d) {
		d.state.link                      = LinkStep::None;
		d.state.step                      = TitleStep::None;
		d.state.problem                   = Problem::Unpaired;
		d.state.systems[0].unpaired_there = true;
	};
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		g_where = std::string("while a title is shown, ") + NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); d.state.show = Show::Nothing; });
		CHECK(p.pages->Alone());
		end(p.data);
		p.data.state.show = Show::Pages;
		p.Settle();
		CHECK(p.pages->Asked() == Question::Problem && p.Says("Not paired", true) && p.Says("Living room", true));
		CHECK(p.Find(Act::Answer, 0)->text == "Pair again" && p.Find(Act::Answer, 1)->text == "Back" && p.Find(Act::Answer, 2) == nullptr);
		p.Frame(3'000'000);
		p.Press(p.Find(Act::Answer, 0));
		CHECK(p.data.wishes.size() == 2 && p.data.wishes[0] == "dismiss" && p.data.wishes[1] == "ask for code living"); // the old pairing stays for now
		CHECK(p.pages->Where() == Page::Code && p.Says("Living room"));
		for (const char* c = MadeUpData::CODE; *c != 0; c++) {
			p.Press(p.Find(Act::Type, *c));
		}
		p.Press(p.Find(Act::Enter));
		p.data.Go();
		p.Settle();
		CHECK(p.pages->Where() != Page::Code && p.pages->Asked() == Question::Connecting && p.data.wishes.back() == "connect living");
		p.data.Go();
		p.Settle();
		CHECK(p.pages->Where() == Page::Library);

		g_where = std::string("later, ") + NameOf(way);
		Player q(way, [&](MadeUpData& d) { d.Connected(9); end(d); });
		q.Press(q.Find(Act::Answer, 1));
		CHECK(q.pages->Asked() == Question::None && q.pages->Where() == Page::Systems && q.data.wishes.size() == 1);
		CHECK(q.FindId("living")->value == "Not paired" && q.FindId("living")->warns && q.FindId("living")->unpairs);
		q.Press(q.FindId("living"));
		CHECK(q.pages->Where() == Page::Code && q.data.wishes.back() == "ask for code living");
		q.Press(q.Find(Act::Leave));
		CHECK(q.data.wishes.back() == "stop pairing" && q.FindId("living")->value == "Not paired");
		q.AskUnpair(q.FindId("living")->key);
		q.Press(q.Find(Act::Answer, 1));
		CHECK(q.data.wishes.back() == "unpair living" && q.FindId("living")->value == "New");

		g_where = std::string("and it is not there, ") + NameOf(way);
		Player r(way, [](MadeUpData& d) { d.Boxes(); d.state.systems[3].unpaired_there = true; });
		CHECK(!r.FindId("cabin")->enabled && r.FindId("cabin")->value == "Not found");
		r.AskUnpair(r.FindId("cabin")->key);
		r.Press(r.Find(Act::Answer, 1));
		CHECK(r.data.wishes.back() == "unpair cabin" && r.FindId("cabin") == nullptr);
	}
	g_where = "one that is off the list";
	Player o(By::Pad, [](MadeUpData& d) { d.Boxes(); d.state.system = "gone"; d.state.problem = Problem::Unpaired; });
	CHECK(o.Find(Act::Answer, 0)->text == "Back" && o.Find(Act::Answer, 1) == nullptr);
}

// As player 1 or 2 of the title that runs.
void WhoPlays() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		const std::string who = std::string(", ") + NameOf(way);
		const auto        run = [](SecondPlace second, bool may_start = true) {
            return [second, may_start](MadeUpData& d) {
                d.Connected(5);
                d.Run(TitleStep::Running);
                d.state.second    = second;
                d.state.may_start = may_start;
            };
		};
		g_where = "nobody is player 2" + who;
		Player p(way, run(SecondPlace::Free));
		p.Press(p.Find(Act::PickRunning));
		const auto *play = p.Choice("Play"), *two = p.Choice("Player 2");
		CHECK(play != nullptr && two != nullptr && two->enabled && two->rect.y == play->rect.y && two->rect.x > play->rect.Right() && p.Choice("Close game")->rect.y == play->rect.y && p.Choice("Close game")->rect.x > two->rect.Right());
		CHECK((way == By::Pointer || p.Focused()->text == "Play") && p.Reachable() == p.Focusable() && !p.Says("Taken") && !p.Says("VR game"));
		p.Press(two);
		CHECK(p.data.wishes.back() == "continue as 2" && p.pages->Alone());
		// Back in the library: it goes on as it was, or as the other one, whose place is his for the asking. His own is no other's.
		p.data.state.title_seen = true;
		p.data.state.show       = Show::Pages;
		p.data.state.second     = SecondPlace::Taken;
		p.data.state.second_is_ours = true;
		p.Settle();
		p.Press(p.Find(Act::PickRunning));
		CHECK(p.Choice("Continue") != nullptr && p.Choice("Player 1")->enabled && p.Choice("Player 2") == nullptr && !p.Says("Taken"));
		p.Press(p.Choice("Continue")); // (that is no new choice)
		CHECK(p.data.wishes.back() == "continue" && p.data.state.player == 2);
		p.data.state.show = Show::Pages;
		p.Settle();
		p.Press(p.Find(Act::PickRunning));
		p.Press(p.Choice("Player 1"));
		CHECK(p.data.wishes.back() == "continue as 1" && p.data.state.player == 1);

		// Not connected any more, and somebody else is player 2 by now.
		p.data.state.player         = 2;
		p.data.state.second_is_ours = false;
		p.data.state.show           = Show::Pages;
		p.Settle();
		p.Press(p.Find(Act::PickRunning));
		const size_t asked = p.data.wishes.size();
		CHECK(!p.Choice("Continue")->enabled && p.Says("Taken", true) && p.Choice("Player 1")->enabled && p.Reachable() == p.Focusable());
		p.Press(p.Choice("Continue"));
		CHECK(p.pages->Asked() == Question::PlayOrClose && p.data.wishes.size() == asked);
		p.data.state.second = SecondPlace::Free; // while it is asked
		p.Settle();
		CHECK(p.Choice("Continue")->enabled && !p.Says("Taken"));
		p.Press(p.Choice("Continue")); // (that is no new choice)
		CHECK(p.data.wishes.back() == "continue" && p.data.state.player == 2);

		for (const auto& [second, why]: {std::pair {SecondPlace::Taken, "Taken"}, {SecondPlace::VrGame, "VR game"}}) {
			g_where = why + who;
			Player q(way, run(second));
			q.Press(q.Find(Act::PickRunning));
			CHECK(!q.Choice("Player 2")->enabled && q.Says(why, true) && q.Choice("Play")->enabled && q.Reachable() == q.Focusable());
			const size_t wishes = q.data.wishes.size();
			q.Press(q.Choice("Player 2"));
			CHECK(q.pages->Asked() == Question::PlayOrClose && q.data.wishes.size() == wishes);
			q.data.state.second = SecondPlace::Free; // while it is asked
			q.Settle();
			CHECK(q.Choice("Player 2")->enabled && !q.Says(why));
			q.Press(q.Choice("Play"));
			CHECK(q.data.wishes.back() == "continue as 1");
		}

		g_where = "one that loads" + who;
		Player l(way, run(SecondPlace::Free));
		l.data.state.step = TitleStep::Loading;
		l.Settle();
		l.Press(l.Find(Act::PickRunning));
		CHECK(!l.Choice("Player 2")->enabled);

		g_where = "a system that does not know it" + who;
		Player o(way, run(SecondPlace::None));
		o.Press(o.Find(Act::PickRunning));
		CHECK(o.Choice("Player 2") == nullptr && o.Choice("Play")->rect.y == o.Choice("Close game")->rect.y);

		// Who may not close it is asked only when there is something to choose.
		g_where = "a guest" + who;
		Player g(way, run(SecondPlace::Free, false));
		g.Press(g.Find(Act::PickRunning));
		CHECK(g.pages->Asked() == Question::PlayOrClose && g.Choice("Close game") == nullptr && g.Reachable() == g.Focusable());
		g.Press(g.Choice("Player 2"));
		CHECK(g.data.wishes.back() == "continue as 2");
		for (const SecondPlace second: {SecondPlace::None, SecondPlace::Taken, SecondPlace::VrGame}) {
			Player h(way, run(second, false));
			h.Press(h.Find(Act::PickRunning));
			CHECK(h.pages->Asked() == Question::None && h.data.wishes.back() == "continue as 1");
		}
	}
}

// Or he only watches.
void WhoWatches() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		const std::string who = std::string(", ") + NameOf(way);
		const auto        run = [](SecondPlace second, bool watch, bool may_start = true) {
            return [second, watch, may_start](MadeUpData& d) {
                d.Connected(5);
                d.Run(TitleStep::Running);
                d.state.second    = second;
                d.state.watch     = watch;
                d.state.may_start = may_start;
            };
		};
		const auto back = [](Player& p) { // in the library, after the picture was seen
			p.data.state.title_seen = true;
			p.data.state.show       = Show::Pages;
			p.Settle();
			p.Press(p.Find(Act::PickRunning));
		};
		g_where = "watching" + who;
		Player p(way, run(SecondPlace::Free, true));
		p.Press(p.Find(Act::PickRunning));
		const auto *play = p.Choice("Play"), *two = p.Choice("Player 2"), *watch = p.Choice("Watch");
		CHECK(play != nullptr && two != nullptr && watch != nullptr && watch->enabled && watch->rect.y == play->rect.y && watch->rect.x > two->rect.Right() && p.Choice("Close game")->rect.x > watch->rect.Right());
		CHECK((way == By::Pointer || p.Focused()->text == "Play") && p.Reachable() == p.Focusable());
		p.Press(watch);
		CHECK(p.data.wishes.back() == "continue to watch" && p.pages->Alone());
		back(p);
		// Who watches is offered to play, and can go back to what he did: that is no new choice.
		CHECK(p.Choice("Play")->enabled && p.Choice("Player 1") == nullptr && p.Choice("Player 2")->enabled && p.Choice("Watch")->enabled && p.Choice("Continue") == nullptr && p.Reachable() == p.Focusable());
		p.Press(p.Choice("Watch"));
		CHECK(p.data.wishes.back() == "continue" && p.data.state.player == 0);
		back(p);
		p.Press(p.Choice("Play"));
		CHECK(p.data.wishes.back() == "continue as 1" && p.data.state.player == 1);
		back(p);
		CHECK(p.Choice("Player 1") == nullptr);
		p.Press(p.Choice("Watch"));
		CHECK(p.data.wishes.back() == "continue to watch");

		g_where = "one of his pads has joined" + who; // the place is his own, and he can watch again at once
		p.data.state.player         = 2;
		p.data.state.second         = SecondPlace::Taken;
		p.data.state.second_is_ours = true;
		back(p);
		CHECK(p.Choice("Continue")->enabled && p.Choice("Player 1")->enabled && p.Choice("Player 2") == nullptr && !p.Says("Taken") && p.Choice("Watch")->enabled);
		p.Press(p.Choice("Watch"));
		CHECK(p.data.wishes.back() == "continue to watch");

		g_where = "player 2 is somebody else" + who; // that is nothing to who watches
		Player t(way, run(SecondPlace::Taken, true));
		t.Press(t.Find(Act::PickRunning));
		CHECK(!t.Choice("Player 2")->enabled && t.Choice("Watch")->enabled);

		g_where = "a VR game" + who;
		Player v(way, run(SecondPlace::VrGame, true));
		v.Press(v.Find(Act::PickRunning));
		CHECK(!v.Choice("Watch")->enabled && !v.Choice("Player 2")->enabled && v.Says("VR game", true) && v.Choice("Play")->enabled);
		const size_t wishes = v.data.wishes.size();
		v.Press(v.Choice("Watch"));
		CHECK(v.pages->Asked() == Question::PlayOrClose && v.data.wishes.size() == wishes);

		g_where = "a system that does not know it" + who;
		Player o(way, run(SecondPlace::Free, false));
		o.Press(o.Find(Act::PickRunning));
		CHECK(o.Choice("Watch") == nullptr && o.Choice("Player 2") != nullptr);

		g_where = "a guest" + who;
		Player g(way, run(SecondPlace::Taken, true, false));
		g.Press(g.Find(Act::PickRunning));
		CHECK(g.pages->Asked() == Question::PlayOrClose && g.Choice("Close game") == nullptr && g.Reachable() == g.Focusable());
		g.Press(g.Choice("Watch"));
		CHECK(g.data.wishes.back() == "continue to watch");
		Player h(way, run(SecondPlace::VrGame, true, false));
		h.Press(h.Find(Act::PickRunning));
		CHECK(h.pages->Asked() == Question::None && h.data.wishes.back() == "continue as 1");
	}
}

// The questions about a title, which lie on a card with its picture.
const std::vector<std::pair<const char*, Before>> CARDS = {
	{"running", [](MadeUpData& d) { d.Run(TitleStep::Running); d.state.second = SecondPlace::Free; d.state.watch = true; }},
	{"player 2", [](MadeUpData& d) { d.Run(TitleStep::Running); d.state.second = SecondPlace::Taken; d.state.watch = d.state.title_seen = d.state.second_is_ours = true; d.state.player = 2; d.state.told_player = uint8_t {2}; }},
	{"watching", [](MadeUpData& d) { d.Run(TitleStep::Running); d.state.second = SecondPlace::Taken; d.state.watch = d.state.title_seen = true; d.state.player = 0; d.state.told_player = uint8_t {0}; }},
	{"in VR", [](MadeUpData& d) { d.Run(TitleStep::Running); d.state.second = SecondPlace::VrGame; d.state.watch = true; }},
	{"loading", [](MadeUpData& d) { d.Run(TitleStep::Loading); d.state.second = SecondPlace::Free; d.state.watch = true; }},
	{"a guest", [](MadeUpData& d) { d.Run(TitleStep::Running); d.state.second = SecondPlace::Free; d.state.may_start = false; }},
	{"only at the TV", [](MadeUpData& d) { d.Run(TitleStep::Running); d.state.tv_only = d.state.watch = true; d.state.second = SecondPlace::Free; }},
	{"close it", [](MadeUpData& d) { d.Run(TitleStep::Running); }},
	{"a VR game", [](MadeUpData& d) { d.state.titles[0].vr = true; }},
	{"another runs", [](MadeUpData& d) { d.Run(TitleStep::Running); }},
};

// The first title, or the one that runs, was pressed: the question is there.
void Open(Player& p, const std::string& which) {
	p.Press(which == "a VR game" ? p.FindId("MADE10000") : which == "another runs" ? p.FindId("MADE10001") : p.Find(Act::PickRunning));
	if (which == "close it") {
		p.Press(p.Choice("Close game"));
	}
}

const Element* Find(const Pages& pages, Look look) {
	const auto at = std::ranges::find(pages.Elements(), look, &Element::look);
	return at != pages.Elements().end() ? &*at : nullptr;
}

// The card is open, and what it offers changes: the focus stays where it was, and what cannot be any more does nothing.
void TheCardChanges() {
	const auto open = [](Player& p, int right) {
		p.Send(Kind::Press);
		for (int i = 0; i < right; i++) {
			p.Move(Direction::Right);
		}
		p.Settle();
	};
	const auto card = [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Running); d.state.second = SecondPlace::Free; d.state.watch = true; };
	g_where = "the second place is taken";
	{
		Player p(By::Pad, card);
		open(p, 1);
		CHECK(p.Focused()->text == "Player 2" && p.Focused()->enabled);
		p.data.state.second = SecondPlace::Taken;
		p.Settle();
		const size_t wishes = p.data.wishes.size();
		p.Send(Kind::Press);
		CHECK(p.pages->Asked() == Question::PlayOrClose && !p.Choice("Player 2")->enabled && p.data.wishes.size() == wishes);
	}
	g_where = "from now on it is at the TV alone";
	for (const int at: {0, 1, 2}) {
		Player p(By::Pad, card);
		open(p, at);
		p.data.state.tv_only = true;
		p.Settle();
		CHECK(p.pages->Asked() == Question::PlayOrClose && !p.Choice("Play")->enabled && p.Choice("Player 2") == nullptr && p.Choice("Watch") == nullptr && p.Choice("Close game")->enabled);
		CHECK(p.Focused() != nullptr && p.Focused()->text == "Play"); // (and not on what closes it)
		const size_t wishes = p.data.wishes.size();
		p.Send(Kind::Press);
		CHECK(p.pages->Asked() == Question::PlayOrClose && p.data.wishes.size() == wishes);
	}
}

void QuestionsAboutATitle() {
	const std::string long_name = "The Long Way Home from the Island of Forgotten Lighthouses: Complete Edition with All the Letters and the Diary of the Keeper's Daughter";
	const std::map<std::string, std::pair<std::vector<std::string>, std::string>> expected = { // the buttons, "-" before a grey one, and what the line says
		{"running", {{"Play", "Player 2", "Watch", "Close game"}, "Running"}},
		{"player 2", {{"Continue", "Player 1", "Watch", "Close game"}, "Running \xC2\xB7 Player 2"}},
		{"watching", {{"Play", "-Player 2", "Watch", "Close game"}, "Running \xC2\xB7 Watching"}},
		{"in VR", {{"Play", "-Player 2", "-Watch", "Close game"}, "Running in VR"}},
		{"loading", {{"-Play", "-Player 2", "-Watch", "Close game"}, "Loading"}},
		{"a guest", {{"Play", "Player 2"}, "Running"}},
		{"only at the TV", {{"-Play", "Close game"}, "Running"}},
		{"close it", {{"Cancel", "Close"}, "Save first"}},
		{"a VR game", {{"Play in VR", "Play on screen"}, "VR game"}},
		{"another runs", {{"Cancel", "Switch"}, "Closes "}},
	};
	for (const auto& [which, before]: CARDS) {
		for (const By way: {By::Pad, By::Keys, By::Pointer}) {
			for (const bool longer: {false, true}) {
				for (const auto [width, height]: {std::pair {1280, 800}, {1920, 1080}, {640, 480}, {800, 1280}}) {
					g_where = std::string(which) + (longer ? ", a long name" : "") + ", " + NameOf(way) + " at " + std::to_string(width) + "x" + std::to_string(height);
					Player p(way, [&](MadeUpData& d) {
						d.Connected(5);
						before(d);
						for (auto& t: d.state.titles) {
							t.name = longer ? long_name : "Harbour Lights";
						}
					}, width, height);
					Open(p, which);
					const auto& [buttons, line] = expected.at(which);
					const auto* card            = Find(*p.pages, Look::TitleCard);
					const auto* logo            = Find(*p.pages, Look::Logo);
					CHECK(card != nullptr && logo != nullptr && card->id == (std::string(which) == "another runs" ? "MADE10001" : "MADE10000") && logo->id == card->id);
					const Rect  page   = {0, 0, static_cast<float>(width) / p.pages->Scale(), static_cast<float>(height) / p.pages->Scale()};
					const auto  inside = [](const Rect& r, const Rect& in) { return r.x >= in.x - 0.1f && r.y >= in.y - 0.1f && r.Right() <= in.Right() + 0.1f && r.Bottom() <= in.Bottom() + 0.1f; };
					const Rect  help   = {0, page.h - Style::BOTTOM, page.w, Style::BOTTOM};
					CHECK(inside(card->rect, page) && card->rect.Bottom() <= help.y);
					size_t at    = 0;
					float  right = card->rect.x;
					for (const auto& e: p.pages->Elements()) {
						if (!e.top || e.look == Look::Shade) {
							continue;
						}
						CHECK(inside(e.rect, card->rect));
						if (e.look != Look::Choice) {
							continue;
						}
						CHECK(at < buttons.size() && (e.enabled ? "" : "-") + e.text == buttons[at] && e.rect.x > right && e.marked == (at == 0 && e.text != "Cancel"));
						CHECK(e.note.empty() == (e.enabled || std::string(which) == "loading"));
						right = e.rect.Right();
						at++;
					}
					CHECK(at == buttons.size() && p.Reachable() == p.Focusable());
					CHECK(way == By::Pointer || p.Reach(p.Find(Act::Answer, 0)->key));
					if (buttons.back() == "Close game") {
						CHECK(Near(right, card->rect.Right() - Style::CARD_PAD));
					}
					const auto says = std::ranges::any_of(p.pages->Elements(), [&](const Element& e) { return e.top && (e.look == Look::Note || e.look == Look::Spinner) && (e.text == line || (line == "Closes " && e.text.starts_with(line))); });
					CHECK(says && (Find(*p.pages, Look::Dot) != nullptr) == (line.starts_with("Running")));
					// Only a name that is too long is cut, and what matters behind it is not.
					for (const auto& cut: p.pages->Cut()) {
						CHECK(longer && cut.find(long_name) != std::string::npos);
					}
					CHECK(which != std::string("another runs") || p.Says(" \xC2\xB7 Save first", true));

					const size_t wishes = p.data.wishes.size();
					if (way == By::Pointer) { // on the picture, and on the line: nothing
						for (const float y: {100.0f, 460.0f}) {
							const Rect r = Find(*p.pages, Look::TitleCard)->rect;
							p.At(Kind::PointerPress, r.CentreX(), r.y + y);
							CHECK(p.pages->Asked() != Question::None && std::string_view(p.pages->Pressed() != nullptr ? p.pages->Pressed() : "on nothing") == "on nothing");
						}
						p.At(Kind::PointerPress, page.w / 2, card->rect.y / 2);
					} else {
						p.Send(Kind::Back);
					}
					CHECK(p.pages->Asked() == Question::None && p.data.wishes.size() == wishes);
				}
			}
		}
	}
	std::vector<std::string> store;
	std::vector<const char*> longer;
	SayLonger(store, longer);
	SetTexts(longer);
	for (const auto& [which, before]: CARDS) { // in a language with longer words
		g_where = std::string(which) + ", translated";
		Player t(By::Pad, [&](MadeUpData& d) { d.Connected(5); before(d); });
		t.Press(which == std::string("a VR game") ? t.FindId("MADE10000") : which == std::string("another runs") ? t.FindId("MADE10001") : t.Find(Act::PickRunning));
		const Rect card  = Find(*t.pages, Look::TitleCard)->rect;
		float      right = card.x + Style::CARD_PAD - 1;
		for (const auto& e: t.pages->Elements()) {
			if (e.look == Look::Choice) {
				CHECK(e.rect.x > right && e.rect.Right() <= card.Right() - Style::CARD_PAD + 0.1f && e.rect.w > 100);
				right = e.rect.Right();
			}
		}
		CHECK(t.Reachable() == t.Focusable());
	}
	SetTexts({});
	g_where = "beside the card, before anybody can have seen it";
	Player p(By::Pointer, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Running); });
	CHECK(p.Reach(p.Find(Act::PickRunning)->key));
	PageEvent press;
	press.kind = Kind::PointerPress;
	press.by   = By::Pointer;
	press.x    = 0.5f;
	press.y    = 0.2f;
	p.pages->Take(press);
	p.Frame();
	p.Frame();
	CHECK(p.pages->Asked() == Question::PlayOrClose);
	press.x = 0.02f;
	p.pages->Take(press); // the second half of a double click
	p.Frame();
	CHECK(p.pages->Asked() == Question::PlayOrClose);
	g_where = "outside the page";
	p.Settle();
	press.x = -0.1f;
	p.Send(press);
	CHECK(p.pages->Asked() == Question::PlayOrClose);
	press.x = 0.02f;
	p.Send(press);
	CHECK(p.pages->Asked() == Question::None);
	g_where = "beside another question";
	Player q(By::Pointer, [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::Lost; });
	q.Send(press);
	CHECK(q.pages->Asked() == Question::Problem);
}

void TheFocusStartsWhereAPressCounts() {
	g_where = "no smaller picture";
	Player a(By::Pad, [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; d.state.problem = Problem::NoMemory; d.state.settings.picture = {1280, 800}; });
	CHECK(a.Focused()->enabled && a.Focused()->text == "Back");
	g_where = "a title that loads";
	Player b(By::Pad, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Loading); });
	CHECK(b.Focused()->enabled && b.Focused()->act == Act::PickRunning);
	b.Send(Kind::Press);
	CHECK(b.pages->Asked() == Question::PlayOrClose && b.Says("Loading", true) && !b.Choice("Play")->enabled && b.Choice("Close game")->enabled && b.Focused()->text == "Play");
	b.data.Go();
	b.Settle();
	CHECK(b.Focused()->text == "Play" && b.Focused()->enabled);
	b.Send(Kind::Back);
	CHECK(b.Focused()->act == Act::PickRunning && b.data.wishes.empty());
	b.data.state.step = TitleStep::Loading;
	b.Press(b.Find(Act::PickTitle));
	CHECK(b.pages->Asked() == Question::CloseFirst && b.Focused()->text == "Cancel"); // not "Switch"
	g_where = "a title that is only at the TV";
	Player tv(By::Pad, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Running); d.state.tv_only = true; });
	CHECK(tv.Says("Running", true) && tv.Says("TV only", true) && tv.Focused()->act == Act::PickRunning && tv.Focused()->enabled);
	tv.Send(Kind::Press);
	CHECK(tv.pages->Asked() == Question::PlayOrClose && !tv.Choice("Play")->enabled && tv.Says("TV only", true) && tv.Choice("Close game")->enabled && tv.Focused()->text == "Play");
	tv.Press(tv.Choice("Close game"));
	CHECK(tv.pages->Asked() == Question::CloseGame);
	Player only(By::Pad, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Running); d.state.tv_only = true; d.state.may_start = false; });
	CHECK(only.Says("TV only", true) && !only.Find(Act::PickRunning)->enabled); // nothing can be done with it from here
	g_where = "too many tries";
	Player c(By::Pad, [](MadeUpData& d) { d.Boxes(); d.follows = false; });
	c.Press(c.FindId("study"));
	c.data.state.pairing = PairingStep::TooManyTries;
	c.Settle();
	CHECK(c.Focused()->enabled && c.Focused()->act == Act::Leave);
}

void QuestionsAreInFront() {
	g_where = "a wheel over a question";
	Player p(By::Pointer, [](MadeUpData& d) { d.Connected(300); d.Run(TitleStep::Running); });
	p.AskClose();
	CHECK(p.pages->Asked() == Question::CloseGame);
	const auto place = [&]() {
		for (const auto& e: p.pages->Elements()) {
			if (e.act == Act::PickTitle) {
				return p.pages->Shown(e).y;
			}
		}
		return 0.0f;
	};
	const float before = place();
	for (const Kind kind: {Kind::Scroll, Kind::ScrollSpeed}) {
		PageEvent wheel;
		wheel.kind = kind;
		wheel.y    = 1;
		p.Send(wheel);
		p.Frame();
		CHECK(place() == before);
	}
}

void TheSameTwice() {
	g_where = "two titles with one id";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(9); d.state.titles[3].id = d.state.titles[2].id; });
	CHECK(p.Focusable().size() == 4 + 8);
	std::set<uint64_t> row;
	for (int i = 0; i < 12; i++) {
		row.insert(p.FocusKey());
		p.Move(Direction::Right);
	}
	CHECK(row.size() == 7);
	g_where = "two boxes with one id";
	Player q(By::Pad, [](MadeUpData& d) { d.Boxes(); d.state.systems[1].id = "living"; });
	size_t cards = 0;
	for (const auto& e: q.pages->Elements()) {
		cards += e.look == Look::Card ? 1 : 0;
	}
	CHECK(cards == 3 && q.Reachable() == q.Focusable());
}

void NamesThatSayNothing() {
	g_where = "names";
	const std::string japanese = "\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x83\x8A\xE3\x83\xAB";
	Player p(By::Pad, [&](MadeUpData& d) {
		d.Connected(9);
		d.state.systems[0].name = "";
		d.state.titles[1].name = "";
		d.state.titles[2].name = " \n ";
		d.state.titles[3].name = japanese;
		d.state.titles[4].name = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t \xE2\x84\xA2";
		d.state.titles[6].name = "\xFF\xFE\x80";
	});
	for (const char* id: {"MADE10001", "MADE10002", "MADE10003", "MADE10006"}) {
		CHECK(p.FindId(id)->text == id); // which is on the box's screen too
	}
	CHECK(p.FindId("MADE10004")->text == p.data.state.titles[4].name && p.FindId("MADE10005")->text == p.data.state.titles[5].name);
	CHECK(p.Says("living"));
	p.data.state.step  = TitleStep::Running;
	p.data.state.title = "MADE10001";
	p.Settle();
	CHECK(p.Says("MADE10001"));
	p.AskClose();
	CHECK(p.Says("MADE10001", true));

	Player s(By::Pad, [](MadeUpData& d) { d.Boxes(); });
	for (const char* nothing: {"\xC2\xA0\xC2\xA0", "\x7F", "\xC2\x80\xC2\x9F", "\xC2\xAD", "\xCC\x88\xCC\x81", "\xE2\x80\x8B\xE2\x80\x8E", "\xE3\x80\x80", "\xEF\xBB\xBF"}) {
		g_where = "a name of which nothing is to be seen, " + std::to_string(static_cast<unsigned char>(nothing[0])) + " " + std::to_string(static_cast<unsigned char>(nothing[1]));
		s.data.state.systems[0].name = nothing;
		s.Settle();
		CHECK(s.FindId("living")->text == "living");
		s.AskUnpair(s.FindId("living")->key);
		CHECK(s.pages->Asked() == Question::Unpair && s.Says("living", true));
		s.Send(Kind::Back);
	}
	g_where = "and one with more in it";
	s.data.state.systems[0].name = "Li\xC2\x85ving\x7Froom \xE2\x80\x8BZoe\xCC\x88";
	s.data.state.systems[2].used_by = "A\xC2\x9F deck";
	s.Settle();
	CHECK(s.FindId("living")->text == "Living room Zoe\xCC\x88" && s.FindId("kids")->note == "A deck");

	g_where = "a long box name beside the tabs";
	for (const auto [width, height]: SIZES) {
		Player q(By::Pad, [](MadeUpData& d) { d.Connected(1); d.state.systems[0].name = std::string(200, 'W'); }, width, height);
		float tabs = 0;
		float dot  = 0;
		for (const auto& e: q.pages->Elements()) {
			tabs = e.act == Act::GoTo ? std::max(tabs, e.rect.Right()) : tabs;
			dot  = e.act == Act::AskDisconnect && e.header ? e.rect.x : dot;
		}
		CHECK(dot > tabs + 10 + 40 + 8); // the pad's button lies between them
	}
}

// What cannot be started or closed now is grey and does nothing; and nothing is asked that no answer could be given to.
void WhatCannotBeStartedNow() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		g_where = std::string("files away, ") + NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Connected(5); d.state.titles[1].away = true; });
		const auto* tile = p.FindId("MADE10001");
		CHECK(tile != nullptr && !tile->enabled && tile->note == "Missing" && p.FindId("MADE10000")->enabled && p.FindId("MADE10000")->note.empty());
		p.Press(tile->key);
		CHECK(p.data.wishes.empty() && p.pages->Asked() == Question::None);
		p.data.state.titles[1].away = false;
		p.Settle();
		p.Press(p.FindId("MADE10001")->key);
		CHECK(p.data.wishes.size() == 1);

		g_where = std::string("the service is away, ") + NameOf(way);
		Player q(way, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Running); });
		q.AskClose();
		CHECK(q.pages->Asked() == Question::CloseGame);
		q.data.state.service_away = true;
		q.Settle();
		CHECK(q.pages->Asked() == Question::None && !q.FindId("MADE10001")->enabled && q.Find(Act::PickRunning)->enabled);
		q.Press(q.Find(Act::PickRunning));
		CHECK(q.pages->Asked() == Question::PlayOrClose && !q.Choice("Close game")->enabled && q.Choice("Play")->enabled);
		q.Press(q.Choice("Close game"));
		CHECK(q.pages->Asked() == Question::PlayOrClose);
		q.LeaveCard();
		q.Press(q.FindId("MADE10001")->key);
		CHECK(q.data.wishes.empty() && q.pages->Asked() == Question::None);
		q.data.state.step = TitleStep::NoAnswer;
		q.Settle();
		CHECK(q.pages->Asked() == Question::None);
		q.data.state.service_away = false;
		q.Settle();
		CHECK(q.pages->Asked() == Question::NoAnswer);
	}
}

// How a title ended, which one, and why if that is known.
void HowATitleEnded() {
	{
		g_where = "outside Steam";
		Player p(By::Pad, [](MadeUpData& d) { d.Boxes(); d.state.problem = Problem::OutsideSteam; });
		CHECK(p.Says("Outside Steam", true) && p.Says("No controllers", true) && p.Find(Act::Answer, 1) == nullptr);
	}
	for (const auto& [problem, words]: {std::pair {Problem::Ended, "Game ended"}, {Problem::TitleCrashed, "Game crashed"}, {Problem::TitleClosed, "Game closed"}, {Problem::TitleStopped, "Game stopped"},
	                                    {Problem::NotStarted, "Not started"}, {Problem::NotClosed, "Not closed"}, {Problem::TvOnly, "TV only"}}) {
		g_where = words;
		Player p(By::Pad, [&](MadeUpData& d) { d.Connected(5); d.state.problem = problem; d.state.problem_title = "Orchard\n"; });
		CHECK(p.pages->Where() == Page::Library && p.Says(words, true) && p.Says("Orchard ", true) && p.Find(Act::Answer, 1) == nullptr);
		p.data.state.problem_note = "Full disk";
		p.Settle();
		CHECK(p.Says("Orchard ", true) && p.Says("Full disk", true));
		p.Press(p.Find(Act::Answer, 0));
		CHECK(p.pages->Asked() == Question::None && p.pages->Where() == Page::Library && p.data.wishes.size() == 1);
	}
}

void AStartThatFailed() {
	g_where = "not started";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(5); d.follows = false; });
	p.Send(Kind::Press);
	CHECK(p.data.wishes.back() == "start MADE10000");
	p.data.state.problem = Problem::NotStarted;
	p.Settle();
	CHECK(p.pages->Asked() == Question::Problem);
	p.Send(Kind::Press);
	p.data.state.step  = TitleStep::Starting; // at the TV
	p.data.state.title = "MADE10000";
	p.Settle();
	CHECK(p.pages->Asked() == Question::None);
	g_where = "another one than was started here";
	Player q(By::Pad, [](MadeUpData& d) { d.Connected(5); d.follows = false; });
	q.Send(Kind::Press);
	q.data.state.step  = TitleStep::Starting;
	q.data.state.title = "MADE10003";
	q.Settle();
	CHECK(q.pages->Asked() == Question::None);
	q.data.state.title = "MADE10000"; // the one, after all
	q.Settle();
	CHECK(q.pages->Asked() == Question::Starting);
}

void TheMiddle() {
	for (const bool searching: {false, true}) {
		g_where = searching ? "searching" : "no boxes";
		Player p(By::Pad, [&](MadeUpData& d) { d.state.searching = searching; });
		CHECK(Near(p.Find(Act::TypeAddress)->rect.CentreX(), 640));
		for (const auto& e: p.pages->Elements()) {
			CHECK((e.look != Look::Head && e.look != Look::Spinner) || (e.centred && Near(e.rect.CentreX(), 640)));
		}
	}
}

// ---- What is drawn

int Light(uint32_t colour) {
	return static_cast<int>((colour & 0xFF) + (colour >> 8 & 0xFF) + (colour >> 16 & 0xFF));
}

double Luminance(uint32_t colour) {
	const auto part = [&](int shift) {
		const double c = (colour >> shift & 0xFF) / 255.0;
		return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * part(0) + 0.7152 * part(8) + 0.0722 * part(16);
}

void FaultsAreAmber() {
	const auto amber = [](Player& p) {
		size_t      count = 0;
		const auto  drawn = p.Drawn();
		const Rect  r     = [&]() {
			for (const auto& e: p.pages->Elements()) {
				if (e.look == Look::Head) {
					return e.rect;
				}
			}
			return Rect {};
		}();
		for (float y = r.y; y < r.Bottom(); y += 1) {
			for (float x = r.x; x < r.Right(); x += 1) {
				count += p.At(drawn, x, y) == Style::AMBER ? 1 : 0;
			}
		}
		return count;
	};
	for (const auto problem: {Problem::NotFound, Problem::OtherKey, Problem::Busy, Problem::NoMemory, Problem::Lost, Problem::NotStarted, Problem::Ended, Problem::Unpaired, Problem::Crashed, Problem::TitleCrashed, Problem::TitleClosed, Problem::TitleStopped, Problem::NotClosed, Problem::TvOnly, Problem::OutsideSteam}) {
		g_where = "problem " + std::to_string(static_cast<int>(problem));
		Player p(By::Pad, [&](MadeUpData& d) { d.Boxes(); d.state.problem = problem; });
		CHECK(amber(p) > 50);
	}
	g_where = "a question";
	Player q(By::Pad, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); });
	q.AskClose();
	CHECK(amber(q) == 0);
}

void WatchOnlyIsDim() {
	g_where = "watch only";
	int light[2] = {};
	for (const bool may_start: {false, true}) {
		Player      p(By::Pad, [&](MadeUpData& d) { d.Connected(9); d.icon = 512; d.state.may_start = may_start; });
		const auto  drawn = p.Drawn();
		const Rect  r     = p.pages->Shown(*p.FindId("MADE10003"));
		for (float y = 20; y < 140; y += 5) {
			for (float x = 20; x < 140; x += 5) {
				light[may_start ? 1 : 0] += Light(p.At(drawn, r.x + x, r.y + y));
			}
		}
	}
	CHECK(light[0] > 0 && 2 * light[0] < light[1]);
}

void TheScrollBar() {
	for (const auto [width, height]: {std::pair {1280, 800}, {1920, 1080}, {3840, 2160}}) {
		g_where = "scroll bar at " + std::to_string(width);
		Player      p(By::Pad, [](MadeUpData& d) { d.Connected(60); }, width, height);
		const auto  drawn = p.Drawn();
		const Rect  view  = p.pages->View();
		size_t      wide  = 0;
		for (float x = view.Right() - Style::MARGIN + 6; x < view.Right(); x += 1 / p.pages->Scale()) {
			wide += (Luminance(p.At(drawn, x, view.y + 20)) + 0.05) / (Luminance(Style::GROUND) + 0.05) >= 4.5 ? 1 : 0;
		}
		CHECK(static_cast<float>(wide) >= 6 * p.pages->Scale());
	}
	g_where = "nothing to scroll";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(14); d.background = 0; });
	CHECK(p.At(p.Drawn(), p.pages->View().Right() - Style::MARGIN / 2, p.pages->View().y + 20) == Style::GROUND); // two whole rows
}

// An icon fills its square; another shape is whole and in the middle of it.
struct OneColour: MadeUpData {
	static constexpr uint32_t COLOUR = 0xFF20F040;

	int                                     width  = 512;
	int                                     height = 512;
	std::map<std::string, std::vector<int>> asked;

	bool Picture(const std::string& title, Art kind, int w, int h, TitlePicture& picture) override {
		if (kind != Art::Icon) {
			return false;
		}
		asked[title].push_back(w);
		CHECK(w == h);
		picture.width  = width;
		picture.height = height;
		picture.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
		for (size_t i = 0; i < picture.rgba.size(); i++) {
			picture.rgba[i] = static_cast<uint8_t>(COLOUR >> (i % 4 * 8));
		}
		return true;
	}
};

void SquarePictures() {
	for (const auto [width, height]: SIZES) {
		for (const auto [w, h]: {std::pair {512, 512}, {512, 768}, {768, 432}}) {
			g_where = std::to_string(w) + "x" + std::to_string(h) + " at " + std::to_string(width) + "x" + std::to_string(height);
			OneColour data;
			data.Connected(9);
			data.Run(TitleStep::Running);
			data.width  = w;
			data.height = h;
			for (auto& t: data.state.titles) {
				t.vr = false;
			}
			Pages pages(data);
			ImGui::SetCurrentContext(pages.Context());
			{
				Raster raster;
				for (uint64_t i = 1; i < 10; i++) {
					raster.Textures(pages.Frame(width, height, i * 300'000));
				}
				std::vector<uint32_t> drawn;
				raster.Draw(pages.Frame(width, height, 3'300'000), width, height, 0, drawn);
				int seen = 0;
				for (const auto& e: pages.Elements()) {
					const bool card = e.look == Look::Picture;
					if (!card && e.look != Look::Tile) {
						continue;
					}
					const float s     = pages.Scale();
					const Rect  r     = pages.Shown(e);
					const float side  = (card ? r.w : r.w - 2 * Style::TILE_PAD) * s;
					const float left  = (card ? r.x : r.x + Style::TILE_PAD) * s;
					const float top   = (card ? r.y : r.y + Style::TILE_PAD) * s;
					if (top + side > pages.View().Bottom() * s) {
						continue;
					}
					CHECK(!card || r.w == r.h);
					int x0 = width, x1 = 0, y0 = height, y1 = 0;
					for (int y = static_cast<int>(r.y * s); y < static_cast<int>(r.Bottom() * s); y++) {
						for (int x = static_cast<int>(r.x * s); x < static_cast<int>(r.Right() * s); x++) {
							if (drawn[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] == OneColour::COLOUR) {
								x0 = std::min(x0, x);
								x1 = std::max(x1, x + 1);
								y0 = std::min(y0, y);
								y1 = std::max(y1, y + 1);
							}
						}
					}
					const float most   = static_cast<float>(std::max(w, h));
					const float want_w = side * static_cast<float>(w) / most;
					const float want_h = side * static_cast<float>(h) / most;
					CHECK(std::abs(static_cast<float>(x1 - x0) - want_w) <= 2.5f && std::abs(static_cast<float>(y1 - y0) - want_h) <= 2.5f);
					CHECK(std::abs(static_cast<float>(x0 + x1) / 2 - left - side / 2) <= 2 && std::abs(static_cast<float>(y0 + y1) / 2 - top - side / 2) <= 2);
					// Beside an icon there is nothing, not even in its round corners.
					const uint32_t corner = drawn[static_cast<size_t>(top + 0.5f) * static_cast<size_t>(width) + static_cast<size_t>(left + 0.5f)];
					CHECK(w != h || card || corner == Style::GROUND);
					seen++;
				}
				CHECK(seen >= 8);
			}
			ImGui::SetCurrentContext(pages.Context());
		}
	}
	g_where = "about as wide as before";
	for (const auto [width, height]: SIZES) {
		Player p(By::Pad, [](MadeUpData& d) { d.Connected(60); }, width, height);
		const Rect r = p.Focused()->rect;
		CHECK(r.w >= 146 && r.w <= 200);
	}
}

void PicturesGrow() {
	g_where = "from the running title's place to a tile";
	OneColour data;
	data.Connected(9);
	data.Run(TitleStep::Running);
	Pages pages(data);
	ImGui::SetCurrentContext(pages.Context());
	{
		Raster   raster;
		uint64_t now    = 0;
		const auto look = [&](int width, int height) {
			for (int i = 0; i < 12; i++) {
				raster.Textures(pages.Frame(width, height, now += 300'000));
			}
		};
		look(1280, 800);
		const auto& first = data.asked["MADE10000"];
		CHECK(first.size() == 1 && first[0] == 96);
		data.state.step = TitleStep::None;
		data.state.title.clear();
		look(1280, 800);
		CHECK(first.size() == 2 && first[1] >= 140);
		g_where           = "a window that becomes larger";
		const auto& other = data.asked["MADE10003"];
		CHECK(other.size() == 1);
		look(3840, 2160);
		CHECK(other.size() == 2 && other[1] >= 3 * 140);
		CHECK(pages.TitlePictures().Count() == 9); // the old ones are gone
		look(1280, 800);
		look(1400, 860);
		CHECK(other.size() == 2);
	}
	ImGui::SetCurrentContext(pages.Context());
	g_where = "a tall window shows more than are kept";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(300); }, 1080, 1920);
	for (int i = 0; i < 60; i++) {
		p.Frame();
	}
	size_t seen = 0;
	for (const auto& e: p.pages->Elements()) {
		seen += e.look == Look::Tile && p.pages->Shown(e).y < p.pages->View().Bottom() ? 1 : 0;
	}
	CHECK(seen > Pictures::KEPT && p.pages->TitlePictures().Count() == seen);
}

// Wherever the page comes to rest, it ends between two rows or in a picture, and what has the focus is whole; while it moves, no name is cut either.
// Nothing more comes below: the last tiles stand at the lower edge.
bool AtTheEnd(const Player& p) {
	float last = 0;
	for (const auto& e: p.pages->Elements()) {
		last = e.look == Look::Tile ? std::max(last, p.pages->Shown(e).Bottom()) : last;
	}
	return Near(last, p.pages->View().Bottom() - 8);
}

// The titles begin right under the tabs, and the end of the list is the end, however the player gets there.
void WhereTheListEnds() {
	for (const auto [width, height]: {std::pair {1280, 720}, {1280, 800}, {1920, 1080}, {2560, 1440}, {3840, 2160}}) {
		for (const size_t titles: {1, 7, 8, 16, 200}) {
			for (const int kind: {0, 1, 2}) { // nothing runs; one does; watch only
				for (const By way: {By::Pad, By::Keys, By::Pointer}) {
					g_where = std::to_string(titles) + " titles at " + std::to_string(width) + "x" + std::to_string(height) + ", kind " + std::to_string(kind) + ", " + NameOf(way);
					Player p(way, [&](MadeUpData& d) {
						d.Connected(titles);
						d.icon = 8;
						kind == 1 ? d.Run(TitleStep::Running) : void();
						d.state.may_start = kind != 2;
					}, width, height);
					const auto tiles = [&](bool last) {
						const Element* found = nullptr;
						for (const auto& e: p.pages->Elements()) {
							found = e.look == Look::Tile && (found == nullptr || (last && e.rect.y > found->rect.y)) ? &e : found;
						}
						return found != nullptr ? p.pages->Shown(*found) : Rect {};
					};
					const auto wheel = [&](float y) {
						PageEvent e;
						e.kind = Kind::Scroll;
						e.y    = y;
						p.Send(e);
					};
					if (way == By::Pointer) { // (without the line of help the page is higher)
						p.At(Kind::Point, 2, 2);
						p.At(Kind::Point, 20, 20);
					}
					const Rect  view  = p.pages->View();
					const float above = kind == 1 ? Style::BAND + 16 : kind == 2 ? 40.0f : 0.0f;
					if (titles == 1 && kind == 1) { // it is the card
						CHECK(tiles(false).w == 0);
						continue;
					}
					const Rect first = tiles(false);
					CHECK(Near(first.y, view.y + 8 + above));
					const bool fits = tiles(true).Bottom() + 8 <= view.Bottom() + 0.5f;
					CHECK(fits || titles > 8);
					CHECK(!fits || titles <= 16);
					const auto ends = [&]() {
						const Rect last = tiles(true);
						CHECK(fits ? tiles(false).y == first.y : AtTheEnd(p) && last.y >= view.y);
						for (const auto& e: p.pages->Elements()) { // as many as there is room for
							CHECK(fits || e.look != Look::Tile || p.pages->Shown(e).y <= view.Bottom());
						}
					};
					if (way == By::Pointer) {
						for (int i = 0; i < 12; i++) {
							wheel(1);
						}
						ends();
						wheel(1);
						ends();
						wheel(-0.05f);
						CHECK(fits ? tiles(false).y == first.y : tiles(true).Bottom() > view.Bottom() - 8);
						for (int i = 0; i < 14; i++) {
							wheel(-1);
						}
						CHECK(tiles(false).y == first.y);
						continue;
					}
					const auto whole = [&]() {
						const auto* e = p.Focused();
						const Rect  r = p.pages->Shown(*e);
						CHECK(!e->scrolls || (r.y >= view.y && r.Bottom() <= view.Bottom()));
					};
					for (int i = 0; i < 32; i++) {
						p.Move(Direction::Down);
						whole();
					}
					ends();
					if (!fits) { // the row above is there too, and nothing moves for it
						const float at = tiles(true).y;
						p.Move(Direction::Up);
						whole();
						CHECK(tiles(true).y == at || at - view.y < tiles(true).h);
					}
					wheel(1); // a stick
					ends();
					for (int i = 0; i < 32 && !p.Focused()->header; i++) {
						p.Move(Direction::Up);
						whole();
					}
					CHECK(tiles(false).y == first.y && p.Focused()->marked);
				}
			}
		}
	}
	for (const int page: {0, 1}) { // the others end as they began
		g_where = page == 0 ? "many systems" : "settings";
		Player p(By::Pointer, [&](MadeUpData& d) {
			d.Connected(1);
			for (int i = 0; i < 12; i++) {
				d.state.systems.push_back({"more" + std::to_string(i), "Another " + std::to_string(i), true, true, ""});
			}
		});
		p.Press(p.Find(Act::GoTo, static_cast<int>(page == 0 ? Page::Systems : Page::Settings)));
		for (int i = 0; i < 6; i++) {
			PageEvent e;
			e.kind = Kind::Scroll;
			e.y    = 1;
			p.Send(e);
		}
		float last = 0;
		for (const auto& e: p.pages->Elements()) {
			last = e.scrolls ? std::max(last, p.pages->Shown(e).Bottom()) : last;
		}
		CHECK(Near(last, p.pages->View().Bottom() - 8));
	}
}

// A pointer needs no line of help, so the page goes down to the edge; and nothing jumps when another way of input takes over.
void TheLineOfHelp() {
	PageEvent key;
	key.kind = Kind::Digit; // that does nothing here
	PageEvent point;
	point.kind = Kind::Point;
	point.by   = By::Pointer;
	for (const auto [width, height]: SIZES) {
		for (const int page: {0, 1, 2}) {
			for (const bool end: {false, true}) {
				g_where = "page " + std::to_string(page) + " at " + std::to_string(width) + "x" + std::to_string(height) + (end ? ", at its end" : "");
				Player p(By::Pad, [&](MadeUpData& d) {
					d.Connected(60);
					d.icon = 8;
					for (int i = 0; i < 30; i++) {
						d.state.systems.push_back({"more" + std::to_string(i), "Another " + std::to_string(i), true, true, ""});
					}
				}, width, height);
				if (page != 1) {
					p.Press(p.Find(Act::GoTo, page));
				}
				PageEvent wheel;
				wheel.kind = Kind::Scroll;
				wheel.y    = 1;
				for (int i = 0; i < (end ? 40 : 0); i++) {
					p.Send(wheel);
				}
				const float bottom = static_cast<float>(height) / p.pages->Scale();
				const auto  first  = [&]() {
					for (const auto& e: p.pages->Elements()) {
						if (e.scrolls) {
							return p.pages->Shown(e).y;
						}
					}
					return 0.0f;
				};
				const auto places = [&]() {
					std::string all;
					for (const auto& e: p.pages->Elements()) {
						all += std::to_string(e.key) + ":" + std::to_string(e.rect.x) + "," + std::to_string(e.rect.y) + "," + std::to_string(e.rect.w) + "," + std::to_string(e.rect.h) + ";";
					}
					return all;
				};
				const std::string before = places();
				const float       at     = first();
				CHECK(Near(p.pages->View().Bottom(), bottom - Style::BOTTOM));
				const bool hides = end && at < p.pages->View().y; // there is an end to glide to
				float      last  = at;
				for (const float x: {0.001f, 0.02f}) { // (in the margin: nothing is pointed at)
					point.x = x;
					point.y = 0.5f;
					p.pages->Take(point);
					p.Frame();
				}
				for (int i = 0; i < 100; i++) {
					CHECK(first() >= last - 0.01f && first() - last < Style::BOTTOM / 3);
					last = first();
					p.Frame();
				}
				CHECK(places() == before && Near(p.pages->View().Bottom(), bottom));
				CHECK(hides ? first() > at && first() - at <= Style::BOTTOM + 0.5f : Near(first(), at));
				key.by = By::Keys;
				p.pages->Take(key);
				p.Frame();
				CHECK(places() == before && Near(p.pages->View().Bottom(), bottom - Style::BOTTOM));
			}
		}
	}
	g_where = "it is gone, and what is on the page is seen there";
	Player     p(By::Pointer, [](MadeUpData& d) { d.Connected(1); d.background = 0; for (int i = 0; i < 12; i++) { d.state.systems.push_back({"more" + std::to_string(i), "Another", true, true, ""}); } });
	const auto lower = [&]() { // the same as the page above it, from left to right
		const auto drawn = p.Drawn();
		int        other = 0;
		for (float y = 800 - Style::BOTTOM; y < 800; y += 1) {
			for (float x = 0; x < 200; x += 1) { // beside the cards
				other += p.At(drawn, x, y) != Style::GROUND ? 1 : 0;
			}
		}
		return other;
	};
	p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Systems)));
	CHECK(lower() == 0);
	const auto drawn = p.Drawn();
	int        card  = 0;
	for (float y = 800 - Style::BOTTOM; y < 800; y += 1) {
		card += p.At(drawn, 640, y) == Style::PANEL ? 1 : 0;
	}
	CHECK(card > 20);
	key.by = By::Keys;
	p.pages->Take(key);
	p.Frame();
	CHECK(lower() > 100);
}

// Whatever the name's length and the window's size, and however quick the hand: a press counts wherever a button has lain for long enough.
void EveryPressCounts() {
	std::mt19937 random(5);
	PageEvent    e;
	e.by = By::Pointer;
	for (size_t n = 0; n < 160; n++) {
		const auto [width, height] = SIZES[n % SIZES.size()];
		std::string name;
		while (name.size() < 1 + n % 23) {
			name += "abcdefghijklmnopqrstuvwxyz0123456789-ABCW "[random() % 42];
		}
		for (const int how: {0, 1, 2, 3}) { // there and pressed in one frame; the pointer rests there first; only the press, as of a finger; it moves on in the frame of the press
			for (const int which: {0, 1, 2, 3}) { // the system's name; a tab; the button beside the system; a title
				g_where = "\"" + name + "\" at " + std::to_string(width) + "x" + std::to_string(height) + ", how " + std::to_string(how) + ", which " + std::to_string(which);
				Player p(By::Pointer, [&](MadeUpData& d) { d.Connected(16); d.icon = 8; d.state.systems[0].name = name; }, width, height);
				if (which == 2) {
					p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Systems)));
				}
				p.Settle();
				p.Frame();
				const auto* to = which == 0 ? p.Find(Act::AskDisconnect, 0) : which == 1 ? p.Find(Act::GoTo, static_cast<int>(Page::Settings)) : which == 2 ? p.Find(Act::AskDisconnect, 1) : p.FindId("MADE10003");
				CHECK(to != nullptr);
				const Rect r    = p.pages->Shown(*to);
				const auto send = [&](Kind kind) {
					e.kind = kind;
					p.pages->Take(e);
				};
				e.x = (r.x + r.w * static_cast<float>(random() % 80 + 10) / 100) * p.pages->Scale() / static_cast<float>(width);
				e.y = (r.y + r.h * static_cast<float>(random() % 80 + 10) / 100) * p.pages->Scale() / static_cast<float>(height);
				if (how != 2) {
					send(Kind::Point);
				}
				for (int i = 0; i < (how == 1 ? 30 : 0); i++) {
					p.Frame();
				}
				send(Kind::PointerPress);
				if (how == 3) {
					e.x += 1 / static_cast<float>(width);
					send(Kind::Point);
				}
				p.Frame();
				CHECK(p.pages->Pressed() != nullptr && std::string(p.pages->Pressed()) == "taken");
				if (how == 2) {
					send(Kind::PointerGone);
				}
				p.Frame();
				CHECK(p.pages->Pressed() == nullptr);
				CHECK(which == 1 ? p.pages->Where() == Page::Settings : which == 3 ? p.data.wishes.size() == 1 : p.pages->Asked() == Question::Disconnect);
			}
		}
	}
}

void Disconnecting() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		for (const bool headset: {false, true}) {
			for (const bool runs: {false, true}) {
				for (const int from: {0, 1, 2, 3, 4}) { // the name above the library, the settings, the systems; the button beside the system; the panel
					if (from == 4 && !runs) {
						continue;
					}
					g_where = "disconnect from " + std::to_string(from) + (runs ? ", while a title runs, " : ", ") + NameOf(way) + (headset ? ", in a headset" : "");
					Player p(way, [&](MadeUpData& d) {
						d.Connected(9);
						d.state.headset = headset;
						runs ? d.Run(TitleStep::Running) : void();
						d.state.show = from == 4 ? Show::Panel : Show::Pages;
					});
					if (from >= 1 && from <= 3) {
						p.Press(p.Find(Act::GoTo, static_cast<int>(from == 1 ? Page::Settings : Page::Systems)));
					}
					const auto* button = p.Find(Act::AskDisconnect, from < 3 ? 0 : 1);
					CHECK(button != nullptr && button->enabled && button->header == (from < 3) && button->text == (from < 3 ? "Living room" : "Disconnect") && button->verb == Text::Disconnect);
					const uint64_t key  = button->key;
					const Page     page = p.pages->Where();
					p.Press(key);
					CHECK(p.pages->Asked() == Question::Disconnect && p.Says("Living room", true) && p.data.wishes.empty());
					CHECK(p.Find(Act::Answer, 0)->text == "Disconnect" && p.Find(Act::Answer, 1)->text == "Cancel" && p.Find(Act::Answer, 2) == nullptr);
					p.Press(p.Choice("Cancel"));
					CHECK(p.pages->Asked() == Question::None && p.pages->Where() == page && p.data.wishes.empty() && (way == By::Pointer || p.FocusKey() == key));
					if (way != By::Pointer) {
						p.Send(Kind::Press);
						p.Send(Kind::Back);
						CHECK(p.pages->Asked() == Question::None && p.data.wishes.empty() && p.FocusKey() == key);
					}
					p.Press(key);
					p.Press(p.Choice("Disconnect"));
					CHECK(p.data.wishes.size() == 1 && p.data.wishes[0] == "disconnect" && p.pages->Where() == Page::Systems && p.pages->Asked() == Question::None);
					CHECK(p.Find(Act::AskDisconnect) == nullptr && p.FindId("living")->value == "Ready" && !p.Find(Act::GoTo, static_cast<int>(Page::Library))->enabled);
					CHECK(way == By::Pointer || p.Focused()->id == "living");
					if (from % 2 == 0) {
						p.Frame(60'000'000);
						CHECK(p.data.wishes.size() == 1);
					}
					p.Press(p.FindId("living")); // the next press counts, as nothing has ended
					CHECK(p.data.wishes.size() == 2 && p.data.wishes[1] == "connect living");
				}
			}
		}
	}
	g_where = "the connection goes while it is asked";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(9); });
	p.Press(p.Find(Act::AskDisconnect));
	p.data.state.link = LinkStep::Connecting;
	p.Settle();
	CHECK(p.pages->Asked() == Question::Connecting);
	p.data.state.link = LinkStep::Connected;
	p.Settle();
	CHECK(p.pages->Asked() == Question::None && p.pages->Where() == Page::Library && p.data.wishes.empty());
	g_where = "from a title the way up leads to the tabs, and not to the system";
	Player u(By::Pad, [](MadeUpData& d) { d.Connected(9); });
	for (int i = 0; i < 6; i++) {
		u.Move(Direction::Right);
	}
	u.Move(Direction::Up);
	CHECK(u.Focused()->act == Act::GoTo && u.Focused()->marked);
	u.Move(Direction::Right);
	u.Move(Direction::Right);
	CHECK(u.Focused()->act == Act::AskDisconnect);
	u.Move(Direction::Down);
	CHECK(u.Focused()->id == "MADE10006");
	g_where = "a title that was starting is not watched after it";
	Player s(By::Pad, [](MadeUpData& d) { d.Connected(1); });
	s.Send(Kind::Press);
	s.Send(Kind::Back);
	s.Press(s.Find(Act::AskDisconnect));
	s.Send(Kind::Press);
	s.data.Connected(1);
	s.data.Run(TitleStep::Loading);
	s.Settle();
	CHECK(s.pages->Where() == Page::Library && s.pages->Asked() == Question::None);
}

void WholeRows() {
	for (const auto [width, height]: SIZES) {
		for (const int kind: {0, 1, 2, 3}) {
			for (const size_t titles: {15, 23, 60}) {
				g_where = std::to_string(titles) + " titles at " + std::to_string(width) + "x" + std::to_string(height) + ", kind " + std::to_string(kind);
				Player p(
					By::Pad,
					[&](MadeUpData& d) {
						d.Connected(titles);
						if (kind == 1 || kind == 3) {
							d.Run(TitleStep::Running);
						}
						d.state.may_start = kind < 2;
					},
					width, height);
				size_t     whole = 0;
				const auto look  = [&]() {
					const Rect       view = p.pages->View();
					std::set<float>  rows;
					for (const auto& e: p.pages->Elements()) {
						if (e.look != Look::Tile) {
							continue;
						}
						const Rect  r    = p.pages->Shown(e);
						const float end  = r.y + r.w - Style::TILE_PAD + Style::TILE_GAP + Style::TILE_NAME;
						CHECK(r.y >= view.y || end <= view.y || AtTheEnd(p));
						CHECK(end <= view.Bottom() || r.y + 0.95f * r.w >= view.Bottom());
						if (r.y >= view.y && r.Bottom() <= view.Bottom()) {
							rows.insert(r.y);
						}
					}
					whole = std::max(whole, rows.size());
				};
				look();
				for (const auto way: {Direction::Down, Direction::Up}) {
					for (int i = 0; i < 12; i++) {
						p.Move(way);
						look();
					}
				}
				CHECK(whole >= 2 || titles < 15);
				if (width == 1280 && titles == 60) {
					CHECK(whole >= 3);
				}
			}
		}
	}
	g_where = "1920x1080, while one runs";
	Player r(By::Pad, [](MadeUpData& d) { d.Connected(60); d.Run(TitleStep::Running); }, 1920, 1080);
	size_t seen = 0;
	for (const auto& e: r.pages->Elements()) {
		seen += e.look == Look::Tile && r.pages->Shown(e).Bottom() <= r.pages->View().Bottom() ? 1 : 0;
	}
	CHECK(seen == 14); // two whole rows
	g_where = "a wheel";
	Player p(By::Pointer, [](MadeUpData& d) { d.Connected(60); d.pictures = false; }, 1280, 720);
	int cut = 0;
	for (int i = 0; i < 40; i++) {
		PageEvent wheel;
		wheel.kind = Kind::Scroll;
		wheel.y    = 0.03f;
		p.Send(wheel);
		const auto drawn = p.Drawn();
		const Rect view  = p.pages->View();
		for (const auto& e: p.pages->Elements()) {
			if (e.look != Look::Tile || e.key == p.FocusKey()) {
				continue;
			}
			const Rect  t    = p.pages->Shown(e);
			const float name = t.y + t.w - Style::TILE_PAD + Style::TILE_GAP;
			for (const float edge: {view.y + 1, view.Bottom() - 2}) {
				if (name + 1 < edge && name + Style::TILE_NAME - 1 > edge) {
					cut++;
					for (float x = t.x; x < t.Right(); x += 1) {
						CHECK(Light(p.At(drawn, x, edge)) <= Light(Style::GROUND) + 60);
					}
				}
			}
		}
	}
	CHECK(cut > 20);
}

// ---- Faults that the second look found

// The pointer rests on the arrow first, as every hand does.
void ArrowsUnderAPointer() {
	for (const int which: {SETTING_CONTROLLERS, SETTING_SWAP, SETTING_PADS_BEHIND, SETTING_TRACKPADS, SETTING_GYRO, SETTING_CLICK, SETTING_PICTURE, SETTING_FULLSCREEN, SETTING_FRAME_RATE, SETTING_BITRATE, SETTING_HDR, SETTING_FULL_COLOUR, SETTING_BRIGHTNESS, SETTING_TONE, SETTING_TV, SETTING_SOUND, SETTING_MUTE_BEHIND, SETTING_WARNS}) {
		for (const Act act: {Act::Change, Act::ChangeBack}) {
			for (const int rests: {1, 3, 30, 300}) {
				g_where = "setting " + std::to_string(which) + (act == Act::Change ? ", on, " : ", back, ") + std::to_string(rests) + " frames";
				Player p(By::Pointer, [](MadeUpData& d) { d.Connected(5); d.state.screen_hdr = d.state.trackpads = d.state.deck = d.state.clicks = d.state.tv_row = d.state.tv_known = true; });
				p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
				const auto place = [&]() {
					for (const auto& e: p.pages->Elements()) {
						if (e.look == Look::Arrow && e.act == act && e.which == which) {
							return p.pages->Shown(e);
						}
					}
					return Rect {};
				};
				PageEvent e;
				e.by   = By::Pointer;
				e.kind = Kind::Scroll; // to the last ones
				e.y    = 0.15f;
				for (int i = 0; i < 10 && place().Bottom() > p.pages->View().Bottom(); i++) {
					p.Send(e);
				}
				p.Settle();
				const Rect arrow = place();
				CHECK(arrow.h > 0 && arrow.Bottom() <= p.pages->View().Bottom());
				for (const float beside: {40.0f, 0.0f}) {
					e.kind = Kind::Point;
					e.x    = (arrow.CentreX() - beside) / 1280;
					e.y    = arrow.CentreY() / 800;
					p.pages->Take(e);
					p.Frame();
				}
				for (int i = 0; i < std::max(rests, 16); i++) {
					p.Frame();
				}
				CHECK(p.data.wishes.empty());
				e.kind = Kind::PointerPress;
				p.pages->Take(e);
				p.Frame();
				CHECK(p.data.wishes.size() == 1);
			}
		}
	}
}

// Whoever plays presses on when the title ends or hangs, and none of that may do anything here.
void StillPlaying() {
	PageEvent press;
	press.kind = Kind::Press;
	press.by   = By::Pad;
	const auto runs  = [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); };
	const auto ended = [](MadeUpData& d) {
		d.state.step = TitleStep::None;
		d.state.title.clear();
	};
	const auto unseen = [&](MadeUpData& d) {
		runs(d);
		d.state.show = Show::Nothing;
	};
	// It ends; and that is said; it ended before the pages come; and they have never seen it run; no answer, with the button alone, and steering too.
	for (const int how: {0, 1, 2, 3, 4, 5}) {
		const bool ends = how < 4;
		for (const int every: {130, 300, 450}) {
			g_where = "still playing, " + std::to_string(how) + ", every " + std::to_string(every) + " ms";
			Player p(By::Pad, how == 3 ? std::function<void(MadeUpData&)>(unseen) : runs);
			p.data.state.show = Show::Nothing;
			p.Settle();
			if (ends) {
				ended(p.data);
				p.data.state.show    = how >= 2 ? Show::Nothing : Show::Pages;
				p.data.state.problem = how == 1 ? Problem::Ended : Problem::None;
			} else {
				p.data.state.step = TitleStep::NoAnswer;
			}
			if (every > 250 && !ends) { // (that slowly, the question has been seen)
				continue;
			}
			const auto focus = [&]() { return p.Focused() != nullptr ? p.Focused()->text : std::string(); };
			p.Frame(10'000);
			const std::string first = focus();
			for (int ms = 20; ms < 3000; ms += 10) {
				if (ms % every == 0) {
					p.pages->Take(press);
				}
				if ((how == 5 && ms % 90 == 0) || (ends && ms % 240 == 0)) {
					PageEvent stick = press;
					stick.kind      = Kind::Move;
					stick.direction = Direction::Right;
					stick.down      = ms % 20 == 0;
					p.pages->Take(stick);
				}
				if (ms % 390 == 0) {
					PageEvent back = press;
					back.kind      = Kind::Back;
					p.pages->Take(back);
				}
				if (ends && ms % 210 == 0) {
					PageEvent shoulder = press;
					shoulder.kind      = Kind::Tab;
					shoulder.down      = ms % 420 == 0;
					p.pages->Take(shoulder);
				}
				if (ends && ms % 330 == 0) {
					PageEvent erase = press;
					erase.kind      = Kind::Text;
					erase.character = '\b';
					p.pages->Take(erase);
				}
				p.Frame(10'000);
				CHECK(p.data.wishes.empty() && focus() == first && p.pages->Where() == Page::Library);
			}
			for (int i = 0; i < 110; i++) {
				p.Frame(10'000);
			}
			p.pages->Take(press); // and now they mean it
			p.Frame();
			CHECK(p.data.wishes.size() == 1);
		}
	}
	for (const int every: {130, 400, 490}) {
		for (const bool seen: {false, true}) {
			g_where = std::string("they press on") + (seen ? "" : ", never seen to run") + ", every " + std::to_string(every) + " ms";
			Player p(By::Pad, seen ? std::function<void(MadeUpData&)>(runs) : unseen);
			ended(p.data);
			p.Frame(10'000);
			int ms = 0;
			while (p.data.wishes.empty() && ms < 5000) {
				ms += 10;
				if (ms % every == 0) {
					p.pages->Take(press);
				}
				p.Frame(10'000);
			}
			CHECK(ms >= 3000 && ms < 3000 + every);
		}
	}
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		for (const int ms: {20, 260, 600, 950, 1050}) {
			g_where = std::string("one press, ") + NameOf(way) + ", " + std::to_string(ms) + " ms after the end";
			Player p(way, runs);
			CHECK(p.Reach(p.Find(Act::PickRunning)->key));
			const Rect tile = [&]() {
				Player q(way, [](MadeUpData& d) { d.Connected(9); });
				return q.pages->Shown(*q.FindId("MADE10000"));
			}();
			ended(p.data);
			for (int at = 0; at < ms; at += 10) {
				p.Frame(10'000);
			}
			PageEvent e = press;
			e.by        = way;
			e.kind      = way == By::Pointer ? Kind::PointerPress : Kind::Press;
			e.x         = tile.CentreX() / 1280;
			e.y         = tile.CentreY() / 800;
			p.pages->Take(e);
			p.Frame(10'000);
			CHECK(p.data.wishes.size() == (ms > 1000 ? 1 : 0));
		}
	}
	g_where = "one that was closed here is started again at once";
	Player c(By::Pad, runs);
	c.AskClose();
	c.Press(c.Find(Act::Answer, 1));
	c.data.Go();
	c.Frame();
	c.Frame(260'000);
	c.pages->Take(press);
	c.Frame();
	CHECK(c.data.wishes.back() == "start MADE10000");
}

// A finger comes down where something else lay a moment ago, while the focus is elsewhere.
void TapsWhileTheListMoves() {
	PageEvent tap;
	tap.kind = Kind::PointerPress;
	tap.by   = By::Pointer;
	const auto on = [&](const Player& p, const Element* e) {
		CHECK(e != nullptr);
		const Rect r = p.pages->Shown(*e);
		tap.x        = r.CentreX() / 1280;
		tap.y        = r.CentreY() / 800;
	};
	PageEvent gone;
	gone.kind = Kind::PointerGone;
	gone.by   = By::Pointer;
	const auto on_tab = [&](Player& p) { // the focus
		for (const Page page: {Page::Settings, Page::Library}) {
			p.Press(p.Find(Act::GoTo, static_cast<int>(page)));
			p.Send(gone);
		}
		p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Library)));
		p.Send(gone);
		p.data.wishes.clear();
	};
	g_where = "a tap where a title begins to lie";
	Player a(By::Pointer, [](MadeUpData& d) { d.Connected(40); });
	on_tab(a);
	on(a, a.FindId("MADE10003"));
	a.data.state.titles.push_back({"NEWEST", "Newest", 5000, false});
	a.pages->Take(tap);
	a.Frame();
	a.pages->Take(tap);
	a.Frame();
	CHECK(a.data.wishes.empty() && a.pages->Asked() == Question::None);
	a.Settle();
	a.pages->Take(tap);
	a.Frame();
	CHECK(a.data.wishes.size() == 1 || a.pages->Asked() == Question::HowToPlay);

	g_where = "a tap on a title as another one starts at the TV";
	Player b(By::Pointer, [](MadeUpData& d) { d.Connected(40); });
	on_tab(b);
	on(b, b.FindId("MADE10008"));
	b.data.state.step  = TitleStep::Running;
	b.data.state.title = "MADE10001";
	b.pages->Take(tap);
	b.Frame();
	CHECK(b.data.wishes.empty() && b.pages->Asked() == Question::None);

	g_where = "a tap on a box as another one goes";
	Player c(By::Pointer, [](MadeUpData& d) { d.Boxes(); });
	c.Press(c.Find(Act::GoTo, static_cast<int>(Page::Systems)));
	c.Send(gone);
	on(c, c.FindId("living"));
	c.data.state.systems.erase(c.data.state.systems.begin());
	c.data.state.systems[1].used_by.clear(); // the one that comes to lie there
	c.pages->Take(tap);
	c.Frame();
	CHECK(c.data.wishes.empty() && c.pages->Where() == Page::Systems);
}

void ASystemThatComesAndGoes() {
	for (const uint64_t every_us: {16'000, 100'000, 200'000}) {
		g_where = "every " + std::to_string(every_us / 1000) + " ms";
		Player    p(By::Pointer, [](MadeUpData& d) { d.Boxes(); });
		const auto tap = [&](uint64_t key, bool cross = false) {
			const Rect r = p.pages->Shown(*p.Find(key, cross));
			PageEvent  e;
			e.kind = Kind::PointerPress;
			e.by   = By::Pointer;
			e.x    = r.CentreX() / 1280;
			e.y    = r.CentreY() / 800;
			p.pages->Take(e);
		};
		const auto blinks = [&]() {
			for (int i = 0; i < 40; i++) {
				p.data.state.systems[1].here = !p.data.state.systems[1].here;
				p.Frame(every_us);
			}
		};
		blinks();
		p.data.state.systems[1].here = false;
		p.Frame();
		tap(p.Find(Act::TypeAddress)->key);
		p.data.state.systems[1].here = true; // and lies there now
		p.Frame();
		CHECK(p.pages->Where() == Page::Systems && p.pages->Asked() == Question::None && p.data.wishes.empty());
		blinks();
		tap(p.FindId("living")->key, true);
		p.Frame();
		CHECK(p.pages->Asked() == Question::Unpair);
		p.Press(p.Find(Act::Answer, 0));
		blinks();
		tap(p.FindId("living")->key);
		p.Frame();
		CHECK(p.pages->Asked() == Question::Connecting && p.data.wishes.size() == 1 && p.data.wishes[0] == "connect living");
	}
}

void WhichOneTheySawRunning() {
	g_where = "the app leaves the last title's id";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(9); d.state.title = "MADE10004"; });
	p.Press(p.FindId("MADE10002"));
	CHECK(p.pages->Asked() == Question::HowToPlay);
	p.data.state.step = TitleStep::Running; // at the TV
	p.Send(Kind::Press);
	CHECK(p.pages->Asked() == Question::None && p.data.wishes.empty());

	const auto runs = [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); };
	g_where = "closed";
	Player q(By::Pad, runs);
	q.AskClose();
	q.Press(q.Find(Act::Answer, 1));
	CHECK(q.data.wishes.back() == "close MADE10000");
	for (const bool vr: {false, true}) {
		g_where = vr ? "another one in VR" : "another one";
		Player s(By::Pad, runs);
		s.Press(s.FindId(vr ? "MADE10002" : "MADE10003"));
		s.Press(s.Find(Act::Answer, 1));
		if (vr) {
			CHECK(s.pages->Asked() == Question::HowToPlay);
			s.Press(s.Find(Act::Answer, 0));
		}
		CHECK(s.data.wishes.back() == (vr ? "start MADE10002 in VR instead of MADE10000" : "start MADE10003 instead of MADE10000"));
	}
	g_where = "none ran";
	Player n(By::Pad, [](MadeUpData& d) { d.Connected(9); d.state.title = "MADE10004"; });
	n.Press(n.FindId("MADE10003"));
	CHECK(n.data.wishes.back() == "start MADE10003");
	g_where = "ended from outside";
	Player e(By::Pad, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::NoAnswer); });
	e.Press(e.Find(Act::Answer, 1));
	CHECK(e.data.wishes.back() == "end MADE10000");
}

void TheTitleEndsAndNobodySays() {
	g_where = "Show::Nothing stays when the title has ended";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(5); d.Run(TitleStep::Running); d.state.show = Show::Nothing; });
	CHECK(p.pages->Alone());
	p.data.state.step = TitleStep::None;
	p.data.state.title.clear();
	p.Settle();
	CHECK(!p.pages->Alone() && p.Frame()->TotalVtxCount > 0 && p.pages->Where() == Page::Library);
}

// Whoever picks a system sees its titles, the one that runs first, and says what is to become of it.
void TheTitleThatRuns() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		for (const bool headset: {false, true}) {
			const std::string who = std::string(", ") + NameOf(way) + (headset ? ", in a headset" : "");
			g_where               = "a system is picked" + who;
			Player p(way, [&](MadeUpData& d) { d.Boxes(); d.state.headset = headset; });
			p.Press(p.FindId("living"));
			p.data.Go();
			p.data.state.step  = TitleStep::Running;
			p.data.state.title = "MADE10006"; // not the last one that was played
			p.Settle();
			const auto* card = p.Find(Act::PickRunning);
			CHECK(p.pages->Where() == Page::Library && p.pages->Asked() == Question::None && !p.pages->Alone() && card != nullptr && p.Says("Running"));
			CHECK(way == By::Pointer || p.Focused() == card);
			for (const auto& e: p.pages->Elements()) {
				CHECK(e.act != Act::PickTitle || (e.id != "MADE10006" && e.rect.y >= card->rect.Bottom()));
			}
			p.Press(card);
			CHECK(p.pages->Asked() == Question::PlayOrClose && p.Says("Running", true) && p.Says(p.data.state.titles[6].name, true));
			CHECK(p.Find(Act::Answer, 0)->text == "Play" && p.Find(Act::Answer, 1)->text == "Close game" && p.Find(Act::Answer, 2) == nullptr);
			CHECK(p.Reachable() == p.Focusable() && p.data.wishes.size() == 1);
			p.LeaveCard();
			CHECK(p.pages->Asked() == Question::None && p.data.wishes.size() == 1 && (way == By::Pointer || p.Focused()->act == Act::PickRunning)); // (a pointer still points where the answer was)
			p.Press(p.Find(Act::PickRunning));
			p.Press(p.Choice("Play"));
			CHECK(p.data.wishes.back() == "continue as 1" && p.pages->Alone());

			g_where = "back in the library" + who;
			p.data.state.title_seen = true;
			for (const bool settings: {false, true}) { // whichever page was open before
				p.data.state.show = Show::Panel;
				p.Settle();
				p.Press(p.Find(Act::ToPages));
				CHECK(p.pages->Where() == Page::Library && (way == By::Pointer || p.Focused()->act == Act::PickRunning));
				p.Press(p.FindId("MADE10003"));
				p.Send(Kind::Back);
				if (settings) {
					p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
				}
				p.data.state.show = Show::Nothing;
				p.Settle();
				CHECK(p.pages->Alone());
			}
			p.data.state.show = Show::Panel;
			p.Settle();
			p.Press(p.Find(Act::ToPages));
			p.Press(p.Find(Act::PickRunning));
			CHECK(p.Choice("Continue") != nullptr && p.Choice("Play") == nullptr);
			p.Press(p.Choice("Close game"));
			CHECK(p.pages->Asked() == Question::CloseGame && p.Says("Save first", true) && p.Find(Act::Answer, 1)->text == "Close" && (way == By::Pointer || p.Focused()->text == "Cancel"));
			p.Press(p.Choice("Close"));
			CHECK(p.data.wishes.back() == "close MADE10006" && !p.Find(Act::PickRunning)->enabled);
			p.data.Go();
			p.Settle();
			CHECK(p.pages->Where() == Page::Library && p.pages->Asked() == Question::None && (way == By::Pointer || p.Focused()->id == "MADE10006"));

			g_where = "one that this device may not close" + who;
			Player w(way, [&](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); d.state.may_start = false; d.state.headset = headset; });
			CHECK(w.Says("Watch only") && w.Find(Act::PickRunning)->verb == Text::Play);
			w.Press(w.Find(Act::PickRunning));
			CHECK(w.pages->Asked() == Question::None && w.data.wishes.size() == 1 && w.data.wishes[0] == "continue as 1");
		}
	}
	for (const bool panel: {false, true}) {
		g_where = panel ? "it ends under the panel" : "it ends while it is seen";
		Player p(By::Pad, [](MadeUpData& d) { d.Connected(9); d.state.step = TitleStep::Running; d.state.title = "MADE10006"; });
		p.Send(Kind::Tab);
		CHECK(p.pages->Where() == Page::Settings);
		p.data.state.show = Show::Nothing;
		p.Settle();
		if (panel) {
			p.data.state.show = Show::Panel;
			p.Settle();
		}
		p.data.state.show = Show::Pages;
		p.data.state.step = TitleStep::None;
		p.data.state.title.clear();
		p.Settle();
		CHECK(p.pages->Where() == Page::Library && p.Focused()->id == "MADE10006");
	}
	g_where = "the question about it, and then";
	for (const int what: {0, 1, 2, 3}) {
		Player p(By::Pad, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); });
		p.Send(Kind::Press);
		CHECK(p.pages->Asked() == Question::PlayOrClose);
		p.data.state.title     = what == 0 ? "MADE10004" : p.data.state.title;
		p.data.state.step      = what == 1 ? TitleStep::Closing : TitleStep::Running;
		p.data.state.may_start = what != 2;
		p.data.state.link      = what == 3 ? LinkStep::None : LinkStep::Connected;
		p.Settle();
		CHECK(p.pages->Asked() == Question::None && p.data.wishes.empty());
	}
	g_where = "a system that is connected is picked once more";
	Player c(By::Pad, [](MadeUpData& d) { d.Connected(9); d.Run(TitleStep::Running); });
	CHECK(c.Reach(c.FindId("MADE10003")->key));
	c.Send(Kind::Back);
	c.Press(c.FindId("living"));
	CHECK(c.pages->Where() == Page::Library && c.Focused()->act == Act::PickRunning && c.data.wishes.empty());
}

void NotFoundSaysWhy() {
	g_where = "not found";
	Player p(By::Pad, [](MadeUpData& d) { d.Boxes(); d.state.systems.push_back({"attic", "Attic", true, false, ""}); });
	CHECK(p.FindId("cabin")->note == "12 days ago" && p.FindId("attic")->note.empty()); // it is still being looked for
	p.data.state.searching = false;
	p.Settle();
	CHECK(p.FindId("cabin")->note == "KytyLink off? \xC2\xB7 12 days ago" && p.FindId("attic")->note == "KytyLink off?" && p.FindId("attic")->value == "Not found");
	CHECK(p.FindId("living")->note.empty() && p.FindId("study")->note.empty() && p.FindId("kids")->note == "Steam Deck");
	for (const bool paired: {false, true}) {
		Player q(By::Pad, [&](MadeUpData& d) { d.Boxes(); d.state.system = paired ? "living" : "study"; d.state.problem = Problem::NotFound; });
		const auto says = [&](const char* text) { return std::ranges::any_of(q.pages->Elements(), [&](const Element& e) { return e.top && e.look == Look::Note && e.text == text; }); };
		CHECK(q.pages->Asked() == Question::Problem && says(paired ? "Living room" : "Study") && says("KytyLink off?") == paired);
	}
}

void AnAddressWithoutABox() {
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		g_where = std::string("an address, ") + NameOf(way);
		Player p(way, [](MadeUpData& d) { d.Boxes(); d.state.system = "living"; });
		p.Press(p.Find(Act::TypeAddress));
		p.Press(p.Find(Act::Type, '4'));
		p.Press(p.Find(Act::Enter));
		CHECK(p.pages->Asked() == Question::Problem && p.Says("4", true) && !p.Says("Living room", true) && p.Find(Act::Answer, 2) == nullptr);
		p.Press(p.Find(Act::Answer, 0));
		CHECK(p.data.wishes.back() == "find 4" && p.data.wishes.size() == 3 && p.pages->Asked() == Question::Problem);
		p.Press(p.Find(Act::Answer, 1));
		CHECK(p.data.wishes.back() == "dismiss" && p.pages->Asked() == Question::None);
		g_where = std::string("and then a box that is gone, ") + NameOf(way);
		p.Press(p.FindId("cabin"));
		p.data.Go();
		p.Settle();
		CHECK(p.pages->Asked() == Question::Problem && p.data.state.system == "cabin" && !p.Says("4", true));
		p.Press(p.Find(Act::Answer, 0));
		CHECK(p.data.wishes.back() == "try again cabin");

		g_where = std::string("a box is at the address, but does not answer, ") + NameOf(way);
		Player q(way, [](MadeUpData& d) { d.Boxes(); });
		q.Press(q.Find(Act::TypeAddress));
		q.Press(q.Find(Act::Type, '4'));
		q.data.state.systems.push_back({"attic", "Attic", true, true, ""});
		q.data.follows = false;
		q.Press(q.Find(Act::Enter));
		q.Press(q.FindId("attic"));
		q.data.state.system  = "attic";
		q.data.state.problem = Problem::NotFound;
		q.Settle();
		CHECK(q.data.wishes.back() == "connect attic" && q.Says("Attic", true) && !q.Says("4", true));
	}
}

void BrokenNames() {
	g_where = "names with bytes that are no letters";
	Player p(By::Pad, [](MadeUpData& d) {
		d.Connected(9);
		d.state.titles[1].name  = "Copper\xFF Sky \xC3";
		d.state.titles[2].name  = "Sal\xEF\xBF\xBDt & Cedar";
		d.state.titles[3].name  = "Rook and more \xE6\x97\xA5";
		d.state.systems[0].name = "Living\x80 room";
	});
	CHECK(p.FindId("MADE10001")->text == "Copper Sky " && p.FindId("MADE10002")->text == "Salt & Cedar" && p.FindId("MADE10003")->text == "Rook and more ");
	CHECK(p.Says("Living room"));
	p.data.state.problem      = Problem::Ended;
	p.data.state.problem_note = "Out of \xFFmemory";
	p.Settle();
	CHECK(p.Says("Out of memory", true));
}

// The page of "--install": all of it is there at any shape of the window, and each button by a pointer, the keys and a pad.
void ThePageThatInstalls() {
	using Mark = InstallPage::Mark;
	const InstallPage::Shown fault {"KytyLink 0.10.10",
	                                {{Mark::Tick, "Installed"}, {Mark::Fault, "No menu entry"}, {Mark::Fault, "No answer"}},
	                                "Start it from Steam. Keep the folder ~/kytylink-0.1.0-frame. Its pictures show after the headset restarts.",
	                                {"Close"}};
	const InstallPage::Shown remove {"Remove KytyLink?", {}, "Pairing and settings can stay for a later install.", {"Cancel", "Keep pairing", "Remove all"}};
	const InstallPage::Shown turns {"KytyLink 0.1.0", {{Mark::Tick, "Installed"}, {Mark::Turns, "Asking Steam"}}, "", {}};
	const InstallPage::Shown asks {"Install KytyLink 0.10.10?", {}, "It goes into your home folder and into Steam.", {"Cancel", "Install"}};
	const InstallPage::Shown updates {"Update KytyLink?", {}, "An older one is installed, this is 0.10.10. It goes into your home folder and into Steam.", {"Cancel", "Update"}};
	for (const auto [width, height]: {std::pair {880, 500}, {1920, 1080}, {640, 480}, {3840, 2160}}) {
		g_where = "installing at " + std::to_string(width) + "x" + std::to_string(height);
		InstallPage page;
		ImGui::SetCurrentContext(page.Context());
		Raster   raster;
		uint64_t now   = 0;
		auto     frame = [&](const InstallPage::Shown& shown, int times = 1) {
			for (int i = 0; i < times; i++) {
				raster.Textures(page.Frame(width, height, now += 100'000, shown));
			}
		};
		const auto press = [&](Kind kind, float x = 0, float y = 0) {
			PageEvent e;
			e.kind = kind;
			e.down = true;
			e.x    = x;
			e.y    = y;
			e.direction = Direction::Right;
			return page.Take(e);
		};
		CHECK(press(Kind::Press) == -1);
		frame(turns);
		CHECK(page.Cut().empty() && page.Buttons().empty() && press(Kind::Press) == -1 && press(Kind::Back) == -1);
		frame(fault);
		CHECK(page.Cut().empty() && page.Buttons().size() == 1 && press(Kind::Press) == -1); // too soon: it was for what was there before
		frame(fault, 5);
		CHECK(press(Kind::Press) == 0 && press(Kind::Back) == 0);
		frame(remove, 6);
		CHECK(page.Cut().empty() && page.Buttons().size() == 3 && press(Kind::Back) == 0 && press(Kind::Press) == 0);
		for (int i = 0; i < 3; i++) {
			const Rect r = page.Buttons()[static_cast<size_t>(i)];
			CHECK(r.x >= 0 && r.Right() <= 1 && r.y >= 0 && r.Bottom() <= 1 && press(Kind::PointerPress, r.CentreX(), r.CentreY()) == i);
			CHECK(press(Kind::Press) == i && press(Kind::Move) == -1);
		}
		CHECK(press(Kind::Press) == 2 && press(Kind::Back) == 0 && press(Kind::PointerPress, 0.5f, 0.1f) == -1);
		for (const auto& question: {asks, updates}) { // it stands on the one that changes nothing
			frame(turns);
			frame(question);
			CHECK(page.Cut().empty() && page.Buttons().size() == 2 && press(Kind::Press) == -1);
			frame(question, 5);
			CHECK(press(Kind::Press) == 0 && press(Kind::Back) == 0 && press(Kind::Move) == -1 && press(Kind::Press) == 1 && press(Kind::Back) == 0);
		}
	}
}

void SteamInputSaysWhatItIs() {
	g_where = "Steam Input";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(5); });
	p.Send(Kind::Tab);
	const auto note = [&]() { return p.Find(Act::Change, SETTING_CONTROLLERS)->note; };
	CHECK(note().empty());
	p.Move(Direction::Right);
	CHECK(p.Says("Steam Input") && note() == "Xbox pad");
	// Held for three seconds it is still one change.
	const auto so_far = p.data.wishes.size();
	PageEvent  held;
	held.kind      = Kind::Move;
	held.by        = By::Pad;
	held.direction = Direction::Right;
	held.down      = true;
	p.pages->Take(held);
	for (int i = 0; i < 180; i++) {
		p.Frame();
	}
	CHECK(p.data.wishes.size() == so_far + 1 && note().empty());
	held.down = false;
	p.Send(held);
	p.Move(Direction::Right);
	CHECK(note() == "Xbox pad");
	// What is in the way of a Steam Controller: Steam beside the app matters only for one that is used directly, a right that is missing in both ways.
	p.data.state.pad_trouble = PadTrouble::SteamToo;
	p.Settle();
	CHECK(note() == "Xbox pad");
	p.data.state.pad_trouble = PadTrouble::NoRight;
	p.Settle();
	CHECK(note() == "No access");
	p.Move(Direction::Right);
	CHECK(p.Says("Direct") && note() == "No access");
	p.data.state.pad_trouble = PadTrouble::SteamToo;
	p.Settle();
	CHECK(note() == "Steam runs");
	p.data.state.pad_trouble = PadTrouble::None;
	p.Settle();
	CHECK(note().empty());
}

void GyroOfADeck() {
	g_where = "gyro aim";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(5); d.state.trackpads = true; });
	p.Send(Kind::Tab);
	CHECK(p.Find(Act::Change, SETTING_GYRO) == nullptr); // a Steam Controller: it is held as others are
	p.data.state.deck = true;
	p.Settle();
	const auto is = [&](GyroAim aim, std::string_view value, std::string_view note) { return p.data.state.settings.gyro == aim && p.Find(Act::Change, SETTING_GYRO)->value == value && p.Find(Act::Change, SETTING_GYRO)->note == note; };
	CHECK(p.Says("Gyro aim") && is(GyroAim::Yaw, "Yaw", "Held upright"));
	CHECK(p.Reach(p.Find(Act::Change, SETTING_GYRO)->key));
	p.Move(Direction::Right);
	CHECK(is(GyroAim::Player, "Player space", "By gravity"));
	p.Move(Direction::Right);
	CHECK(is(GyroAim::Roll, "Roll", "Steering wheel"));
	p.Move(Direction::Up);
	CHECK(p.Focused()->which == SETTING_TRACKPADS);
	p.Move(Direction::Down);
	p.Move(Direction::Right);
	CHECK(is(GyroAim::Yaw, "Yaw", "Held upright"));
	p.Move(Direction::Left);
	CHECK(is(GyroAim::Roll, "Roll", "Steering wheel"));
}

void GyroOfAHeadset() {
	g_where = "gyro hand";
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		Player p(way, [](MadeUpData& d) { d.Connected(5); });
		p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
		CHECK(p.Find(Act::Change, SETTING_GYRO_HAND) == nullptr); // without one there are no such hands
		p.data.state.headset = true;
		p.Settle();
		const auto is = [&](GyroHand hand, std::string_view value) { return p.data.state.settings.gyro_hand == hand && p.Find(Act::Change, SETTING_GYRO_HAND)->value == value; };
		CHECK(p.Says("Gyro hand") && is(GyroHand::Right, "Right") && p.Find(Act::Change, SETTING_GYRO) == nullptr);
		p.Press(p.Find(Act::Change, SETTING_GYRO_HAND));
		CHECK(is(GyroHand::Left, "Left"));
		p.Press(p.Find(Act::Change, SETTING_GYRO_HAND));
		CHECK(is(GyroHand::Right, "Right"));
	}
}

// What the TV shows meanwhile: only while a title for the headset runs, in there and in the window.
void TheTvPicture() {
	g_where = "TV picture";
	for (const By way: {By::Pad, By::Keys, By::Pointer}) {
		for (const bool headset: {false, true}) {
			Player p(way, [](MadeUpData& d) { d.Connected(5); });
			p.data.state.headset = headset;
			p.Press(p.Find(Act::GoTo, static_cast<int>(Page::Settings)));
			const auto row = [&] { return p.Find(Act::Change, SETTING_TV); };
			CHECK(row() == nullptr && !p.Says("TV picture"));
			p.data.state.tv_row = true; // an older system, or one that has not said it yet
			p.Settle();
			CHECK(row() != nullptr && !row()->enabled && row()->value.empty() && row()->note == "Older system" && p.Says("TV picture"));
			p.data.state.tv_known = true;
			p.Settle();
			CHECK(row()->value == "One eye" && row()->note.empty() && row()->enabled);
			for (const char* const next: {"Both eyes", "Off", "One eye"}) {
				p.Press(row());
				CHECK(row()->value == next);
			}
			p.ChangeBack(row()->key);
			CHECK(row()->value == "Off" && p.data.state.settings.tv == TvPicture::Off);
			p.data.state.settings.tv = TvPicture::BothEyes; // changed there
			p.Settle();
			CHECK(row()->value == "Both eyes");
		}
	}
}

void TheTrackpads() {
	g_where = "trackpads";
	Player p(By::Pad, [](MadeUpData& d) { d.Connected(5); });
	p.Send(Kind::Tab);
	CHECK(p.Find(Act::Change, SETTING_TRACKPADS) == nullptr && p.Find(Act::Change, SETTING_CLICK) == nullptr); // no such pad
	p.data.state.trackpads = true;                                                                               // a Steam Deck's: it clicks without us
	p.Settle();
	CHECK(p.Find(Act::Change, SETTING_CLICK) == nullptr && p.Find(Act::Change, SETTING_TRACKPADS)->value == "Split" && !p.data.state.settings.one_trackpad);
	CHECK(p.Reach(p.Find(Act::Change, SETTING_TRACKPADS)->key));
	p.Move(Direction::Right);
	CHECK(p.Find(Act::Change, SETTING_TRACKPADS)->value == "Single" && p.data.state.settings.one_trackpad);
	p.Move(Direction::Left);
	CHECK(p.Find(Act::Change, SETTING_TRACKPADS)->value == "Split" && !p.data.state.settings.one_trackpad);
	p.data.state.clicks = true;
	p.Settle();
	p.Move(Direction::Down);
	const auto click = [&]() { return p.Find(Act::Change, SETTING_CLICK)->value; };
	CHECK(click() == "100%");
	for (const auto& [says, is]: {std::pair {"150%", 150u}, {"200%", 200u}, {"Off", 0u}, {"25%", 25u}, {"50%", 50u}}) {
		p.Move(Direction::Right);
		CHECK(click() == says && p.data.state.settings.click == is);
	}
	p.Move(Direction::Left);
	CHECK(click() == "25%");
	p.data.state.trackpads = p.data.state.clicks = false; // it is switched off, and the player goes on
	p.Settle();
	p.Move(Direction::Down);
	CHECK(p.Find(Act::Change, SETTING_CLICK) == nullptr && p.Says("Picture size"));
}

void HowToPlay() {
	for (const bool headset: {false, true}) {
		g_where = headset ? "how to play, in a headset" : "how to play";
		Player p(By::Pad, [&](MadeUpData& d) { d.Connected(5); d.state.headset = headset; });
		p.Press(p.FindId("MADE10002"));
		CHECK(p.pages->Asked() == Question::HowToPlay && p.Focused()->text == "Play in VR");
		CHECK(p.Says("Play in VR", true) && p.Says("Play on screen", true) && p.Says("VR game", true) && !p.Says("Cancel", true));
	}
}

// ---- The titles' own pictures

// Pictures of one colour, or as a test wants them.
struct OwnArt: MadeUpData {
	uint32_t                           colour = 0xFFFFFFFF; // of all backgrounds
	int                                width  = 1920;       // theirs
	int                                height = 1080;
	std::function<bool(TitlePicture&)> logo;
	std::function<bool(TitlePicture&)> start; // false: it may still come
	bool                               known = true; // which of them there are

	bool Lacks(const std::string&, Art kind, int, int) override { return known && (kind == Art::Icon || (kind == Art::Logo ? !logo : kind == Art::Start ? !start : width == 0)); }
	bool Picture(const std::string& title, Art kind, int w, int h, TitlePicture& picture) override {
		asked_for.push_back(title + (kind == Art::Icon ? " icon " : kind == Art::Logo ? " logo " : kind == Art::Start ? " start " : " background ") + std::to_string(w) + "x" + std::to_string(h));
		if (kind == Art::Logo) {
			return logo && logo(picture);
		}
		if (kind == Art::Start) {
			return start && start(picture);
		}
		if (kind == Art::Icon || width == 0) {
			return false;
		}
		picture.width  = width;
		picture.height = height;
		picture.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
		for (size_t i = 0; i < picture.rgba.size(); i++) {
			picture.rgba[i] = static_cast<uint8_t>(colour >> (i % 4 * 8));
		}
		return true;
	}
	size_t Asked(const char* what) const {
		return static_cast<size_t>(std::count_if(asked_for.begin(), asked_for.end(), [&](const std::string& a) { return a.find(what) != std::string::npos; }));
	}
};

// Pages over other data than the player's own.
struct Viewer {
	Viewer(MadeUpData& of, int w, int h): data(of), pages(of), width(w), height(h) {
		ImGui::SetCurrentContext(pages.Context());
		raster = std::make_unique<Raster>();
	}
	~Viewer() {
		ImGui::SetCurrentContext(pages.Context());
		raster.reset();
	}
	void Frames(int count, uint64_t us = 16'000) {
		for (int i = 0; i < count; i++) {
			data.now_us = now += us;
			raster->Textures(pages.Frame(width, height, now));
			CHECK(pages.Behind().Count() <= Backdrop::MOST);
		}
	}
	std::vector<uint32_t> Drawn() {
		std::vector<uint32_t> drawn;
		data.now_us = now += 1000;
		raster->Draw(pages.Frame(width, height, now), width, height, 0xFF000000, drawn);
		return drawn;
	}
	uint32_t At(const std::vector<uint32_t>& drawn, float x, float y) const { // in units
		const auto px = std::clamp(static_cast<int>(x * pages.Scale()), 0, width - 1);
		const auto py = std::clamp(static_cast<int>(y * pages.Scale()), 0, height - 1);
		return drawn[static_cast<size_t>(py) * static_cast<size_t>(width) + static_cast<size_t>(px)];
	}
	void Send(Kind kind, Direction direction = Direction::Down) {
		PageEvent e;
		e.kind      = kind;
		e.by        = By::Pad;
		e.direction = direction;
		e.down      = true;
		pages.Take(e);
		if (kind == Kind::Move) {
			e.down = false;
			pages.Take(e);
		}
	}

	MadeUpData&             data;
	Pages                   pages;
	std::unique_ptr<Raster> raster;
	int                     width;
	int                     height;
	uint64_t                now = 1'000'000;
};

void BackgroundsFollowTheFocus() {
	g_where = "one is asked for when the focus stays";
	OwnArt data;
	data.Connected(60);
	Viewer v(data, 1280, 800);
	v.Frames(1);
	CHECK(v.pages.Behind().Title() == "MADE10000" && data.Asked("MADE10000 background 1280x720") == 1);
	v.Frames(60);
	CHECK(v.pages.Behind().Here().seen >= 1);
	for (int i = 0; i < 6; i++) { // a step each 112 ms
		v.Send(Kind::Move, Direction::Right);
		v.Frames(7);
		CHECK(v.pages.Behind().Title() == "MADE10000");
	}
	CHECK(data.Asked(" background ") == 1);
	v.Frames(60);
	CHECK(data.Asked(" background ") == 2 && v.pages.Behind().Title() == "MADE10006" && v.pages.Behind().Before().title.empty());

	g_where = "it fades over";
	data.colour = 0xFF000000; // the next one is black
	const auto seen = [&]() { return Light(v.At(v.Drawn(), 1240, 500)); };
	const int  bright = seen();
	v.Send(Kind::Move, Direction::Left);
	int last = bright;
	int most = 0;
	for (int i = 0; i < 60; i++) {
		v.Frames(1);
		const int now = seen();
		CHECK(now <= last + 1);
		most = std::max(most, last - now);
		last = now;
	}
	CHECK(last < bright / 4 && most < bright / 5);

	g_where = "from white to white nothing is seen";
	data.colour = 0xFFFFFFFF;
	v.Send(Kind::Move, Direction::Left);
	v.Frames(60);
	const int white = seen();
	CHECK(white == bright);
	v.Send(Kind::Move, Direction::Left);
	for (int i = 0; i < 60; i++) {
		v.Frames(1);
		CHECK(std::abs(seen() - white) <= 6);
	}
	g_where = "on to a third one while the second still fades";
	v.Send(Kind::Move, Direction::Right);
	std::string now    = v.pages.Behind().Title();
	bool        fades  = false;
	int         others = 0;
	for (int i = 0; i < 150; i++) {
		if (i == 32) {
			v.Send(Kind::Move, Direction::Right);
		}
		v.Frames(1, 10'000);
		if (v.pages.Behind().Title() != now) {
			CHECK(!fades);
			now = v.pages.Behind().Title();
			others++;
		}
		fades = !v.pages.Behind().Before().title.empty();
	}
	CHECK(others == 2 && !fades);
	g_where = "the tabs and another page";
	const std::string title = v.pages.Behind().Title();
	v.Send(Kind::Move, Direction::Up);
	v.Frames(60);
	CHECK(v.pages.Behind().Title() == title);
	v.Send(Kind::Tab);
	v.Frames(30);
	CHECK(v.pages.Where() == Page::Settings && v.At(v.Drawn(), 1240, 160) == Style::GROUND);
	v.Send(Kind::Tab);
	v.Send(Kind::Tab);
	v.Frames(1);
	CHECK(v.pages.Where() == Page::Library && seen() == white); // at once
	g_where = "their memory while a title is shown";
	data.Run(TitleStep::Running);
	data.state.show = Show::Nothing;
	v.Frames(10);
	CHECK(v.pages.Behind().Count() == 0);
	data.state.show = Show::Pages;
	v.Frames(60);
	CHECK(v.pages.Behind().Title() == data.state.title && v.pages.Behind().Here().seen >= 1); // it has the focus
	g_where = "the graphics card was lost";
	v.raster.reset();
	v.raster = std::make_unique<Raster>();
	v.Frames(60);
	CHECK(v.pages.Behind().Count() == 1 && v.pages.Behind().Here().seen >= 1);
	g_where = "the titles of another box";
	data.state.step = TitleStep::None;
	data.state.title.clear();
	data.state.titles = {{"OTHER1", "Other", 1, false}};
	v.Frames(120);
	CHECK(v.pages.Behind().Title() == "OTHER1");
	data.state.titles.clear();
	v.Frames(120);
	CHECK(v.pages.Behind().Title().empty() && v.pages.Behind().Count() == 0);
}

void BackgroundsAreBounded() {
	for (const auto [width, height, asked]: {std::tuple {1280, 800, "1280x720"}, {1280, 720, "1280x720"}, {800, 480, "1280x720"}, {1920, 1080, "1920x1080"}, {3840, 2160, "1920x1080"}, {1080, 1920, "1920x1080"}}) {
		for (const auto [w, h]: {std::pair {3840, 2160}, {1920, 1080}, {1280, 720}, {2300, 1000}, {4096, 4096}, {500, 4000}, {4096, 256}}) {
			g_where = std::to_string(w) + "x" + std::to_string(h) + " for " + std::to_string(width) + "x" + std::to_string(height);
			OwnArt data;
			data.width  = w;
			data.height = h;
			data.Connected(3);
			Viewer v(data, width, height);
			v.Frames(8);
			CHECK(data.Asked(asked) >= 1 && data.Asked(" background ") == 1);
			const auto* kept = v.pages.Behind().Here().picture.get();
			CHECK(kept != nullptr && kept->Width <= 1920 && kept->Height <= 1080);
			CHECK(std::abs(static_cast<float>(kept->Width) / static_cast<float>(kept->Height) - static_cast<float>(w) / static_cast<float>(h)) < 0.02f * static_cast<float>(w) / static_cast<float>(h));
			v.Send(Kind::Move, Direction::Right);
			v.Frames(40);
			CHECK(v.raster->Bytes() <= 2u * 1920 * 1080 * 4 + (6u << 20)); // and the letters
		}
	}
	g_where = "too large, or not what it says";
	OwnArt data;
	data.width  = 5000;
	data.height = 10;
	data.Connected(3);
	Viewer v(data, 1280, 800);
	v.Frames(20);
	CHECK(v.pages.Behind().Count() == 0);
	for (const auto [w, h]: {std::pair {4096, 1}, {1, 4096}, {4096, 200}, {3, 100}}) {
		g_where     = "a stripe of " + std::to_string(w) + "x" + std::to_string(h);
		data.width  = w;
		data.height = h;
		data.logo   = [&data](TitlePicture& p) { return data.Picture("", Art::Background, 0, 0, p); };
		v.Frames(20);
		v.Drawn();
		CHECK(v.pages.Behind().Count() == 0 && v.pages.Behind().Here().logo == nullptr);
	}
	data.logo   = {};
	g_where     = "a window that becomes larger";
	data.width  = 1280;
	data.height = 720;
	v.Send(Kind::Move, Direction::Right); // (one that was of no use is not asked for again)
	v.Frames(60);
	CHECK(v.pages.Behind().Count() == 1);
	const size_t before = data.Asked("1920x1080");
	v.width  = 1920;
	v.height = 1080;
	v.Frames(10);
	CHECK(before == 0 && data.Asked("background 1920x1080") == 1 && v.pages.Behind().Count() == 1 && v.pages.Behind().Here().seen >= 1);
	v.width  = 1280;
	v.height = 800;
	v.Frames(10);
	CHECK(data.Asked("background 1920x1080") == 1);
}

// The background is made for the whole screen. It lies there and stays, also while a title starts: only the dark over it goes.
void BackgroundsStandStill() {
	constexpr float ACROSS = 0.45f;
	constexpr float DOWN   = 0.25f;
	struct Corner: OwnArt { // white at the upper left, black elsewhere
		bool Picture(const std::string& title, Art kind, int w, int h, TitlePicture& picture) override {
			const bool there = OwnArt::Picture(title, kind, w, h, picture);
			for (size_t i = 0; there && i < picture.rgba.size(); i++) {
				const auto x = static_cast<float>(i / 4 % static_cast<size_t>(picture.width));
				const auto y = static_cast<float>(i / 4 / static_cast<size_t>(picture.width));
				if (i % 4 != 3 && (x >= ACROSS * static_cast<float>(picture.width) || y >= DOWN * static_cast<float>(picture.height))) {
					picture.rgba[i] = 0;
				}
			}
			return there;
		}
	};
	for (const auto [width, height]: {std::pair {1920, 1080}, {1280, 800}, {2560, 1080}, {1080, 1920}}) {
		Corner data;
		data.Connected(3);
		Viewer      v(data, width, height);
		const float wide = std::max(static_cast<float>(width), static_cast<float>(height) * 16 / 9);
		const float high = wide * 9 / 16;
		const float x    = (static_cast<float>(width) - wide) / 2 + ACROSS * wide;
		const float y    = (static_cast<float>(height) - high) / 2 + DOWN * high;
		const auto  lies = [&] { // where white goes over into black along the page's left and upper edge, where nothing else stands
			const auto drawn = v.Drawn();
			const auto ends  = [&](int length, size_t step) {
				const size_t from = static_cast<size_t>(width) * 2 + 2;
				int          at   = 0;
				int          most = 0;
				for (int i = 1; i < length - 2; i++) {
					const auto red  = [&](int n) { return static_cast<int>(drawn[from + static_cast<size_t>(n) * step] & 255u); };
					const int  fall = red(i - 1) - red(i);
					at              = fall > most ? i + 2 : at;
					most            = std::max(most, fall);
				}
				return static_cast<float>(at);
			};
			return std::abs(ends(width, 1) - x) <= 1.5f && std::abs(ends(height, static_cast<size_t>(width)) - y) <= 1.5f;
		};
		g_where = "in the library at " + std::to_string(width) + "x" + std::to_string(height);
		v.Frames(60);
		CHECK(lies());
		v.Send(Kind::Press);
		for (int i = 1; i <= 40; i++) {
			g_where = "a title starts at " + std::to_string(width) + "x" + std::to_string(height) + ", frame " + std::to_string(i);
			v.Frames(1);
			CHECK(v.pages.Asked() == Question::Starting && lies());
		}
		g_where = "and back at " + std::to_string(width) + "x" + std::to_string(height);
		v.Send(Kind::Press);
		v.Frames(2);
		CHECK(v.pages.Asked() == Question::None && lies());
	}
}

// With and without pictures, early or late, everything lies where it lay.
void LatePicturesMoveNothing() {
	const auto places = [](const Pages& pages) {
		std::string all;
		for (const auto& e: pages.Elements()) {
			all += std::to_string(e.key) + ":" + std::to_string(e.rect.x) + "," + std::to_string(e.rect.y) + "," + std::to_string(e.rect.w) + "," + std::to_string(e.rect.h) + ";";
		}
		return all;
	};
	g_where = "late pictures";
	MadeUpData data;
	data.Connected(20);
	data.background    = 320;
	data.background_ms = 1000;
	data.icon          = 64;
	Viewer v(data, 1280, 800);
	v.Frames(30);
	CHECK(v.pages.Behind().Count() == 0 && v.At(v.Drawn(), 1240, 160) == Style::GROUND);
	const std::string before = places(v.pages);
	v.Frames(100);
	CHECK(v.pages.Behind().Count() == 1 && v.At(v.Drawn(), 1240, 160) != Style::GROUND && places(v.pages) == before);
	g_where = "from one with a picture to one without";
	v.Send(Kind::Move, Direction::Right);
	v.Send(Kind::Move, Direction::Right);
	v.Send(Kind::Move, Direction::Right);
	v.Frames(120);
	CHECK(v.pages.Behind().Title() == "MADE10003" && v.pages.Behind().Count() == 0 && v.At(v.Drawn(), 1240, 160) == Style::GROUND);
	CHECK(places(v.pages) == before);
	g_where = "a title starts: its card comes above the others";
	const auto row = [&]() {
		for (const auto& e: v.pages.Elements()) {
			if (e.look == Look::Tile) {
				return e.rect.y;
			}
		}
		return 0.0f;
	};
	const float y = row();
	data.Run(TitleStep::Running);
	v.Frames(30);
	CHECK(y == v.pages.View().y + 8 && row() == y + Style::BAND + 16);
}

// The brightest that can be behind a text is a white picture: 4.5 to 1 against it everywhere (WCAG 2, small text).
double Contrast(const Viewer& v, const std::vector<uint32_t>& drawn, const Rect& text, ImU32 ink) {
	constexpr float PIECE    = 40;
	const float     step     = 1 / v.pages.Scale();
	double          darkest  = 1; // of what is behind it: in each piece of its length more than half of the pixels are no letter
	double          lightest = 0;
	for (float from = text.x; from + PIECE <= text.Right() + 1; from += PIECE) {
		std::vector<double> all;
		for (float y = text.y; y < text.Bottom(); y += step) {
			for (float x = from; x < from + PIECE; x += step) {
				all.push_back(Luminance(v.At(drawn, x, y)));
			}
		}
		std::nth_element(all.begin(), all.begin() + static_cast<ptrdiff_t>(all.size() / 2), all.end());
		darkest  = std::min(darkest, all[all.size() / 2]);
		lightest = std::max(lightest, all[all.size() / 2]);
	}
	bool there = false; // the text; when it is small, its lines are thinner than a pixel and never quite of its colour
	for (float y = text.y; y < text.Bottom(); y += step) {
		for (float x = text.x; x < text.Right(); x += step) {
			const double l = Luminance(v.At(drawn, x, y));
			there          = there || std::abs(l - Luminance(ink)) < 0.5 * std::abs((lightest + darkest) / 2 - Luminance(ink));
		}
	}
	CHECK(there);
	return std::max((Luminance(ink) + 0.05) / (lightest + 0.05), (darkest + 0.05) / (Luminance(ink) + 0.05));
}

void EveryTextCanBeRead() {
	double                        least = 100;
	std::map<std::string, double> of;
	const auto read = [&](Viewer& v, int kind) {
		const auto drawn = v.Drawn();
		std::string name;
		const auto look  = [&](const char* what, const Rect& r, ImU32 ink) {
			g_where        = std::string(what) + " (" + name + ") at " + std::to_string(v.width);
			const double c = Contrast(v, drawn, r, ink);
			g_where        = std::string(what) + " (" + name + ") at " + std::to_string(v.width) + "x" + std::to_string(v.height) + ", kind " + std::to_string(kind) + ": " + std::to_string(c);
			CHECK(c >= 4.5);
			least    = std::min(least, c);
			of[what] = of.count(what) != 0 ? std::min(of[what], c) : c;
		};
		const float h = static_cast<float>(v.height) / v.pages.Scale();
		look("help", {Style::MARGIN + 38, h - Style::BOTTOM / 2 - 10, 60, 20}, Style::GREY);
		for (const auto& e: v.pages.Elements()) {
			const Rect r = v.pages.Shown(e);
			if ((kind == 6 && !e.top) || (e.scrolls && (r.y < v.pages.View().y || r.Bottom() > v.pages.View().Bottom()))) {
				continue;
			}
			name = e.text;
			switch (e.look) {
				case Look::Tab: look("tab", {r.x + 14, r.y + 8, r.w - 28, r.h - 16}, e.marked || e.key == v.pages.Elements()[static_cast<size_t>(v.pages.Focus())].key ? Style::WHITE : Style::GREY); break;
				case Look::Tile: look("name of a title", {r.x + 8, r.y + r.w - Style::TILE_PAD + Style::TILE_GAP, r.w - 16, Style::TILE_NAME}, Style::WHITE); break;
				case Look::System: look("system", {r.x + Style::SYSTEM_NAME, r.y + 10, r.w - Style::SYSTEM_NAME - Style::SYSTEM_DOT, r.h - 20}, Style::WHITE); break;
				case Look::Label: look("label", {r.x, r.y + 6, e.centred ? r.w : 100, r.h - 12}, e.warns ? Style::AMBER : Style::ACCENT); break;
				case Look::Spinner: look("how far it is", {r.x + 36, r.y + 5, 60, r.h - 10}, Style::GREY); break;
				case Look::Name: look("name", {r.x, r.y + 4, 200, r.h - 8}, Style::WHITE); break;
				case Look::Button:
					if (!e.enabled) { // it is meant to be faint
						break;
					}
					look("button", {r.x + 12, r.y + 12, r.w - 24, r.h - 24}, e.marked ? Style::ON_ACCENT : Style::WHITE);
					break;
				default: break;
			}
		}
	};
	for (const auto [width, height]: SIZES) {
		for (const int kind: {0, 1, 2, 3, 4, 5, 6, 7}) { // a title in focus; the tabs; one runs; watch only; that, and one runs; further down; starting; and back
			OwnArt data;
			data.Connected(60);
			if (kind == 2 || kind == 4) {
				data.Run(TitleStep::Running);
			}
			data.state.may_start = kind != 3 && kind != 4;
			Viewer v(data, width, height);
			v.Frames(20);
			if (kind == 0) {
				v.Send(Kind::Move, Direction::Right); // the long name
			} else if (kind == 1) {
				v.Send(Kind::Move, Direction::Up);
				v.Send(Kind::Move, Direction::Right);
			} else if (kind == 5) {
				for (int i = 0; i < 4; i++) {
					v.Send(Kind::Move, Direction::Down);
					v.Frames(30);
				}
			} else if (kind >= 6) {
				v.Send(Kind::Press);
			}
			if (kind == 6) { // from its first moment on
				int at = 0;
				for (const int frame: {1, 4, 8, 12, 16, 20, 26}) {
					v.Frames(frame - at);
					at = frame;
					CHECK(v.pages.Asked() == Question::Starting);
					read(v, kind);
				}
			}
			v.Frames(90);
			CHECK(kind != 6 || v.pages.Asked() == Question::Starting);
			if (kind == 7) { // in the first frame
				CHECK(v.pages.Asked() == Question::Starting);
				v.Send(Kind::Back);
				v.Frames(1, 1000);
				CHECK(v.pages.Asked() == Question::None);
			}
			CHECK(v.pages.Behind().Here().seen >= 1);
			read(v, kind);
		}
	}
	for (const auto [width, height]: {std::pair {1280, 800}}) { // (a card is the same at every size)
		for (const auto& [which, before]: CARDS) {
			OwnArt data;
			data.Connected(9);
			before(data);
			Viewer v(data, width, height);
			v.Frames(60);
			if (which == std::string("another runs")) {
				v.Send(Kind::Move);
				v.Frames(8);
			}
			v.Send(Kind::Press);
			v.Frames(60);
			CHECK(!v.pages.Behind().Title().empty() && Find(v.pages, Look::TitleCard) != nullptr);
			const auto drawn = v.Drawn();
			for (const auto& e: v.pages.Elements()) {
				const Rect& r    = e.rect;
				const auto  look = [&](const char* what, const Rect& at, ImU32 ink) {
					g_where        = std::string(what) + " (" + e.text + ") on the card, " + which + ", at " + std::to_string(width);
					const double c = Contrast(v, drawn, at, ink);
					CHECK(c >= 4.5);
					of[what] = of.count(what) != 0 ? std::min(of[what], c) : c;
				};
				if (e.look == Look::Logo) {
					look("name on a card", {r.x, r.Bottom() - 34, 120, 30}, Style::WHITE);
				} else if (e.look == Look::Choice && e.enabled) {
					look("button on a card", {r.x + 12, r.y + 12, r.w - 24, r.h - 24}, e.marked ? Style::ON_ACCENT : Style::WHITE);
				} else if (e.look == Look::Choice && !e.note.empty()) {
					look("why it is grey", {r.x + 10, r.y + 32, r.w - 20, 16}, Style::GREY);
				} else if (e.look == Look::Note && e.top && r.w >= 45) {
					look("line on a card", {r.x, r.y + 4, r.w, r.h - 8}, Style::GREY);
				}
			}
		}
	}
	for (const auto& [what, c]: of) {
		std::printf("  %-16s %.2f to 1\n", what.c_str(), c);
	}
	CHECK(of.size() == 12);
}

void AStartShowsThePictureAsItIs() {
	for (const auto [width, height]: SIZES) {
		g_where = "starting at " + std::to_string(width) + "x" + std::to_string(height);
		OwnArt data;
		data.Connected(9);
		data.colour = 0xFF40C0F0;
		Viewer v(data, width, height);
		v.Frames(60);
		const float w     = static_cast<float>(width) / v.pages.Scale();
		const float h     = static_cast<float>(height) / v.pages.Scale();
		const auto  count = [&](const std::vector<uint32_t>& drawn) { return static_cast<size_t>(std::count(drawn.begin(), drawn.end(), data.colour)); };
		CHECK(count(v.Drawn()) == 0); // dark behind the library
		v.Send(Kind::Press);
		v.Frames(60);
		CHECK(v.pages.Asked() == Question::Starting);
		const auto  drawn = v.Drawn();
		const float fades = h - Style::BOTTOM - Style::START_ROOM - Style::START_FADE;
		CHECK(fades > 0.6f * h);
		// Down to where it becomes dark: its edges, its middle, and where the tabs and the titles were.
		for (const float x: {2.0f, w / 2, w - 2}) {
			for (const float y: {2.0f, fades / 2, fades - 2}) {
				CHECK(v.At(drawn, x, y) == data.colour);
			}
		}
		const auto expected = static_cast<double>(w * fades * v.pages.Scale() * v.pages.Scale());
		CHECK(static_cast<double>(count(drawn)) / expected > 0.99);
		// From there it becomes darker without a step, and is still seen at the page's lower edge.
		const auto part = [&](uint32_t under, int shift) { return Style::EDGES_SHARE * static_cast<float>(under >> shift & 255u) + (1 - Style::EDGES_SHARE) * static_cast<float>(Style::GROUND >> shift & 255u); };
		for (const float x: {2.0f, w / 2, w - 2}) {
			int last = Light(data.colour);
			for (float y = fades - 4; y < h - 1; y += 1) {
				if (x > w / 4 && x < w * 3 / 4 && y > h - Style::BOTTOM - Style::START_ROOM + 44) { // (how the panel is opened, and the help may be as long as that)
					break;
				}
				const int light = Light(v.At(drawn, x, y));
				CHECK(light <= last && light >= last - 12);
				last = light;
			}
		}
		for (const float x: {2.0f, w - 2}) {
			for (const int shift: {0, 8, 16}) {
				CHECK(std::abs(static_cast<float>(v.At(drawn, x, h - 1) >> shift & 255u) - part(data.colour, shift)) <= 2);
			}
		}
		g_where = "and back, at once";
		v.Send(Kind::Press);
		v.Frames(1, 1000);
		CHECK(v.pages.Asked() == Question::None);
		const auto   first = v.Drawn();
		v.Frames(60);
		const auto   later = v.Drawn();
		const auto   below = static_cast<ptrdiff_t>((v.pages.View().y + 8 + Style::BAND + 8) * v.pages.Scale()) * width; // (beside the title's name something turns)
		CHECK(count(first) == 0 && std::equal(first.begin() + below, first.end(), later.begin() + below));
	}
	g_where = "without a picture";
	OwnArt data;
	data.width = 0;
	data.Connected(9);
	Viewer v(data, 1280, 800);
	v.Frames(20);
	v.Send(Kind::Press);
	v.Frames(60);
	CHECK(v.pages.Asked() == Question::Starting && v.At(v.Drawn(), 640, 300) == Style::GROUND);
	g_where = "another one than had the focus long enough";
	OwnArt other;
	other.Connected(9);
	Viewer u(other, 1280, 800);
	u.Frames(60);
	u.Send(Kind::Move, Direction::Right);
	u.Send(Kind::Press);
	u.Frames(60);
	CHECK(u.pages.Behind().Title() == "MADE10001");
}

const Element* NameOfAStart(const Pages& pages) {
	const auto e = std::ranges::find_if(pages.Elements(), [](const Element& one) { return one.look == Look::Name && one.top; });
	return e == pages.Elements().end() ? nullptr : &*e;
}

void LogosInsteadOfNames() {
	// A box of one colour on a clear layer.
	const auto box = [](float x, float y, float w, float h, uint32_t colour) {
		return [=](TitlePicture& p) {
			p.width  = 1920;
			p.height = 1080;
			p.rgba.assign(1920u * 1080 * 4, 0);
			for (int py = static_cast<int>(y * 1080); py < static_cast<int>((y + h) * 1080); py++) {
				for (int px = static_cast<int>(x * 1920); px < static_cast<int>((x + w) * 1920); px++) {
					for (size_t c = 0; c < 4; c++) {
						p.rgba[(static_cast<size_t>(py) * 1920 + static_cast<size_t>(px)) * 4 + c] = static_cast<uint8_t>(colour >> (8 * c));
					}
				}
			}
			return true;
		};
	};
	constexpr uint32_t GOLD = 0xFF30C0F0;
	// Black around what is there, and clearer the further away: `size` pixels.
	const auto shadowed = [](std::function<bool(TitlePicture&)> logo, int size) {
		return [=](TitlePicture& p) {
			logo(p);
			int x0 = p.width, x1 = 0, y0 = p.height, y1 = 0;
			for (int y = 0; y < p.height; y++) {
				for (int x = 0; x < p.width; x++) {
					if (p.rgba[(static_cast<size_t>(y) * static_cast<size_t>(p.width) + static_cast<size_t>(x)) * 4 + 3] != 0) {
						x0 = std::min(x0, x);
						x1 = std::max(x1, x);
						y0 = std::min(y0, y);
						y1 = y;
					}
				}
			}
			for (int y = std::max(y0 - size, 0); y < std::min(y1 + size, p.height); y++) {
				for (int x = std::max(x0 - size, 0); x < std::min(x1 + size, p.width); x++) {
					const int away = std::max({x0 - x, x - x1, y0 - y, y - y1});
					if (away > 0) {
						p.rgba[(static_cast<size_t>(y) * static_cast<size_t>(p.width) + static_cast<size_t>(x)) * 4 + 3] = static_cast<uint8_t>(127 * (size - away) / size);
					}
				}
			}
			return true;
		};
	};
	// So much of one colour where nothing else is.
	const auto hazy = [](std::function<bool(TitlePicture&)> logo, Rect at, uint32_t colour) {
		return [=](TitlePicture& p) {
			logo(p);
			for (size_t i = 0; i < p.rgba.size(); i += 4) {
				const auto x = static_cast<float>(i / 4 % static_cast<size_t>(p.width)) / static_cast<float>(p.width);
				const auto y = static_cast<float>(i / 4 / static_cast<size_t>(p.width)) / static_cast<float>(p.height);
				for (size_t c = 0; at.Holds(x, y) && p.rgba[i + 3] != 255 && c < 4; c++) {
					p.rgba[i + c] = static_cast<uint8_t>(colour >> (8 * c));
				}
			}
			return true;
		};
	};
	struct Case {
		const char*                        name;
		std::function<bool(TitlePicture&)> logo;
		bool                               shown;
		bool                               shadow = false; // (it belongs to the logo's shape, but is not to be seen over black)
	};
	const Case cases[] = {
		{"a logo", box(0.1f, 0.6f, 0.3f, 0.2f, GOLD), true},
		{"a wide one", box(0.05f, 0.4f, 0.9f, 0.1f, GOLD), true},
		{"red", box(0.1f, 0.6f, 0.3f, 0.2f, 0xFF0000FF), true},
		{"a speck", box(0.5f, 0.5f, 0.02f, 0.03f, GOLD), false},
		{"a line", box(0.1f, 0.8f, 0.6f, 0.02f, GOLD), false},
		{"a long name in one line", box(0.1f, 0.8f, 0.78f, 0.11f, GOLD), true},
		{"none", {}, false},
		{"nothing on the layer", box(0, 0, 0, 0, GOLD), false},
		{"a layer of the picture", box(0.1f, 0.1f, 0.8f, 0.9f, GOLD), false},
		{"a black one", box(0.1f, 0.6f, 0.3f, 0.2f, 0xFF101010), false},
		{"a soft shadow around it", shadowed(box(0.15f, 0.65f, 0.25f, 0.03f, GOLD), 40), true, true},
		{"a soft shadow around a black one", shadowed(box(0.15f, 0.65f, 0.25f, 0.06f, 0xFF101010), 40), false},
		{"a shadow alone", box(0.1f, 0.6f, 0.3f, 0.2f, 0x60000000), false},
		// As real layers are.
		{"a faint haze over the whole layer", hazy(box(0.11f, 0.8f, 0.78f, 0.1f, GOLD), {0, 0, 1, 1}, 0x30FFC080), true},
		{"thick haze around it, and up to the layer's edge", hazy(box(0.3f, 0, 0.4f, 0.42f, GOLD), {0, 0, 1, 0.5f}, 0xA0FFC080), true},
		{"a figure over most of the layer", hazy(box(0.17f, 0, 0.83f, 1, GOLD), {0, 0.2f, 1, 0.3f}, 0x60FFC080), false},
		{"a whole picture", box(0, 0, 1, 1, GOLD), false},
		{"haze alone", hazy(box(0, 0, 0, 0, GOLD), {0, 0, 1, 0.5f}, 0xA0FFC080), false},
	};
	for (const auto& c: cases) {
		for (const auto [width, height]: {std::pair {1280, 800}, {3840, 2160}}) {
			g_where = std::string(c.name) + " at " + std::to_string(width);
			OwnArt data;
			data.colour = 0xFF000000;
			data.logo   = c.logo;
			data.Connected(9);
			Viewer v(data, width, height);
			v.Frames(60);
			const auto& here = v.pages.Behind().Here();
			CHECK((here.logo != nullptr) == c.shown);
			if (c.shown) {
				CHECK(here.logo->Width < 1920 && here.logo_seen >= 1); // only the piece that something is on
			}
			CHECK(data.Asked(" logo ") == (c.logo ? 1 : data.asked_for.size() - data.Asked(" background ") - data.Asked(" icon ") - data.Asked(" start ")));
		}
	}
	for (const auto [width, height]: {std::pair {1280, 800}, {1920, 1080}}) {
		g_where = "no hard edge where the cut runs through haze, at " + std::to_string(width);
		OwnArt data;
		data.colour = 0xFF000000;
		data.logo   = hazy(box(0.4f, 0.2f, 0.2f, 0.2f, GOLD), {0, 0, 1, 0.5f}, 0xA0C0C0C0);
		data.Connected(9);
		Viewer v(data, width, height);
		v.Frames(60);
		v.Send(Kind::Press);
		v.Frames(60);
		const auto drawn = v.Drawn();
		const auto step  = [&](float x0, float y0, float dx, float dy, int count) { // the largest, up to the logo
			int most  = 0;
			int light = Light(v.At(drawn, x0, y0));
			for (int i = 1; i < count; i++) {
				const int next = Light(v.At(drawn, x0 + dx * static_cast<float>(i), y0 + dy * static_cast<float>(i)));
				most           = std::max(most, std::abs(next - light));
				light          = next;
			}
			return std::pair {most, light};
		};
		const float w = static_cast<float>(width) / v.pages.Scale();
		const float h = static_cast<float>(height) / v.pages.Scale();
		const float l = std::max(w, h * 16 / 9);
		CHECK(v.pages.Asked() == Question::Starting);
		for (const auto [most, light]: {step((w - l) / 2 + 0.3f * l, 0.3f * h, 1, 0, static_cast<int>(0.1f * l) - 3), step(w / 2, 0.1f * h, 0, 1, static_cast<int>(0.1f * h) - 3)}) {
			CHECK(light > 60 && most < 40); // (the haze is seen, 360 of it; without softening all of that at once)
		}
	}
	g_where = "one that comes late";
	OwnArt data;
	bool   there = false;
	data.logo    = [&](TitlePicture& p) { return there && box(0.1f, 0.5f, 0.3f, 0.2f, GOLD)(p); };
	data.Connected(9);
	Viewer v(data, 1280, 800);
	v.Frames(30);
	CHECK(v.pages.Behind().Here().seen >= 1 && v.pages.Behind().Here().logo == nullptr);
	there = true;
	v.Frames(2);
	CHECK(v.pages.Behind().Here().logo_seen < 0.5f);
	v.Frames(30);
	CHECK(v.pages.Behind().Here().logo_seen >= 1);
	g_where = "while it starts, the logo lies where the title has it";
	data.colour = 0xFF000000;
	v.Send(Kind::Press);
	v.Frames(60);
	const auto drawn = v.Drawn();
	CHECK(v.pages.Asked() == Question::Starting);
	const float high = 800; // the layer's
	const float wide = high * 16 / 9;
	const float left = (1280 - wide) / 2;
	CHECK(v.At(drawn, left + 0.12f * wide, 0.52f * high) == GOLD && v.At(drawn, left + 0.08f * wide, 0.52f * high) != GOLD && v.At(drawn, left + 0.12f * wide, 0.48f * high) != GOLD);
	for (const auto [width, height]: SIZES) {
		g_where = "one near the lower edge takes the name's place at " + std::to_string(width) + "x" + std::to_string(height);
		OwnArt low;
		low.colour = 0xFF000000;
		low.logo   = box(0.3f, 0.83f, 0.4f, 0.15f, GOLD);
		low.Connected(9);
		Viewer u(low, width, height);
		u.Frames(60);
		u.Send(Kind::Press);
		u.Frames(60);
		const auto  all    = u.Drawn();
		const auto  gold   = static_cast<double>(std::count(all.begin(), all.end(), GOLD));
		const float across = Style::LOGO_WIDTH * u.pages.Scale();
		CHECK(u.pages.Asked() == Question::Starting && NameOfAStart(u.pages) == nullptr && std::abs(gold / (across * across * 0.15 / 0.4 * 9 / 16) - 1) < 0.05);
	}
}

// One colour, and another one within a part of it, from 0 to 1.
std::function<bool(TitlePicture&)> Two(int width, int height, uint32_t all, uint32_t part = 0, Rect at = {}) {
	return [=](TitlePicture& p) {
		p.width  = width;
		p.height = height;
		p.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
		uint8_t* to = p.rgba.data();
		for (int y = 0; y < height; y++) {
			for (int x = 0; x < width; x++, to += 4) {
				const uint32_t c = at.Holds((static_cast<float>(x) + 0.5f) / static_cast<float>(width), (static_cast<float>(y) + 0.5f) / static_cast<float>(height)) ? part : all;
				std::memcpy(to, &c, 4); // (as all the colours here: red first)
			}
		}
		return true;
	};
}

// While it starts the title shows pic1 and the whole of its layer over it, when they are there; and never more is in the graphics card than two backgrounds.
void ThePictureOfAStart() {
	constexpr uint32_t BEHIND = 0xFF30A030; // pic0
	constexpr uint32_t GROUND = 0xFF803020; // pic1
	constexpr uint32_t FIGURE = 0xFF20C0E0; // on the layer
	constexpr Rect     PART   = {0.5f, 0.1f, 0.4f, 0.6f}; // ends above the text
	const auto         is     = [](uint32_t a, uint32_t b, int off = 2) {
		for (int i = 0; i < 24; i += 8) {
			if (std::abs(static_cast<int>(a >> i & 255) - static_cast<int>(b >> i & 255)) > off) {
				return false;
			}
		}
		return true;
	};
	struct Looks { // at places of the picture, from 0 to 1, that no text and no dark edge is over
		Viewer& v;
		uint32_t operator()(float x, float y, const std::vector<uint32_t>& drawn) const {
			const float w    = static_cast<float>(v.width) / v.pages.Scale();
			const float h    = static_cast<float>(v.height) / v.pages.Scale();
			const float wide = std::max(w, h * 16 / 9);
			return v.At(drawn, (w - wide) / 2 + x * wide, (h - wide * 9 / 16) / 2 + y * wide * 9 / 16);
		}
	};
	const auto ready = [&](OwnArt& data) {
		data.colour = BEHIND;
		data.logo   = Two(1920, 1080, 0, FIGURE, PART);
		data.start  = Two(1920, 1080, GROUND);
		data.Connected(5);
	};
	const auto first = [](const OwnArt& data, const std::string& what) { return std::ranges::find_if(data.asked_for, [&](const std::string& a) { return a.starts_with(what); }) - data.asked_for.begin(); };
	const auto begin = [](Viewer& v) {
		v.Send(Kind::Press);
		v.Frames(1);
		CHECK(v.pages.Asked() == Question::Starting && v.data.wishes.back().starts_with("start "));
	};
	constexpr size_t BOUND = 2u * 1920 * 1080 * 4 + (6u << 20);

	for (const auto [width, height]: {std::pair {640, 400}, {1920, 1080}, {800, 1280}}) {
		for (const auto [layer_w, layer_h]: {std::pair {1920, 1080}, {1280, 720}}) {
			g_where = "in time, at " + std::to_string(width) + "x" + std::to_string(height) + " with a layer of " + std::to_string(layer_w);
			OwnArt data;
			ready(data);
			data.logo = Two(layer_w, layer_h, 0, FIGURE, PART);
			Viewer v(data, width, height);
			Looks  looks {v};
			v.Frames(60);
			CHECK(first(data, "MADE10000 background") < first(data, "MADE10000 logo") && first(data, "MADE10000 logo") < first(data, "MADE10000 start"));
			CHECK(data.Asked(" start ") == 1 && data.Asked(" logo ") == 1);
			const auto& here = v.pages.Behind().Here();
			CHECK(v.pages.Behind().Count() == 1 && here.start_whole && here.layer.rgba.empty() && here.start.rgba.size() <= size_t {1920} * 1080 * 4); // one picture, not in the graphics card
			begin(v);
			const bool quick = width < 1000 && height < 1000; // (to draw a large page takes long)
			uint32_t   last  = quick ? looks(0.7f, 0.3f, v.Drawn()) : 0;
			int        went  = 0; // over to the picture of the start: only towards it, a little at a time
			for (int i = 0; quick && i < 40; i++) {
				v.Frames(1);
				const uint32_t now = looks(0.7f, 0.3f, v.Drawn());
				went += now != last ? 1 : 0;
				CHECK(static_cast<int>(now & 255) <= std::max(static_cast<int>(last & 255), static_cast<int>(BEHIND & 255)) + 16);
				last = now;
			}
			CHECK(!quick || went > 10);
			v.Frames(40);
			const auto drawn = v.Drawn();
			CHECK(is(looks(0.7f, 0.3f, drawn), FIGURE) && is(looks(0.52f, 0.12f, drawn), FIGURE) && is(looks(0.48f, 0.3f, drawn), GROUND) && is(looks(0.52f, 0.07f, drawn), GROUND));
			CHECK(v.pages.Behind().Count() == 2 && here.start_seen >= 1 && v.raster->Bytes() <= BOUND);
			CHECK(std::ranges::any_of(v.pages.Elements(), [&](const Element& e) { return e.text == data.state.titles[0].name; })); // the name stays
			v.data.Go();
			v.Frames(30);
			CHECK(is(looks(0.7f, 0.3f, v.Drawn()), FIGURE)); // loading: the same

			g_where += ", and it fails";
			data.state.step = TitleStep::None;
			data.state.title.clear();
			v.Frames(1);
			CHECK(v.pages.Asked() == Question::None && Light(looks(0.3f, 0.3f, v.Drawn())) < Light(BEHIND)); // dark at once
			v.Frames(200);
			CHECK(v.pages.Behind().Count() == 1 && here.start_seen <= 0 && here.start_whole); // (nor does a press count for a while after a title has ended by itself)
			const size_t asked = data.asked_for.size();
			begin(v);
			v.Frames(40);
			CHECK(is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && data.asked_for.size() == asked); // the second time nothing is asked for
			data.state.step = TitleStep::None;
			data.state.title.clear();
			v.Frames(200);
			v.Send(Kind::Move, Direction::Right);
			v.Frames(60);
			CHECK(v.pages.Behind().Title() == "MADE10001" && v.pages.Behind().Count() == 1 && v.raster->Bytes() <= BOUND);
		}
	}

	g_where = "half clear";
	{
		OwnArt data;
		ready(data);
		data.logo = Two(1280, 720, 0x00FFFFFF, 0x800000FF, PART); // (white where it is clear: that has no colour)
		Viewer v(data, 960, 600);
		Looks  looks {v};
		v.Frames(60);
		begin(v);
		v.Frames(60);
		const auto drawn = v.Drawn();
		CHECK(is(looks(0.7f, 0.3f, drawn), 0xFF40188F, 3));
		for (float x = 0.49f; x < 0.51f; x += 0.0005f) { // no light edge
			CHECK(static_cast<int>(looks(x, 0.3f, drawn) >> 8 & 255) <= 0x30 + 2);
		}
	}

	for (const bool layer_too: {false, true}) {
		g_where = layer_too ? "it comes late, and the layer after it" : "it comes late";
		OwnArt data;
		ready(data);
		bool       there = false;
		bool       laid  = !layer_too;
		const auto start = data.start;
		const auto layer = data.logo;
		data.start       = [&](TitlePicture& p) { return there && start(p); };
		data.logo        = [&](TitlePicture& p) { return laid && layer(p); };
		Viewer v(data, 640, 400);
		Looks  looks {v};
		v.Frames(60);
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), BEHIND) && v.pages.Behind().Count() == 1);
		there = true;
		if (layer_too) { // without the layer it is not whole, and is not shown
			v.Frames(20);
			CHECK(is(looks(0.3f, 0.3f, v.Drawn()), BEHIND) && v.pages.Behind().Count() == 1);
			laid = true;
		}
		const auto gap = [&](uint32_t c) { return std::abs(static_cast<int>(c >> 8 & 255) - static_cast<int>(GROUND >> 8 & 255)); };
		int        last = gap(BEHIND);
		for (int i = 0; i < 40; i++) {
			v.Frames(1);
			const int now = gap(looks(0.3f, 0.3f, v.Drawn()));
			CHECK(now <= last + 1 && now >= last - 14);
			last = now;
		}
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), GROUND) && is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && v.raster->Bytes() <= BOUND);
	}

	g_where = "no pic1: as it was before there was one";
	{
		OwnArt data;
		ready(data);
		data.start = {};
		Viewer v(data, 640, 400);
		Looks  looks {v};
		v.Frames(60);
		CHECK(v.pages.Behind().Here().layer.rgba.empty() && v.pages.Behind().Here().start.rgba.empty()); // nothing waits
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), BEHIND) && is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && v.pages.Behind().Count() == 1);
	}
	g_where = "no pic2";
	{
		OwnArt data;
		ready(data);
		data.logo = {};
		Viewer v(data, 640, 400);
		Looks  looks {v};
		v.Frames(60);
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), GROUND) && is(looks(0.7f, 0.3f, v.Drawn()), GROUND) && v.pages.Behind().Count() == 2);
	}
	g_where = "a pic2 that covers all";
	{
		OwnArt data;
		ready(data);
		data.logo = Two(1920, 1080, FIGURE);
		Viewer v(data, 640, 400);
		Looks  looks {v};
		v.Frames(60);
		CHECK(v.pages.Behind().Here().logo == nullptr);
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), FIGURE) && is(looks(0.7f, 0.3f, v.Drawn()), FIGURE));
	}
	g_where = "one of no use";
	{
		OwnArt data;
		ready(data);
		data.start = [](TitlePicture& p) { p = {1920, 1080, std::vector<uint8_t>(16)}; return true; };
		Viewer v(data, 640, 400);
		Looks  looks {v};
		v.Frames(60);
		CHECK(data.Asked(" start ") == 1 && v.pages.Behind().Here().layer.rgba.empty());
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), BEHIND) && v.pages.Behind().Count() == 1);
	}
	g_where = "a background of no use";
	{
		OwnArt data;
		ready(data);
		data.width  = 1920;
		data.height = 60;
		Viewer v(data, 640, 400);
		v.Frames(60);
		CHECK(data.Asked(" background ") == 1 && v.pages.Behind().Here().picture == nullptr);
	}
	g_where = "the list says only later that there is a pic1";
	{
		OwnArt data;
		ready(data);
		const auto start = data.start;
		data.start       = {};
		Viewer v(data, 640, 400);
		Looks  looks {v};
		v.Frames(60);
		CHECK(v.pages.Behind().Here().layer.rgba.empty());
		data.start = start;
		v.Frames(10);
		CHECK(v.pages.Behind().Here().start_whole && data.Asked(" logo ") == 2);
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), GROUND) && is(looks(0.7f, 0.3f, v.Drawn()), FIGURE));
	}
	g_where = "which there are is not known yet";
	{
		OwnArt data;
		ready(data);
		const auto layer = data.logo;
		data.known       = false;
		data.logo        = [](TitlePicture&) { return false; };
		Viewer v(data, 640, 400);
		Looks  looks {v};
		v.Frames(60);
		CHECK(!v.pages.Behind().Here().start_whole); // without its layer it is not taken for whole
		data.known = true;
		data.logo  = layer;
		v.Frames(10);
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.3f, 0.3f, v.Drawn()), GROUND) && is(looks(0.7f, 0.3f, v.Drawn()), FIGURE));
	}
	g_where = "a window that becomes larger, and the layer for it is late";
	{
		OwnArt data;
		ready(data);
		bool       there = true;
		const auto layer = data.logo;
		data.logo        = [&](TitlePicture& p) { return there && layer(p); };
		Viewer v(data, 1280, 800);
		Looks  looks {v};
		v.Frames(60);
		there    = false;
		v.width  = 1920;
		v.height = 1080;
		v.Frames(40);
		CHECK(v.pages.Behind().Here().start_whole && data.Asked("start 1920x1080") == 0); // the smaller one serves
		begin(v);
		v.Frames(40);
		CHECK(is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && is(looks(0.3f, 0.3f, v.Drawn()), GROUND));
	}
	g_where = "a window that becomes larger before there is a pic1, and the layer for it is late";
	{
		OwnArt data;
		ready(data);
		bool       there = true;
		const auto layer = data.logo;
		const auto start = data.start;
		data.logo        = [&](TitlePicture& p) { return there && layer(p); };
		data.start       = [&](TitlePicture& p) { return !there && start(p); };
		Viewer v(data, 1280, 800);
		Looks  looks {v};
		v.Frames(60);
		there    = false;
		v.width  = 1920;
		v.height = 1080;
		v.Frames(10);
		CHECK(!v.pages.Behind().Here().start_whole); // a larger layer may still come
		begin(v);
		v.Frames(60);
		CHECK(is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && is(looks(0.3f, 0.3f, v.Drawn()), GROUND)); // now none will: the smaller one is taken
	}
	g_where = "a window that becomes larger, and there is no layer for it";
	{
		OwnArt data;
		ready(data);
		Viewer v(data, 1280, 800);
		Looks  looks {v};
		v.Frames(60);
		data.logo = {};
		v.width   = 1920;
		v.height  = 1080;
		v.Frames(40);
		begin(v);
		v.Frames(40);
		CHECK(is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && is(looks(0.3f, 0.3f, v.Drawn()), GROUND));
	}
	g_where = "a window that becomes larger";
	{
		OwnArt data;
		ready(data);
		Viewer v(data, 1280, 800);
		Looks  looks {v};
		v.Frames(60);
		v.width  = 1920;
		v.height = 1080;
		v.Frames(40);
		const auto& here = v.pages.Behind().Here();
		CHECK(data.Asked("start 1920x1080") == 1 && data.Asked("logo 1920x1080") == 1 && here.start_whole && here.layer.rgba.empty() && here.logo != nullptr && v.pages.Behind().Count() == 1);
		begin(v);
		v.Frames(40);
		CHECK(is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && is(looks(0.3f, 0.3f, v.Drawn()), GROUND));
		g_where = "the graphics card was lost during the start";
		v.raster.reset();
		v.raster = std::make_unique<Raster>();
		v.Frames(60);
		CHECK(is(looks(0.7f, 0.3f, v.Drawn()), FIGURE) && v.pages.Behind().Count() == 2 && here.layer.rgba.empty());
		g_where = "their memory while the title is shown";
		data.state.step = TitleStep::Running;
		data.state.show = Show::Nothing;
		v.Frames(10);
		CHECK(v.pages.Behind().Count() == 0 && here.start.rgba.empty());
	}
}

// A logo that would lie under the text of a start stands in place of the name there, and nowhere else. One that ends above it stays where the title has it.
void ALowLogo() {
	const auto light = [](Viewer& v, float x, float y, const std::vector<uint32_t>& drawn) { // at a place of the layer
		const float w    = static_cast<float>(v.width) / v.pages.Scale();
		const float h    = static_cast<float>(v.height) / v.pages.Scale();
		const float wide = std::max(w, h * 16 / 9);
		return Light(v.At(drawn, (w - wide) / 2 + x * wide, (h - wide * 9 / 16) / 2 + y * wide * 9 / 16));
	};
	for (const auto [width, height]: {std::pair {640, 400}, {400, 640}, {860, 360}}) {
		for (const bool low: {false, true}) {
			for (const int late: {0, 1, 2}) { // nothing, pic1, there is none
				g_where = std::string(low ? "a little too low" : "just high enough") + (late == 0 ? "" : late == 1 ? ", with a late pic1" : ", without pic1") + " at " + std::to_string(width) + "x" + std::to_string(height);
				OwnArt data;
				data.Connected(5);
				data.colour = 0xFF000000;
				bool there  = false;
				if (late != 2) {
					data.start = [&, black = Two(1920, 1080, 0xFF000000)](TitlePicture& p) { return there && black(p); };
				}
				Viewer v(data, width, height);
				v.Frames(1);
				const float page   = static_cast<float>(height) / v.pages.Scale();
				const float layer  = std::max(1.0f, static_cast<float>(width) / static_cast<float>(height) * 9 / 16); // its height, in pages
				const float bottom = 0.5f + (0.5f - Style::START_CLEAR / page) / layer + (low ? 0.004f : -0.004f);
				data.logo          = Two(1920, 1080, 0, 0xFFFFFFFF, {0.52f, bottom - 0.1f, 0.12f, 0.1f});
				there              = late == 0;
				v.Frames(60);
				v.Send(Kind::Press);
				for (int i = 0; i < (late == 1 ? 60 : 30); i++) {
					there            = there || (late == 1 && i == 30);
					v.Frames(1);
					if (low && i % 3 == 0) { // never at both places
						const auto drawn = v.Drawn();
						CHECK(light(v, 0.58f, bottom - 0.05f, drawn) == light(v, 0.5f, bottom - 0.05f, drawn));
					}
				}
				const auto  drawn = v.Drawn();
				const auto* logo  = Find(v.pages, Look::Logo);
				CHECK(v.pages.Asked() == Question::Starting && (logo != nullptr) == low && (NameOfAStart(v.pages) != nullptr) == !low);
				CHECK((light(v, 0.58f, bottom - 0.05f, drawn) > 250) == !low);
				CHECK(logo == nullptr || (logo->text == data.state.titles[0].name && Light(v.At(drawn, logo->rect.x + 20, logo->rect.Bottom() - 20)) == 3 * 255));
			}
		}
	}

	g_where = "one that comes late: the name stays where it was until then, and is as large";
	OwnArt data;
	data.Connected(5);
	data.colour      = 0xFF000000;
	bool       there = false;
	data.logo        = [&, low = Two(1920, 1080, 0, 0xFF404040 | 0xFF00FF00, {0.4f, 0.8f, 0.2f, 0.1f})](TitlePicture& p) { return there && low(p); };
	Viewer v(data, 1280, 720);
	v.Frames(60);
	v.Send(Kind::Press);
	v.Frames(60);
	const Rect name    = NameOfAStart(v.pages)->rect;
	const auto letters = [&] { // where they are
		const auto drawn = v.Drawn();
		Rect       all   = {2000, 2000, 0, 0};
		for (float y = name.y - 60; y < name.Bottom(); y += 1) {
			for (float x = name.x; x < name.x + 400; x += 1) {
				if ((v.At(drawn, x, y) & 255) > 120) { // (the logo has less red)
					all = {std::min(all.x, x), std::min(all.y, y), std::max(all.w, x), std::max(all.h, y)};
				}
			}
		}
		return std::array {all.x, all.y, all.w, all.h};
	};
	const auto before = letters();
	there             = true;
	v.Frames(3);
	const auto after = letters();
	CHECK(Find(v.pages, Look::Logo) != nullptr && v.pages.Behind().Here().logo_seen < 0.3f && before[0] < 2000);
	for (size_t i = 0; i < before.size(); i++) {
		CHECK(std::abs(after[i] - before[i]) <= 1); // (it is already a little fainter)
	}

	g_where = "one of full height over a white picture";
	OwnArt white;
	white.Connected(5);
	white.start = Two(1920, 1080, 0xFFFFFFFF);
	white.logo  = Two(1920, 1080, 0, 0xFFFFFFFF, {0.4f, 0.7f, 0.1f, 0.2f});
	Viewer u(white, 1280, 720);
	u.Frames(60);
	u.Send(Kind::Press);
	u.Frames(60);
	const auto drawn = u.Drawn();
	const Rect logo  = Find(u.pages, Look::Logo)->rect;
	CHECK(static_cast<float>(Light(u.At(drawn, logo.x - 10, logo.CentreY()))) <= 3 * 255 * Style::EDGES_SHARE + 3 * 24); // as dark there as at the edges
}

// On the card lies the picture that is behind the page, whole, and the title's logo.
void TheCardsPicture() {
	const auto open = [](Viewer& v) {
		v.Send(Kind::Press);
		v.Frames(20);
		CHECK(v.pages.Asked() == Question::PlayOrClose && Find(v.pages, Look::TitleCard) != nullptr);
	};
	const auto word = [](int x, int y, int w, int h, uint32_t colour) { // three bars, on a layer of 1920 * 1080
		return [=](TitlePicture& p) {
			p.width  = 1920;
			p.height = 1080;
			p.rgba.assign(1920u * 1080 * 4, 0);
			for (int py = y; py < y + h; py++) {
				for (int px = x; px < x + w; px++) {
					const bool bar = (px - x) * 5 / w % 2 == 0;
					for (size_t c = 0; bar && c < 4; c++) {
						p.rgba[(static_cast<size_t>(py) * 1920 + static_cast<size_t>(px)) * 4 + c] = static_cast<uint8_t>(colour >> (8 * c));
					}
				}
			}
			return true;
		};
	};
	for (const auto [width, height]: {std::pair {1280, 800}, {1920, 1080}, {800, 1280}}) {
		const std::string where = " at " + std::to_string(width) + "x" + std::to_string(height);
		g_where                 = "the picture" + where;
		OwnArt data;
		data.colour = 0xFF40C0F0;
		data.Connected(5);
		data.Run(TitleStep::Running);
		Viewer v(data, width, height);
		v.Frames(60);
		const size_t asked = data.Asked(" background ");
		open(v);
		const Rect card  = Find(v.pages, Look::TitleCard)->rect;
		auto       drawn = v.Drawn();
		for (const float x: {card.x + 3, card.CentreX(), card.Right() - 3}) { // as it is, from edge to edge, and then more and more the card
			CHECK(v.At(drawn, x, card.y + 24) == data.colour && v.At(drawn, x, card.y + Style::CARD_FADE - 2) == data.colour);
			int last = Light(data.colour);
			for (float y = Style::CARD_FADE; y < Style::CARD_NAME - 60; y += 1) {
				const int light = Light(v.At(drawn, x, card.y + y));
				CHECK(light <= last && light >= last - 12);
				last = light;
			}
			CHECK(v.At(drawn, x, card.y + Style::CARD_PICTURE + 1) == Style::PANEL);
		}
		CHECK(data.Asked(" background ") == asked && v.pages.Behind().Count() == 1); // no second one for it
		CHECK(Light(v.At(drawn, 10, v.pages.Elements()[0].rect.Bottom() + 60)) < Light(data.colour) / 4); // behind it stays dark

		// In another shape it is whole too.
		g_where = "a picture of another shape" + where;
		OwnArt wide;
		wide.width  = 1920;
		wide.height = 540;
		wide.colour = data.colour;
		wide.Connected(5);
		wide.Run(TitleStep::Running);
		Viewer u(wide, width, height);
		u.Frames(60);
		open(u);
		drawn = u.Drawn();
		CHECK(u.At(drawn, card.x + 3, card.y + 100) == Style::PANEL && u.At(drawn, card.x + 3, card.y + 130) == data.colour && u.At(drawn, card.Right() - 3, card.y + 130) == data.colour);

		// The name is there until the logo is. Nothing else moves for either of them.
		for (const uint32_t ground: {0xFFFFFFFFu, 0xFF000000u}) {
			g_where = std::string("a picture and a logo that come late, over ") + (ground == 0xFF000000u ? "black" : "white") + where;
			struct Late: OwnArt {
				bool there = false;
				bool Picture(const std::string& title, Art kind, int w, int h, TitlePicture& picture) override { return there && OwnArt::Picture(title, kind, w, h, picture); }
			} late;
			late.colour = ground;
			late.logo   = word(700, 300, 500, 200, 0xFFFFFFFF);
			late.Connected(5);
			late.Run(TitleStep::Running);
			Viewer w(late, width, height);
			w.Frames(20);
			open(w);
			const auto places = [&] {
				std::vector<std::array<float, 4>> all;
				for (const auto& e: w.pages.Elements()) {
					all.push_back({e.rect.x, e.rect.y, e.rect.w, e.rect.h});
				}
				return all;
			};
			const auto before = places();
			auto       plain  = w.Drawn();
			const Rect logo   = Find(w.pages, Look::Logo)->rect;
			CHECK(w.At(plain, card.CentreX(), card.y + 24) == Style::PANEL && w.At(plain, card.Right() - 20, logo.y) == Style::PANEL);
			const auto name = [&](const std::vector<uint32_t>& of) { // white, in the lower line of the name
				size_t count = 0;
				for (float y = logo.Bottom() - 38; y < logo.Bottom(); y += 1) {
					for (float x = logo.x; x < logo.x + 200; x += 1) {
						count += Light(w.At(of, x, y)) > 600 ? 1 : 0;
					}
				}
				return count;
			};
			CHECK(name(plain) > 50 && name(plain) < 2500);
			late.there = true;
			w.Frames(2);
			CHECK(w.pages.Behind().Here().seen < 0.5f && places() == before);
			w.Frames(40);
			CHECK(places() == before && w.pages.Behind().Here().logo_seen >= 1);
			const auto   whole = w.Drawn();
			const float  high  = std::min(Style::LOGO_HEIGHT, Style::LOGO_WIDTH * 200 / 500);
			const float  long_ = high * 500 / 200;
			CHECK(w.At(whole, card.CentreX(), card.y + 24) == ground);
			for (const int bar: {0, 2, 4}) { // where the bars lie, it is white; between them there is no name any more, and white has 3 to 1 against it from top to bottom
				const float x = logo.x + (static_cast<float>(bar) + 0.5f) * long_ / 5;
				for (float y = logo.Bottom() - high + 2; y < logo.Bottom() - 2; y += 1) {
					CHECK(w.At(whole, x, y) == 0xFFFFFFFF);
					const double beside = Luminance(w.At(whole, logo.x + long_ + 40, y));
					CHECK(1.05 / (beside + 0.05) >= 4.5);
					if (y > logo.Bottom() - high / 2) { // and a logo of a middle brightness its lower half
						CHECK((0.19 + 0.05) / (beside + 0.05) >= 3);
					}
				}
			}
			CHECK(w.At(whole, logo.x - 4, logo.CentreY()) != 0xFFFFFFFF && w.At(whole, logo.x + long_ + 4, logo.CentreY()) != 0xFFFFFFFF);
			CHECK(w.raster->Bytes() <= 1920u * 1080 * 4 + (6u << 20));
		}

		g_where = "a dark logo, or none: the name" + where;
		OwnArt dark;
		dark.colour = 0xFF000000;
		dark.logo   = word(700, 300, 500, 200, 0xFF101010);
		dark.Connected(5);
		dark.Run(TitleStep::Running);
		Viewer w(dark, width, height);
		w.Frames(60);
		open(w);
		const Rect logo = Find(w.pages, Look::Logo)->rect;
		CHECK(w.pages.Behind().Here().logo == nullptr && Contrast(w, w.Drawn(), {logo.x, logo.Bottom() - 36, 160, 34}, Style::WHITE) >= 4.5);
	}

	g_where = "a title that is not the one behind: at once, and never more than two pictures";
	OwnArt data;
	data.Connected(9);
	data.Run(TitleStep::Running);
	Viewer v(data, 1920, 1080);
	v.Frames(60);
	CHECK(v.pages.Behind().Title() == "MADE10000");
	v.Send(Kind::Move);
	v.Frames(8);
	v.Send(Kind::Press);
	v.Frames(2);
	CHECK(v.pages.Asked() == Question::CloseFirst && v.pages.Behind().Title() == "MADE10004" && data.Asked("MADE10004 background") == 1);
	v.Frames(60);
	CHECK(v.pages.Behind().Here().seen >= 1 && v.raster->Bytes() <= 2u * 1920 * 1080 * 4 + (6u << 20));
}

// Over a white picture: from left to right nothing changes, and downwards it only becomes brighter, but for the help.
void NothingSmears() {
	for (const auto [width, height]: SIZES) {
		g_where = "over white at " + std::to_string(width) + "x" + std::to_string(height);
		OwnArt data;
		data.Connected(60);
		Viewer v(data, width, height);
		v.Frames(60);
		const auto  drawn = v.Drawn();
		const Rect  view  = v.pages.View();
		const float left  = Style::MARGIN / 4; // beside the tabs and the titles
		int         last  = 0;
		for (float y = 1; y < view.Bottom() - 1; y += 1) {
			const int light = Light(v.At(drawn, left, y));
			CHECK(light >= last - 1 && light <= last + 6 + (last == 0 ? 999 : 0));
			last = light;
			if (y < view.y + 4 && y > view.y) { // where nothing stands
				for (float x = 700; x < view.Right() - Style::MARGIN; x += 4) {
					CHECK(std::abs(Light(v.At(drawn, x, y)) - light) <= 3);
				}
			}
		}
		CHECK(last > Light(Style::GROUND) + 50);
	}
}

void TheMarkOfTheApp() {
	const auto marks = [](const Player& p) {
		return std::count_if(p.pages->Elements().begin(), p.pages->Elements().end(), [](const Element& e) { return e.look == Look::Mark; });
	};
	g_where = "where the app's own mark is";
	Player none(By::Pad);
	CHECK(marks(none) == 1);
	const auto drawn = none.Drawn();
	size_t     green = 0;
	for (const uint32_t c: drawn) {
		green += c == IM_COL32(15, 143, 134, 255) ? 1 : 0;
	}
	CHECK(green > 3000);
	none.data.Boxes();
	none.Settle();
	CHECK(marks(none) == 0);
	Player library(By::Pad, [](MadeUpData& d) { d.Connected(9); });
	CHECK(marks(library) == 0);
}

// Whatever comes, in whatever order, while the box does what it wants.
void AnythingGoes(uint32_t seed, int count) {
	std::mt19937 random(seed);
	const auto   upto = [&](uint32_t n) { return static_cast<uint32_t>(random() % n); };
	const float  odd[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1e30f, 1e30f, -0.5f, 1.5f, 0, 1};
	const auto   place = [&]() { return upto(40) == 0 ? odd[upto(8)] : static_cast<float>(upto(1000)) / 1000; };
	MadeUpData   data;
	data.icon       = 64;
	data.background = 64;
	Pages        pages(data);
	ImGui::SetCurrentContext(pages.Context());
	auto                  raster = std::make_unique<Raster>();
	uint64_t              now    = 0;
	int                   width  = 1280;
	int                   height = 800;
	std::vector<uint32_t> picture;
	std::set<std::pair<Page, Question>> seen;
	const char*           names[] = {"", "\n\t", "A", "\xFF\xFE\x80", "\xF0\x9F\x8E\xAE \xE6\x97\xA5\xE6\x9C\xAC", "Ein ganz langer Name, der nirgends Platz hat, und noch viel l\xC3\xA4nger ist als das"};
	for (int i = 0; i < count; i++) {
		g_where = "seed " + std::to_string(seed) + ", event " + std::to_string(i);
		PageEvent e;
		e.kind      = static_cast<Kind>(upto(12));
		e.by        = static_cast<By>(upto(3));
		e.pad       = static_cast<PadLook>(upto(4));
		e.direction = static_cast<Direction>(upto(4));
		e.down      = upto(3) != 0;
		e.dot       = upto(2) == 0;
		e.character = e.kind == Kind::Digit ? static_cast<char>('0' + upto(10)) : static_cast<char>(upto(256));
		e.x         = place();
		e.y         = e.kind == Kind::Scroll || e.kind == Kind::ScrollSpeed ? place() * 2 - 1 : place();
		pages.Take(e);
		auto& s = data.state;
		if (upto(12) == 0) {
			switch (upto(20)) {
				case 0: s.link = static_cast<LinkStep>(upto(3)); break;
				case 1: s.pairing = static_cast<PairingStep>(upto(5)); break;
				case 2: s.problem = static_cast<Problem>(upto(static_cast<uint32_t>(Problem::OutsideSteam) + 1)); break;
				case 3: s.step = static_cast<TitleStep>(upto(6)); break;
				case 4: s.show = static_cast<Show>(upto(3)); break;
				case 5: s.title = s.titles.empty() ? "gone" : s.titles[upto(static_cast<uint32_t>(s.titles.size()))].id; break;
				case 6: s.titles.resize(upto(static_cast<uint32_t>(s.titles.size()) + 1)); break;
				case 7: s.systems.resize(upto(static_cast<uint32_t>(s.systems.size()) + 1)); break;
				case 8: data.Boxes(); break;
				case 9:
				case 10: data.Connected(upto(60)); break;
				case 11:
					if (!s.titles.empty()) {
						s.titles[upto(static_cast<uint32_t>(s.titles.size()))].name = names[upto(6)];
						s.titles[upto(static_cast<uint32_t>(s.titles.size()))].away = upto(2) == 0;
					}
					break;
				case 12:
					width  = static_cast<int>(1 + upto(3000));
					height = static_cast<int>(1 + upto(2000));
					break;
				case 13: s.settings.picture = {upto(3) * 1000, 5}; break;
				case 14: s.system = upto(2) == 0 || s.systems.empty() ? "nowhere" : s.systems[0].id; break;
				case 15:
					s.may_start   = upto(4) != 0;
					s.has_service = upto(4) != 0;
					s.service_away = upto(4) == 0;
					s.problem_title = names[upto(6)];
					s.sound_moves = upto(4) != 0;
					break;
				case 16:
					if (!s.systems.empty()) {
						s.systems[0] = {names[upto(6)], names[upto(6)], upto(2) == 0, upto(2) == 0, names[upto(6)], upto(2) == 0, static_cast<int>(upto(5)) - 1, names[upto(6)]};
					}
					break;
				case 17:
					s.searching = !s.searching;
					s.wrong_codes += upto(2);
					break;
				default: data.Go(); break;
			}
		}
		if (upto(3) != 0) {
			continue;
		}
		now += upto(5) == 0 ? upto(2'000'000) : upto(20'000);
		data.now_us = now;
		auto* drawn = pages.Frame(width, height, now);
		if (upto(300) == 0) {
			raster->Draw(drawn, std::min(width, 400), std::min(height, 300), 0, picture);
		} else {
			raster->Textures(drawn);
		}
		if (upto(2000) == 0) { // the graphics card is lost
			ImGui::SetCurrentContext(pages.Context());
			raster.reset();
			raster = std::make_unique<Raster>();
		}
		if (!pages.Alone()) {
			CHECK(pages.Focus() >= 0);
			CHECK(pages.Elements()[static_cast<size_t>(pages.Focus())].top);
			seen.insert({pages.Where(), pages.Asked()});
		}
		CHECK(pages.TitlePictures().Count() <= Pictures::MOST && pages.Behind().Count() <= Backdrop::MOST);
	}
	std::printf("  seed %u: %zu pages and questions seen\n", seed, seen.size());
	ImGui::SetCurrentContext(pages.Context());
}

void HowLong() {
	Player     p(By::Pad, [](MadeUpData& d) { d.Connected(300); }, 1920, 1080);
	const auto begin = std::chrono::steady_clock::now();
	for (int i = 0; i < 500; i++) {
		p.Frame();
	}
	const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - begin).count() / 500;
	std::printf("  a frame with 300 titles: %lld us, textures %zu KB\n", static_cast<long long>(us), p.raster->Bytes() / 1024);
	for (const auto [width, height]: {std::pair {3840, 2160}, {1920, 1080}}) { // the frame that takes a background
		OwnArt data;
		data.width  = width;
		data.height = height;
		data.Connected(3);
		TitlePicture made;
		data.Picture("", Art::Background, 0, 0, made);
		struct Ready: MadeUpData {
			TitlePicture picture;
			bool         there = false;
			bool Picture(const std::string&, Art kind, int, int, TitlePicture& to) override {
				if (kind != Art::Background || !there) {
					return false;
				}
				to = std::move(picture);
				return true;
			}
		} ready;
		ready.Connected(3);
		ready.picture = std::move(made);
		Viewer v(ready, 1920, 1080);
		v.Frames(5);
		ready.there       = true;
		const auto before = std::chrono::steady_clock::now();
		v.pages.Frame(1920, 1080, v.now + 16'000);
		const auto took = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - before).count();
		std::printf("  a frame that takes a background of %dx%d: %lld us\n", width, height, static_cast<long long>(took));
	}
	const auto whole = [](int width, int height, uint32_t colour) {
		TitlePicture made {width, height, {}};
		made.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
		for (size_t at = 0; at < made.rgba.size(); at++) {
			made.rgba[at] = static_cast<uint8_t>(colour >> (at % 4 * 8));
		}
		return made;
	};
	const auto layer = [](uint32_t colour) { // the frame that takes one that is all of this colour; the best of some
		long long best = std::numeric_limits<long long>::max();
		for (int i = 0; i < 7; i++) {
			OwnArt data;
			data.width = 0;
			data.Connected(3);
			TitlePicture made;
			made.width  = 1920;
			made.height = 1080;
			made.rgba.resize(1920u * 1080 * 4);
			for (size_t at = 0; at < made.rgba.size(); at++) {
				made.rgba[at] = static_cast<uint8_t>(colour >> (at % 4 * 8));
			}
			bool there = false;
			data.logo  = [&](TitlePicture& p) {
				p = there ? std::move(made) : TitlePicture {};
				return there;
			};
			Viewer v(data, 1920, 1080);
			v.Frames(5);
			there             = true;
			const auto before = std::chrono::steady_clock::now();
			v.pages.Frame(1920, 1080, v.now + 16'000);
			best = std::min(best, static_cast<long long>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - before).count()));
		}
		return best;
	};
	const long long covers = layer(0xFF8090A0);
	const long long clear  = layer(0x008090A0);
	std::printf("  one that takes a layer: %lld us, a clear one: %lld us\n", covers, clear);
	const auto lays = [&](int width, int height, uint32_t colour) { // the frame in which such a layer comes to the picture of the start
		long long best = std::numeric_limits<long long>::max();
		for (int i = 0; i < 5; i++) {
			OwnArt data;
			data.Connected(3);
			bool there = false;
			data.start = Two(1920, 1080, 0xFF804020);
			data.logo  = [&, made = whole(width, height, colour)](TitlePicture& p) mutable {
				p = there ? std::move(made) : TitlePicture {};
				return there;
			};
			Viewer v(data, 1920, 1080);
			v.Frames(60);
			there             = true;
			const auto before = std::chrono::steady_clock::now();
			v.pages.Frame(1920, 1080, v.now + 16'000);
			best = std::min(best, static_cast<long long>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - before).count()));
			CHECK(v.pages.Behind().Here().start_whole);
		}
		return best;
	};
	std::printf("  one that lays it on the picture of the start: %lld us, a clear one %lld, one of 1280x720 %lld\n", lays(1920, 1080, 0xE08090A0), lays(1920, 1080, 0), lays(1280, 720, 0xE08090A0));
#ifdef NDEBUG // (what is not optimised is slow everywhere)
	CHECK(covers < 8 * clear); // (3 times as long; 15 times when each pixel's brightness is worked out anew)
#endif
}
} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	SomeOfThem some(argc, argv);
	if (argc > 2) { // more of it: ui_tests <first seed> <count of seeds>
		for (int i = 0; i < std::atoi(argv[2]); i++) {
			AnythingGoes(static_cast<uint32_t>(std::atoi(argv[1]) + i), 60'000);
		}
		return 0;
	}
	const std::pair<const char*, void (*)()> tests[] = {
		{"how long", HowLong},
		{"short texts", ShortTexts},
		{"more fonts", MoreFonts},
		{"only a text", OnlyAText},
		{"swapped signs", SwappedSigns},
		{"settings' values", SettingsValues},
		{"the version at the settings' end", TheVersionAtTheEnd},
		{"a newer version", ANewerVersion},
		{"picture over the title", PictureOverTitle},
		{"what the picture is", WhatThePictureIs},
		{"sign over the title", SignOverTitle},
		{"hint over the title", HintOverTitle},
		{"ray", TheRay},
		{"code", TheCode},
		{"code by two hands", TheCodeByTwoHands},
		{"address", TheAddress},
		{"back on the first page", BackOnTheFirstPage},
		{"buttons of pad and keys", TheButtonsOfPadAndKeys},
		{"holding repeats", HoldingRepeats},
		{"what comes in between", WhatComesInBetween},
		{"pictures of titles", PicturesOfTitles},
		{"nothing is cut off", NothingIsCutOff},
		{"300 titles", ManyTitles},
		{"few titles while one runs", FewTitlesWhileOneRuns},
		{"watch only ends nothing", WatchOnlyEndsNothing},
		{"without a service", WithoutAService},
		{"the press that comes late", ThePressThatComesLate},
		{"which game is closed", WhichGameIsClosed},
		{"the screen in the list", TheScreenInTheList},
		{"wrong codes in a row", WrongCodesInARow},
		{"problems over the title", ProblemsOverTheTitle},
		{"boxes that are not there", BoxesThatAreNotThere},
		{"paired ones first", PairedOnesFirst},
		{"two of one name", TwoOfOneName},
		{"unpairing", Unpairing},
		{"the pairing breaks", ThePairingBreaks},
		{"unpaired by the other end", UnpairedByTheOtherEnd},
		{"where the focus starts", TheFocusStartsWhereAPressCounts},
		{"who plays", WhoPlays},
		{"who watches", WhoWatches},
		{"questions about a title", QuestionsAboutATitle},
		{"a card changes", TheCardChanges},
		{"the card's picture", TheCardsPicture},
		{"questions are in front", QuestionsAreInFront},
		{"the same twice", TheSameTwice},
		{"names that say nothing", NamesThatSayNothing},
		{"a start that failed", AStartThatFailed},
		{"what cannot be started now", WhatCannotBeStartedNow},
		{"how a title ended", HowATitleEnded},
		{"the middle", TheMiddle},
		{"faults are amber", FaultsAreAmber},
		{"watch only is dim", WatchOnlyIsDim},
		{"the scroll bar", TheScrollBar},
		{"square pictures", SquarePictures},
		{"pictures grow", PicturesGrow},
		{"whole rows", WholeRows},
		{"where the list ends", WhereTheListEnds},
		{"disconnecting", Disconnecting},
		{"the line of help", TheLineOfHelp},
		{"every press counts", EveryPressCounts},
		{"arrows under a pointer", ArrowsUnderAPointer},
		{"still playing", StillPlaying},
		{"taps while the list moves", TapsWhileTheListMoves},
		{"a system that comes and goes", ASystemThatComesAndGoes},
		{"which one they saw running", WhichOneTheySawRunning},
		{"the title ends and nobody says", TheTitleEndsAndNobodySays},
		{"the title that runs", TheTitleThatRuns},
		{"not found says why", NotFoundSaysWhy},
		{"an address without a box", AnAddressWithoutABox},
		{"broken names", BrokenNames},
		{"Steam Input says what it is", SteamInputSaysWhatItIs},
		{"the trackpads", TheTrackpads},
		{"gyro aim", GyroOfADeck},
		{"gyro hand", GyroOfAHeadset},
		{"TV picture", TheTvPicture},
		{"the page that installs", ThePageThatInstalls},
		{"how to play", HowToPlay},
		{"backgrounds follow the focus", BackgroundsFollowTheFocus},
		{"backgrounds stand still", BackgroundsStandStill},
		{"nothing smears", NothingSmears},
		{"the picture of a start", ThePictureOfAStart},
		{"a low logo", ALowLogo},
		{"backgrounds are bounded", BackgroundsAreBounded},
		{"late pictures move nothing", LatePicturesMoveNothing},
		{"every text can be read", EveryTextCanBeRead},
		{"a start shows the picture as it is", AStartShowsThePictureAsItIs},
		{"logos instead of names", LogosInsteadOfNames},
		{"the mark of the app", TheMarkOfTheApp},
		{"everything with each alone", EverythingWithEachAlone},
	};
	for (const auto& [name, test]: tests) {
		if (!some.Next(name)) {
			continue;
		}
		const auto begin = std::chrono::steady_clock::now();
		std::printf("%s\n", name);
		std::fflush(stdout);
		test();
		std::printf("  %lld ms\n", static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count()));
	}
	for (uint32_t seed = 1; seed <= 3; seed++) {
		if (some.Next("anything goes")) {
			AnythingGoes(seed, 30'000);
		}
	}
	std::printf("all right\n");
	return 0;
}
