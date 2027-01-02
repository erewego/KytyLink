// The pages' events, their focus and what a press does. layout.cpp says what is where, drawing.cpp how it looks.
#include "app/ui/pages.h"

#include "app/ui/focus.h"
#include "app/ui/look.h"
#include "app/ui/sizes.h"
#include "protocol/pose.h" // IsWithin

#include <algorithm>
#include <cmath>
#include <utility>

extern const unsigned char ROBOTO[];
extern const size_t        ROBOTO_BYTES;

namespace KytyLink {

namespace {
constexpr uint64_t REPEAT_AFTER_US = 400'000;
constexpr uint64_t ONE_FRAME_US = 16'000;
constexpr uint64_t HINT_US = 5'000'000; // long enough to find three buttons on the pad
constexpr uint64_t REPEAT_EVERY_US = 110'000;
// A second press right after the first must not answer the question that the first one has brought.
constexpr uint64_t SETTLE_US       = 250'000;
// Whoever played until now is still pressing, and has to see first that the title has ended.
constexpr uint64_t ENDED_US        = 1'000'000;
constexpr uint64_t STILL_US        = 500'000;   // and each further press shows that they have not yet,
constexpr uint64_t ENDED_MOST_US   = 3'000'000; // but whoever presses on for so long means it
constexpr float    POINTER_WAKES   = 8;  // a mouse that is bumped, or a hand that trembles, does not take the focus from a pad
constexpr float    VIEW_EDGE       = 16; // left free above and below what has the focus
constexpr float    REST_FOLLOWS    = 0.5f; // seconds: a hand that sinks slowly does not either
constexpr uint64_t GONE_US         = 5'000'000; // a box may be missing for so long while its code is typed
constexpr size_t   MOST_EVENTS     = 512;

bool IsTab(Page page) {
	return page == Page::Systems || page == Page::Library || page == Page::Settings;
}

// And lets this device in, as far as is known here.
bool IsPaired(const SystemInfo& box) {
	return box.paired && !box.unpaired_there;
}

uint64_t PlaceOf(const Element& e) {
	uint64_t all = 0;
	for (const uint64_t part: {e.key, static_cast<uint64_t>(std::lround(e.rect.x)), static_cast<uint64_t>(std::lround(e.rect.y)), static_cast<uint64_t>(std::lround(e.rect.w))}) {
		all = (all ^ part) * 1099511628211ull;
	}
	return all;
}

bool Overlaps(const Rect& a, const Rect& b) {
	return a.x < b.Right() && b.x < a.Right() && a.y < b.Bottom() && b.y < a.Bottom();
}
} // namespace

Pages::Pages(AppData& data): m_data(data) {
	ImGuiContext* before = ImGui::GetCurrentContext();
	m_context.reset(ImGui::CreateContext());
	ImGui::SetCurrentContext(m_context.get());
	auto& io       = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.LogFilename = nullptr;
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	m_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(ROBOTO), static_cast<int>(ROBOTO_BYTES), Style::TEXT, &config);
	ImGui::SetCurrentContext(before);
}

Pages::~Pages() {
	ImGuiContext* before = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(m_context.get());
	m_pictures.Clear();
	m_backdrop.Clear();
	ImGui::SetCurrentContext(before == m_context.get() ? nullptr : before);
}

bool Pages::AddFont(std::span<const uint8_t> ttf) {
	// ImGui ends the program when it is something else.
	constexpr std::array<std::string_view, 4> BEGINNINGS = {std::string_view("\0\1\0\0", 4), "true", "OTTO", "ttcf"};
	const std::string_view                    begins(reinterpret_cast<const char*>(ttf.data()), std::min<size_t>(ttf.size(), 4));
	if (std::find(BEGINNINGS.begin(), BEGINNINGS.end(), begins) == BEGINNINGS.end()) {
		return false;
	}
	ImGuiContext* before = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(m_context.get());
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	config.MergeMode            = true;
	config.Flags                = ImFontFlags_NoLoadError;
	const bool added = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(ttf.data()), static_cast<int>(ttf.size()), Style::TEXT, &config) != nullptr;
	ImGui::SetCurrentContext(before);
	return added;
}

void Pages::Take(const PageEvent& event) {
	if (m_events.size() >= MOST_EVENTS) { // nobody has asked for a frame for long
		m_events.clear();
		m_events.push_back({}); // (LetGo: what was held may have been let go among them)
	}
	m_events.push_back(event);
}

float Pages::NewFrame(int width, int height, uint64_t now_us) {
	ImGui::SetCurrentContext(m_context.get());
	const auto  w       = static_cast<float>(std::clamp(width, 64, 16384));
	const auto  h       = static_cast<float>(std::clamp(height, 64, 16384));
	const float seconds = std::clamp(static_cast<float>(now_us - std::min(m_now, now_us)) / 1e6f, 1e-4f, 0.1f);
	m_now               = std::max(m_now, now_us);
	auto& io            = ImGui::GetIO();
	io.DisplaySize      = {w, h};
	io.DeltaTime        = seconds;
	ImGui::NewFrame();
	m_scale  = std::min(w / Style::LEAST_WIDTH, h / Style::LEAST_HEIGHT);
	m_width  = w / m_scale;
	m_height = h / m_scale;
	m_painter.Begin(ImGui::GetBackgroundDrawList(), m_font, m_scale);
	return seconds;
}

void Pages::Rested(uint64_t now_us) {
	m_now = std::max(m_now, now_us - std::min(now_us, ONE_FRAME_US));
}

ImDrawData* Pages::Only(Text text, int width, int height, uint64_t now_us) {
	NewFrame(width, height, now_us);
	m_painter.Write({0, 0, m_width, m_height}, Say(text), Style::TEXT_HEAD, Style::GREY, Align::Middle);
	ImGui::Render();
	return ImGui::GetDrawData();
}

