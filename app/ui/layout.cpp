// What is where on each page.
#include "app/ui/look.h"
#include "app/ui/pages.h"
#include "app/ui/sizes.h"

#include <imgui_internal.h> // ImTextCharFromUtf8

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>
#include <utility>

namespace KytyLink {

namespace {
constexpr float VIEW_TOP    = 8;  // above and below what scrolls
constexpr float TAB_Y       = 22;
constexpr float TAB_HEIGHT  = 44;
constexpr float TAB_PAD     = 22;
constexpr float SHOULDER    = 46; // room for the pad's button beside the tabs
constexpr float GAP         = 12;
constexpr float CARD_HEIGHT = 84;
constexpr float ROW_HEIGHT  = 76;
constexpr float ARROW       = 48;
constexpr float WAY_HEIGHT = 40; // of the line below the pads that says how the panel is opened
constexpr float VALUE_WIDTH = 320; // with the arrows
constexpr float BUTTON      = 56;
constexpr float BUTTON_PAD  = 28;
constexpr float BUTTON_LEAST = 132;
constexpr float VERSION_WIDTH = 190; // "KytyLink 10.10.10"
constexpr float UPDATE_WIDTH = 170;
constexpr float BAND_GAP    = 16;
constexpr float LINE_HEIGHT = 32; // of one alone above the titles

constexpr uint64_t MINUTE_US = 60000000;

using Letters = std::pair<unsigned int, unsigned int>; // the first and the last of some that follow each other

bool IsAmong(unsigned int c, std::span<const Letters> some) {
	return std::any_of(some.begin(), some.end(), [c](const Letters& l) { return c >= l.first && c <= l.second; });
}

// They say how to write what is beside them, and show as nothing or as a mark.
bool IsControl(unsigned int c) {
	constexpr std::array<Letters, 6> CONTROLS = {{{0x7F, 0x9F}, {0xAD, 0xAD}, {0x200B, 0x200F}, {0x2028, 0x202E}, {0x2060, 0x206F}, {0xFEFF, 0xFEFF}}};
	return IsAmong(c, CONTROLS);
}

// False: nothing is to be seen of it, or an accent without its letter.
bool IsSeen(unsigned int c) {
	constexpr std::array<Letters, 7> SPACES = {{{0, ' '}, {0xA0, 0xA0}, {0x300, 0x36F}, {0x2000, 0x200A}, {0x202F, 0x202F}, {0x205F, 0x205F}, {0x3000, 0x3000}}};
	return !IsAmong(c, SPACES) && !IsControl(c);
}

// Names come from outside: a line break or a tab in one would tear the page, and what is no UTF-8 would show as a mark that says nothing.
std::string Clean(std::string_view text) {
	std::string       clean;
	const char* const end = text.data() + text.size();
	clean.reserve(text.size());
	for (const char* at = text.data(); at < end;) {
		if (const auto c = static_cast<unsigned char>(*at); c < 0x80) {
			clean += c < ' ' || c == 0x7F ? ' ' : *at;
			at++;
			continue;
		}
		unsigned int c      = 0;
		const int    length = std::max(ImTextCharFromUtf8(&c, at, end), 1);
		if (c != IM_UNICODE_CODEPOINT_INVALID && c <= IM_UNICODE_CODEPOINT_MAX && !IsControl(c)) {
			clean.append(at, static_cast<size_t>(length));
		}
		at += length;
	}
	return clean;
}

// Whether the space under what lies above `room` ends between two rows, or in a picture so that it is seen that it goes on: never in a name.
bool IsClean(float room, int rows, float side, float height, float step) {
	const float whole = std::floor(room / step);
	const float left  = room - whole * step;
	return whole < 0 || whole >= static_cast<float>(rows) || left >= height || left <= Style::TILE_PAD ||
		(left >= Style::TILE_PAD + 0.15f * side && left <= Style::TILE_PAD + 0.9f * side);
}

// As a player looks for them: part 2 before part 10, and capitals or not does not matter.
int CompareNames(std::string_view a, std::string_view b) {
	const auto digit = [](char c) { return c >= '0' && c <= '9'; };
	const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 'a' - 'A') : c; };
	while (!a.empty() && !b.empty()) {
		if (digit(a[0]) && digit(b[0])) {
			const auto take = [&](std::string_view& text) { // one number, without the zeros before it
				text.remove_prefix(std::min(text.find_first_not_of('0'), text.size()));
				const auto end    = static_cast<size_t>(std::find_if_not(text.begin(), text.end(), digit) - text.begin());
				const auto number = text.substr(0, end);
				text.remove_prefix(end);
				return number;
			};
			const auto one   = take(a);
			const auto other = take(b);
			if (one.size() != other.size()) {
				return one.size() < other.size() ? -1 : 1;
			}
			if (const int order = one.compare(other); order != 0) {
				return order;
			}
			continue;
		}
		const auto one   = static_cast<unsigned char>(lower(a[0]));
		const auto other = static_cast<unsigned char>(lower(b[0]));
		if (one != other) {
			return one < other ? -1 : 1;
		}
		a.remove_prefix(1);
		b.remove_prefix(1);
	}
	return a.empty() && b.empty() ? 0 : a.empty() ? -1 : 1;
}

Text StepText(TitleStep step) {
	switch (step) {
		case TitleStep::None: return Text::None;
		case TitleStep::Starting: return Text::Starting;
		case TitleStep::Loading: return Text::Loading;
		case TitleStep::Running: return Text::Running;
		case TitleStep::Closing: return Text::Closing;
		case TitleStep::NoAnswer: return Text::NoAnswer;
	}
	return Text::None;
}

Text ProblemText(Problem problem) {
	switch (problem) {
		case Problem::None: return Text::None;
		case Problem::NotFound: return Text::NotFound;
		case Problem::OtherKey: return Text::SystemChanged;
		case Problem::Busy: return Text::Busy;
		case Problem::NoMemory: return Text::NoMemory;
		case Problem::Lost: return Text::ConnectionLost;
		case Problem::NotStarted: return Text::NotStarted;
		case Problem::Ended: return Text::GameEnded;
		case Problem::Unpaired: return Text::NotPaired;
		case Problem::Crashed: return Text::Crashed;
		case Problem::TitleCrashed: return Text::GameCrashed;
		case Problem::TitleClosed: return Text::GameClosed;
		case Problem::TitleStopped: return Text::GameStopped;
		case Problem::TvOnly: return Text::TvOnly;
		case Problem::NotClosed: return Text::NotClosed;
		case Problem::OutsideSteam: return Text::OutsideSteam;
	}
	return Text::None;
}

std::string Number(uint32_t value, const char* unit) {
	char out[32];
	std::snprintf(out, sizeof(out), "%u%s", value, unit);
	return out;
}

constexpr const char* MIDDLE_DOT = " \xC2\xB7 "; // a dot

std::string Beside(std::string one, const std::string& other) {
	return one.empty() || other.empty() ? one + other : one + MIDDLE_DOT + other;
}

std::string DaysText(int days) {
	return days < 0 ? "" : days == 0 ? Say(Text::Today) : days == 1 ? Say(Text::Yesterday) : Number(static_cast<uint32_t>(days), " ") + Say(Text::DaysAgo);
}
} // namespace

uint64_t KeyOf(Act act, int which, std::string_view id) {
	uint64_t   hash = 14695981039346656037ull; // FNV-1a
	const auto add  = [&hash](uint8_t byte) { hash = (hash ^ byte) * 1099511628211ull; };
	add(static_cast<uint8_t>(act));
	add(static_cast<uint8_t>(which));
	for (const char c: id) {
		add(static_cast<uint8_t>(c));
	}
	return hash != 0 ? hash : 1;
}

