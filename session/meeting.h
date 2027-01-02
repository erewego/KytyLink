#ifndef KYTYLINK_SESSION_MEETING_H_
#define KYTYLINK_SESSION_MEETING_H_

#include "protocol/agreement.h"
#include "protocol/greeting.h"
#include "protocol/screenLight.h"
#include "protocol/wishes.h"
#include "transport/address.h"
#include "transport/keys.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// What the two ends say to each other before anything is shown:
//
//   app   Greeting                        what it can do
//   host  Greeting, Agreement, MediaWay   what will come and where its datagrams go; or Close, when nothing comes of it
//   app   MediaWay
//
// The keys for the datagrams are those of the connection itself, one TakeKeys at each end.
namespace KytyLink {

// Made up anew each time the app starts. The same one again is an app that lost its connection and is back before the host noticed.
using AppInstance = std::array<uint8_t, 16>;

// Whether an app is a player: by what the emulator has made of it (HostSession::AppIs, SessionStatus::player), and before a word of that by what its own player has chosen.
inline bool Plays(std::optional<uint8_t> is, uint8_t chosen) {
	return is.value_or(chosen) != 0;
}

// Which players an app can ask to be (HostSettings).
struct HostPlayers {
	uint8_t last  = 1;     // 1 also when the host does not say it
	bool    watch = false; // or none

	[[nodiscard]] bool Has(uint8_t player) const { return player == 0 ? watch : player <= last; }
	bool               operator==(const HostPlayers&) const = default;
};

// What the app said in its greeting. Nothing in it is believed further than it has to be: numbers are limited where they are used.
struct AppCan {
	std::array<char, 64> name          = {};
	AppInstance          instance      = {};
	uint32_t             width         = 0; // of the picture, at most; 0: whatever the title has. With two eyes both side by side
	uint32_t             height        = 0;
	uint32_t             eyes_width    = 0;     // the same for both eyes, if it said so; 0: `width`
	uint32_t             eyes_height   = 0;
	uint32_t             rate          = 0;     // pictures in 1000 s, at most: its screen's refreshes, or fewer when its player wants that. 0: it does not say
	uint32_t             pieces        = 0;     // of the largest picture
	uint32_t             picture_bytes = 0;     // 0: it has no wish
	bool                 pyrowave      = false;
	bool                 full_colour   = false; // the same in 4:4:4: it can, and its player wants it
	bool                 sdr           = false;
	bool                 hdr           = false;
	bool                 two_eyes      = false;
	bool                 sound         = false;
	uint8_t              sound_channels = 2;    // that its device plays: 2, 6 or 8
	bool                 head          = false;
	bool                 eyes          = false; // it follows them
	bool                 fine          = false; // it unpacks more than 8 bits a colour of an SDR picture and can show them
	bool                 due_times     = false; // it can use the time at which a picture is due
	bool                 recentres     = false; // it moves the seat to the player's head when the host asks for it (HostPads::Recentre)
	bool                 apart         = false; // it can hang the emulator's performance figures at a hand or a sleeve (OverlayPicture::apart)
	bool                 chooses_tv    = false; // its player can say what the TV shows meanwhile, and it takes that from the host. Only with `head`, as the next two
	TvShows              tv            = TvShows::NotSaid; // what he has just chosen: in one greeting, and not in the next
	RoomSize             room          = {};
	uint8_t              pads          = 0;     // so many at once
	uint8_t              player        = 1;     // that its player has chosen to be: 1 or 2; 0: he only watches
	uint32_t             choice        = 0;     // another number each time that he has chosen that; 0: he has not, or the app does not say it
	uint32_t             ceiling_kbit  = 0;     // for the pictures; 0: none
	SdrLook              look          = {};
	std::optional<ScreenLight> light   = {}; // of its screen, if that shows HDR and says it

