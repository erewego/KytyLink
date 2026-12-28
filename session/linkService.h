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
		ArtCoding            coding = ArtCoding::Png;
		uint32_t             width  = 0;
		uint32_t             height = 0;
		uint64_t             stamp  = 0; // as in TitleFacts::art, of the picture that this is a copy of
		std::vector<uint8_t> bytes  = {}; // MOST_ART_BYTES at most
	};
	// The title's own picture made small, never larger. `title_runs`: only what is kept already; else ArtLater.
	virtual ArtLack Art(const TitleId& title, ArtKind kind, ArtSize size, bool jpeg, bool title_runs, ArtCopy& copy) = 0;

	// Does what the player would do at the system, and returns as soon as that is done: the title attaches when it is there. Accepted, NoFiles, NoScreen or Failed; NotYet
	// when a title runs of which the service does not know, because it does not take part.
	virtual RunAnswer Start(const TitleId& title, PlayOn on, LibraryText& text) = 0;

	struct Ended {
		RunEnd      why  = RunEnd::Unknown;
		LibraryText text = {};
	};
	// Of one that was started and has not attached yet, or whose connection to the service has just ended without a word. None: it still goes on, or is not known yet; it is asked again.
	virtual std::optional<Ended> HasEnded(const TitleId& title) = 0;
	// Without asking the title: first in a way that it can still hear, then for good. `process`: a descriptor of it (pidfd), so that nobody else is hit; -1: it has none.
	virtual void EndFromOutside(const TitleId& title, int process) = 0;

	// Any thread. Whether this device may start and close titles; LinkService::RightsChanged says that it is another now.
	virtual bool MayStart(const PublicKey& device) = 0;

	// A line for the log. Any thread; no more than a few in a second, whatever is done over the network.
	virtual void Log(const char* line) = 0;
};

struct ServiceSettings {
	std::array<Address, 2> doors   = {};      // as HostSettings::doors
	HostPairing*           pairing = nullptr; // begun, and it stays longer. Its files belong to this process (docs/SERVICE.md, "Who has the door")
	SessionSecret          secret  = {};      // for tests: who knows it comes in too. It may start and close
	TitlesHere*            titles  = nullptr; // stays longer
	std::filesystem::path  socket  = {};      // where titles attach (session/titleAtService.h); in a folder that only this user can open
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
// Threads: one at the door, one for each app (MOST_APPS), one for the titles that attach, one that calls TitlesHere. With nobody there the first and the third sleep, and the
// others are not there.
class LinkService {
public:
	static constexpr uint32_t MOST_APPS       = 8;  // one more: the one that has said nothing for longest goes, but none that sees the title
	static constexpr uint32_t MOST_OF_ONE     = 2;  // device
	static constexpr uint32_t MOST_ART_ASKS   = 16; // that wait, of one app; one more is answered with ArtLater
	static constexpr uint64_t STARTS_US       = 120000000; // so long may a title take to attach: Steam may have to end first
	static constexpr uint64_t CLOSES_US       = 10000000;  // so long may it take to close, then it is NoAnswer
	static constexpr uint64_t START_AGAIN_US  = 3000000;   // no sooner after a title has ended or a start has failed

	LinkService();
	~LinkService(); // as End(false)
	LinkService(const LinkService&)            = delete;
	LinkService& operator=(const LinkService&) = delete;

	// False: a door cannot be opened (a title that listens itself still has it: it lets go within some seconds after `socket` is there, so try again), or the socket cannot be made.
	bool Begin(const ServiceSettings& settings, Error& error);
	// This machine has other addresses now. Those who are connected stay.
	bool Listen(const std::array<Address, 2>& doors, Error& error);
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