ImDrawData* Pages::Frame(int width, int height, uint64_t now_us) {
	const float seconds = NewFrame(width, height, now_us);
	m_pictures.BeginFrame();
	m_backdrop.BeginFrame();

	if (m_by != By::Pointer && m_pointer) {
		const float share = 1 - std::exp(-seconds / REST_FOLLOWS);
		m_rest_x += (m_px - m_rest_x) * share;
		m_rest_y += (m_py - m_rest_y) * share;
	}
	const bool was_alone = m_alone;
	m_alone              = Alone();
	m_sign               = {};
	m_hint               = {};
	m_hint_waits         = m_hint_waits || (m_question != Question::Starting && (State().link != LinkStep::Connected || !Runs()));
	m_pressed            = nullptr;
	m_left               = was_alone && !m_alone;
	if (m_alone) {
		m_seen_title = State().title;
		m_events.clear();
		m_held  = false;
		m_speed = 0;
		m_pictures.LetAllGo(); // their memory belongs to the title now
		m_backdrop.LetAllGo();
		m_whole = 0;
		if (State().no_picture || State().weak_network) {
			DrawSign();
		}
		TellPanelWay();
		if (m_now < m_hint_until) {
			DrawHint();
		}
	} else {
		if (was_alone) { // what is pressed now was meant for the title
			Settle(SETTLE_US);
			if (!Runs() && State().link == LinkStep::Connected) { // (the pages may never have seen it run)
				SettleEnded();
			}
		}
		Build();
		for (const auto& e: m_events) {
			const bool helped = HasHelp();
			Handle(e);
			if (e.kind != PageEvent::Kind::Point || helped != HasHelp()) {
				Build();
			}
		}
		m_events.clear();
		if (m_held && m_now >= m_repeat_at) {
			m_repeat_at = m_now + REPEAT_EVERY_US;
			Step(m_direction, true);
			Build();
		}
		if (m_speed != 0) {
			ScrollBy(m_speed * seconds * m_height);
		}
		MoveScroll(seconds);
		FollowFocus(width, height, seconds);
		Draw();
		if (m_question == Question::Starting) { // it stands there
			TellPanelWay();
		} else {
			m_hint_waits = m_hint_waits || (m_now < m_hint_until && !OverTitle()); // (whoever is in the panel has found it)
			m_hint_until = 0;
		}
	}
	ImGui::Render();
	return ImGui::GetDrawData();
}

// ---- Input

void Pages::Handle(const PageEvent& e) {
	using Kind = PageEvent::Kind;
	if (e.kind == Kind::LetGo) {
		m_held  = false;
		m_speed = 0;
		return;
	}
	if (e.kind == Kind::PointerGone) {
		m_pointer = false;
		return;
	}
	if (e.kind == Kind::Point || e.kind == Kind::PointerPress) {
		if (!IsWithin(e.x, -4, 4) || !IsWithin(e.y, -4, 4)) {
			return;
		}
		const bool first = !m_pointer && m_by != By::Pointer;
		m_px             = e.x * m_width;
		m_py             = e.y * m_height;
		m_pointer        = true;
		m_dot            = e.dot;
		if (e.kind == Kind::Point && m_by != By::Pointer) {
			if (first) {
				m_rest_x = m_px;
				m_rest_y = m_py;
			}
			if (std::abs(m_px - m_rest_x) + std::abs(m_py - m_rest_y) < POINTER_WAKES) {
				return;
			}
		}
		m_by          = By::Pointer;
		m_held        = false;
		const int hit = Hit(m_px, m_py);
		if (hit >= 0) {
			SetFocus(hit);
		}
		if (e.kind == Kind::PointerPress) {
			const auto* on = hit >= 0 ? &m_elements[static_cast<size_t>(hit)] : nullptr;
			const bool beside = on == nullptr && IsBeside(m_px, m_py);
			m_pressed      = on == nullptr && !beside ? "on nothing" : IsTooSoon(e) ? "too soon after something else came" : beside ? "beside the card" : !HasSettled(*on) ? "on what has just come there" : !on->enabled ? "on what is grey" : "taken";
			if (std::string_view(m_pressed) == "taken") {
				Do(Element(*on));
			} else if (std::string_view(m_pressed) == "beside the card") {
				GoBack();
			}
		}
		return;
	}
	if (e.kind == Kind::Scroll || e.kind == Kind::ScrollSpeed) {
		if (!IsWithin(e.y, -100, 100)) {
			return;
		}
		if (e.kind == Kind::Scroll) {
			m_by = e.by;
			ScrollBy(e.y * m_height);
		} else {
			m_by    = e.y != 0 ? e.by : m_by; // a stick that comes to rest says nothing
			m_speed = e.y;
		}
		m_pad = e.by == By::Pad ? e.pad : m_pad;
		return;
	}
	if (e.kind == Kind::Move && !e.down) {
		m_held = m_held && e.direction != m_direction;
		return;
	}
	if (m_by == By::Pointer && e.by != By::Pointer) {
		m_rest_x = m_px;
		m_rest_y = m_py;
		// The last digit under the pointer is grey now: the focus goes on to "OK", and is seen there before a press counts.
		if (m_page == Page::Code && m_question == Question::None && m_typed.size() == CODE_DIGITS) {
			FocusEnter();
			Settle(SETTLE_US);
		}
	}
	m_by  = e.by;
	m_pad = e.by == By::Pad ? e.pad : m_pad;
	if (IsTooSoon(e)) {
		return;
	}
	switch (e.kind) {
		case Kind::Move:
			m_held      = true;
			m_direction = e.direction;
			m_repeat_at = m_now + REPEAT_AFTER_US;
			Step(e.direction, false);
			break;
		case Kind::Press:
			if (const int f = Focus(); f >= 0) {
				Do(Element(m_elements[static_cast<size_t>(f)])); // (a copy: what it does may lay the page out anew)
			}
			break;
		case Kind::Back: GoBack(); break;
		case Kind::Tab: NextTab(e.down); break;
		case Kind::Digit:
		case Kind::Text: Type(e.character); break;
		default: break;
	}
}

void Pages::Settle(uint64_t us) {
	m_settled = std::max(m_settled, m_now + us);
}

// A title has ended by itself.
void Pages::SettleEnded() {
	Settle(ENDED_US);
	m_ended_until = m_settled;
	m_ended_most  = m_now + ENDED_MOST_US;
}

