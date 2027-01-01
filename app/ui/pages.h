#ifndef KYTYLINK_APP_UI_PAGES_H_
#define KYTYLINK_APP_UI_PAGES_H_

#include "app/ui/backdrop.h"
#include "app/ui/data.h"
#include "app/ui/element.h"
#include "app/ui/events.h"
#include "app/ui/look.h"
#include "app/ui/painter.h"
#include "app/ui/pictures.h"

#include <imgui.h>

#include <array>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KytyLink {

// (PicturePanel: the settings of the picture, over the title, so that it shows what they do.)
enum class Page : uint8_t { Systems, Library, Settings, Code, Address, Panel, PicturePanel, Count };

// What is in front of the page.
enum class Question : uint8_t { None, Problem, NoAnswer, Connecting, Starting, PlayOrClose, CloseGame, CloseFirst, HowToPlay, SystemGone, Quit, Unpair, Disconnect };

// All pages of the app. They know nothing of windows, headsets or graphics interfaces: events in, ImGui's triangles out.
//
// The renderer is one of ImGui's own (imgui_impl_*), or another that keeps up ImDrawData's textures: set ImGui's current context to Context()
// before each call of it, and end it before the pages.
class Pages {
public:
	explicit Pages(AppData& data);
	~Pages();
	Pages(const Pages&)            = delete;
	Pages& operator=(const Pages&) = delete;

	[[nodiscard]] ImGuiContext* Context() const { return m_context.get(); }

	// For letters that ours does not have: it has Latin, Greek and Cyrillic ones. The bytes (TTF) must stay where they are. False: not a font.
	bool AddFont(std::span<const uint8_t> ttf);

	void Take(const PageEvent& event);

	// A direction or a stick is held: something of it comes with each frame, though nothing may be seen of it between two.
	[[nodiscard]] bool Holds() const { return m_held || m_speed != 0; }
	// Nothing was seen to move until now, and there were few frames: what begins with the next one begins there, and not with a leap.
	void Rested(uint64_t now_us);

	// Width and height in pixels. What it returns is good until the next call; its background is clear while a title is shown.
	ImDrawData* Frame(int width, int height, uint64_t now_us);
	// In place of it: nothing but this, for a window that will show nothing new for a while.
	ImDrawData* Only(Text text, int width, int height, uint64_t now_us);

	// Only the title's picture is there, and the events are the title's. False while Show::Nothing is asked for, but no title runs or something must be
	// said: a problem, a title that does not answer, a connection that is gone.
	[[nodiscard]] bool Alone() const;
	// Where the sign for a weak network is that may be over it then. It takes no events. Empty: it is not there.
	[[nodiscard]] Rect Sign() const { return m_sign; }
	// And how the panel is opened, for some seconds: of a picture that comes without the page before a start, where it stands else. It takes none either.
	[[nodiscard]] Rect Hint() const { return m_hint; }
	// What became of the last press of a pointer in this frame, for the log; null: there was none.
	[[nodiscard]] const char* Pressed() const { return m_pressed; }

	// What is there now, for tests.
	[[nodiscard]] const std::vector<Element>& Elements() const { return m_elements; }
	[[nodiscard]] Rect                        Shown(const Element& e) const; // where it was drawn
	[[nodiscard]] int                         Focus() const { return Find(m_focus); }
	[[nodiscard]] Page                        Where() const { return m_page; }
	[[nodiscard]] Question                    Asked() const { return m_question; }
	[[nodiscard]] Rect                        View() const { return m_view; } // where the list scrolls
	[[nodiscard]] float                       Scale() const { return m_scale; }
	[[nodiscard]] bool                        Moving() const { return m_scroll != m_scroll_to; }
	[[nodiscard]] const std::vector<std::string>& Cut() const { return m_painter.Cut(); }
	[[nodiscard]] const Pictures&             TitlePictures() const { return m_pictures; }
	[[nodiscard]] const Backdrop&             Behind() const { return m_backdrop; }

private:
	static constexpr size_t CODE_DIGITS  = 6;
	static constexpr size_t MOST_ADDRESS = 64;