// The name without the letters that are in no font; or the id when there is none, or little of it is left.
std::string Pages::NameOf(std::string_view name, std::string_view id) const {
	constexpr unsigned int LAST_OF_OURS = 0x52F; // Cyrillic: looking up each letter of 300 names takes too long
	int                    letters      = 0;
	int                    missing      = 0;
	std::string            kept;
	const char* const      end          = name.data() + name.size();
	for (const char* at = name.data(); at < end;) {
		unsigned int c       = 0;
		const int    length  = std::max(ImTextCharFromUtf8(&c, at, end), 1);
		const bool   unknown = c > LAST_OF_OURS && (c == IM_UNICODE_CODEPOINT_INVALID || c > IM_UNICODE_CODEPOINT_MAX || !m_font->IsGlyphInFont(static_cast<ImWchar>(c)));
		letters += IsSeen(c) ? 1 : 0;
		missing += unknown && IsSeen(c) ? 1 : 0;
		if (!unknown) {
			kept.append(at, static_cast<size_t>(length));
		}
		at += length;
	}
	return Clean(letters == 0 || 2 * missing > letters ? id : std::string_view(kept));
}

std::string Pages::TitleName(const std::string& id) const {
	const auto* title = FindTitle(id);
	return NameOf(title != nullptr ? std::string_view(title->name) : std::string_view(), id);
}

std::string Pages::BoxName(const std::string& id) const {
	const auto* box = FindBox(id);
	return box != nullptr ? NameOf(box->name, id) : std::string();
}

std::string Pages::ConnectedName() const {
	const std::string name = BoxName(State().system);
	return name.empty() ? NameOf({}, State().system) : name;
}

// A new one that went is nothing any more.
bool Pages::IsListed(const SystemInfo& box) const {
	return box.paired || box.here || (State().link == LinkStep::Connected && State().system == box.id);
}

std::vector<std::string> Pages::TwinNames() const {
	std::vector<std::pair<std::string, std::string>> all; // name and id: one that is there twice has no twin
	for (const auto& box: State().systems) {
		if (IsListed(box)) {
			all.emplace_back(NameOf(box.name, box.id), box.id);
		}
	}
	std::sort(all.begin(), all.end());
	all.erase(std::unique(all.begin(), all.end()), all.end());
	std::vector<std::string> twins;
	for (size_t i = 1; i < all.size(); i++) {
		if (all[i].first == all[i - 1].first && (twins.empty() || twins.back() != all[i].first)) {
			twins.push_back(all[i].first);
		}
	}
	return twins;
}

std::string Pages::AddressOf(const SystemInfo& box, const std::vector<std::string>& twins) const {
	return std::binary_search(twins.begin(), twins.end(), NameOf(box.name, box.id)) ? Clean(box.address) : std::string();
}

bool Pages::IsNew(uint64_t key) {
	const auto at = std::lower_bound(m_keys.begin(), m_keys.end(), key);
	if (at != m_keys.end() && *at == key) {
		return false;
	}
	m_keys.insert(at, key);
	return true;
}

Element& Pages::Add(Look look, const Rect& rect, std::string_view text) {
	auto& e = m_elements.emplace_back();
	e.look  = look;
	e.rect  = rect;
	e.text  = Clean(text);
	e.top   = m_question == Question::None;
	return e;
}

Element& Pages::AddAct(Look look, const Rect& rect, std::string_view text, Act act, int which, std::string_view id) {
	auto& e = Add(look, rect, text);
	e.act   = act;
	e.which = which;
	e.id    = id;
	e.key   = KeyOf(act, which, id);
	return e;
}

Rect Pages::Column(float widest) const {
	const float w = std::min(m_width - 2 * Style::MARGIN, widest);
	return {(m_width - w) / 2, Style::TOP, w, m_height - Style::TOP - Style::BOTTOM};
}

std::string Pages::SizeText(const PictureSize& size) const {
	return size.width == 0 ? Say(Text::Automatic) : Number(size.width, "x") + Number(size.height, "");
}

void Pages::Build() {
	Follow();
	m_elements.clear();
	m_view    = AboveHelp();
	m_content = 0;
	m_rows    = 0;
	m_keys.clear();
	switch (m_page) {
		case Page::Systems:
			BuildTabs();
			BuildBoxes();
			break;
		case Page::Library:
			BuildTabs();
			BuildLibrary();
			break;
		case Page::Settings:
			BuildTabs();
			BuildSettings();
			break;
		case Page::Code:
		case Page::Address: BuildTyping(); break;
		case Page::Panel: BuildPanel(); break;
		case Page::PicturePanel: BuildPicturePanel(); break;
		case Page::Count: break;
	}
	// Without the line of help the page is seen down to the edge. What is on it has been laid out for the page with the line: so nothing moves when another way of input takes over, but at
	// the very end of a list, which glides by as much.
	if (!HasHelp() && !OverTitle()) {
		m_view.h += Style::BOTTOM;
	}
	if (m_question != Question::None) {
		BuildQuestion();
	}
	for (auto& e: m_elements) {
		e.start = e.enabled ? e.start : 0;
	}
	KeepFocus();
	KeepPlaces();
}

void Pages::BuildTabs() {
	float x = Style::MARGIN + SHOULDER;
	for (const auto [page, text]: {std::pair {Page::Systems, Text::Systems}, {Page::Library, Text::Library}, {Page::Settings, Text::Settings}}) {
		const float w = m_painter.Width(Say(text), Style::TEXT) + 2 * TAB_PAD;
		auto&       e = AddAct(Look::Tab, {x, TAB_Y, w, TAB_HEIGHT}, text, Act::GoTo, static_cast<int>(page));
		e.header      = true;
		e.marked      = page == m_page;
		e.start       = e.marked ? 1 : 0;
		e.enabled     = TabOpen(page);
		x += w + 8;
	}
	constexpr float NEXT = 90; // the other button beside the tabs
	const float     room = m_width - Style::MARGIN - x - NEXT;
	if (State().link == LinkStep::Connected && room > 0) {
		const std::string name = ConnectedName();
		const float       w    = std::min(Style::SYSTEM_NAME + m_painter.Width(name, Style::TEXT_SMALL) + 1 + Style::SYSTEM_DOT - 2, room);
		auto&             e    = AddAct(Look::System, {m_width - Style::MARGIN - w, TAB_Y, w, TAB_HEIGHT}, name, Act::AskDisconnect);
		e.header               = true;
		e.verb                 = Text::Disconnect;
	}
}

