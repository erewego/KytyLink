#ifndef KYTYLINK_PROTOCOL_LIBRARY_H_
#define KYTYLINK_PROTOCOL_LIBRARY_H_

#include "protocol/control.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// The library: which titles a system has, their pictures, starting and closing them. It has a connection of its own, which stays while titles come and go, and
// for which something has to be there that is always there: the service (docs/SERVICE.md). A title is seen over another connection, the one that begins with a Greeting.
//
//   app   Enter                          its first message. A host without a service says Close to it
//   host  Now, Library, a Title for each
//   app   ArtAsk, Start, CloseTitle      whenever it likes
//   host  Art and ArtPieces, Answer      to those; Now at each change, Library and all Titles when others are there, one Title when only that changed
//
// Each writes a whole message, or gives 0: something in it cannot be, or it does not fit. Reading refuses the same, and leaves an empty one. A number that is not known here,
// from a later build, becomes what is said at each.
namespace KytyLink {

inline constexpr size_t   MOST_TITLES    = 1000;
inline constexpr size_t   MOST_ART_BYTES = size_t {8} << 20u; // of one picture as it is sent
inline constexpr uint32_t MOST_ART_SIDE  = 1920;
inline constexpr size_t   ART_PIECE_BYTES = 4064;
inline constexpr size_t   ART_KINDS       = 4;

// 1 to 32 letters of ASCII, digits, - and _, then zeros. So it can be a file's name at either end, and never a path or an option of a program.
using TitleId = std::array<char, 33>;
bool IsTitleId(const TitleId& id);

using LibraryText = std::array<char, 128>; // UTF-8 up to a zero

struct Enter {
	std::array<uint8_t, 16> instance = {}; // as in the Greeting: the same one again takes the place of its connection before

	bool operator==(const Enter&) const = default;
};

// So many Titles with this list's number follow. When all are there they take the place of the list before; until then that one counts.
struct LibraryHead {
	uint32_t list   = 0; // from 1
	uint32_t titles = 0;

	bool operator==(const LibraryHead&) const = default;
};

enum class TitleFiles : uint8_t {
	Here = 0, // also one that is not known: whether it can be started the host says when it is asked
	Away = 1  // its drive is not there, for instance: it is on the list and cannot be started now
};

// With the number of a list that is whole: this one has changed, or is new.
struct TitleFacts {
	uint32_t    list          = 0;
	TitleId     id            = {};
	LibraryText name          = {}; // empty: the id is all there is
	uint64_t    last_played_s = 0;  // seconds since 1970; 0: never, or not known
	bool        vr            = false; // it can be played in a headset
	TitleFiles  files         = TitleFiles::Here;
	bool        screen        = false; // it is no title but the whole screen of the system, with whatever is started there. It gives way to a title that takes part (docs/SERVICE.md, "The system's own screen")
	std::array<uint64_t, ART_KINDS> art = {}; // of each picture, ArtKind less 1, a number that is another one when the picture is; 0: it has none. So an app knows
	                                          // without asking whether what it has kept is still right

	bool operator==(const TitleFacts&) const = default;
};

enum class RunStep : uint8_t {
	Nothing  = 0, // no title runs
	Starting = 1, // it was asked for, and is not there yet
	Loading  = 2, // it is there and has shown nothing yet. Also one that is not known: something goes on
	Running  = 3,
	Closing  = 4,
	NoAnswer = 5  // it was to close and has not for ten seconds, or was started and is not there after two minutes. It may still do so
};

enum class RunEnd : uint8_t {
	Unknown     = 0,
	Quit        = 1, // the player, at the system: in the title or in the emulator's menu. Only when that is known, for an app says nothing about it
	Asked       = 2, // CloseTitle
	Crashed     = 3,
	OutOfMemory = 4,
	NotStarted  = 5, // it did not get so far as to run
	Stopped     = 6  // from outside: by CloseTitle::outside, or by somebody at the system
};

// Whether an app can ask to be player 2 of the title that runs (Capability::Player).
enum class PlaceTwo : uint8_t {
	NotOffered = 0, // the emulator does not know it. Also one that is not known
	Free       = 1,
	Taken      = 2, // somebody plays there now
	InVr       = 3  // who wears the headset is player 1
};

// How the system stands, as this app sees it. All of it each time.
struct SystemNow {
	RunStep     step      = RunStep::Nothing;
	uint32_t    run       = 0;     // counts what was started. The same for as long as the title runs, also when it starts itself again; 0 with Nothing
	TitleId     title     = {};    // empty with Nothing. It need not be on the list
	LibraryText name      = {};
	bool        headset   = false; // it was started for one
	bool        takes_app = false; // a Greeting is answered now, and the title can be seen; it may still load
	bool        other_app = false; // another device sees it: a Greeting would be answered with Busy
	bool        may_start = false; // this device may start and close titles
	PlaceTwo    second    = PlaceTwo::NotOffered;
	bool        watch     = false; // an app can only watch it (Capability::Watch), but for InVr
	bool        alone     = false; // it runs at the system without taking part, and can never be seen from here. It is closed as any other

	// How the last one ended. It stays until the next one is started, so an app has to know the run for one of its own before it says anything to its player.
	struct Last {
		uint32_t    run   = 0;
		RunEnd      why   = RunEnd::Unknown;
		TitleId     title = {};
		LibraryText text  = {}; // a few words more, for the player

		bool operator==(const Last&) const = default;
	};
	std::optional<Last> last = {};