	bool operator==(const AppCan&) const = default;
};
size_t WriteAppGreeting(const AppCan& can, std::span<uint8_t> out);
// `players`: those that this host has; another one counts as 1.
bool   ReadAppGreeting(std::span<const uint8_t> message, const HostPlayers& players, AppCan& can);
// Whether it is one at all. The app says it again when its screen has become another or its player wants something else: then only colours, full colour, rate, ceiling, look, light, player, fine, choice, sound channels, due times, TV picture and room count.
bool   IsGreeting(std::span<const uint8_t> message);

// What the title gives. The host may change it at any time (HostSession::Offer), but for the sound.
struct HostOffer {
	uint32_t width         = 0; // of the picture for a screen; 0: there is none
	uint32_t height        = 0;
	uint32_t eyes_width    = 0; // of both eyes side by side; 0: the title is not in VR
	uint32_t eyes_height   = 0;
	Colour   colour        = Colour::Sdr709; // may change with the title. An app that cannot show it gets Sdr709, and the emulator has to be able to make that
	bool     title_hdr     = false;          // the title's own picture is, also when the emulator gives only SDR of it
	bool     full_colour   = false;          // the emulator can make flat pictures in 4:4:4 now. Both eyes go out in 4:2:0
	std::optional<ScreenLight> title_light = {}; // what it was told of the screen last
	uint32_t rate          = 60000;          // pictures in 1000 s
	uint32_t picture_bytes = 0;              // of one coded picture at its full size; 0: as many as its colour needs, UsualBytes. In full colour the same half more
	std::optional<SoundFormat> sound = SoundFormat {.frames = 120}; // the pieces that go out: 2.5 ms

	bool operator==(const HostOffer&) const = default;
};

// One bit a pixel, and a quarter more in HDR: with that PQ loses no more that can be seen (dE ITP, ITU-R BT.2124) than SDR does with one. It is the bright
// daylight that needs it; in the dark PQ would do with less.
uint64_t UsualBytes(Colour colour, uint64_t width, uint64_t height);
// In full colour half as much again. With that, brightness comes out no worse than in 4:2:0 in any of the pictures of tests/full-colour.cpp, and colour better in all; with a
// quarter more, thin lines and red on blue lose brightness, by up to 1.4 dB.
constexpr uint64_t FullColourBytes(uint64_t bytes) {
	return bytes + bytes / 2;
}
// And no less than a quarter more: under that 4:2:0 looks better.
constexpr uint64_t LeastFullColourBytes(uint64_t bytes) {
	return bytes + bytes / 4;
}

// Why an app gets 4:2:0. The first that is true.
enum class HalfColour : uint8_t {
	No,      // it gets 4:4:4
	Wanted,  // it does not want anything else
	Host,    // the emulator cannot make 4:4:4 now (HostOffer::full_colour)
	Eyes,    // both eyes always go out so
	Size,    // more than MOST_FULL_COLOUR_PIXELS
	Room,    // the app has no room for such large pictures
	Bitrate, // the ceiling that the player has set, or the bytes that the app wants for a picture at most, are too low for it
	Trying,  // it is being found out whether the network carries it
	Network  // it does not. It is tried again after a while
};

// Of a pixel in thousandths of a bit: with less, PyroWave has nothing left for the colour, and all that has an edge gets a halo.
inline constexpr uint64_t LEAST_MILLIBITS = 100;

// The bytes of coded pictures that the app's ceiling leaves in a second; 0: it has none.
uint64_t CeilingBytes(const AppCan& can);

// The best that both can do: the title's picture, made smaller in its own shape when the app's screen is, and never larger. False: they have no
// codec, colour or kind of picture in common. A ceiling of the app's makes each picture smaller in bytes. Where they would fall under LEAST_MILLIBITS so, there are fewer
// pictures instead, every second one, or third: `rate` says it. Full colour only when all that is known here leaves it LeastFullColourBytes; `half` gets the reason if not. Whether the network
// carries it is not looked at (fullColour.h).
// `pace`: so many pictures does the title really make in 1000 s; 0: not known. A ceiling is one for a second, so with clearly fewer than were agreed on each may have more, up to what it asks for
// without a ceiling. Nothing else goes by it: a title may be quick again at any time, and colour and rate are not to change with that.
bool Settle(const HostOffer& offer, const AppCan& can, uint32_t session, Agreement& agreement, HalfColour* half = nullptr, uint32_t pace = 0);
// The pace to settle with, from the one before and what the title made in the last second. It is a little under that, so that each picture's own limit (HostPictures) has the last word, and stays while the
// title only wavers.
uint32_t NextPace(uint32_t pace, uint32_t makes);

size_t      WriteHostGreeting(std::span<const char> name, const HostPlayers& players, std::span<uint8_t> out);
HostPlayers ReadHostPlayers(std::span<const uint8_t> greeting);

// `local`: this end of the connection. The other end needs only the port, since the address that the connection goes to is one that works.
size_t WriteWay(const Address& local, uint16_t port, uint32_t session, std::span<uint8_t> out);
// False: not such a message, or another session.
bool ReadWay(std::span<const uint8_t> message, uint32_t session, uint16_t& port);

AppInstance NewInstance();

} // namespace KytyLink

#endif // KYTYLINK_SESSION_MEETING_H_
