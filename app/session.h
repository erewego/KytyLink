#ifndef KYTYLINK_APP_SESSION_H_
#define KYTYLINK_APP_SESSION_H_

#include "app/padsLink.h"
#include "app/playerFeed.h"
#include "app/ui/data.h"
#include "protocol/agreement.h"
#include "transport/address.h"
#include "transport/handshake.h"

#include <array>
#include <cstdint>
#include <optional>

namespace KytyLink {

// How it stands, in the pages' own words (app/ui/data.h), so that they go into AppState as they are.
struct SessionStatus {
	uint32_t              connection = 0; // PadsLink::Connection
	LinkStep              link       = LinkStep::None;
	Problem               problem    = Problem::None; // why the last one ended or did not come about; None: the player ended it
	std::array<char, 128> note       = {};            // more about that, UTF-8 up to a zero
	bool                  picture    = false;         // one has come: the title can be seen
	bool                  wants_pads = false;         // the emulator's menu or a dialog of the title is open. The pads go to the host all the same
	Agreement             agreed     = {};            // while connected
	bool                  headset    = false;         // while connected: the host was told of one that says where the head is
	std::optional<uint8_t> player    = {};            // that this app is now, as the host says it, 0: none. It stays while a lost connection is looked for. None: it has not said it, and an older one never does
	TvShows               tv         = TvShows::NotSaid; // what the TV there shows, as the host says it. NotSaid: it has not said it, and an older one never does
	uint32_t              tv_said    = 0;             // so many times: it answers each choice, also with what was before
	Figures               figures    = {};            // of the last second
};

// One connection to a host at a time. Its two threads are its own: one for the connection that keeps order, one for the datagrams, and they are there only
// while something is or is being connected.
//
// Finding and pairing are not in here (session/systemList.h). The list of titles, and what goes on at the system, is the library's (app/library.h).
//
// In a test: MadeUpSession (tests/made-up-parts.h) is in the state that the test sets.
class Session {
public:
	virtual ~Session() = default;

	// The window's thread, and no other. None of these waits: what comes of them is in Status().

	// Ends what there was. A connection that is lost without a word is looked for again for half a minute, and `link` is Connecting meanwhile; one that
	// the host ended is not. `again`: there was one, and the app has left it for a while: this one is looked for as long from the start, since the network may
	// have to wake up as well.
	virtual void          Connect(const Address& to, const Introduction& by, const PlayerCan& can, bool again = false) = 0;
	virtual void          Disconnect()                                                                                 = 0;
	// What Connect said is another now: the window is on another screen, or the player wants it otherwise. Of `can` only `hdr`, `full_colour`, `rate`, `ceiling_kbit`, `look`, `light`, `player`, `fine`, `choice`, `due_times`, `tv` and `room` count:
	// all else is for the next Connect. The connection stays; what is on its way may still have the former colours.
	virtual void          Wish(const PlayerCan& can)                                                                   = 0;
	virtual SessionStatus Status()                                                                                     = 0;

	virtual PlayerFeed& Player() = 0;
	virtual PadsLink&   Pads()   = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_SESSION_H_