void Pages::BuildBoxes() {
	constexpr float APART = 24; // more between the paired ones and the new ones than between any two

	const auto& s      = State();
	const auto  twins  = TwinNames();
	const Rect  column = Column(Style::COLUMN);
	float       y      = column.y + VIEW_TOP;
	uint8_t     start  = 200;
	size_t      count  = 0;
	for (const bool paired: {true, false}) {
		const size_t before = count;
		for (const auto& box: s.systems) {
			const bool connected = s.link == LinkStep::Connected && s.system == box.id;
			if (box.paired != paired || !IsListed(box) || !IsNew(KeyOf(Act::PickBox, 0, box.id))) {
				continue;
			}
			y += before != 0 && count == before ? APART : 0;
			count++;
			const bool busy  = !connected && box.here && !box.used_by.empty();
			const bool ended = !connected && box.unpaired_there; // from the other end
			const bool off   = paired && !s.searching;           // may be why it is not found
			const float leave = connected ? std::max(m_painter.Width(Say(Text::Disconnect), Style::TEXT) + 2 * BUTTON_PAD, BUTTON_LEAST) : 0; // the button beside it
			const Rect  r     = {column.x, y, column.w - (connected ? leave + GAP : 0), CARD_HEIGHT};
			auto&      e     = AddAct(Look::Card, r, NameOf(box.name, box.id), Act::PickBox, 0, box.id);
			e.scrolls        = true;
			e.marked         = connected;
			e.unpairs        = paired;
			e.enabled        = connected || (!busy && (box.here || !ended)); // (one that was not found may be there, in a network that hides it)
			e.warns          = busy || (box.here && ended);
			e.faint          = !connected && !box.here;
			e.value          = Say(connected ? Text::Connected : !box.here ? Text::Away : busy ? Text::Busy : !paired ? Text::New : ended ? Text::NotPaired : Text::Ready);
			e.note           = Beside(AddressOf(box, twins), busy ? Clean(box.used_by) : e.faint ? Beside(off ? Say(Text::OffPerhaps) : "", DaysText(box.last_seen_days)) : std::string());
			e.verb           = connected ? Text::Library : !paired ? Text::Pair : ended ? Text::PairAgain : Text::Connect;
			// The first that can be used; the last one that was, before all others.
			e.start          = s.system == box.id ? 255 : start;
			start            = static_cast<uint8_t>(std::max(start - 1, 4));
			if (const uint64_t key = e.key; paired) {
				auto& cross      = AddAct(Look::Cross, {r.Right() - Style::CROSS, y, Style::CROSS, r.h}, "", Act::AskUnpair, 0, box.id);
				cross.scrolls    = true;
				cross.by_pointer = true;
				cross.key        = key;
			}
			if (connected) {
				auto& button   = AddAct(Look::Button, {r.Right() + GAP, y, leave, CARD_HEIGHT}, Text::Disconnect, Act::AskDisconnect, 1);
				button.scrolls = true;
				button.start   = 2;
				button.verb    = Text::Disconnect;
			}
			y += CARD_HEIGHT + GAP;
		}
	}
	if (count == 0) {
		constexpr float MARK = 104;
		Add(Look::Mark, {column.CentreX() - MARK / 2, y + 28, MARK, MARK});
		y += 28 + MARK + 8;
		auto& e   = Add(s.searching ? Look::Spinner : Look::Head, {column.x, y, column.w, CARD_HEIGHT}, s.searching ? Text::Searching : Text::NoSystems);
		e.centred = true;
		y += CARD_HEIGHT + GAP;
	}
	const float w  = std::max(m_painter.Width(Say(Text::Address), Style::TEXT) + 2 * BUTTON_PAD, BUTTON_LEAST);
	auto&       at = AddAct(Look::Button, {count == 0 ? column.CentreX() - w / 2 : column.x, y, w, BUTTON}, Text::Address, Act::TypeAddress);
	at.scrolls     = true;
	at.start       = 3;
	if (s.searching && count != 0) {
		Add(Look::Spinner, {column.x + w + 24, y, column.w - w - 24, BUTTON}, Text::Searching).scrolls = true;
	}
	m_content = y + BUTTON + VIEW_TOP - Style::TOP;
}

void Pages::BuildTyping() {
	constexpr float LEFT    = 530;
	constexpr float BETWEEN = 90;
	constexpr float KEY_W   = 116;
	constexpr float KEY_H   = 92;
	constexpr float CELL    = 78;
	constexpr float CELL_H  = 96;

	const auto& s    = State();
	const bool  code = m_page == Page::Code;
	const float w    = m_painter.Width(Say(Text::Back), Style::TEXT) + 2 * TAB_PAD + 20;
	AddAct(Look::Tab, {Style::MARGIN, TAB_Y, w, TAB_HEIGHT}, Text::Back, Act::Leave).verb = Text::Back; // the first, and so the focus is here when nothing can be typed

	const float keys_w = 3 * KEY_W + 2 * GAP;
	const float keys_h = 4 * KEY_H + 3 * GAP;
	const float left   = (m_width - LEFT - BETWEEN - keys_w) / 2;
	const float top    = m_view.y + (m_view.h - keys_h) / 2;
	const bool  full   = m_typed.size() >= (code ? CODE_DIGITS : MOST_ADDRESS);
	const bool  shut   = code && (s.pairing == PairingStep::Checking || s.pairing == PairingStep::Wait || s.pairing == PairingStep::TooManyTries);

	float y = top + 40;
	Add(Look::Head, {left, y, LEFT, 44}, code ? Text::CodeOnTv : Text::Address);
	y += 50;
	if (code) {
		Add(Look::Note, {left, y, LEFT, 30}, m_picked_name);
	}
	y += 56;
	if (code) {
		for (int i = 0; i < static_cast<int>(CODE_DIGITS); i++) {
			const auto at = static_cast<size_t>(i);
			auto&      e  = Add(Look::Cell, {left + static_cast<float>(i) * (CELL + GAP), y, CELL, CELL_H}, at < m_typed.size() ? std::string_view(m_typed).substr(at, 1) : std::string_view());
			e.marked      = at == m_typed.size() && !shut;
		}
	} else {
		Add(Look::Cell, {left, y, LEFT, CELL_H}, m_typed).marked = true;
	}
	y += CELL_H + 20;
	if (code && m_gone_at != 0) {
		Add(Look::Spinner, {left, y, LEFT, 40}, Text::Searching);
	} else if (code && (s.pairing == PairingStep::Checking || (s.pairing == PairingStep::Wait && !m_was_wrong))) {
		Add(Look::Spinner, {left, y, LEFT, 40}, s.pairing == PairingStep::Checking ? Text::Checking : Text::WaitAMinute);
	} else if (code && (s.pairing != PairingStep::None || m_was_wrong) && m_typed.empty()) {
		const uint64_t left_us = m_wait_until - std::min(m_now + 1, m_wait_until); // (the last minute lasts until the system has answered)
		const auto     minutes = m_wait_s != 0 ? Number(static_cast<uint32_t>(left_us / MINUTE_US + 1), " min") : std::string();
		Add(Look::Label, {left, y, LEFT, 40}, Beside(Say(s.pairing == PairingStep::TooManyTries ? Text::TooManyTries : Text::WrongCode), minutes)).warns = true;
	}

	const float keys_x = left + LEFT + BETWEEN;
	const auto  place  = [&](int column, int row) { return Rect {keys_x + static_cast<float>(column) * (KEY_W + GAP), top + static_cast<float>(row) * (KEY_H + GAP), KEY_W, KEY_H}; };
	const auto  key    = [&](int column, int row, char c) {
		auto& e   = AddAct(Look::Key, place(column, row), std::string_view(&c, 1), Act::Type, c);
		e.enabled = !shut && !full;
		e.start   = c == '5' ? 3 : 2; // the shortest way to all others
	};
	for (int i = 0; i < 9; i++) {
		key(i % 3, i / 3, static_cast<char>('1' + i));
	}
	const float half = (KEY_W - GAP) / 2;
	Rect        r    = place(0, 3);
	if (!code) { // an address needs its point: beside the erasing key
		auto& point   = AddAct(Look::Key, {r.x, r.y, half, r.h}, ".", Act::Type, '.');
		point.enabled = !full;
		r             = {r.x + half + GAP, r.y, half, r.h};
	}
	auto& erase   = AddAct(Look::Key, r, "", Act::Type, '\b');
	erase.enabled = !shut && !m_typed.empty();
	erase.verb    = Text::Erase;
	key(1, 3, '0');
	auto& enter   = AddAct(Look::Key, place(2, 3), Text::Ok, Act::Enter);
	enter.enabled = !shut && (code ? full : !m_typed.empty());
	enter.marked  = enter.enabled;
	enter.verb    = Text::Ok;
	enter.start   = m_by == By::Keys ? 4 : 0; // the digits are typed, not picked
}

