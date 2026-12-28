#ifndef KYTYLINK_SESSION_SYSTEMLIST_H_
#define KYTYLINK_SESSION_SYSTEMLIST_H_

#include "app/ui/data.h"
#include "session/appPairing.h"
#include "session/finder.h"
#include "session/knownSystems.h"
#include "transport/address.h"
#include "transport/error.h"
#include "transport/handshake.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace KytyLink {

// All hosts as the app's pages want them (app/ui/data.h): those that it is paired with, those that are found, and those whose address was typed. Any app
// can stand on this, whatever it draws with. The window's thread, and no other; nothing here waits for the network.
//
// A system keeps its id for as long as the program runs: the mark of its key, or, when it was typed before anything was known of it, its address.
class SystemList {
public:
	explicit SystemList(const char* device_name): m_pairing(device_name) {} // UTF-8, for the host's screen and list

	// `folder`: the app's own, where only this user can read; it has to be there. `finding`: null for none, and then every known system counts as there.
	bool Begin(const std::filesystem::path& folder, const FinderSettings* finding, Error& error);
	void End();

	// Before each frame of the pages: fills in systems, searching, pairing, wrong_codes, locked_s, and looks at link and system. A problem of pairing comes back, once.
	struct Trouble {
		Problem     problem = Problem::None;
		std::string note;
	};
	Trouble Follow(AppState& state);

	// The system there, by its id.
	std::string FindAt(const Address& at);
	void        AskForCode(const std::string& system);
	void        SendCode(const std::string& code) { m_pairing.Send(code); }
	void        StopPairing();
	// This device does not know it any more. The system is told, if it is there, and takes this device off its list as well.
	void Unpair(const std::string& system);
	void AskNow() { m_finder.AskNow(); }
	// While the app is put away nobody is looked for. Pairing goes on: whoever wears a headset may have to take it off to see the code.
	void Rest(bool rests) { m_finder.Rest(rests); }

	// Where it is, and how to get in. False: there is no such system, or it is not paired.
	bool WayTo(const std::string& system, Address& at, Introduction& by) const;
	// The connection to it stands: the next time it is looked for there first.
	void Worked(const std::string& system, const Address& at);
	// It did not let this device in there, or said that the two are not paired any more: Problem::OtherKey and Unpaired. Its pairing stays, for anybody could
	// be there in its place, and it counts as SystemInfo::unpaired_there until it is paired again, has let this device in, or is found somewhere else. What
	// comes back is what to tell the player: OtherKey only if there is another system there now.
	Problem Refused(const std::string& system, const Address& at, Problem problem);

private:
	static constexpr size_t MOST_TYPED = 16;

	struct Typed { // or paired in this run
		std::string              id;
		Address                  at;
		std::string              name;
		std::optional<PublicKey> key;
		bool                     found = false; // since then. If it never was, the network may not pass on such questions, and it counts as there
	};

	struct Marked { // of m_known
		PublicKey key;
		HostMark  mark = {};
	};

	[[nodiscard]] std::string      IdOf(const Marked& system) const;
	[[nodiscard]] const Marked*    FindKnown(const std::string& id) const;
	[[nodiscard]] const FoundHost* FindFound(std::string_view mark) const;
	[[nodiscard]] Address          PlaceOf(const std::string& id) const;
	Typed*                         FindTyped(const std::string& id);
	void                           KnowThem();

	AppPairing             m_pairing;
	Finder                 m_finder;
	KnownSystems           m_known;
	std::vector<Marked>    m_marks;
	std::vector<Typed>     m_typed;
	std::vector<FoundHost> m_found; // as of the last Follow
	std::string            m_pairs; // the system whose code is asked for
	bool                   m_broken = false; // that has ended with a problem
	bool                   m_finds  = false;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_SYSTEMLIST_H_