	struct EndContext {
		void operator()(ImGuiContext* c) const { ImGui::DestroyContext(c); }
	};
	struct Choice {
		Text text;
		bool enabled = true;
		Text why     = Text::None; // on a card, in the button: why it is grey
	};
	// What the line on a card begins with.
	enum class Begins : uint8_t { Plain, Dot, Turning };
	enum class Tone : uint8_t { Asks, Waits, Fault };
	struct Place {
		uint64_t what  = 0; // of its key and its rect
		uint64_t since = 0;
	};
	struct Tiles {
		int   columns = 1;
		float width   = 0;
		float across  = 0; // from one to the next
	};

	float NewFrame(int width, int height, uint64_t now_us); // seconds since the last one

	// Layout: what is where.
	void     Build(); // and brings the page, the question and the focus up to what the data says
	void     BuildTabs();
	void     BuildBoxes();
	void     BuildTyping();
	void     BuildLibrary();
	void     BuildRunning(float& y);
	void     BuildSettings();
	void     AddUpdate(const Rect& r);
	void     BuildPanel();
	void     BuildPicturePanel();
	void     AddPictureSettings(float& y, const Rect& column);
	void     BuildQuestion();
	void     BuildStarting();
	// About a title: its picture and its logo, a line, and a row of buttons. The first choice has the focus, and keeps it while it is grey: the others are no better for whoever presses twice.
	// `main`: it is what the player came for. `apart`: the last one lies away from the others. Of the line `rest` is always seen whole.
	void     AskAbout(const std::string& title, Begins begins, std::string_view line, std::string_view rest, std::vector<Choice> choices, bool main, bool apart);
	void     Ask(std::string_view head, std::string_view note, std::vector<Choice> choices, Tone tone = Tone::Asks, std::string_view more = {}); // the first choice has the focus
	void     Ask(Text head, std::string_view note, std::vector<Choice> choices, Tone tone = Tone::Asks, std::string_view more = {}) { Ask(std::string_view(Say(head)), note, std::move(choices), tone, more); }
	Tiles    PlaceTiles(const Rect& column, float first, int count);
	Element& Add(Look look, const Rect& rect, std::string_view text = {});
	Element& Add(Look look, const Rect& rect, Text text) { return Add(look, rect, std::string_view(Say(text))); }
	Element& AddAct(Look look, const Rect& rect, std::string_view text, Act act, int which = 0, std::string_view id = {});
	Element& AddAct(Look look, const Rect& rect, Text text, Act act, int which = 0) { return AddAct(look, rect, std::string_view(Say(text)), act, which); }
	Element& AddSetting(float& y, const Rect& column, int which, Text name, std::string_view value, std::string_view note, bool warns, bool enabled = true);
	[[nodiscard]] Rect        AboveHelp() const { return {0, Style::TOP, m_width, m_height - Style::TOP - Style::BOTTOM}; } // between the tabs and the line of help
	[[nodiscard]] Rect        Column(float widest) const; // in the middle, under the tabs
	[[nodiscard]] std::string SizeText(const PictureSize& size) const;
	[[nodiscard]] std::string NameOf(std::string_view name, std::string_view id) const;
	[[nodiscard]] std::string TitleName(const std::string& id) const;
	[[nodiscard]] std::string BoxName(const std::string& id) const;
	[[nodiscard]] std::string ConnectedName() const;
	[[nodiscard]] bool        IsListed(const SystemInfo& box) const;
	[[nodiscard]] std::vector<std::string> TwinNames() const; // those that more than one on the list has, in order
	[[nodiscard]] std::string AddressOf(const SystemInfo& box, const std::vector<std::string>& twins) const; // empty: its name is enough
	[[nodiscard]] float       RestFor(int row, float now) const;
	bool                      IsNew(uint64_t key); // false: the box has said the same twice

	// Input: what happens.
	void Handle(const PageEvent& e);
	void Settle(uint64_t us); // no press counts for so long
	void SettleEnded();
	bool IsTooSoon(const PageEvent& e);
	void Step(Direction direction, bool repeated);
	void Do(const Element& e);
	void Answer(Text answer);
	void GoBack();
	void GoTo(Page page);
	void Opened(); // another page or question is there
	void NextTab(bool forward);
	void Type(char c);
	[[nodiscard]] int ToUnpair(char c) const; // the element that this character asks to unpair; -1: none
	void EnterTyped();
	void FindAt(const std::string& address);
	void FocusEnter();
	void PickBox(const std::string& id);
	void PairWith(const std::string& id);
	void AskUnpair(const std::string& id);
	void Disconnect();
	void PickTitle(const std::string& id);
	void PickRunning();
	void GoToTitle(Text way); // by one of the answers of Question::PlayOrClose
	void StartPicked();
	void Start(bool in_vr); // the picked one
	void Change(int setting, int by);
	[[nodiscard]] bool OverTitle() const { return m_page == Page::Panel || m_page == Page::PicturePanel; }
	void Follow(); // what the box did
	void LeaveTitle();
	void FollowTitle();
	void FollowPairing();