// Whether it was meant for what was there before.
bool Pages::IsTooSoon(const PageEvent& e) {
	using Kind = PageEvent::Kind;
	if (m_now >= (e.kind == Kind::PointerPress ? m_settled : std::max(m_settled, m_focus_settled))) { // (a pointer has HasSettled for that)
		return false;
	}
	const bool ended = m_now < m_ended_until;
	const bool press = e.kind == Kind::Press || e.kind == Kind::PointerPress;
	// Whoever plays also steers, leaves menus, and has a use for the shoulder buttons and for the one that erases here.
	const bool other = (ended || m_question == Question::NoAnswer || m_question == Question::Problem) && (e.kind == Kind::Move || e.kind == Kind::Back);
	const bool turns = ended && (e.kind == Kind::Tab || (e.kind == Kind::Text && e.character == '\b'));
	const bool parts = e.kind == Kind::Text && ToUnpair(e.character) >= 0; // it was meant for the system that lay here
	const bool early = press || other || turns || parts;
	if (early && ended) {
		m_settled     = std::max(m_settled, std::min(m_now + STILL_US, m_ended_most));
		m_ended_until = m_settled;
	} else if (early) {
		Settle(SETTLE_US);
	}
	return early;
}

void Pages::Step(Direction direction, bool repeated) {
	const int f = Focus();
	if (f < 0) {
		return;
	}
	const auto& e = m_elements[static_cast<size_t>(f)];
	if (e.act == Act::Change && (direction == Direction::Left || direction == Direction::Right)) {
		if (!repeated && e.enabled) { // three values that race past help nobody
			Change(e.which, direction == Direction::Right ? 1 : -1);
		}
		return;
	}
	const auto above = [this](int i) { return m_elements[static_cast<size_t>(i)].header; };
	// From the page itself its header comes last: what lies askew above a title must not be passed by.
	int next = above(f) ? -1 : NextInDirection(m_elements, f, direction, false);
	next     = next >= 0 ? next : NextInDirection(m_elements, f, direction, true);
	if (next < 0) {
		return;
	}
	if (above(next) && !above(f)) {
		if (repeated) { // whoever holds "up" wants the first title, not the tabs
			return;
		}
		m_kept[static_cast<size_t>(m_page)] = m_focus;
		for (int i = 0; i < static_cast<int>(m_elements.size()); i++) {
			next = above(i) && m_elements[static_cast<size_t>(i)].marked ? i : next;
		}
	} else if (above(f) && !above(next)) {
		const int kept = Find(m_kept[static_cast<size_t>(m_page)]);
		next           = kept >= 0 ? kept : next;
	}
	SetFocus(next);
}

void Pages::Do(const Element& e) {
	if (!e.enabled) {
		return;
	}
	switch (e.act) {
		case Act::None: break;
		case Act::GoTo:
			if (e.marked) { // it is open: into it
				m_focus = m_kept[static_cast<size_t>(m_page)];
				m_moved = m_focus != 0;
			}
			GoTo(static_cast<Page>(e.which));
			break;
		case Act::PickBox: PickBox(e.id); break;
		case Act::TypeAddress: GoTo(Page::Address); break;
		case Act::Type: Type(static_cast<char>(e.which)); break;
		case Act::Enter: EnterTyped(); break;
		case Act::Leave: GoBack(); break;
		case Act::PickTitle: PickTitle(e.id); break;
		case Act::PickRunning: PickRunning(); break;
		case Act::Continue: m_data.Continue(); break;
		case Act::Change: Change(e.which, 1); break;
		case Act::ChangeBack: Change(e.which, -1); break;
		case Act::AskUnpair: AskUnpair(e.id); break;
		case Act::AskDisconnect:
			m_asked_at = e.header ? e.key : 0;
			m_moved    = true;
			m_ask      = Question::Disconnect;
			break;
		case Act::MakeReport: m_data.MakeReport(); break;
		case Act::AddToSteam: m_data.AddToSteam(); break;
		case Act::Update: m_data.Update(); break;
		case Act::Quit: m_data.Quit(); break;
		case Act::ToPages: m_data.ShowPages(); break;
		case Act::Answer:
			if (static_cast<size_t>(e.which) < m_choices.size()) {
				Answer(m_choices[static_cast<size_t>(e.which)].text);
			}
			break;
	}
}

void Pages::Answer(Text answer) {
	// Copies: the data may change with the first call.
	const std::string box      = m_question == Question::Problem ? ProblemBox() : State().system;
	const std::string address  = IsSought() ? m_address : std::string();
	const bool        pairing  = IsPairing();
	const Question    question = m_question;
	m_ask                      = Question::None;
	switch (question) {
		case Question::None: break;
		case Question::Problem:
			m_address.clear();
			m_data.DismissProblem();
			if (!address.empty()) {
				if (answer == Text::Again) {
					FindAt(address);
				}
				break;
			}
			if (answer == Text::SmallerPicture) {
				Settings settings = State().settings;
				settings.picture  = SmallerThan(settings.picture);
				m_data.Set(settings);
			}
			if (answer == Text::PairAgain || (answer == Text::Again && pairing)) {
				PairWith(box);
				break;
			}
			if (pairing) { // no code is waited for any more
				GoTo(Page::Systems);
			}
			if (answer == Text::Again || answer == Text::SmallerPicture) {
				m_data.TryAgain(box);
			} else if (answer == Text::Unpair) {
				AskUnpair(box);
			}
			break;
		case Question::NoAnswer:
			if (answer == Text::EndGame) {
				m_data.EndTitle(m_ran_title);
			} else {
				m_data.WaitLonger();
			}
			break;
		case Question::Connecting: m_data.Disconnect(); break;
		case Question::Starting: m_started = false; break; // it goes on, and the library shows it
		case Question::PlayOrClose:
			if (answer == Text::CloseGame) {
				m_ask = Question::CloseGame;
			} else if (answer == Text::Close) { // the system's own screen: there is nothing to be saved
				m_data.CloseTitle(m_asked_of);
			} else if (answer != Text::Cancel) {
				GoToTitle(answer);
			}
			break;
		case Question::CloseGame:
			if (answer == Text::Close) {
				m_data.CloseTitle(m_asked_of);
			}
			break;
		case Question::CloseFirst:
			if (answer == Text::Switch) {
				StartPicked();
			}
			break;
		case Question::HowToPlay:
			if (answer != Text::Cancel) {
				Start(answer == Text::InVr);
			}
			break;
		case Question::Unpair:
			if (answer == Text::Unpair) {
				m_data.Unpair(m_picked_box);
			}
			break;
		case Question::Disconnect:
			if (answer == Text::Disconnect) {
				Disconnect();
			}
			break;
		case Question::SystemGone: break;
		case Question::Quit:
			if (answer == Text::Quit) {
				m_data.Quit();
			}
			break;
	}
}