	bool operator==(const SystemNow&) const = default;
};

enum class PlayOn : uint8_t {
	AsSet     = 0, // as when it is started at the system. Also one that is not known
	OnScreen  = 1,
	InHeadset = 2
};

struct StartAsk {
	uint32_t number = 0; // the app counts its questions, from 1; the answer has it
	TitleId  title  = {};
	PlayOn   on     = PlayOn::AsSet;
	uint32_t ends   = 0; // the run that the player has agreed to end for it; 0: he saw none. When another one runs by now, nothing is done

	bool operator==(const StartAsk&) const = default;
};

struct CloseAsk {
	uint32_t number  = 0;
	uint32_t run     = 0;     // this one, and no other
	bool     outside = false; // without asking the title any more: only while the step is NoAnswer. Without it, then: it is asked once more, and has ten seconds more

	bool operator==(const CloseAsk&) const = default;
};

enum class RunAnswer : uint8_t {
	Accepted   = 1, // what comes of it is in Now
	NotAllowed = 2, // this device may not
	NotListed  = 3,
	OtherRun   = 4, // another title runs than the app thinks, or none
	NotYet     = 5, // something is just being started or closed, or was a moment ago. (Not: the one before is still being put away. The host waits for that by itself)
	NoFiles    = 6, // TitleFiles::Away
	NoScreen   = 7, // nobody is signed in at the system, so there is nothing to show it on
	Failed     = 8  // also one that is not known
};

struct RunReply {
	uint32_t    number = 0;
	RunAnswer   what   = RunAnswer::Failed;
	LibraryText text   = {}; // a few words more, for the player

	bool operator==(const RunReply&) const = default;
};

// Logo: a layer over Background and Start, whole and as large as they are, clear but for what is on it. Start: what is shown under it while the title starts.
// One that is not known is handed on: the answer to it is NoArt.
enum class ArtKind : uint8_t { Icon = 1, Background = 2, Logo = 3, Start = 4 };

// Its shape is the picture's own, and it is never made larger. Two sizes, so that a system keeps no more than two copies of each.
enum class ArtSize : uint8_t {
	Small = 1, // an icon within 256 * 256, the others within 1280 * 720
	Large = 2  // an icon within 512 * 512, the others within 1920 * 1080. Also one that is not known
};

enum class ArtCoding : uint16_t { Png = 1, Jpeg = 2 }; // one that is not known is handed on

struct ArtAsk {
	uint32_t number = 0;
	TitleId  title  = {};
	ArtKind  kind   = ArtKind::Icon;
	ArtSize  size   = ArtSize::Small;
	bool     jpeg   = false; // the app can unpack that as well as PNG

	bool operator==(const ArtAsk&) const = default;
};

enum class ArtLack : uint8_t {
	Comes    = 0,
	NoArt    = 1, // there is no such picture. Also one that is not known
	ArtLater = 2  // not now: a title runs and needs the memory, for instance. To be asked again when one has ended, else on the next connection
};

// Its bytes follow in ArtPieces, in order, with no other Art between them; other messages may be.
struct ArtHead {
	uint32_t  number = 0;
	ArtLack   lack   = ArtLack::Comes; // else all below is 0, and nothing follows
	ArtCoding coding = ArtCoding {0};
	uint32_t  width  = 0;
	uint32_t  height = 0;
	uint32_t  bytes  = 0;
	uint64_t  stamp  = 0; // as in TitleFacts::art: of the picture that comes, for it may have changed since

	bool operator==(const ArtHead&) const = default;
};

struct ArtPiece {
	uint32_t                 number = 0;
	uint32_t                 offset = 0;
	std::span<const uint8_t> bytes  = {}; // inside the message, 1 to ART_PIECE_BYTES
};

size_t WriteEnter(const Enter& enter, std::span<uint8_t> out);
bool   ReadEnter(std::span<const uint8_t> message, Enter& enter);
size_t WriteLibraryHead(const LibraryHead& head, std::span<uint8_t> out);
bool   ReadLibraryHead(std::span<const uint8_t> message, LibraryHead& head);
size_t WriteTitleFacts(const TitleFacts& facts, std::span<uint8_t> out);
bool   ReadTitleFacts(std::span<const uint8_t> message, TitleFacts& facts);
size_t WriteSystemNow(const SystemNow& now, std::span<uint8_t> out);
bool   ReadSystemNow(std::span<const uint8_t> message, SystemNow& now);
size_t WriteStartAsk(const StartAsk& ask, std::span<uint8_t> out);
bool   ReadStartAsk(std::span<const uint8_t> message, StartAsk& ask);
size_t WriteCloseAsk(const CloseAsk& ask, std::span<uint8_t> out);
bool   ReadCloseAsk(std::span<const uint8_t> message, CloseAsk& ask);
size_t WriteRunReply(const RunReply& reply, std::span<uint8_t> out);
bool   ReadRunReply(std::span<const uint8_t> message, RunReply& reply);
size_t WriteArtAsk(const ArtAsk& ask, std::span<uint8_t> out);
bool   ReadArtAsk(std::span<const uint8_t> message, ArtAsk& ask);
size_t WriteArtHead(const ArtHead& head, std::span<uint8_t> out);
bool   ReadArtHead(std::span<const uint8_t> message, ArtHead& head);
size_t WriteArtPiece(const ArtPiece& piece, std::span<uint8_t> out);
bool   ReadArtPiece(std::span<const uint8_t> message, ArtPiece& piece);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_LIBRARY_H_
