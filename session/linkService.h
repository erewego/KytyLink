#ifndef KYTYLINK_SESSION_LINKSERVICE_H_
#define KYTYLINK_SESSION_LINKSERVICE_H_

#include "protocol/library.h"
#include "transport/address.h"
#include "transport/error.h"
#include "transport/keys.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace KytyLink {

class HostPairing;

// What an emulator has to supply for the service: which titles there are, their pictures, and how one is started and ended.
//
// All of it is called by one thread of the service's, one call after the other, but for MayStart. That thread does nothing else, so a call may take its time; the apps are
// answered meanwhile. Nothing in here comes from the network but a title's id, and that is always one that Titles has given.
class TitlesHere {
public:
	virtual ~TitlesHere() = default;

	// Another number when the list is another one. Asked once a second while an app is there: it should not cost more than a look at a file.
	virtual uint64_t Revision() = 0;
	// All of them, MOST_TITLES at most; `list` of each is the service's to fill in. False: they are not known now, and the list before stays.
	virtual bool Titles(std::vector<TitleFacts>& titles) = 0;

	struct ArtCopy {
		ArtCoding             coding = ArtCoding::Png;
		uint32_t              width  = 0;
		uint32_t              height = 0;
		uint64_t              stamp  = 0;  // as in TitleFacts::art, of the picture that this is a copy of
		std::filesystem::path file   = {}; // the copy on the disk, MOST_ART_BYTES at most. The service opens it before the next call, and sends it from there: so no app costs the memory of
		                                   // a picture. It is whole when it has this name, and may be deleted at any time after that
	};
	// The title's own picture made small, never larger. `title_runs`: only what is kept already; else ArtLater, as when the copy cannot be written. One that is too large to be unpacked
	// (docs/SERVICE.md, "Bounds") is NoArt.
	virtual ArtLack Art(const TitleId& title, ArtKind kind, ArtSize size, bool jpeg, bool title_runs, ArtCopy& copy) = 0;

	// Does what the player would do at the system, and returns as soon as that is done: the title attaches when it is there. Accepted, NoFiles, NoScreen or Failed, which is also the
	// answer when a title runs that does not take part and that Alone has not named. NotYet: the one before has ended and is still being put away; nothing was done, and it is asked again each second for CLEARS_US.
	// That is so as well in the moment after a title has said that it ends, when its program is still there: a start in the place of another title comes right behind that word. `before` is
	// that title, or empty when none has ended in the last CLEARS_US: if it is the one that still runs, that is NotYet and not Failed.
	// What it starts may not belong to the service's own unit, whose bounds are not made for it.
	virtual RunAnswer Start(const TitleId& title, PlayOn on, const TitleId& before, LibraryText& text) = 0;

	struct Ended {
		RunEnd      why  = RunEnd::Unknown;
		LibraryText text = {};
	};
	struct Begun {
		TitleId     title = {};
		LibraryText name  = {};
	};
	// A title that somebody has started at the system itself, as soon as that is known, and that has not attached yet. Asked some times in a second, but only while the system's own screen is seen
	// (TitleFacts::screen): that has to be gone before the title is there, for its pads would be further players. An emulator without such a screen leaves it as it is.
	virtual std::optional<Begun> Begins() { return std::nullopt; }
	// A title that runs at the system without taking part, whoever has started it: it never attaches. For as long as it runs. Asked once a second, but only while an app looks at the library and
	// nothing else is known to run, or for a title that was started and has not come. The apps are told of it (SystemNow::alone), and may close it: by EndFromOutside, for it hears nothing itself.
	virtual std::optional<Begun> Alone() { return std::nullopt; }

	// Of one that was started and has not attached, or that Alone has named, for as long as that is so, or whose connection to the service has just ended without a word. None: it still goes on, or is not known yet; it
	// is asked again. Not for ever: when nothing of the title is there STARTS_US after its start, or after EndFromOutside, it has ended.
	virtual std::optional<Ended> HasEnded(const TitleId& title) = 0;
	// Without asking the title: first in a way that it can still hear, then for good. `process`: a descriptor of it (pidfd), so that nobody else is hit; -1: it has none, for the title was
	// started and has never attached.
	virtual void EndFromOutside(const TitleId& title, int process) = 0;

