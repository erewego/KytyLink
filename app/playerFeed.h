#ifndef KYTYLINK_APP_PLAYERFEED_H_
#define KYTYLINK_APP_PLAYERFEED_H_

#include "protocol/agreement.h"
#include "protocol/fkat.h"
#include "protocol/overlay.h"
#include "protocol/pictureFacts.h"
#include "protocol/screenLight.h"
#include "protocol/wishes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// What the session gives to those who show and play. All times are NowUs() (transport/sleeper.h).
namespace KytyLink {

// What the player's side can use, and what the player wants of it: goes into the greeting, and the host sends no more than that.
struct PlayerCan {
	uint32_t width        = 0;     // of the picture; 0: whatever the title has
	uint32_t height       = 0;
	uint32_t eyes_width   = 0;     // of both eyes side by side, where that is another matter; 0: as `width`
	uint32_t eyes_height  = 0;
	uint32_t rate         = 60000; // refreshes of the screen in 1000 s, or fewer pictures when the player wants that
	uint32_t most_packets = 2048;  // of one picture
	bool     hdr          = false;
	bool     full_colour  = false; // it can unpack Codec::PyroWave1Full, and the player wants it: flat pictures come so when the host can make them
	bool     two_eyes     = false;
	bool     fine         = false; // SDR pictures with more than 8 bits a colour are unpacked and shown so
	bool     due_times    = false; // it is of use to know when a picture is due (PictureFacts::due_us)
	bool     sound        = true;
	uint8_t  sound_channels = 2; // loudspeakers of the sound device: 2, 6 or 8
	uint32_t ceiling_kbit = 0; // for the pictures; 0: none
	SdrLook  look         = {};
	uint8_t  player       = 1; // that the player wants to be: 1 or 2 (SystemNow::second), or 0: none, he only watches (SystemNow::watch)
	uint32_t choice       = 0; // counts how often he has chosen that
	TvShows  tv           = TvShows::NotSaid; // what the player has just chosen for the TV there: it is told once, and only of a headset, as the next
	RoomSize room         = {};
	std::optional<ScreenLight> light = {}; // of the screen, with `hdr`: titles keep to it. None: the system does not say it
};

// When a picture came, for whoever measures. 0: not known.
struct PictureTimes {
	uint64_t sent_us  = 0; // the host began to send it: its own clock
	uint64_t whole_us = 0; // the last piece was here; also 0 when one is missing
	int64_t  apart_us = 0; // our clock less the host's, right to within half of
	uint32_t trip_us  = 0; // the shortest way there and back lately
	bool     paced    = false; // it said when it is due (PictureFacts::due_us), and was let wait for that if it was early
};

// One coded picture. What it points to stays until TakePicture gives the next one.
struct PictureToShow {
	uint32_t                                  number = 0; // begins anew with each connection; what is left out was never shown
	PictureFacts                              facts;
	std::span<const uint8_t>                  tables;  // PictureFacts::Tables() places, for TablePlace
	std::span<const std::span<const uint8_t>> packets; // for the decoder, in order and as the coder made them. An empty one is missing
	uint32_t                                  coarse  = 0; // so many of the first are the coarse parts, and these are all here
	uint32_t                                  missing = 0; // so many are not; 0: it is whole
	PictureTimes                              times   = {};
};

struct SoundToPlay {
	uint32_t                 number  = 0;
	uint32_t                 missing = 0; // so many pieces of this size before it never came: the player fills the gap
	SoundFormat              format;      // may change from one piece to the next; more than two channels are in the order of protocol/sound.h
	uint64_t                 at_us = 0;   // when it came. Playing it at a steady distance from that is the player's
	std::span<const uint8_t> bytes;       // until the next call
};

// The session makes one, and it is there for as long as the app is, also while nothing is connected: then nothing comes. No call waits for the network, and
// none takes long: they share a lock with the network's thread, which holds it for some microseconds.
//
// In a test: MadeUpFeed (tests/made-up-parts.h) gives pictures, sound and a menu that the test puts in.
class PlayerFeed {
public:
	virtual ~PlayerFeed() = default;

	// The thread that draws, and no other:

	// Until there is something to take that was not there at the last call, or until then. False: there is nothing new.
	virtual bool Wait(uint64_t until_us) = 0;
	// A whole picture is there and waits for its time: TakePicture has none until then, and Wait comes back at that moment.
	[[nodiscard]] virtual bool Holds() const { return false; }
	// At the last moment for the next refresh, `next_us` being when it will be asked again. The newest whole picture, or when there is none and none is to be
	// expected by then, one with holes. Each once. Null: the last one stays on the screen, also after the end of the connection.
	virtual const PictureToShow* TakePicture(uint64_t now_us, uint64_t next_us) = 0;
	// How far apart the refreshes of the screen are, at any time and as often as is convenient: only by it a picture that the screen had no time for can be
	// told from one that came too late. 0: not known.
	virtual void Refreshes(uint64_t /*every_us*/) {}
	// It was handed to the screen then; for the delay that the player is told.
	virtual void Shown(uint32_t number, uint64_t at_us) = 0;
	// And the screen began with it then, or never because a newer one took its place: where the graphics card's driver says that, some refreshes after Shown.
	virtual void Seen(uint32_t /*number*/, uint64_t /*at_us*/, bool /*ever*/) {}
	// What its strip and the bar at its edge say, some time after Shown. Only with ScreenWish::fkat.
	virtual void SawFkat(uint32_t /*number*/, const FkatSeen& /*seen*/, const FkatEdge& /*edge*/) {}
	// The emulator's own menu and messages, over the picture, as OverlayReceiver::Take: only the part that changed, copied into `room`, which may be memory
	// of the graphics card. After the end of a connection and at the beginning of one it says once that there is nothing to show.
	virtual bool TakeOverlay(std::span<uint8_t> room, OverlayChange& change) = 0;
	// The graphics card was lost with all that was on it: the next change is the whole.
	virtual void TakeOverlayAgain() = 0;

	// The thread that plays, and no other. False: nothing is here now.
	virtual bool TakeSound(uint64_t now_us, SoundToPlay& piece) = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYERFEED_H_