void Pages::BuildRunning(float& y) {
	constexpr float HEIGHT  = Style::BAND;
	constexpr float PAD     = 12;
	constexpr float PICTURE = HEIGHT - 2 * PAD;

	const auto&       s      = State();
	const Rect        column = Column(100000);
	const Rect        r      = {column.x, y, column.w, HEIGHT};
	const std::string name   = TitleName(s.title);
	const bool        runs   = s.step == TitleStep::Running;
	const bool        open   = runs && !s.tv_only; // it can be seen here
	auto&             card   = AddAct(Look::Panel, r, "", Act::PickRunning);
	card.scrolls             = true;
	card.enabled             = open || (s.may_start && !s.service_away && s.step != TitleStep::Closing);
	card.start               = 255;
	card.verb                = s.may_start || HasChoice() ? Text::Select : SeeText();

	auto& picture   = Add(Look::Picture, {r.x + PAD, r.y + PAD, PICTURE, PICTURE}, name);
	picture.scrolls = true;
	picture.id      = s.title;

	float right = r.Right() - 24;
	if (const Text only = s.tv_only ? Text::TvOnly : !s.may_start && s.has_service ? Text::WatchOnly : Text::None; only != Text::None) {
		const float w = m_painter.Width(Say(only), Style::TEXT_SMALL) + 1;
		auto&       e = Add(Look::Label, {right - w, r.y, w, HEIGHT}, only);
		e.scrolls     = true;
		e.warns       = true;
		right -= w + 24;
	}

	const float text_x = r.x + PAD + PICTURE + 24;
	const float text_w = right - text_x;
	const bool  two    = m_painter.Width(name, Style::TEXT_NAME) > text_w; // lines
	Add(Look::Name, {text_x, r.y + (two ? 9.0f : 20.0f), text_w, two ? 64.0f : 40.0f}, name).scrolls = true;
	auto& step   = Add(runs ? Look::Label : Look::Spinner, {text_x, r.y + (two ? 77.0f : 64.0f), text_w, 32}, StepText(s.step));
	step.scrolls = true;
	y += HEIGHT + BAND_GAP;
}

// The size of the tiles, and where their rows lie. Wherever a pad can bring the page to rest, the line of help must not cut through a name; for that
// the pictures become a little smaller, or the rows lie a little further apart.
Pages::Tiles Pages::PlaceTiles(const Rect& column, float first, int count) {
	constexpr float LEAST     = 160; // a tile's width, before it is fitted
	constexpr float BETWEEN   = 8;
	constexpr float LEAST_GAP = 6;
	constexpr float MOST_GAP  = 24;
	constexpr float MOST_LESS = 0.1f;

	Tiles t;
	t.columns          = std::max(static_cast<int>((column.w + BETWEEN) / (LEAST + BETWEEN)), 1);
	const int   rows   = (count + t.columns - 1) / t.columns;
	const float widest = (column.w + BETWEEN) / static_cast<float>(t.columns) - BETWEEN;
	const auto  height = [](float width) { return width - Style::TILE_PAD + Style::TILE_BELOW; };
	t.width            = widest;
	m_row_step         = height(widest) + LEAST_GAP;
	bool found         = false;
	for (float less = 0; less <= MOST_LESS * widest && !found; less += 1) {
		for (float gap = LEAST_GAP; gap <= MOST_GAP && !found; gap += 1) {
			const float width = widest - less;
			const float side  = width - 2 * Style::TILE_PAD;
			const float step  = height(width) + gap;
			// At the page's beginning, and with any row at the top.
			if (IsClean(m_view.Bottom() - first, rows, side, height(width), step) && IsClean(m_view.h - VIEW_TOP, rows, side, height(width), step)) {
				found      = true;
				t.width    = width;
				m_row_step = step;
			}
		}
	}
	t.across     = t.columns > 1 ? (column.w - t.width) / static_cast<float>(t.columns - 1) : 0;
	m_rows       = rows;
	m_row_first  = first;
	m_row_height = height(t.width);
	return t;
}

// Where the page rests so that the row is seen whole: at its beginning, at its end, or with a whole row at the top. The nearest one to where it is.
float Pages::RestFor(int row, float now) const {
	const auto  top    = [this](int i) { return m_row_first + static_cast<float>(i) * m_row_step - VIEW_TOP - m_view.y; };
	const float end    = std::max(m_content - m_view.h, 0.0f);
	const float needed = top(row) + VIEW_TOP + m_row_height + Style::FOCUS_LINE - m_view.h;
	if (needed <= 0 && row == 0) {
		return 0;
	}
	if (row == m_rows - 1 || (now >= end && top(row) + VIEW_TOP - Style::FOCUS_LINE >= end)) { // it is there, and the row is seen
		return end;
	}
	if (needed <= 0 && now < top(0) / 2) {
		return 0;
	}
	const int least = std::clamp(static_cast<int>(std::ceil((needed - top(0)) / m_row_step)), 0, row);
	const int near  = static_cast<int>(std::lround((now - top(0)) / m_row_step));
	return std::clamp(top(std::clamp(near, least, row)), 0.0f, end);
}

void Pages::BuildLibrary() {
	const auto& s      = State();
	const Rect  column = Column(100000);
	float       y      = column.y + VIEW_TOP;
	m_order.clear();
	for (size_t i = 0; i < s.titles.size(); i++) {
		const auto& id = s.titles[i].id;
		if (!(Runs() && id == s.title) && IsNew(KeyOf(Act::PickTitle, 0, id))) {
			m_order.push_back(i);
		}
	}
	std::sort(m_order.begin(), m_order.end(), [&](size_t a, size_t b) {
		const auto& one   = s.titles[a];
		const auto& other = s.titles[b];
		if (one.screen != other.screen) {
			return one.screen;
		}
		if (one.last_played != other.last_played) {
			return one.last_played > other.last_played;
		}
		const int by_name = CompareNames(one.name, other.name);
		return by_name != 0 ? by_name < 0 : a < b;
	});
	if (Runs()) {
		BuildRunning(y);
	} else if (!s.may_start && s.has_service) {
		auto& only   = Add(Look::Label, {column.x + Style::TILE_PAD, y, column.w - Style::TILE_PAD, LINE_HEIGHT}, Text::WatchOnly);
		only.scrolls = true;
		only.warns   = true;
		y += LINE_HEIGHT + VIEW_TOP;
	}
	if (m_order.empty()) {
		const Rect all = {column.x, y, column.w, 3 * CARD_HEIGHT};
		if (!Runs() && s.titles_known) {
			Add(Look::Head, all, Text::NoTitles).centred = true;
		} else if (!Runs()) {
			Add(Look::Spinner, all, Text::Loading).centred = true;
		}
		return;
	}
	const Tiles tiles = PlaceTiles(column, y, static_cast<int>(m_order.size()));
	int         count = 0;
	for (const size_t i: m_order) {
		const auto& title  = s.titles[i];
		const auto  across = static_cast<float>(count % tiles.columns);
		const auto  down   = static_cast<float>(count / tiles.columns);
		auto&       e      = AddAct(Look::Tile, {column.x + across * tiles.across, y + down * m_row_step, tiles.width, m_row_height}, NameOf(title.name, title.id), Act::PickTitle, 0, title.id);
		e.scrolls          = true;
		e.enabled          = s.may_start && s.step != TitleStep::Closing && !s.service_away && !title.away;
		e.note             = title.away ? Say(title.screen ? Text::DesktopMode : Text::FilesAway) : "";
		e.marked           = title.vr;
		e.start            = count == 0 ? 3 : 2;
		e.verb             = Text::Start;
		count++;
	}
	m_content = y + static_cast<float>(m_rows - 1) * m_row_step + m_row_height + VIEW_TOP - Style::TOP;
}

