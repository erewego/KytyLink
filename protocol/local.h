#ifndef KYTYLINK_PROTOCOL_LOCAL_H_
#define KYTYLINK_PROTOCOL_LOCAL_H_

#include "protocol/control.h"
#include "protocol/library.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// What the service and a running title say to each other, on one machine and as one user (docs/SERVICE.md). Not over the network: neither end of it takes these numbers.
//
//   title    Attach                            it is there
//   service  Welcome, and from then on the title has no door of its own. Once more when the service gets the door or loses it
//   title    TitleNow, at each change          loading, running, closing; whether an app can see it, and which one does
//   service  Handed, with the connection       an app that wants to see it (transport/handOver.h, which has that message to itself, for there are keys in it)
//   title    Taken                             it has it. Else the service ends that connection
//   service  EndTitle, Drop                    the title is to end; a device is not paired any more
//   title    Left                              a device has said that it is not paired any more
//   title    Ending, the last                  how it ends. Without it the service asks how the program ended
//   service  Leaving, the last                 without it the title takes the service for gone, and for coming back
//
// They are read and written as those of the connection, a packet each, and what is not known is skipped: a title that runs is often of an older build than the service, or the
// other way round.
namespace KytyLink {

enum class LocalKind : uint16_t { Attach = 256, Welcome = 257, TitleNow = 258, Handed = 259, EndTitle = 260, Drop = 261, Left = 262, Ending = 263, Leaving = 264, Taken = 265 };

using LocalKey = std::array<uint8_t, 32>; // a device's, as PublicKey

struct Attach {
	uint16_t    handed = 0;     // the newest layout of Handed that it can read (HandOver::LAYOUT). The service writes that one or an older one; if it can do neither, no app sees the title
	TitleId     title  = {};
	LibraryText name   = {};
	bool        goes_on = false; // it was there a moment ago, and starts again or goes on with its next program: the run stays the same
	bool        yields  = false; // it is the system's own screen (TitleFacts::screen) and no title: it is asked to go as soon as a title comes

	bool operator==(const Attach&) const = default;
};

struct Welcome {
	uint32_t run  = 0;     // SystemNow::run
	bool     door = false; // the service has the door now. Else no app can come, and the title's menu says so

	bool operator==(const Welcome&) const = default;
};

struct TitleNow {
	RunStep                 step      = RunStep::Loading; // or Running or Closing
	bool                    takes_app = false;
	bool                    headset   = false;
	bool                    app       = false; // one sees it
	std::optional<LocalKey> device    = {};    // which: then `app` is true as well. Not there: it came in by a secret
	PlaceTwo                second    = PlaceTwo::NotOffered;
	bool                    watch     = false; // as in SystemNow

	bool operator==(const TitleNow&) const = default;
};

struct EndTitle {
	LibraryText who = {}; // the device's name, for the screen of the system

	bool operator==(const EndTitle&) const = default;
};

// Drop and Left
struct LocalDevice {
	LocalKey key = {};

	bool operator==(const LocalDevice&) const = default;
};

struct Ending {
	RunEnd      why     = RunEnd::Unknown;
	bool        goes_on = false; // it is back in a moment (Attach::goes_on)
	LibraryText text    = {};

	bool operator==(const Ending&) const = default;
};

struct Leaving {
	bool off = false; // KytyLink was switched off: the title sends its app away and lets nobody in any more. Else the service is back in a moment

	bool operator==(const Leaving&) const = default;
};

struct Taken {
	uint32_t number = 0; // HandOver::Caller::number

	bool operator==(const Taken&) const = default;
};

// False: not one of these. A `kind` that is not in LocalKind is one of a later build.
bool ReadLocalKind(std::span<const uint8_t> packet, LocalKind& kind);

size_t WriteAttach(const Attach& attach, std::span<uint8_t> out);
bool   ReadAttach(std::span<const uint8_t> packet, Attach& attach);
size_t WriteWelcome(const Welcome& welcome, std::span<uint8_t> out);
bool   ReadWelcome(std::span<const uint8_t> packet, Welcome& welcome);
size_t WriteTitleNow(const TitleNow& now, std::span<uint8_t> out);
bool   ReadTitleNow(std::span<const uint8_t> packet, TitleNow& now);
size_t WriteEndTitle(const EndTitle& end, std::span<uint8_t> out);
bool   ReadEndTitle(std::span<const uint8_t> packet, EndTitle& end);
size_t WriteLocalDevice(LocalKind drop_or_left, const LocalDevice& device, std::span<uint8_t> out);
bool   ReadLocalDevice(std::span<const uint8_t> packet, LocalKind drop_or_left, LocalDevice& device);
size_t WriteEnding(const Ending& ending, std::span<uint8_t> out);
bool   ReadEnding(std::span<const uint8_t> packet, Ending& ending);
size_t WriteLeaving(const Leaving& leaving, std::span<uint8_t> out);
bool   ReadLeaving(std::span<const uint8_t> packet, Leaving& leaving);
size_t WriteTaken(const Taken& taken, std::span<uint8_t> out);
bool   ReadTaken(std::span<const uint8_t> packet, Taken& taken);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_LOCAL_H_
