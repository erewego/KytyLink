#ifndef KYTYLINK_APP_WINDOW_PAGESDATA_H_
#define KYTYLINK_APP_WINDOW_PAGESDATA_H_

#include "app/library.h"
#include "app/playerFeed.h"
#include "app/session.h"
#include "app/ui/data.h"
#include "session/pacer.h"
#include "session/systemList.h"
#include "transport/address.h"
#include "transport/keys.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

// What the pages show and do: the hosts, and of the one that the player has picked its titles, or, when nobody there tells them (docs/SERVICE.md: no service), only the one that runs, whose name
// nobody tells either; then `may_start` and `has_service` are false. It is all in the window's thread.
//
// Two connections: the library's stays from the player's picking the system to his leaving it, the session's is there while a title is seen. The app goes to a title by itself when he has started it
// here, and to nobody else's: one that runs when he picks the system is only shown. It comes back to one that he sees, when that has started itself again, or the connection was lost or put away.
// What came of a title is said when he has started or seen it here, and in the words of the service; how the session ended is only the end of that connection.
//
// With SystemList the hosts are found and paired. For tests there is one secret for all of them instead: then they are those whose addresses were given, every
// one counts as paired, and `may_pair` is false.
class PagesData final: public AppData {
public:
	// `art`: the folder for the titles' pictures; empty: they are not kept.
	PagesData(Session& session, TitleLibrary& library, SystemList& systems, const std::filesystem::path& art);
	PagesData(Session& session, TitleLibrary& library, const SessionSecret& secret);

	// The system's id, or empty: not an address.
	std::string AddSystem(const std::string& address);

	// Before each frame of the pages.
	void Follow(const SessionStatus& status, const PlayerCan& can, uint64_t now_us);
	// The player asks for it while the title has the screen.
	void OpenPanel() { m_show = Show::Panel; }
	void InHeadset(bool follows_eyes) {
		m_state.headset      = true;
		m_state.follows_eyes = follows_eyes;
	}
	// For a window that goes into the headset for a title that is for one, and comes back (AppWindow). WantsHeadset asks, InHeadset or NoHeadset answers, and only then the session is opened: so the
	// host hears at once of the two eyes and the head, or that there is none.
	void               MayGoIntoHeadset() { m_may_headset = true; }
	[[nodiscard]] bool WantsHeadset() const { return m_wants_headset; }
	void               NoHeadset() { m_no_headset = true; } // the window shows the title, until the player goes to one from the pages
	void               OutOfHeadset() { m_state.headset = false; } // (whether it follows the eyes stays known: that row of the settings is seen nowhere else)
	// It is lost, or the player has left the app from within it: the pages come, and the title goes on without being seen.
	void HeadsetGone() {
		m_wants_headset = false;
		m_show          = Show::Pages;
	}
	// Where the report is, and whether it is being made. `crashed`: the start before this one, and then `before` is what that has left.
	void HasReport(const std::string& at) { m_state.report = at; }
	void Reporting(bool now) { m_state.reporting = now; }
	void HasCrashed(const std::string& before) { m_trouble = {Problem::Crashed, before, {}}; }
	void IsOutsideSteam() { m_trouble = {Problem::OutsideSteam, {}, {}}; }
	void HasSteam(SteamEntry entry, SteamStep step) {
		m_state.steam      = entry;
		m_state.steam_step = step;
	}
	void HasPadTrouble(PadTrouble is) { m_state.pad_trouble = is; }
	void HasTrackpads(bool is, bool click, bool deck) { m_state.trackpads = is, m_state.clicks = click, m_state.deck = deck; }
	void HasWeakNetwork(bool is) { m_state.weak_network = is && m_state.settings.warns && !m_state.headset; }
	void HasPanelWay(const PanelWay& is) { m_state.to_panel = is; }
	void HasNoPicture(bool is) { m_state.no_picture = is; }
	void HasUpdate(const UpdateState& is) { m_state.update = is; }
	// A title's picture is here, or a connection for one, or it is on its way.
	[[nodiscard]] bool HasTitle() const { return m_here || m_may_go || m_starts || m_ended_at != 0 || m_session.Status().link != LinkStep::None; }
	bool TakeWantsUpdate() { return std::exchange(m_wants_update, false); }
	bool TakeWantsSteam() { return std::exchange(m_wants_steam, false); }
	bool TakeWantsReport() { return std::exchange(m_wants_report, false); }
	// The app cannot be seen for a while, and is perhaps not even given time: the connection ends, and comes back with it.
	void Rest();
	void WakeUp();
	// What was said at the start: it goes before the setting until that is changed, and is not kept.
	void FullColour(std::optional<bool> on) { m_full_colour = on; }
	void Paces(std::optional<Pacing> as) { m_pacing = as; }
	// How the title's pictures go to the screen: what counts of the two. In a headset its runtime says when, and it is always Off.
	[[nodiscard]] Pacing Paces() const;
	void IsFullscreen(bool now) { m_state.fullscreen = now; }
	// Whether the title's picture is under the pages, or nothing.
	[[nodiscard]] bool ShowsTitle() const { return m_here && m_show != Show::Pages; }
	[[nodiscard]] bool IsOver() const { return m_over; }
	// Settings::brightness as SdrLook::white_nits.
	static uint32_t WhiteOf(int brightness);