Element& Pages::AddSetting(float& y, const Rect& column, int which, Text name, std::string_view value, std::string_view note, bool warns, bool enabled) {
	const Rect   r   = {column.x, y, column.w, ROW_HEIGHT};
	const size_t at  = m_elements.size();
	auto&        row = AddAct(Look::Row, r, name, Act::Change, which);
	row.scrolls       = true;
	row.value         = value;
	row.note          = note;
	row.verb          = Text::Change;
	row.start         = which == 0 ? 3 : 2;
	row.warns         = warns;
	row.enabled       = enabled;
	const uint64_t key = row.key;
	const float    x   = r.Right() - 16 - VALUE_WIDTH;
	for (const bool forward: {false, true}) {
		auto& arrow      = AddAct(Look::Arrow, {forward ? x + VALUE_WIDTH - ARROW : x, r.y + (r.h - ARROW) / 2, ARROW, ARROW}, "", forward ? Act::Change : Act::ChangeBack, which);
		arrow.scrolls    = true;
		arrow.by_pointer = true;
		arrow.enabled    = enabled;
		arrow.key        = key;
	}
	y += ROW_HEIGHT + GAP;
	return m_elements[at];
}

// What can be seen at once in the title's picture.
void Pages::AddPictureSettings(float& y, const Rect& column) {
	const auto& s = State();
	if (!s.headset) {
		const uint32_t rate = s.settings.frame_rate;
		const bool     less = !CanShow(rate, s.screen_rate); // it was set at another screen
		AddSetting(y, column, SETTING_FRAME_RATE, Text::FrameRate, rate == 0 ? std::string(Say(Text::Automatic)) : Number(rate, "/s"),
		           less ? std::string(Say(Text::Now)) + " " + Number((s.screen_rate + 500) / 1000, "/s") : std::string(), true);
		// What it cannot do is said before it is chosen, and what runs when it is not what was set. A system that does not say when its pictures are due leaves nothing to choose.
		const FramePacing set     = s.settings.pacing;
		const FramePacing wanted  = s.pacing_said.value_or(set);
		const FramePacing runs    = wanted == FramePacing::Even && !s.figures.even_fits ? FramePacing::Automatic : wanted;
		const bool        no_time = s.link == LinkStep::Connected && !s.figures.says_due;
		const auto        name    = [](FramePacing p) { return std::string(Say(p == FramePacing::Even ? Text::Even : p == FramePacing::Off ? Text::Off : Text::Automatic)); };
		const std::string note    = no_time            ? Say(Text::NoTimes)
		                            : s.pacing_compares ? Say(Text::Comparing)
		                            : runs != set       ? std::string(Say(Text::Now)) + " " + name(runs)
		                            : s.figures.even_fits ? ""
		                                                  : name(FramePacing::Even) + ": " + Say(Text::SlowScreen);
		AddSetting(y, column, SETTING_PACING, Text::FramePacing, name(set), note, !no_time && (s.pacing_compares || runs != set), !no_time);
	}
	AddSetting(y, column, SETTING_BITRATE, Text::Bitrate, s.settings.most_mbit == 0 ? std::string(Say(Text::Automatic)) : Number(s.settings.most_mbit, " Mbit/s"), "", false);
	AddSetting(y, column, SETTING_HDR, Text::Hdr, Say(s.settings.hdr ? Text::Automatic : Text::Off), s.headset && !s.screen_hdr ? Say(s.figures.hdr_refused ? Text::HdrRefused : Text::SdrHeadset) : "", false, s.screen_hdr);
	if (!s.headset) {
		const bool other = s.settings.full_colour && s.link == LinkStep::Connected && s.figures.shown.width != 0 && !s.figures.full_colour;
		AddSetting(y, column, SETTING_FULL_COLOUR, Text::FullColour, Say(s.settings.full_colour ? Text::On : Text::Off), other ? std::string(Say(Text::Now)) + " 4:2:0" : std::string(), true);
	}
	auto& brightness = AddSetting(y, column, SETTING_BRIGHTNESS, Text::Brightness, (s.Brightness() > 0 ? "+" : "") + std::to_string(s.Brightness()), "", false, s.makes_sdr || s.brightens_here || s.whitens_here);
	brightness.steps = static_cast<int8_t>(BRIGHTNESS_STEPS);
	brightness.step  = static_cast<int8_t>(s.Brightness());
	const Text tone  = s.settings.tone == ToneStyle::Highlights ? Text::Highlights : s.settings.tone == ToneStyle::Contrast ? Text::Contrast : Text::Natural;
	AddSetting(y, column, SETTING_TONE, Text::ToneMapping, Say(tone), "", false, s.makes_sdr);
}

void Pages::BuildSettings() {
	const auto& s = State();
	float       y = Style::TOP + VIEW_TOP;
	const Rect  column = Column(Style::COLUMN);
	const bool  steam = s.settings.controllers == Controllers::SteamInput;
	const Text  note  = s.pad_trouble == PadTrouble::NoRight ? Text::NoAccess : steam ? Text::AsXboxPad : s.pad_trouble == PadTrouble::SteamToo ? Text::SteamToo : Text::None;
	AddSetting(y, column, SETTING_CONTROLLERS, Text::Controllers, Say(steam ? Text::SteamInput : Text::Direct), Say(note), true);
	Add(Look::PanelWay, {column.x + 16, y - GAP, column.w - 32, WAY_HEIGHT}).scrolls = true;
	y += WAY_HEIGHT;
	AddSetting(y, column, SETTING_SWAP, Text::SwapButtons, Say(s.settings.swaps_buttons ? Text::On : Text::Off), "", false);
	if (!s.headset) {
		AddSetting(y, column, SETTING_PADS_BEHIND, Text::PadsBehind, Say(s.settings.pads_behind ? Text::On : Text::Off), "", false);
	}
	if (s.trackpads) {
		AddSetting(y, column, SETTING_TRACKPADS, Text::Trackpads, Say(s.settings.one_trackpad ? Text::Single : Text::Split), "", false);
	}
	if (s.deck) {
		const GyroAim is = s.settings.gyro;
		AddSetting(y, column, SETTING_GYRO, Text::GyroAim, Say(is == GyroAim::Yaw ? Text::Yaw : is == GyroAim::Player ? Text::PlayerSpace : Text::Roll),
		           Say(is == GyroAim::Yaw ? Text::GyroUpright : is == GyroAim::Player ? Text::GyroGravity : Text::GyroWheel), false);
	}
	if (s.headset) {
		AddSetting(y, column, SETTING_GYRO_HAND, Text::GyroHand, Say(s.settings.gyro_hand == GyroHand::Right ? Text::Right : Text::Left), "", false);
	}
	if (s.clicks) {
		AddSetting(y, column, SETTING_CLICK, Text::ClickFeedback, s.settings.click == 0 ? std::string(Say(Text::Off)) : Number(s.settings.click, "%"), "", false);
	}
	const bool other = s.link == LinkStep::Connected && s.figures.shown.width != 0 && s.figures.shown != s.settings.picture;
	AddSetting(y, column, SETTING_PICTURE, Text::PictureSize, SizeText(s.settings.picture), other ? std::string(Say(Text::Now)) + " " + SizeText(s.figures.shown) : std::string(), s.settings.picture.width != 0);
	if (!s.headset) {
		AddSetting(y, column, SETTING_FULLSCREEN, Text::FullScreen, Say(s.fullscreen.value_or(s.settings.fullscreen) ? Text::On : Text::Off), "", false);
	}
	AddPictureSettings(y, column);
	const Text sound = s.settings.sound == SoundAt::Here ? Text::SoundHere : s.settings.sound == SoundAt::Tv ? Text::SoundTv : Text::SoundBoth;
	AddSetting(y, column, SETTING_SOUND, Text::Sound, Say(sound), s.plays_on && s.settings.sound == SoundAt::Here ? std::string(Say(Text::Now)) + " " + Say(Text::SoundBoth) : std::string(), false, s.sound_moves && !s.plays_on);
	if (!s.headset) {
		AddSetting(y, column, SETTING_MUTE_BEHIND, Text::MuteBehind, Say(s.settings.mute_behind ? Text::On : Text::Off), "", false);
		AddSetting(y, column, SETTING_WARNS, Text::ConnectionWarning, Say(s.settings.warns ? Text::On : Text::Off), "", false);
	}
	if (s.tv_row) {
		const TvPicture is = s.settings.tv;
		AddSetting(y, column, SETTING_TV, Text::TvPicture, !s.tv_known ? "" : Say(is == TvPicture::OneEye ? Text::OneEye : is == TvPicture::BothEyes ? Text::BothEyes : Text::Off), s.tv_known ? "" : Say(Text::OlderSystem), false, s.tv_known);
	}
	if (s.follows_eyes) {
		AddSetting(y, column, SETTING_EYES, Text::EyeTracking, Say(s.settings.eyes ? Text::On : Text::Off), "", false);
	}

	if (s.steam != SteamEntry::NotHere) {
		const Text name = s.steam == SteamEntry::NoSteam ? Text::NoSteam : s.steam == SteamEntry::There ? Text::InSteam : s.steam == SteamEntry::Moved ? Text::UpdateInSteam : Text::AddToSteam;
		const Text note = s.steam_step == SteamStep::CloseFirst ? Text::CloseSteam : s.steam_step == SteamStep::Asked ? Text::SteamAsked : s.steam_step == SteamStep::Failed ? Text::NotWritten : Text::None;
		auto&      row  = AddAct(Look::Row, {column.x, y, column.w, ROW_HEIGHT}, name, Act::AddToSteam);
		row.scrolls     = true;
		row.enabled     = (s.steam == SteamEntry::Missing || s.steam == SteamEntry::Moved) && s.steam_step != SteamStep::Asked;
		row.note        = Say(note);
		row.warns       = s.steam_step != SteamStep::Asked;
		y += ROW_HEIGHT + GAP;
	}
	if (s.update.step != UpdateStep::NotHere) {
		AddSetting(y, column, SETTING_UPDATES, Text::UpdateCheck, Say(s.settings.looks_for_updates ? Text::On : Text::Off), "", false);
	}
	if (!s.report.empty()) {
		auto& report   = AddAct(Look::Row, {column.x, y, column.w, ROW_HEIGHT}, Text::Report, Act::MakeReport);
		report.scrolls = true;
		report.enabled = !s.reporting;
		report.note    = s.reporting ? std::string(Say(Text::Checking)) : s.report;
		report.verb    = Text::Make;
		y += ROW_HEIGHT + GAP;
	}
	auto& quit   = AddAct(Look::Row, {column.x, y, column.w, ROW_HEIGHT}, Text::Quit, Act::Quit);
	quit.scrolls = true;
	quit.verb    = Text::Quit;
	y += ROW_HEIGHT;
	if (!s.version.empty()) { // no row: nothing can be done with it
		const bool  newer = s.update.step != UpdateStep::NotHere && s.update.step != UpdateStep::None;
		const float line  = newer ? BUTTON : 30;
		y += GAP;
		Add(Look::Note, {column.x + 28, y, newer ? VERSION_WIDTH : column.w - 56, line}, "KytyLink " + s.version).scrolls = true;
		if (newer) {
			AddUpdate({column.x + 28 + VERSION_WIDTH, y, column.w - 28 - VERSION_WIDTH, line});
		}
		y += line;
	}
	m_content = y + VIEW_TOP - Style::TOP;
}