void Pages::GoBack() {
	if (m_question != Question::None) {
		// What changes nothing.
		Answer(m_question == Question::NoAnswer ? Text::Wait : m_question == Question::Problem || m_question == Question::Starting || m_question == Question::SystemGone ? Text::Back : Text::Cancel);
		return;
	}
	switch (m_page) {
		case Page::Library: GoTo(Page::Systems); break;
		case Page::Settings: GoTo(TabOpen(Page::Library) ? Page::Library : Page::Systems); break;
		case Page::Code:
		case Page::Address: GoTo(Page::Systems); break;
		case Page::Panel: m_data.Continue(); break;
		case Page::PicturePanel: GoTo(Page::Panel); break;
		case Page::Systems: m_ask = Question::Quit; break; // there is nothing before it
		case Page::Count: break;
	}
}

void Pages::GoTo(Page page) {
	if (page == m_page || !TabOpen(page)) {
		return;
	}
	if (m_question == Question::None) {
		Keep();
	}
	if (m_page == Page::Code) {
		const auto* box = FindBox(m_picked_box);
		if (box == nullptr || !IsPaired(*box) || !m_anew) {
			m_data.StopPairing();
		}
	}
	const bool typing = page == Page::Code || page == Page::Address;
	m_typed.clear();
	m_page  = page;
	m_tab   = IsTab(page) ? page : m_tab;
	m_focus = typing ? 0 : m_kept[static_cast<size_t>(page)];
	Opened();
}

void Pages::Opened() {
	m_moved   = m_focus != 0;
	m_held    = false;
	m_speed   = 0;
	Settle(SETTLE_US);
	m_jump    = m_jump || m_question == Question::None;
}

void Pages::NextTab(bool forward) {
	if (m_question != Question::None || !IsTab(m_page)) {
		return;
	}
	constexpr int TABS = 3;
	const int     by   = forward ? 1 : TABS - 1;
	int           tab  = static_cast<int>(m_page);
	do {
		tab = (tab + by) % TABS;
	} while (!TabOpen(static_cast<Page>(tab)));
	GoTo(static_cast<Page>(tab));
}

int Pages::ToUnpair(char c) const {
	const int f = m_question == Question::None ? Focus() : -1;
	// The key '\b' goes back everywhere, and whoever wants that may press it once too often.
	return f >= 0 && m_elements[static_cast<size_t>(f)].unpairs && (c == DELETE_KEY || (c == '\b' && m_by == By::Pad)) ? f : -1;
}

void Pages::Type(char c) {
	const bool code = m_page == Page::Code;
	if (m_question != Question::None || (!code && m_page != Page::Address)) {
		if (const int f = ToUnpair(c); f >= 0) {
			SetFocus(f); // (now it is the player's choice, and stays on it)
			AskUnpair(std::string(m_elements[static_cast<size_t>(f)].id));
		} else if (c == '\b' && (m_question != Question::None || m_page != Page::Systems)) { // (from the first page it does not lead out of the app)
			GoBack();
		}
		return;
	}
	if (code && (State().pairing == PairingStep::Checking || State().pairing == PairingStep::Wait || State().pairing == PairingStep::TooManyTries)) {
		return;
	}
	const bool digit = c >= '0' && c <= '9';
	const bool other = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == ':';
	if (c == '\b' || c == DELETE_KEY) {
		if (!m_typed.empty()) {
			m_typed.pop_back();
		}
	} else if ((digit || (other && !code)) && m_typed.size() < (code ? CODE_DIGITS : MOST_ADDRESS)) {
		m_typed += c;
	} else {
		return;
	}
	// "Enter" then sends it, instead of typing the digit that has the focus.
	if (m_by == By::Keys || (code && m_typed.size() == CODE_DIGITS)) {
		FocusEnter();
	}
}

void Pages::FocusEnter() {
	for (int i = 0; i < static_cast<int>(m_elements.size()); i++) {
		if (m_elements[static_cast<size_t>(i)].act == Act::Enter) {
			SetFocus(i);
		}
	}
}

void Pages::EnterTyped() {
	const std::string typed = m_typed;
	if (m_page == Page::Code && typed.size() == CODE_DIGITS) {
		m_data.SendCode(typed);
	} else if (m_page == Page::Address && !typed.empty()) {
		GoTo(Page::Systems);
		FindAt(typed);
	}
}

void Pages::FindAt(const std::string& address) {
	m_address = address;
	m_data.FindAt(address);
}

void Pages::PickBox(const std::string& id) {
	const auto* box = FindBox(id);
	if (box == nullptr) {
		return;
	}
	if (State().link == LinkStep::Connected && State().system == id) {
		auto& kept = m_kept[static_cast<size_t>(Page::Library)];
		kept       = Runs() ? 0 : kept;
		GoTo(Page::Library);
	} else if (IsPaired(*box)) {
		m_address.clear();
		m_data.Connect(id);
	} else {
		PairWith(id);
	}
}

void Pages::PairWith(const std::string& id) {
	m_picked_box   = id;
	m_picked_name  = BoxName(id);
	m_anew         = false;
	m_gone_at      = 0;
	m_pairing      = PairingStep::None; // of the one before
	m_wrong_codes  = 0;
	m_was_wrong    = false;
	m_wait_s       = 0;
	m_typed.clear();
	m_address.clear();
	m_data.AskForCode(id);
	GoTo(Page::Code);
}

void Pages::AskUnpair(const std::string& id) {
	m_picked_box = id;
	m_ask        = Question::Unpair;
}

