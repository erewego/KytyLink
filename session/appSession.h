#ifndef KYTYLINK_SESSION_APPSESSION_H_
#define KYTYLINK_SESSION_APPSESSION_H_

#include "app/session.h"
#include "session/feed.h"
#include "session/line.h"
#include "session/mediaEnd.h"
#include "session/meeting.h"
#include "session/networkSign.h"
#include "session/padsEnd.h"
#include "session/thread.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

namespace KytyLink {

// The app's end of KytyLink (app/session.h says what it is to the app). It looks for a host for a few seconds. When a connection that worked is lost without
// a word, it tries to come back for half a minute, first quickly and then every two seconds; when the host said why it ended, it does not.
class AppSession final: public Session {
public:
	explicit AppSession(const char* name); // of this device, for the host's log and menu; UTF-8
	~AppSession() override;                // ends what there is: some hundred ms, two seconds when it is just looking for a host
	AppSession(const AppSession&)            = delete;
	AppSession& operator=(const AppSession&) = delete;

	void          Connect(const Address& to, const Introduction& by, const PlayerCan& can, bool again = false) override;
	void          Disconnect() override;
	void          Wish(const PlayerCan& can) override;
	SessionStatus Status() override;
	PlayerFeed&   Player() override { return m_feed; }
	PadsLink&     Pads() override { return m_pads; }

	// For a headset, any thread: where it is, with each picture it shows, and that the player wants to look straight ahead from here on. That it
	// has one and follows the eyes has to be said before Connect.
	void HasHeadset(bool eyes);
	void HasNoHeadset(); // any more. What a connection was told it was told: this is for the next one
	void Headset(const HeadsetState& state);
	void Recentre() { m_pads.Recentre(); }
	// The player has asked for that in the title: the seat is to go to where the head is now, and then Recentre says so. Once each time.
	bool TakeWantsRecentre() { return m_pads.TakeWantsRecentre(); }
	// What this end sends is marked as moving pictures from the next connection on: HostSettings::marked for the other one.
	void MarksVideo(bool on) { m_marks = on; }
	// Something of this system lies over the title, a menu of Steam's for one, or the headset that it is played in was taken off. The host hears of it as long as this app is a player, each connection anew. Any thread, as often as one likes.
	void Covered(bool is) { m_covered = is; }
	// As PadsEnd::Strongest.
	std::array<float, 2> Strongest(uint8_t pad) { return m_pads.Strongest(pad); }

	// How evenly the pictures come and are shown, for a log: Feed says more. The window's thread.
	void          Watched(bool is) { m_feed.Watched(is); }
	bool          TakeUneven(uint64_t now_us, bool over, Evenness::Second& second) { return m_feed.TakeUneven(now_us, over, second); }
	Evenness::Sum AllEvenness() { return m_feed.AllEvenness(); }
	// Whether pictures wait for their time, as Feed::Paces; what the host has to say for that is PlayerCan::due_times. And what it made of them, for a log.
	void     Paces(Pacing pacing) { m_feed.Paces(pacing); }
	PacedSum TakePaced() { return m_feed.TakePaced(); }
	// How many datagrams went to the host in a second, since the last call: many small ones take the air from the pictures.
	struct Sent {
		uint32_t seconds = 0;
		uint32_t all     = 0;
		uint32_t most    = 0; // in one of them
		bool     marked  = false; // as moving pictures
	};
	Sent TakeSent();

	// The last thing that went wrong, for a log: more than the player is told. The window's thread.
	Error LastError();

private:
	struct Target {
		uint32_t     number = 0; // of the call of Connect
		Address      to;
		Introduction by;
		PlayerCan    can;
		bool         again = false; // it was connected before
	};
	// How one try ended.
	struct Outcome {
		bool        final   = false; // trying again is of no use
		bool        unless  = false; // unless it has worked with this host before
		bool        ran     = false; // it was a connection, and something came over it
		uint64_t    ran_us  = 0;
		Problem     problem = Problem::NotFound;
		const char* note    = "";
	};

	void               Run();
	void               Pursue(const Target& target);
	Outcome            Try(const Target& target);
	Outcome            Meet(const Target& target, const Address& local, Agreement& agreed);
	Outcome            Talk(const Target& target, Agreement& agreed);
	void               Datagrams();
	void               Look(uint64_t now_us);
	Outcome            Said(const Close& word);
	static Outcome     HasNoPlayer(uint8_t player);
	[[nodiscard]] bool Is(const Target& target) const { return m_number == target.number; } // still wanted
	void               TakeWish(AppCan& can);
	void               Note(const Error& error);
	template <typename Change>
	void Tell(uint32_t number, Change change); // the window, unless it wants something else by now

	Feed    m_feed;
	PadsEnd m_pads;
	Thread  m_line_thread;
	Thread  m_media_thread;

	std::atomic<uint32_t> m_number {0}; // of the newest wish: Connect and Disconnect count on
	std::mutex              m_mutex;    // for these
	std::condition_variable m_changed;  // m_number did
	bool                    m_running = false;
	bool                    m_wanted  = false;
	Target                  m_target;
	PlayerCan               m_wish; // as it is now: hdr, full_colour, rate, ceiling_kbit, look, light, player and sound_channels
	SessionStatus           m_status;
	Error                   m_error;
	std::optional<AppFigures> m_says; // for the host, from the datagrams' thread to the connection's
	std::optional<NetworkFigures> m_network; // from the host, the other way
	Sent                    m_sent;
	std::atomic<bool>       m_covered {false};
	std::atomic<bool>       m_marks {false};
	bool                    m_head = false;
	bool                    m_eyes = false;

	// The connection's thread fills them in before the datagrams' thread begins.
	const std::array<char, 64> m_name;
	const AppInstance          m_instance;
	std::unique_ptr<Line>      m_line;
	std::unique_ptr<MediaEnd>  m_media;
	uint32_t                   m_connections = 0;
	uint32_t                   m_now         = 0; // number of the target that is connected
	AppCan                     m_said; // our last greeting
	HostPlayers                m_host; // whom its host lets an app be
	PictureSize                m_asked;
	std::atomic<uint64_t>      m_heard_at {0}; // a datagram
	// The datagrams' thread:
	Coarseness                 m_coarse;
	std::atomic<bool>          m_media_over {false};
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_APPSESSION_H_