// Beside the version: that there is a newer one, and the button that brings it, when this app can do that itself.
void Pages::AddUpdate(const Rect& r) {
	const auto& u    = State().update;
	const bool  fell = u.step == UpdateStep::Failed;
	std::string says;
	switch (u.step) {
		case UpdateStep::Downloading: says = std::string(Say(Text::Downloading)) + " " + Number(static_cast<uint32_t>(u.percent), "%"); break;
		case UpdateStep::Installing: says = Say(Text::Installing); break;
		case UpdateStep::Ready: says = Say(u.may ? Text::Ready : Text::DisconnectFirst); break;
		case UpdateStep::Failed:
			switch (u.fault) {
				case UpdateFault::NoConnection: says = Say(Text::Lost); break;
				case UpdateFault::NotThere: says = Say(Text::NotFound); break;
				case UpdateFault::WrongFile: says = Say(Text::WrongFile); break;
				case UpdateFault::DiskFull: says = Say(Text::DiskFull); break;
				case UpdateFault::NotWritable: says = Say(Text::NotWritable); break;
				case UpdateFault::Busy: says = Say(Text::Busy); break;
				case UpdateFault::None:
				case UpdateFault::NotInstalled: says = Say(Text::NotInstalled); break;
			}
			break;
		default: says = u.installs && !u.may ? Say(Text::DisconnectFirst) : std::string(Say(Text::New)) + " " + u.version; break;
	}
	auto& note   = Add(Look::Label, {r.x, r.y, r.w - UPDATE_WIDTH - GAP, r.h}, says);
	note.scrolls = true;
	note.warns   = fell;
	if (u.installs) {
		const Text text = u.step == UpdateStep::Ready ? Text::Restart : Text::Update;
		auto&      e    = AddAct(Look::Button, {r.Right() - UPDATE_WIDTH, r.y, UPDATE_WIDTH, r.h}, text, Act::Update);
		e.scrolls       = true;
		e.enabled       = u.may && (u.step == UpdateStep::Offered || u.step == UpdateStep::Ready || fell);
		e.verb          = text;
	}
}

void Pages::BuildPanel() {
	constexpr float WIDTH = 440;
	constexpr float PAD   = 24;
	constexpr float LINE  = 38;

	const auto& s     = State();
	const auto& f     = s.figures;
	const bool  other = f.shown != f.asked && f.asked.width != 0;
	const float lines = 5 + (other ? 1.0f : 0.0f);
	const Rect  r     = {m_width - Style::MARGIN - WIDTH, Style::MARGIN, WIDTH, PAD + 72 + lines * LINE + 16 + 3 * BUTTON + 2 * GAP + PAD + 40};
	const float x     = r.x + PAD;
	const float w     = WIDTH - 2 * PAD;
	m_view            = r;
	Add(Look::Panel, r).marked = true;
	const Text quality = s.no_picture ? Text::NoPicture : f.quality == Quality::Good ? Text::Good : f.quality == Quality::Weak ? Text::Weak : Text::Lost;
	Add(Look::Dot, {x, r.y + PAD, 14, 34}).warns = quality != Text::Good;
	Add(Look::Name, {x + 26, r.y + PAD, w - 26, 34}, quality);
	Add(Look::Note, {x, r.y + PAD + 36, w, 26}, BoxName(s.system));

	float      y      = r.y + PAD + 72;
	const auto figure = [&](Text name, const std::string& value, bool warns = false) {
		auto& e = Add(Look::Figure, {x, y, w, LINE}, name);
		e.value = value;
		e.warns = warns;
		y += LINE;
	};
	char lost[32];
	std::snprintf(lost, sizeof(lost), "%u.%u %%", f.lost_per_mille / 10, f.lost_per_mille % 10);
	const char* const colour = f.full_colour ? " 4:4:4" : s.settings.full_colour && !s.headset && f.shown.width != 0 ? " 4:2:0" : "";
	const Text range = f.hdr ? Text::Hdr : s.screen_hdr && s.settings.hdr && f.shown.width != 0 ? Text::Sdr : Text::None; // SDR is said to one who could have had HDR
	figure(Text::Picture, SizeText(f.shown) + (range != Text::None ? std::string(" ") + Say(range) : std::string()) + colour, other);
	if (other) {
		figure(Text::Asked, SizeText(f.asked));
	}
	figure(Text::Frames, Number(f.frames_per_second, "/s"));
	figure(Text::Delay, Number(f.delay_ms, " ms"));
	figure(Text::Network, Number(f.mbit_per_second, " Mbit/s"));
	figure(Text::LostData, lost, f.lost_per_mille >= 10);
	y += 16;
	const float half = (w - GAP) / 2;
	auto&       go   = AddAct(Look::Button, {x, y, half, BUTTON}, Text::Continue, Act::Continue);
	go.marked        = true;
	go.start         = 2;
	go.verb          = Text::Continue;
	AddAct(Look::Button, {x + half + GAP, y, half, BUTTON}, Text::Library, Act::ToPages).verb = Text::Library;
	y += BUTTON + GAP;
	AddAct(Look::Button, {x, y, w, BUTTON}, Text::Picture, Act::GoTo, static_cast<int>(Page::PicturePanel)).verb = Text::Picture;
	y += BUTTON + GAP;
	AddAct(Look::Button, {x, y, w, BUTTON}, Text::Disconnect, Act::AskDisconnect, 1).verb = Text::Disconnect;
}