	// Focus.
	[[nodiscard]] int  Find(uint64_t key) const;
	[[nodiscard]] int  Hit(float x, float y) const;
	[[nodiscard]] bool IsBeside(float x, float y) const; // on the page, and not on the card that is in front of it
	[[nodiscard]] bool TabOpen(Page page) const;
	[[nodiscard]] Question QuestionNow() const;
	[[nodiscard]] std::string CardTitle() const; // the one that the question is about; empty: it is another question
	void               SetFocus(int element);
	void               Keep(); // for when the page is seen again
	void               KeepFocus();
	void               KeepPlaces();
	[[nodiscard]] bool HasSettled(const Element& e) const; // for a pointer
	void               ScrollBy(float units);
	void               KeepInView(const Element& e);
	void               MoveScroll(float seconds);

	// Drawing.
	void FollowFocus(int width, int height, float seconds); // the picture behind
	void Draw();
	void DrawBackdrop();
	void DrawDark(float dark);
	void Draw(const Element& e, bool focused);
	[[nodiscard]] bool HasHelp() const { return m_by != By::Pointer; } // a pointer needs no buttons' names
	void DrawHelp();
	[[nodiscard]] Rect TitleAt() const;
	void DrawSign();
	void TellPanelWay();
	void DrawHint();
	// The buttons that open the panel, and its name. Returns the width; `draws`: false only measures.
	float DrawPanelWay(float x, float y, bool draws);
	void DrawTile(const Element& e, const Rect& r);
	void DrawTitleCard(const std::string& title, const Rect& r);
	[[nodiscard]] Rect LogoSize(float room) const;
	void DrawLogo(const std::string& title, std::string_view name, const Rect& r);
	void DrawPicture(const std::string& title, std::string_view name, const Rect& r, bool enabled);

	[[nodiscard]] const AppState&   State() const { return m_data.State(); }
	[[nodiscard]] const SystemInfo* FindBox(const std::string& id) const;
	[[nodiscard]] const TitleInfo*  FindTitle(const std::string& id) const;
	[[nodiscard]] bool              Runs() const { return State().step != TitleStep::None; }
	[[nodiscard]] bool              RunsScreen() const; // the system's own screen, and no title
	[[nodiscard]] std::string       Running() const; // empty: none
	[[nodiscard]] std::string       FirstTitle() const;
	[[nodiscard]] Text              SeeText() const { return State().title_seen ? Text::Continue : Text::Play; }
	// What the player here is when he goes back to the title, or goes there for the first time.
	[[nodiscard]] int               PlaysAs() const { return State().title_seen ? State().player : 1; }
	// Why he cannot be that player now, 0: only watch; Text::None: he can.
	[[nodiscard]] Text              WhyNot(int player) const;
	// The ways to the title, in the order of the question: first as the player he is, and as player 1 if he is none; then the others that this system knows.
	[[nodiscard]] std::vector<int>  Ways() const;
	// More than one way to it for a player who may not close it.
	[[nodiscard]] bool              HasChoice() const;
	[[nodiscard]] bool              IsSought() const;
	[[nodiscard]] std::string       ProblemBox() const;
	[[nodiscard]] bool              IsPairing() const;

	AppData&                                  m_data;
	std::unique_ptr<ImGuiContext, EndContext> m_context;
	ImFont*                                   m_font = nullptr;
	Pictures                                  m_pictures;
	Backdrop                                  m_backdrop;
	float                                     m_whole = 0; // 1: only the picture behind, as it is, while a title starts
	Painter                                   m_painter;

	std::vector<PageEvent>                    m_events;
	std::vector<Element>                      m_elements;
	std::vector<size_t>                       m_order; // the titles, last played first
	std::vector<uint64_t>                     m_keys;  // of the boxes or titles on the page, in order

