#ifndef KYTYLINK_APP_WINDOW_PAGESDATA_H_
#define KYTYLINK_APP_WINDOW_PAGESDATA_H_

#include "app/playerFeed.h"
#include "app/session.h"
#include "app/ui/data.h"
#include "session/systemList.h"
#include "transport/address.h"
#include "transport/keys.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

// What the pages show and do as long as there is no service: the hosts, and of each the title that it runs, whose name nobody tells. It is all in the
// window's thread. The list of titles, starting and closing do nothing here, and the pages do not offer them: `may_start` and `has_service`
// are false.
//
// With SystemList the hosts are found and paired. For tests there is one secret for all of them instead: then they are those whose addresses were given, every
// one counts as paired, and `may_pair` is false.
class PagesData final: public AppData {
public:
	PagesData(Session& session, SystemList& systems);
	PagesData(Session& session, const SessionSecret& secret);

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
	// Where the report is, and whether it is being made. `crashed`: the start before this one, and then `before` is what that has left.
	void HasReport(const std::string& at) { m_state.report = at; }
	void Reporting(bool now) { m_state.reporting = now; }
	void HasCrashed(const std::string& before) { m_trouble = {Problem::Crashed, before}; }
	void HasSteam(SteamEntry entry, SteamStep step) {
		m_state.steam      = entry;
		m_state.steam_step = step;
	}
	void HasWeakNetwork(bool is) { m_state.weak_network = is && m_state.settings.warns && !m_state.headset; }
	bool TakeWantsSteam() { return std::exchange(m_wants_steam, false); }
	bool TakeWantsReport() { return std::exchange(m_wants_report, false); }
	// The app cannot be seen for a while, and is perhaps not even given time: the connection ends, and comes back with it.
	void Rest();
	void WakeUp();
	// What was said at the start: it goes before the setting until that is changed, and is not kept.
	void FullColour(std::optional<bool> on) { m_full_colour = on; }
	void IsFullscreen(bool now) { m_state.fullscreen = now; }
	// Whether the title's picture is under the pages, or nothing.
	[[nodiscard]] bool ShowsTitle() const { return m_state.step == TitleStep::Running && m_show != Show::Pages; }
	[[nodiscard]] bool IsOver() const { return m_over; }
	// Settings::brightness as SdrLook::white_nits.
	static uint32_t WhiteOf(int brightness);

	const AppState& State() override { return m_state; }
	bool            Picture(const std::string&, Art, int, int, TitlePicture&) override { return false; }

	void FindAt(const std::string& address) override;
	void AskForCode(const std::string& system) override;
	void SendCode(const std::string& code) override;
	void StopPairing() override;
	void Connect(const std::string& system) override;
	void Disconnect() override;
	void Unpair(const std::string& system) override;
	void DismissProblem() override;
	void Start(const std::string&, bool, const std::string&) override {}
	void CloseTitle(const std::string&) override {}
	void EndTitle(const std::string&) override {}
	void Continue() override;
	void ShowPages() override { m_show = Show::Pages; }
	void WaitLonger() override {}
	void Set(const Settings& settings) override {
		m_full_colour    = settings.full_colour != m_state.settings.full_colour ? std::nullopt : m_full_colour;
		m_state.settings = settings;
	}
	void MakeReport() override { m_wants_report = true; }
	void AddToSteam() override { m_wants_steam = true; }
	void Quit() override { m_over = true; }

private:
	static constexpr size_t   MOST_SYSTEMS = 16;      // the oldest one goes
	static constexpr uint64_t PATIENCE_US  = 2000000; // a connection that comes back sooner is not spoken of: the last picture stays meanwhile

	explicit PagesData(Session& session);
	[[nodiscard]] PlayerCan Wish() const;
	void Connect(const std::string& system, bool again);
	void Connect(const std::string& system, const Address& at, const Introduction& by, bool again);

	Session&             m_session;
	SystemList*          m_systems = nullptr; // or
	const SessionSecret* m_secret  = nullptr;
	Address              m_at;        // of the last Connect
	std::vector<Address> m_addresses; // of m_state.systems, in the same order
	AppState             m_state;
	PlayerCan            m_can;
	PictureSize          m_asked;                // with the last Connect
	PlayerCan            m_said;                 // so the session knows it
	Show                 m_show = Show::Nothing; // what the player wants; the pages come by themselves when something must be said
	SystemList::Trouble  m_trouble;              // with an address that was typed, or with pairing: the session knows nothing of it
	bool                 m_kept      = false;    // this connection's address is
	Problem              m_refused   = Problem::None; // this connection was, and SystemList has been told
	uint64_t             m_worked_at = 0;        // when it was last connected; 0: not since the last Connect
	std::string          m_rested;               // the system that was connected before Rest; empty: none
	std::optional<bool>  m_full_colour;          // FullColour
	bool                 m_wants_report = false;
	bool                 m_wants_steam  = false;
	bool                 m_over      = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_PAGESDATA_H_