void Pages::Disconnect() {
	m_started = m_ran                          = false; // it goes on there, and is neither watched any more nor has it ended
	m_asked_at                                 = 0;
	m_kept[static_cast<size_t>(Page::Systems)] = 0;
	m_data.Disconnect();
	GoTo(Page::Systems);
}

void Pages::PickTitle(const std::string& id) {
	m_picked_title = id;
	m_asked_of     = Running();
	if (Runs() && !RunsScreen()) {
		m_ask = Question::CloseFirst;
	} else {
		StartPicked();
	}
}

bool Pages::RunsScreen() const {
	const auto* title = Runs() ? FindTitle(State().title) : nullptr;
	return title != nullptr && title->screen;
}

Text Pages::WhyNot(int player) const {
	const auto& s = State();
	if (player == 1 || (player == 2 && s.second_is_ours)) {
		return Text::None;
	}
	return s.second == SecondPlace::VrGame ? Text::VrGame : player == 2 && s.second == SecondPlace::Taken ? Text::Taken : Text::None;
}

std::vector<int> Pages::Ways() const {
	if (State().tv_only) {
		return {1};
	}
	std::vector<int> ways = {std::max(PlaysAs(), 1)};
	for (const int player: {1, 2, 0}) {
		const bool known = player == 1 || player == PlaysAs() || (player == 2 ? State().second != SecondPlace::None : State().watch);
		if (player != ways[0] && known) {
			ways.push_back(player);
		}
	}
	return ways;
}

bool Pages::HasChoice() const {
	const auto ways = Ways();
	return std::any_of(ways.begin() + 1, ways.end(), [this](int player) { return WhyNot(player) == Text::None; });
}

// Going back to it is no choice: he stays what he is, whatever has made him that.
void Pages::GoToTitle(Text way) {
	const bool watches = State().title_seen && State().player == 0;
	if (way == Text::Continue || (way == Text::Watch && watches)) {
		m_data.Continue();
	} else {
		m_data.Play(way == Text::PlayerTwo ? 2 : way == Text::Watch ? 0 : 1);
	}
}

// Whoever may not close it may have nothing to choose.
void Pages::PickRunning() {
	if (!State().may_start && !HasChoice()) {
		GoToTitle(SeeText());
		return;
	}
	m_moved    = true; // (it comes back to it, or to its place among the others)
	m_asked_of = Running();
	m_ask      = Question::PlayOrClose;
}

void Pages::StartPicked() {
	const auto* title = FindTitle(m_picked_title);
	if (title == nullptr) {
		return;
	}
	if (title->vr) {
		m_ask = Question::HowToPlay;
	} else {
		Start(false);
	}
}

void Pages::Start(bool in_vr) {
	m_started       = true;
	m_starts        = false;
	m_started_title = m_picked_title;
	m_data.Start(m_started_title, in_vr, m_asked_of);
}

void Pages::Change(int setting, int by) {
	Settings settings = State().settings;
	switch (setting) {
		case SETTING_CONTROLLERS:
			settings.controllers = settings.controllers == Controllers::Direct ? Controllers::SteamInput : Controllers::Direct;
			break;
		case SETTING_SWAP: settings.swaps_buttons = !settings.swaps_buttons; break;
		case SETTING_PADS_BEHIND: settings.pads_behind = !settings.pads_behind; break;
		case SETTING_TRACKPADS: settings.one_trackpad = !settings.one_trackpad; break;
		case SETTING_GYRO: settings.gyro = static_cast<GyroAim>((static_cast<int>(settings.gyro) + static_cast<int>(GyroAim::Count) + by) % static_cast<int>(GyroAim::Count)); break;
		case SETTING_GYRO_HAND: settings.gyro_hand = settings.gyro_hand == GyroHand::Right ? GyroHand::Left : GyroHand::Right; break;
		case SETTING_CLICK: {
			const auto now   = std::ranges::find(CLICKS, settings.click);
			const auto count = static_cast<int>(CLICKS.size());
			settings.click   = CLICKS[static_cast<size_t>((static_cast<int>(now != CLICKS.end() ? now - CLICKS.begin() : 0) + count + by) % count)];
			break;
		}
		case SETTING_PICTURE: settings.picture = NextSize(settings.picture, by); break;
		case SETTING_FULLSCREEN: // the other one of what is seen
			settings.fullscreen = !State().fullscreen.value_or(settings.fullscreen);
			settings.fullscreen_presses++;
			settings.fullscreen_chosen = true;
			break;
		case SETTING_SOUND: settings.sound = static_cast<SoundAt>((static_cast<int>(settings.sound) + 3 + by) % 3); break;
		case SETTING_MUTE_BEHIND: settings.mute_behind = !settings.mute_behind; break;
		case SETTING_WARNS: settings.warns = !settings.warns; break;
		case SETTING_EYES: settings.eyes = !settings.eyes; break;
		case SETTING_TV: settings.tv = static_cast<TvPicture>((static_cast<int>(settings.tv) + 3 + by) % 3); break;
		case SETTING_UPDATES: settings.looks_for_updates = !settings.looks_for_updates; break;
		case SETTING_HDR: settings.hdr = !settings.hdr; break;
		case SETTING_FULL_COLOUR: settings.full_colour = !settings.full_colour; break;
		case SETTING_FRAME_RATE: settings.frame_rate = NextFrameRate(settings.frame_rate, by, State().screen_rate); break;
		case SETTING_PACING:
			settings.pacing        = NextPacing(settings.pacing, by, State().figures.even_fits);
			settings.pacing_chosen = true;
			break;
		case SETTING_BITRATE: {
			const auto now     = std::ranges::find(BITRATES, settings.most_mbit);
			const auto at      = now != BITRATES.end() ? static_cast<int>(now - BITRATES.begin()) : 0;
			const auto count   = static_cast<int>(BITRATES.size());
			settings.most_mbit   = BITRATES[static_cast<size_t>((at + count + by) % count)];
			settings.mbit_chosen = true;
			break;
		}
		case SETTING_BRIGHTNESS: // it has two ends
			(State().brightens_here ? settings.vr_brightness : settings.brightness) = std::clamp(State().Brightness() + by, -BRIGHTNESS_STEPS, BRIGHTNESS_STEPS);
			break;
		case SETTING_TONE: {
			constexpr int COUNT = static_cast<int>(ToneStyle::Count);
			settings.tone       = static_cast<ToneStyle>((static_cast<int>(settings.tone) + COUNT + by) % COUNT);
			break;
		}
		default: return;
	}
	m_data.Set(settings);
}