	uint64_t                                  m_now    = 0;
	float                                     m_width  = 0; // in units of look.h
	float                                     m_height = 0;
	float                                     m_scale  = 1;

	Page                                      m_page     = Page::Systems;
	Page                                      m_tab      = Page::Systems; // the one under a page without tabs
	Question                                  m_question = Question::None;
	Question                                  m_ask      = Question::None; // that a press here has led to
	std::vector<Choice>                       m_choices;                   // of the question
	uint64_t                                  m_settled  = 0;              // presses count from here on,
	uint64_t                                  m_focus_settled = 0;         // those of a pad and keys, which are for the focus, not before here,
	std::vector<Place>                        m_places;                    // and a pointer's not before what lies under it has lain there for as long
	uint64_t                                  m_ended_until = 0;           // a title has ended by itself, and whoever played may not have seen it yet;
	uint64_t                                  m_ended_most  = 0;           // by then they have
	bool                                      m_started  = false;          // a title was started here, and its start is watched:
	bool                                      m_starts   = false;          // it has begun
	std::string                               m_started_title;
	std::string                               m_asked_of;                  // the title that ran when the question was asked; empty: none
	bool                                      m_ran      = false;          // what ran in the last frame:
	TitleStep                                 m_ran_step = TitleStep::None;
	std::string                               m_ran_title;
	bool                                      m_alone    = false;
	bool                                      m_left     = false;          // the title's picture was alone in the last frame, and is not any more
	std::string                               m_seen_title;                // whose that was
	Rect                                      m_sign;
	Rect                                      m_hint;
	bool                                      m_hint_waits = true;         // for the next title's picture, or the page before it
	uint64_t                                  m_hint_until = 0;
	std::string                               m_hint_of;                   // the title that it was told with,
	bool                                      m_hint_there = false;        // and whether in the headset
	const char*                               m_pressed  = nullptr;
	std::string                               m_picked_box;
	std::string                               m_picked_name;
	bool                                      m_anew     = false; // the box whose code is asked for was seen without a pairing, or its code was right
	uint64_t                                  m_gone_at  = 0;     // since then that box is missing; 0: it is there
	std::string                               m_picked_title;
	std::string                               m_typed;
	std::string                               m_address;          // that was looked for last; empty: a box of the list was tried since then
	LinkStep                                  m_link    = LinkStep::None;
	PairingStep                               m_pairing = PairingStep::None;
	uint32_t                                  m_wrong_codes = 0;
	bool                                      m_was_wrong  = false; // the last code that was sent
	uint32_t                                  m_wait_s     = 0;     // AppState::wait_s, and when it is over
	uint64_t                                  m_wait_until = 0;

	uint64_t                                  m_focus = 0; // an element's key
	Rect                                      m_focus_rect;
	Rect                                      m_kept_rect; // of what had it before the question
	uint64_t                                  m_asked_at = 0; // the button of the header that has led to the question, and gets the focus back; 0: none
	bool                                      m_moved = false; // the player chose the focus; before that it stays on the page's best element
	std::array<uint64_t, static_cast<size_t>(Page::Count)> m_kept = {}; // where it was on each page, below the tabs
	bool                                      m_tile_cut = false;       // the focused title's name does not fit its tile

	Rect                                      m_view;
	float                                     m_content   = 0; // height of what scrolls
	int                                       m_rows       = 0; // of titles; 0: another page
	float                                     m_row_first  = 0;
	float                                     m_row_step   = 0;
	float                                     m_row_height = 0;
	float                                     m_scroll    = 0;
	float                                     m_scroll_to = 0;
	float                                     m_speed     = 0;
	bool                                      m_jump      = true; // to the place at once: another page

	By                                        m_by       = By::Pad;
	PadLook                                   m_pad      = PadLook::Xbox;
	bool                                      m_held     = false;
	Direction                                 m_direction = Direction::Down;
	uint64_t                                  m_repeat_at = 0;
	bool                                      m_pointer   = false; // it is on the page
	bool                                      m_dot       = false;
	float                                     m_px        = 0;
	float                                     m_py        = 0;
	float                                     m_rest_x    = 0; // where it was when a pad or the keys took over
	float                                     m_rest_y    = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_PAGES_H_
