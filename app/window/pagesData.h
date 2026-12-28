#ifndef KYTYLINK_APP_WINDOW_PAGESDATA_H_
#define KYTYLINK_APP_WINDOW_PAGESDATA_H_

#include "app/playerFeed.h"
#include "app/session.h"
#include "app/ui/data.h"
#include "transport/address.h"
#include "transport/keys.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace KytyLink {

// What the pages show and do as long as there is no service: the hosts whose addresses were given, one secret for all of them, and of each the title that
// it runs, whose name nobody tells. It is all in the window's thread.
//
// Finding, pairing, the list of titles, starting and closing do nothing here. The pages do not offer them: every host counts as paired, and `may_start`
// and `has_service` are false.
class PagesData final: public AppData {
public:
	PagesData(Session& session, const SessionSecret& secret);

	// The box's id, or empty: not an address.
	std::string AddBox(const std::string& address);

	// Before each frame of the pages.
	void Follow(const SessionStatus& status, const PlayerCan& can, uint64_t now_us);
	// The player asks for it while the title has the screen.
	void OpenPanel() { m_show = Show::Panel; }
	// Whether the title's picture is under the pages, or nothing.
	[[nodiscard]] bool ShowsTitle() const { return m_state.step == TitleStep::Running && m_show != Show::Pages; }
	[[nodiscard]] bool IsOver() const { return m_over; }

	const AppState& State() override { return m_state; }
	bool            Picture(const std::string&, Art, int, int, TitlePicture&) override { return false; }

	void FindAt(const std::string& address) override;
	void AskForCode(const std::string&) override {}
	void SendCode(const std::string&) override {}
	void StopPairing() override {}
	void Connect(const std::string& box) override;
	void Disconnect() override;
	void Unpair(const std::string& box) override;
	void DismissProblem() override;
	void Start(const std::string&, bool, const std::string&) override {}
	void CloseTitle(const std::string&) override {}
	void EndTitle(const std::string&) override {}
	void Continue() override;
	void ShowPages() override { m_show = Show::Pages; }
	void WaitLonger() override {}
	void Set(const Settings& settings) override { m_state.settings = settings; }
	void Quit() override { m_over = true; }

private:
	static constexpr size_t   MOST_BOXES  = 16;      // the oldest one goes
	static constexpr uint64_t PATIENCE_US = 2000000; // a connection that comes back sooner is not spoken of: the last picture stays meanwhile

	Session&             m_session;
	const SessionSecret& m_secret;
	std::vector<Address> m_addresses; // of m_state.systems, in the same order
	AppState             m_state;
	PlayerCan            m_can;
	PictureSize          m_asked;           // with the last Connect
	Show                 m_show = Show::Nothing; // what the player wants; the pages come by themselves when something must be said
	Problem              m_not_found = Problem::None; // of an address that was typed: the session knows nothing of it
	uint64_t             m_worked_at = 0;             // when it was last connected; 0: not since the last Connect
	bool                 m_over      = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_PAGESDATA_H_