	const AppState& State() override { return m_state; }
	bool            Picture(const std::string& title, Art kind, int width, int height, TitlePicture& picture) override;
	bool            Lacks(const std::string& title, Art kind, int width, int height) override;

	void FindAt(const std::string& address) override;
	void AskForCode(const std::string& system) override;
	void SendCode(const std::string& code) override;
	void StopPairing() override;
	void Connect(const std::string& system) override;
	void TryAgain(const std::string& system) override;
	void Disconnect() override;
	void Unpair(const std::string& system) override;
	void DismissProblem() override;
	void Start(const std::string& title, bool in_vr, const std::string& running) override;
	void CloseTitle(const std::string& running) override;
	void EndTitle(const std::string& running) override;
	void Continue() override;
	void Play(int player) override {
		m_player = static_cast<uint8_t>(player);
		m_choice++;
		Continue();
	}
	void ShowPages() override { m_show = Show::Pages; }
	void WaitLonger() override;
	void Set(const Settings& settings) override {
		m_full_colour    = settings.full_colour != m_state.settings.full_colour ? std::nullopt : m_full_colour;
		m_pacing         = settings.pacing != m_state.settings.pacing ? std::nullopt : m_pacing;
		m_state.settings = settings;
	}
	void MakeReport() override { m_wants_report = true; }
	void AddToSteam() override { m_wants_steam = true; }
	void Update() override { m_wants_update = true; }
	void Quit() override { m_over = true; }

private:
	static constexpr size_t   MOST_SYSTEMS = 16;      // the oldest one goes
	static constexpr uint64_t PATIENCE_US  = 2000000; // a connection that comes back sooner is not spoken of: the last picture stays meanwhile
	static constexpr uint64_t SAYS_US      = 3000000; // after the end of the session the library has said by then what became of the title
	static constexpr uint64_t ANSWERS_US   = 10000000; // and what becomes of a start. A host answers at once
	static constexpr uint64_t COMES_BACK_US = 100000000; // the system's own screen, after a title: Steam may have to be started first
	static constexpr uint64_t ASKS_US       = 1000000;
	static constexpr uint32_t ANY_RUN      = UINT32_MAX;

	// How the system that was picked is seen.
	enum class Way : uint8_t {
		None,
		Asks,  // whether there is a service
		Alone, // there is none: by the session alone
		Served
	};
	struct Trouble {
		Problem     problem = Problem::None;
		std::string note;
		std::string title; // its name
		bool        too_soon = false; // "Connection lost", perhaps said before the host knew that the title has ended
	};
	// A start that was asked for here and whose run is not known yet.
	struct Starting {
		TitleId     title    = {};
		uint32_t    before   = 0; // the newest run that was known then
		uint64_t    until_us = 0; // for the answer; 0: Follow sets it
		bool        accepted = false;
		bool        cut      = false; // the library's connection was lost before the answer came: Now has to say it
		bool        closes   = false; // the one before is being closed for it
		uint64_t    back_us  = 0;     // the way back to the system's own screen, which nobody has pressed: until then it is asked for again when it cannot be yet; 0: a player's start
		uint64_t    ask_at   = 0;     // when that is
	};

	// The one whose picture was here last.
	struct Shown {
		std::string system;
		uint32_t    run   = 0;
		TitleId     title = {};

		bool operator==(const Shown&) const = default;
	};