// ---- What the box did

Question Pages::QuestionNow() const {
	const auto& s         = State();
	const bool  connected = s.link == LinkStep::Connected;
	if (s.problem != Problem::None) {
		return Question::Problem;
	}
	const bool may = s.may_start && !s.service_away;
	if (connected && may && s.step == TitleStep::NoAnswer) {
		return Question::NoAnswer;
	}
	if (s.link == LinkStep::Connecting) {
		return Question::Connecting;
	}
	// Another title than the one that was asked about must not be closed.
	const bool same     = Running() == m_asked_of;
	const bool closable = connected && may && Runs() && same && s.step != TitleStep::Closing;
	const auto* picked  = FindTitle(m_picked_title);
	const bool playable = connected && may && (same || !Runs()) && picked != nullptr && !picked->away;
	switch (m_ask) {
		case Question::PlayOrClose: return connected && (s.may_start || Ways().size() > 1) && Runs() && same && s.step != TitleStep::Closing ? m_ask : Question::None;
		case Question::CloseGame: return closable ? m_ask : Question::None;
		case Question::CloseFirst: return closable && playable ? m_ask : Question::None;
		case Question::HowToPlay: return playable ? m_ask : Question::None;
		case Question::Unpair: {
			const auto* box = FindBox(m_picked_box);
			return box != nullptr && box->paired ? m_ask : Question::None;
		}
		case Question::Disconnect: return connected ? m_ask : Question::None;
		case Question::SystemGone:
		case Question::Quit: return m_ask;
		default: break;
	}
	return connected && m_started && m_starts && (s.step == TitleStep::Starting || s.step == TitleStep::Loading) ? Question::Starting : Question::None;
}

std::string Pages::CardTitle() const {
	switch (m_question) {
		case Question::PlayOrClose:
		case Question::CloseGame: return Running();
		case Question::CloseFirst:
		case Question::HowToPlay: return m_picked_title;
		default: return {};
	}
}

// Nothing was found at the address that was typed: no matter which box was the last one.
bool Pages::IsSought() const {
	return State().problem == Problem::NotFound && !m_address.empty();
}

// Which one the problem is about (data.h).
std::string Pages::ProblemBox() const {
	return m_page == Page::Code && State().link == LinkStep::Connected ? m_picked_box : State().system;
}

// The problem has ended the pairing on this page.
bool Pages::IsPairing() const {
	return m_page == Page::Code && State().problem != Problem::None && ProblemBox() == m_picked_box;
}

// While a title starts there is time to read it, and nothing is covered. Only when that was too short, or a picture comes without it, the hint is over the picture for the rest of its time.
void Pages::TellPanelWay() {
	if (std::exchange(m_hint_waits, false) || State().title != m_hint_of || State().headset != m_hint_there) {
		m_hint_of    = State().title;
		m_hint_there = State().headset; // (other things are in the player's hands there)
		m_hint_until = m_now + HINT_US;
	}
}

bool Pages::Alone() const {
	const auto& s = State();
	return s.show == Show::Nothing && Runs() && s.problem == Problem::None && s.link == LinkStep::Connected && !(s.may_start && !s.service_away && s.step == TitleStep::NoAnswer);
}

// The focus goes from a title that starts to its place at the top, and back to it when it has ended.
void Pages::FollowTitle() {
	const auto&    s       = State();
	auto&          kept    = m_kept[static_cast<size_t>(Page::Library)];
	const bool     here    = m_page == Page::Library && m_question == Question::None;
	const bool     begins  = Runs() && (!m_ran || s.title != m_ran_title);
	const bool     ends    = !Runs() && m_ran;
	const uint64_t tile    = KeyOf(Act::PickTitle, 0, ends ? m_ran_title : s.title);
	const uint64_t card    = KeyOf(Act::PickRunning);
	if (ends) {
		kept = kept == card ? tile : kept;
		if (here && m_focus == card) {
			kept      = tile;
			m_focus   = tile;
			m_moved   = true;
			Settle(SETTLE_US);
		}
		if (m_ran_step != TitleStep::Closing) { // by itself
			SettleEnded();
		}
	} else if (begins) {
		kept = kept == tile ? 0 : kept;
		if (here && m_focus == tile) {
			m_focus   = 0;
			m_moved   = false;
			Settle(SETTLE_US);
		}
	}
	m_ran       = Runs();
	m_ran_step  = s.step;
	m_ran_title = s.title;

	const bool mine = m_started && s.title == m_started_title;
	if (s.problem != Problem::None || (mine && (s.step == TitleStep::Running || s.step == TitleStep::NoAnswer)) || (m_starts && !(mine && Runs()))) {
		m_started = false;
	}
	m_starts = m_started && mine && Runs();
}

void Pages::FollowPairing() {
	const auto& s   = State();
	const auto* box = FindBox(m_picked_box);
	if (m_page == Page::Code) {
		if (box != nullptr) {
			m_picked_name = BoxName(m_picked_box);
			m_anew        = m_anew || !IsPaired(*box); // (one that is paired again may be paired all the time)
		}
		m_anew = m_anew || (m_pairing == PairingStep::Checking && s.pairing == PairingStep::None);
		if (box != nullptr && box->here) {
			m_gone_at = 0;
		} else if (m_gone_at == 0) {
			m_gone_at = std::max<uint64_t>(m_now, 1);
		}
		const bool answered = s.pairing != m_pairing && (s.pairing == PairingStep::WrongCode || s.pairing == PairingStep::Wait || s.pairing == PairingStep::TooManyTries);
		if (box != nullptr && IsPaired(*box) && m_anew) {
			GoTo(Page::Systems);
			PickBox(m_picked_box); // that is what the code was typed for
		} else if (m_gone_at != 0 && m_now - m_gone_at > GONE_US) {
			GoTo(Page::Systems);
			m_ask = Question::SystemGone;
		} else if (answered || s.wrong_codes > m_wrong_codes) {
			m_typed.clear();
			m_focus = 0;
			m_moved = false;
			Settle(SETTLE_US);
		}
	}
	if (m_pairing != s.pairing || m_wait_s != s.wait_s) {
		m_wait_s     = s.wait_s;
		m_wait_until = m_now + s.wait_s * uint64_t {1000000};
	}
	m_was_wrong   = s.wrong_codes > m_wrong_codes || (m_was_wrong && s.pairing != PairingStep::Checking);
	m_pairing     = s.pairing;
	m_wrong_codes = s.wrong_codes;
}