	// Any thread. Whether this device may start and close titles, and see the system's own screen, where it could do that as well; LinkService::RightsChanged says that it is another now.
	virtual bool MayStart(const PublicKey& device) = 0;

	// A line for the log. Any thread; no more than a few in a second, whatever is done over the network.
	virtual void Log(const char* line) = 0;
};

// How long what may take (LinkService says it where it has the names). Others are for tests only.
struct ServiceTimes {
	uint64_t settles_us     = 3000000;
	uint64_t takes_us       = 1000000;
	uint64_t clears_us      = 90000000;
	uint64_t starts_us      = 120000000;
	uint64_t closes_us      = 10000000;
	uint64_t ends_us        = 5000000;
	uint64_t start_again_us = 3000000;
};

struct ServiceSettings {
	SessionSecret         secret = {};      // for tests: who knows it comes in too. It may start and close
	TitlesHere*           titles = nullptr; // stays longer
	std::filesystem::path socket = {};      // where titles attach (session/titleAtService.h); in a folder that only this user can open
	ServiceTimes          times  = {};
};

struct ServiceStatus {
	uint32_t                 apps      = 0; // that have a connection to the library
	uint32_t                 refused   = 0; // as HostStatus::refused
	SystemNow                now       = {}; // without what is each app's own
	std::array<uint16_t, 2>  ports     = {};
	bool                     listens   = false;
};

// The service: has the door while no title and while any title runs, shows the library, has titles started and closed, and gives an app that wants to see the title to it. It sees no
// picture and no sound of a title's.
//
// Threads: one at the door, one for each app (MOST_APPS), one for the titles that attach, one that calls TitlesHere. With nobody there the last two sleep, the one at the door looks up
// some times in a second, and the others are not there. Linux only: elsewhere Begin fails and says so.
class LinkService {
public:
	static constexpr uint32_t MOST_APPS       = 8;  // one more: the one that has said nothing for longest goes, but none that sees the title
	static constexpr uint32_t MOST_OF_ONE     = 2;  // device
	static constexpr uint32_t MOST_ART_ASKS   = 16; // that wait, of one app; one more is answered with ArtLater
	static constexpr uint64_t SETTLES_US      = ServiceTimes {}.settles_us;   // so long after Begin it says to nobody that nothing runs: a title that does looks for it every two seconds
	static constexpr uint64_t TAKES_US        = ServiceTimes {}.takes_us;   // so long may a title take to say Taken
	static constexpr uint64_t CLEARS_US       = ServiceTimes {}.clears_us;  // so long may TitlesHere::Start say NotYet, then it is NotStarted
	static constexpr uint64_t STARTS_US       = ServiceTimes {}.starts_us; // and so long may a title take to attach: Steam may have to end first. Then it is NoAnswer
	static constexpr uint64_t CLOSES_US       = ServiceTimes {}.closes_us;  // so long may it take to close, then it is NoAnswer
	static constexpr uint64_t ENDS_US         = ServiceTimes {}.ends_us; // so long is asked how a title has ended that did not say it; then it has crashed
	static constexpr uint64_t START_AGAIN_US  = ServiceTimes {}.start_again_us; // no sooner after a title has ended or a start has failed

	LinkService();
	~LinkService(); // as End(false)
	LinkService(const LinkService&)            = delete;
	LinkService& operator=(const LinkService&) = delete;

	// Takes the lock beside `socket` (`service.lock`), then makes the socket: titles attach from now on, and one that has the door itself lets go of it. False: another service is there, or the
	// socket cannot be made. Try again each second.
	bool Begin(const ServiceSettings& settings, Error& error);
	// Then opens the doors (as HostSettings::doors), and tells the title. `pairing`: begun, and it stays longer than this. Its files have to belong to this process, which they do only after a
	// title has let go of them (docs/SERVICE.md, "Who has the door"); null: only `secret` lets in. False: try again each second. Again when this machine has other addresses: those who are
	// connected stay, and `pairing` is the same.
	bool Listen(const std::array<Address, 2>& doors, HostPairing* pairing, Error& error);
	// `off`: KytyLink was switched off: the title sends its app away, too. Else it goes on, and waits for the service to be back.
	void End(bool off);

	void RightsChanged(); // any thread
	[[nodiscard]] ServiceStatus Status(); // any thread

private:
	struct Inside;
	std::unique_ptr<Inside> m_inside;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_LINKSERVICE_H_