void Pages::BuildPicturePanel() {
	constexpr float WIDTH = 620;
	constexpr float PAD   = 24;
	constexpr float HEAD  = 46;
	const float     rows  = State().headset ? 4 : 7; // of AddPictureSettings
	const float     high  = State().headset ? ROW_HEIGHT : 68; // seven of the usual ones are more than the lowest page has room for
	const float     each  = State().headset ? ROW_HEIGHT + GAP : high + 8;
	const Rect      r     = {m_width - Style::MARGIN - WIDTH, Style::MARGIN, WIDTH, PAD + HEAD + rows * each + PAD + 40};
	m_view                = r;
	Add(Look::Panel, r).marked = true;
	Add(Look::Name, {r.x + PAD, r.y + PAD, WIDTH - 2 * PAD, 34}, Text::Picture);
	const float  top   = r.y + PAD + HEAD;
	const size_t first = m_elements.size();
	float        y     = top;
	AddPictureSettings(y, {r.x + PAD, y, WIDTH - 2 * PAD, 0});
	for (size_t i = first; i < m_elements.size(); i++) {
		auto&       e   = m_elements[i];
		const float row = std::floor((e.rect.y - top) / (ROW_HEIGHT + GAP));
		e.scrolls       = false; // all of it is there
		if (e.look == Look::Row) {
			e.rect.y = top + row * each;
			e.rect.h = high;
		} else {
			e.rect.y += row * (each - ROW_HEIGHT - GAP) - (ROW_HEIGHT - high) / 2;
		}
	}
}

void Pages::Ask(std::string_view head, std::string_view note, std::vector<Choice> choices, Tone tone, std::string_view more) {
	constexpr float PAD   = 36;
	constexpr float LEAST = 600;
	constexpr float LINE  = 38;

	std::vector<float> widths;
	float              all = -GAP;
	for (const auto& c: choices) {
		widths.push_back(std::max(m_painter.Width(Say(c.text), Style::TEXT) + 2 * BUTTON_PAD, BUTTON_LEAST));
		all += widths.back() + GAP;
	}
	const bool  turning = tone == Tone::Waits;
	const float w       = std::min(std::max(all + 2 * PAD, LEAST), m_width);
	const float h       = PAD + 44 + (note.empty() ? 0 : LINE) + (more.empty() ? 0 : LINE) + 32 + BUTTON + PAD;
	const Rect  r       = {(m_width - w) / 2, (m_height - h) / 2, w, h};
	Add(Look::Shade, {0, 0, m_width, m_height}).top = true;
	Add(Look::Panel, r).top                         = true;
	auto& first = Add(Look::Head, {r.x + PAD, r.y + PAD, w - 2 * PAD - (turning ? 60 : 0), 44}, head);
	first.top   = true;
	first.warns = tone == Tone::Fault;
	if (turning) {
		Add(Look::Spinner, {r.Right() - PAD - 44, r.y + PAD, 44, 44}).top = true;
	}
	float y = r.y + PAD + 48;
	for (const auto line: {note, more}) {
		if (!line.empty()) {
			Add(Look::Note, {r.x + PAD, y, w - 2 * PAD, 30}, line).top = true;
			y += LINE;
		}
	}
	float x = r.x + PAD;
	y       = r.Bottom() - PAD - BUTTON;
	for (size_t i = 0; i < choices.size(); i++) {
		const Text text = choices[i].text;
		auto&      e    = AddAct(Look::Button, {x, y, widths[i], BUTTON}, text, Act::Answer, static_cast<int>(i));
		e.key           = KeyOf(Act::Answer, static_cast<int>(text));
		e.top           = true;
		e.enabled       = choices[i].enabled;
		// When the first cannot be pressed, one that changes nothing.
		e.start = i == 0 ? 3 : text == Text::Cancel || text == Text::Back ? 2 : 1;
		x += widths[i] + GAP;
	}
	m_choices = std::move(choices);
}

void Pages::AskAbout(const std::string& title, Begins begins, std::string_view line, std::string_view rest, std::vector<Choice> choices, bool main, bool apart) {
	constexpr float PAD        = Style::CARD_PAD;
	constexpr float LINE_Y     = 454;
	constexpr float LINE       = 28;
	constexpr float WITHIN     = 24;  // beside the text of a button
	constexpr float LEAST      = 112; // of its width,
	constexpr float LEAST_MAIN = 168; // and of the first one's

	const Rect  r    = {(m_width - Style::CARD_WIDTH) / 2, (m_height - Style::CARD_HEIGHT) / 2, Style::CARD_WIDTH, Style::CARD_HEIGHT};
	const float room = r.w - 2 * PAD;
	Add(Look::Shade, {0, 0, m_width, m_height}).top = true;
	auto& card = Add(Look::TitleCard, r);
	card.top   = true;
	card.id    = title;
	auto& logo = Add(Look::Logo, {r.x + PAD, r.y + Style::CARD_NAME - Style::LOGO_HEIGHT, room, Style::LOGO_HEIGHT}, TitleName(title));
	logo.top   = true;
	logo.id    = title;

	Rect at = {r.x + PAD, r.y + LINE_Y, room, LINE};
	if (begins == Begins::Turning) {
		Add(Look::Spinner, at, line).top = true;
	} else {
		if (begins == Begins::Dot) {
			Add(Look::Dot, {at.x, at.y, 12, at.h}).top = true;
			at.x += 22;
			at.w -= 22;
		}
		const float whole = rest.empty() ? 0 : m_painter.Width(rest, Style::TEXT_SMALL) + 1;
		const float w     = std::min(m_painter.Width(line, Style::TEXT_SMALL) + 1, at.w - whole);
		Add(Look::Note, {at.x, at.y, w, at.h}, line).top = true;
		if (!rest.empty()) {
			Add(Look::Note, {at.x + w, at.y, whole, at.h}, rest).top = true;
		}
	}

	std::vector<float> widths;
	float              all = 0;
	for (const auto& c: choices) {
		const float text = std::max(m_painter.Width(Say(c.text), Style::TEXT), m_painter.Width(Say(c.why), Style::TEXT_WITHIN));
		widths.push_back(std::max(text + 2 * WITHIN, widths.empty() ? LEAST_MAIN : LEAST));
		all += widths.back();
	}
	// (In a language with longer words each gives as much as the others.)
	const float fits = std::min(1.0f, (room - GAP * static_cast<float>(choices.size() - 1)) / all);
	float       x    = r.x + PAD;
	for (size_t i = 0; i < choices.size(); i++) {
		const float w = widths[i] * fits;
		x             = apart && i + 1 == choices.size() ? r.Right() - PAD - w : x;
		auto& e       = AddAct(Look::Choice, {x, r.Bottom() - PAD - BUTTON, w, BUTTON}, choices[i].text, Act::Answer, static_cast<int>(i));
		e.key         = KeyOf(Act::Answer, static_cast<int>(choices[i].text));
		e.top         = true;
		e.enabled     = choices[i].enabled;
		e.note        = Say(choices[i].why);
		e.marked      = main && i == 0;
		e.start       = i == 0 ? 3 : 0;
		x += w + GAP;
	}
	m_choices = std::move(choices);
}