// From its picture to the library, where it has the focus: as the one that runs, or among the others when it has ended.
void Pages::LeaveTitle() {
	if (!TabOpen(Page::Library)) {
		if (OverTitle()) {
			GoTo(TabOpen(m_tab) ? m_tab : Page::Systems);
		}
		return;
	}
	GoTo(Page::Library);
	m_focus = m_seen_title.empty() || m_seen_title == Running() ? 0 : KeyOf(Act::PickTitle, 0, m_seen_title);
	m_moved = m_focus != 0;
	m_kept[static_cast<size_t>(Page::Library)] = m_focus;
}

void Pages::Follow() {
	const auto& s    = State();
	const bool  left = std::exchange(m_left, false);
	if (s.show == Show::Panel && s.link == LinkStep::Connected) {
		m_seen_title = Runs() ? s.title : m_seen_title;
		if (!OverTitle()) {
			GoTo(Page::Panel);
		}
	} else if (OverTitle() || left) {
		LeaveTitle();
	}
	if (s.link == LinkStep::Connected && m_link != LinkStep::Connected) {
		// Other titles than those the focus was on, perhaps.
		m_kept[static_cast<size_t>(Page::Library)] = 0;
		m_ask = m_ask == Question::Unpair ? Question::None : m_ask; // it was about the list, not about the library that comes now
		if (!OverTitle()) {
			GoTo(Page::Library);
		}
	} else if (m_page == Page::Library && !TabOpen(Page::Library)) {
		GoTo(Page::Systems);
	}
	m_link = s.link;
	if (s.link != LinkStep::Connected && (m_ask == Question::PlayOrClose || m_ask == Question::CloseGame || m_ask == Question::CloseFirst || m_ask == Question::HowToPlay || m_ask == Question::Disconnect)) {
		m_ask = Question::None; // not to come back with the connection
	}
	FollowPairing();
	const bool of_title = m_question == Question::PlayOrClose || m_question == Question::CloseGame || m_question == Question::CloseFirst || m_question == Question::NoAnswer || m_question == Question::Starting;
	const bool other    = of_title && m_ran && s.title != m_ran_title;
	FollowTitle();

	const Question question = QuestionNow();
	m_ask                   = question == Question::None ? question : m_ask;
	if (question != m_question || (other && question != Question::None)) { // (the same one about another title is a new one)
		if (m_question == Question::None) {
			Keep();
		}
		m_question   = question;
		m_focus      = question != Question::None ? 0 : m_asked_at != 0 ? m_asked_at : m_kept[static_cast<size_t>(m_page)];
		m_asked_at   = question != Question::None ? m_asked_at : 0;
		m_focus_rect = m_kept_rect;
		Opened();
	}
}

// The picture behind the library is that of the title that has the focus; on the tabs, of the one that had it.
void Pages::FollowFocus(int width, int height, float seconds) {
	constexpr float LIGHTS_UP = 0.4f; // seconds
	const bool      starting  = m_question == Question::Starting;
	m_whole                   = starting ? std::min(m_whole + seconds / LIGHTS_UP, 1.0f) : 0; // (back in the library, the names must be readable at once)
	if (m_page != Page::Library) {
		m_whole = 0;
		m_backdrop.Rest();
		return;
	}
	const std::string about = CardTitle();
	std::string       title = m_backdrop.Wanted();
	const bool  known = !title.empty() && (FindTitle(title) != nullptr || title == Running());
	const int   f     = Focus();
	if (starting) {
		title = m_started_title;
	} else if (!about.empty()) {
		title = about;
	} else if (const auto* e = f >= 0 ? &m_elements[static_cast<size_t>(f)] : nullptr; m_question == Question::None && e != nullptr && (e->act == Act::PickTitle || e->act == Act::PickRunning)) {
		title = e->act == Act::PickTitle ? e->id : Running();
	} else if (!known) {
		title = FirstTitle();
	}
	m_backdrop.Follow(m_data, title, starting ? Backdrop::For::Start : !about.empty() ? Backdrop::For::Card : Backdrop::For::Library, {Backdrop::SizeFor(width, height), m_width / m_height, 1 - Style::START_CLEAR / m_height}, m_now, seconds);
}

std::string Pages::Running() const {
	return Runs() ? State().title : std::string();
}

// What the library is about before anything was chosen.
std::string Pages::FirstTitle() const {
	return Runs() || m_order.empty() ? Running() : State().titles[m_order[0]].id;
}

const SystemInfo* Pages::FindBox(const std::string& id) const {
	const auto& boxes = State().systems;
	const auto  at    = std::find_if(boxes.begin(), boxes.end(), [&](const SystemInfo& b) { return b.id == id; });
	return at != boxes.end() ? &*at : nullptr;
}

const TitleInfo* Pages::FindTitle(const std::string& id) const {
	const auto& titles = State().titles;
	const auto  at     = std::find_if(titles.begin(), titles.end(), [&](const TitleInfo& t) { return t.id == id; });
	return at != titles.end() ? &*at : nullptr;
}

bool Pages::TabOpen(Page page) const {
	return page != Page::Library || State().link == LinkStep::Connected;
}

// ---- Focus