	PagesData(Session& session, TitleLibrary& library);
	[[nodiscard]] PlayerCan Wish() const;
	void Connect(const std::string& system, bool again);
	void Connect(const std::string& system, const Address& at, const Introduction& by, bool again);
	void Leave();
	void Close(uint32_t run, bool outside);
	void See(SessionStatus& status, bool again = false); // the title: opens the session
	void SendOff(SessionStatus& status);                 // ends it
	void FollowLibrary(const LibraryStatus& library, SessionStatus& status, uint64_t now_us);
	void FollowHeadset(const LibraryStatus& library, SessionStatus& status);
	[[nodiscard]] bool HeadsetFirst(const SystemNow& now) const; // the title that runs is for one, and nobody has looked for it yet
	void FollowOver(const LibraryStatus& library, SessionStatus& status);
	void FollowStart(const LibraryStatus& library, SessionStatus& status, uint64_t now_us);
	void GoBack(uint64_t now_us); // to the system's own screen, m_screen
	[[nodiscard]] bool IsScreen(const TitleId& title) const;
	void FollowEnd(const LibraryStatus& library, SessionStatus& status, uint64_t now_us);
	void FollowAnswer(const LibraryStatus& library);
	void FollowTitles(const LibraryStatus& library);
	void FollowWatched(const SessionStatus& status);
	void ShowStep(const LibraryStatus& library, const SessionStatus& status);
	void NotStarted(std::string why);
	[[nodiscard]] std::string NameOf(const TitleId& title) const;
	[[nodiscard]] uint32_t    RunOf(const std::string& running); // Now's, if it is that title's; else 0

	Session&             m_session;
	TitleLibrary&        m_library;
	SystemList*          m_systems = nullptr; // or
	const SessionSecret* m_secret  = nullptr;
	Address              m_at;        // of the last Connect
	std::vector<Address> m_addresses; // of m_state.systems, in the same order
	AppState             m_state;
	PlayerCan            m_can;
	PictureSize          m_asked;                // with the last See
	PlayerCan            m_said;                 // so the session knows it
	TvShows              m_tv      = TvShows::NotSaid; // what the connected system shows, as far as is known here
	uint32_t             m_tv_said = 0;                // SessionStatus::tv_said
	Show                 m_show = Show::Nothing; // what the player wants; the pages come by themselves when something must be said
	std::optional<TitleId> m_screen;             // the title that is seen was started on this one, the system's own screen: the player goes back there when it has ended
	bool                 m_back = false;         // it has ended with something to be said: he goes back when he has read that
	Trouble              m_trouble;              // with an address that was typed, with pairing, or with a title: the session knows nothing of it
	bool                 m_kept      = false;    // this connection's address is
	Problem              m_refused   = Problem::None; // this connection was, and SystemList has been told
	uint64_t             m_now_us    = 0;        // of the last Follow
	uint64_t             m_worked_at = 0;        // when either was last connected; 0: not since the last Connect
	std::string          m_rested;               // the system that was connected before Rest; empty: none
	std::filesystem::path m_art;
	Introduction         m_by;                   // of the last Connect
	Way                  m_way       = Way::None;
	bool                 m_here      = false;    // the title's picture is
	uint64_t             m_seen_at   = 0;        // when the session was last connected; 0: not since See
	bool                 m_again     = false;    // Connect's
	std::optional<TitleId> m_watched;            // the title that the player looks at or is on his way to; empty: without a service, so nobody has said which. It stays while a problem is said
	std::optional<TitleId> m_goes_to;            // from Connect until the library is there: back to that one
	Shown                m_shown;
	uint32_t             m_run       = 0;        // that was started or seen here, last; 0: none
	uint8_t              m_player    = 1;        // that the player here has chosen to be in that run; 0: he only watches. It stays when the connection is lost or put away
	uint32_t             m_choice    = 0;        // so often he has: the same one again is a new wish, for he may be another by now (SessionStatus::player)
	uint32_t             m_seen_run  = 0;        // the last one that the session was opened for
	bool                 m_may_go    = false;    // to m_run by itself, as soon as it takes apps
	std::string          m_run_name;
	TitleId              m_run_title = {};
	std::optional<Starting> m_starts;
	uint32_t             m_closed    = 0;        // the run that the player has closed here
	uint32_t             m_ask_run   = 0;        // of the last CloseTitle, until its answer is here
	TitleStep            m_before    = TitleStep::None; // the last step but NoAnswer: whether it was to start or to close. None: not known
	uint32_t             m_waits     = 0;        // the run that the player waits longer for,
	TitleStep            m_waits_as  = TitleStep::None; // and what it is shown as until its step is another
	uint64_t             m_ended_at  = 0;        // the session has, and the library has not said yet what became of the title; 0: that is not so
	std::string          m_ended_note;
	uint32_t             m_titles_of = 0;        // LibraryStatus::titles that is in m_state
	TitleId              m_running   = {};       // that is in m_state too, also when it is not on the list
	bool                 m_may_headset   = false; // MayGoIntoHeadset
	bool                 m_wants_headset = false;
	bool                 m_no_headset    = false;
	uint32_t             m_headset_run   = 0;    // the last run that was for one; without a service ANY_RUN
	std::optional<bool>  m_full_colour;          // FullColour
	std::optional<Pacing> m_pacing;              // Paces
	bool                 m_wants_report = false;
	bool                 m_wants_steam  = false;
	bool                 m_wants_update = false;
	bool                 m_over      = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_PAGESDATA_H_