// Over the title's picture, which fills the page as it does behind the library; its lower edge is made dark for this (DrawDark).
void Pages::BuildStarting() {
	constexpr float HEIGHT = Style::START_ROOM;

	const float w     = std::max(m_painter.Width(Say(Text::Back), Style::TEXT) + 2 * BUTTON_PAD, BUTTON_LEAST);
	const float y     = m_height - Style::BOTTOM - HEIGHT;
	const float right = m_width - Style::MARGIN - w;
	const float room  = right - 24 - Style::MARGIN;
	const Rect  name  = {Style::MARGIN, y + 10, room, Style::START_NAME};
	if (const auto& here = m_backdrop.Here(); here.logo_low && here.title == State().title) {
		auto& logo = Add(Look::Logo, {name.x, name.Bottom() - Style::LOGO_HEIGHT, name.w, Style::LOGO_HEIGHT}, TitleName(here.title));
		logo.top   = true;
		logo.id    = here.title;
	} else {
		Add(Look::Name, name, TitleName(State().title)).top = true;
	}
	Add(Look::Spinner, {Style::MARGIN, y + 48, room, 30}, StepText(State().step)).top = true;
	auto& way   = Add(Look::PanelWay, {0, y + 48, m_width, 30});
	way.top     = true;
	way.centred = true;
	auto& back  = AddAct(Look::Button, {right, y + (HEIGHT - BUTTON) / 2, w, BUTTON}, Text::Back, Act::Answer);
	back.key   = KeyOf(Act::Answer, static_cast<int>(Text::Back));
	back.top   = true;
	back.start = 3;
	m_choices  = {{Text::Back}};
}

void Pages::BuildQuestion() {
	const auto&       s     = State();
	const std::string about = ProblemBox();
	const auto*       box   = FindBox(about);
	const std::string title = TitleName(s.title);
	switch (m_question) {
		case Question::None: break;
		case Question::Problem: {
			std::vector<Choice> choices = {{Text::Back}};
			if (IsSought()) {
				Ask(Text::NotFound, m_address, {{Text::Again}, {Text::Back}}, Tone::Fault);
				break;
			}
			if (box != nullptr && (s.problem == Problem::NotFound || s.problem == Problem::Lost || s.problem == Problem::Busy)) {
				choices = {{Text::Again}, {Text::Back}};
				if (s.problem == Problem::NotFound && box->paired) {
					choices.push_back({Text::Unpair});
				}
			} else if (box != nullptr && s.problem == Problem::OtherKey) {
				if (s.may_pair) {
					choices.push_back({Text::PairAgain});
				}
			} else if (box != nullptr && s.problem == Problem::Unpaired) {
				choices = {{Text::PairAgain}, {Text::Back}};
			} else if (box != nullptr && s.problem == Problem::NoMemory) {
				const bool smaller = SmallerThan(s.settings.picture) != s.settings.picture;
				choices            = {{Text::SmallerPicture, smaller}, {Text::Back}};
			}
			const bool paired   = s.problem != Problem::NotStarted || !IsPairing(); // else it is the pairing that has not started, and no title
			const bool of_title = paired && (s.problem == Problem::NotStarted || s.problem == Problem::Ended || s.problem == Problem::TitleCrashed || s.problem == Problem::TitleClosed ||
			                                 s.problem == Problem::TitleStopped || s.problem == Problem::NotClosed || s.problem == Problem::TvOnly);
			const std::string which = !of_title ? std::string() : !s.problem_title.empty() ? NameOf(s.problem_title, s.problem_title) : title;
			const bool        both  = !which.empty() && !s.problem_note.empty();
			if (s.problem == Problem::NotFound && box != nullptr && box->paired) {
				Ask(Text::NotFound, BoxName(about), std::move(choices), Tone::Fault, s.problem_note.empty() ? std::string_view(Say(Text::OffPerhaps)) : std::string_view(s.problem_note));
				break;
			}
			if (s.problem == Problem::OutsideSteam) {
				Ask(Text::OutsideSteam, Say(Text::NoControllers), std::move(choices), Tone::Fault);
				break;
			}
			Ask(paired ? ProblemText(s.problem) : Text::NotPaired, both || (of_title && s.problem_note.empty()) ? which : !s.problem_note.empty() ? s.problem_note : BoxName(about), std::move(choices), Tone::Fault,
			    both ? std::string_view(s.problem_note) : std::string_view());
			break;
		}
		case Question::NoAnswer: Ask(Text::NoAnswer, title, {{Text::Wait}, {Text::EndGame}}, Tone::Fault); break;
		case Question::Connecting: Ask(Text::Connecting, BoxName(s.system), {{Text::Cancel}}, Tone::Waits); break;
		case Question::Starting: BuildStarting(); break;
		case Question::PlayOrClose: {
			const bool          runs = s.step == TitleStep::Running;
			const bool          open = runs && !s.tv_only;
			std::vector<Choice> choices;
			for (const int player: Ways()) {
				const Text first = PlaysAs() == 0 ? Text::Play : SeeText(); // (a watcher does not go on, he joins)
				const Text why   = s.tv_only ? Text::TvOnly : WhyNot(player);
				choices.push_back({choices.empty() ? first : player == 1 ? Text::PlayerOne : player == 2 ? Text::PlayerTwo : Text::Watch, open && why == Text::None, why});
			}
			if (s.may_start) {
				choices.push_back({RunsScreen() ? Text::Close : Text::CloseGame, !s.service_away});
			}
			const std::string who = !s.told_player ? std::string() : *s.told_player == 0 ? Say(Text::Watching) : std::string(Say(Text::Player)) + " " + std::to_string(*s.told_player);
			const bool        vr  = open && s.second == SecondPlace::VrGame;
			AskAbout(s.title, runs ? Begins::Dot : Begins::Turning, vr ? Say(Text::RunningInVr) : Beside(Say(StepText(s.step)), open ? who : std::string()), {}, std::move(choices), true, s.may_start);
			break;
		}
		case Question::CloseGame: AskAbout(s.title, Begins::Plain, Say(Text::SaveFirst), {}, {{Text::Cancel}, {Text::Close}}, false, false); break;
		case Question::CloseFirst:
			AskAbout(m_picked_title, Begins::Plain, std::string(Say(Text::Closes)) + " " + title, std::string(MIDDLE_DOT) + Say(Text::SaveFirst), {{Text::Cancel}, {Text::Switch}}, false, false);
			break;
		case Question::HowToPlay: AskAbout(m_picked_title, Begins::Plain, Say(Text::VrGame), {}, {{Text::InVr}, {Text::OnScreen}}, true, false); break;
		case Question::SystemGone: Ask(Text::NotFound, m_picked_name, {{Text::Back}}, Tone::Fault); break;
		case Question::Disconnect: Ask(ConnectedName(), "", {{Text::Disconnect}, {Text::Cancel}}); break;
		case Question::Quit: Ask(Text::QuitThis, "", {{Text::Cancel}, {Text::Quit}}, Tone::Asks); break;
		case Question::Unpair: {
			const auto*       picked  = FindBox(m_picked_box);
			const std::string address = picked != nullptr ? AddressOf(*picked, TwinNames()) : std::string();
			Ask(Text::UnpairThis, BoxName(m_picked_box), {{Text::Cancel}, {Text::Unpair}}, Tone::Asks, address);
			break;
		}
	}
}

} // namespace KytyLink