int Pages::Find(uint64_t key) const {
	for (size_t i = 0; i < m_elements.size() && key != 0; i++) {
		if (m_elements[i].key == key && TakesFocus(m_elements[i])) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

int Pages::Hit(float x, float y) const {
	for (size_t i = m_elements.size(); i-- > 0;) {
		const auto& e = m_elements[i];
		if (e.key != 0 && e.top && Shown(e).Holds(x, y) && (!e.scrolls || m_view.Holds(x, y))) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

bool Pages::IsBeside(float x, float y) const {
	const auto card = std::ranges::find(m_elements, Look::TitleCard, &Element::look);
	return card != m_elements.end() && !card->rect.Holds(x, y) && Rect {0, 0, m_width, m_height}.Holds(x, y);
}

Rect Pages::Shown(const Element& e) const {
	return {e.rect.x, e.rect.y - (e.scrolls ? m_scroll : 0), e.rect.w, e.rect.h};
}

void Pages::SetFocus(int element) {
	m_focus      = m_elements[static_cast<size_t>(element)].key;
	m_focus_rect = m_elements[static_cast<size_t>(element)].rect;
	m_moved      = true;
}

void Pages::Keep() {
	const int f = Focus();
	m_kept_rect = f >= 0 ? m_elements[static_cast<size_t>(f)].rect : Rect {};
	if (f >= 0 && m_moved && m_elements[static_cast<size_t>(f)].act != Act::GoTo && !m_elements[static_cast<size_t>(f)].header) {
		m_kept[static_cast<size_t>(m_page)] = m_focus;
	}
}

void Pages::KeepFocus() {
	const uint64_t had = m_focus;
	int            f   = m_moved ? Focus() : -1;
	if (f < 0 && m_moved && m_focus_rect.w > 0) { // a box that went, a title that started: what lies in its place
		f = NearestTo(m_elements, m_focus_rect, {0, m_view.y + m_scroll_to, m_width, m_view.h});
	}
	if (f < 0) {
		for (int i = 0; i < static_cast<int>(m_elements.size()); i++) {
			const auto& e = m_elements[static_cast<size_t>(i)];
			if (TakesFocus(e) && (f < 0 || e.start > m_elements[static_cast<size_t>(f)].start)) {
				f = i;
			}
		}
	}
	m_focus      = f >= 0 ? m_elements[static_cast<size_t>(f)].key : 0;
	m_focus_rect = f >= 0 ? m_elements[static_cast<size_t>(f)].rect : Rect {};
	if (had != 0 && m_focus != had) { // a press that is on its way was meant for what is gone
		m_focus_settled = m_now + SETTLE_US;
	}
}

// A pointer's press was meant for what lay under it, whatever has the focus. What comes and goes elsewhere on the page does not matter.
void Pages::KeepPlaces() {
	std::vector<Place> places;
	places.reserve(m_elements.size());
	for (const auto& e: m_elements) {
		if (e.key != 0) {
			places.push_back({PlaceOf(e), m_now});
		}
	}
	std::ranges::sort(places, {}, &Place::what);
	auto before = m_places.begin();
	for (auto& p: places) {
		before  = std::ranges::lower_bound(before, m_places.end(), p.what, {}, &Place::what);
		p.since = before != m_places.end() && before->what == p.what ? before->since : m_now;
	}
	m_places = std::move(places);
}

bool Pages::HasSettled(const Element& e) const {
	const auto at = std::ranges::lower_bound(m_places, PlaceOf(e), {}, &Place::what);
	return at != m_places.end() && at->what == PlaceOf(e) && m_now >= at->since + SETTLE_US;
}

void Pages::ScrollBy(float units) {
	if (m_question != Question::None) { // it is in front
		return;
	}
	const float before = m_scroll_to;
	m_scroll_to        = std::clamp(m_scroll_to + units, 0.0f, std::max(m_content - m_view.h, 0.0f));
	const int f        = Focus();
	if (m_scroll_to == before || f < 0 || !m_elements[static_cast<size_t>(f)].scrolls || m_by == By::Pointer) {
		return;
	}
	Rect place = m_elements[static_cast<size_t>(f)].rect;
	place.y += m_scroll_to - before;
	if (const int next = NearestTo(m_elements, place, {0, m_view.y + m_scroll_to, m_width, m_view.h}); next >= 0) {
		SetFocus(next);
	}
}

void Pages::KeepInView(const Element& e) {
	if (m_rows > 0) { // whole rows; the title that runs is above the first
		m_scroll_to = e.look == Look::Tile ? RestFor(static_cast<int>(std::lround((e.rect.y - m_row_first) / m_row_step)), m_scroll_to) : 0;
		return;
	}
	m_scroll_to = std::max(m_scroll_to, e.act == Act::Quit ? m_content - m_view.h : e.rect.Bottom() + VIEW_EDGE - m_view.Bottom()); // (under the last row stands what takes no focus)
	m_scroll_to = std::min(m_scroll_to, e.rect.y - VIEW_EDGE - m_view.y);
}

void Pages::MoveScroll(float seconds) {
	const int f = Focus();
	if (f >= 0 && m_question == Question::None && m_speed == 0 && (m_by != By::Pointer || m_jump) && m_elements[static_cast<size_t>(f)].scrolls) {
		KeepInView(m_elements[static_cast<size_t>(f)]);
	}
	m_scroll_to = std::clamp(m_scroll_to, 0.0f, std::max(m_content - m_view.h, 0.0f));
	if (m_jump || std::abs(m_scroll_to - m_scroll) < 0.5f) {
		m_scroll = m_scroll_to;
	} else {
		m_scroll += (m_scroll_to - m_scroll) * (1 - std::exp(-14 * seconds));
	}
	m_jump = false;
	if (m_by != By::Pointer || f < 0) {
		return;
	}
	// What the pointer points at moves under it; and where a pad takes over must be seen.
	if (const int hit = m_pointer ? Hit(m_px, m_py) : -1; hit >= 0) {
		SetFocus(hit);
	} else if (const auto& e = m_elements[static_cast<size_t>(f)]; e.scrolls && !Overlaps(Shown(e), m_view)) {
		if (const int next = NearestTo(m_elements, e.rect, {0, m_view.y + m_scroll, m_width, m_view.h}); next >= 0) {
			SetFocus(next);
		}
	}
}

} // namespace KytyLink
