#ifndef KYTYLINK_APP_LIBRARY_H_
#define KYTYLINK_APP_LIBRARY_H_

#include "app/ui/data.h"
#include "protocol/library.h"
#include "transport/address.h"
#include "transport/handshake.h"
#include "transport/keys.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace KytyLink {

enum class ServiceIs : uint8_t {
	NotKnown, // nobody has answered yet
	There,
	Missing // a title is there without one. It is seen by Session alone, and nobody can start or close anything
};

struct LibraryStatus {
	ServiceIs             service = ServiceIs::NotKnown;
	LinkStep              link    = LinkStep::None;
	Problem               problem = Problem::None; // as SessionStatus
	std::array<char, 128> note    = {};
	SystemNow             now     = {}; // the last one that came. After the connection was lost it stays until the next one: the pages must not jump
	uint32_t              titles  = 0;  // another number when Titles() is another; 0: they have not come yet
	std::optional<RunReply> reply = {}; // to the last Start or CloseTitle; none: it has not come yet
};

// The connection to the library of one system: it stays from the player's choosing the system to his leaving it, while titles come and go. A title is seen over Session, to the same address and by the
// same keys; whoever has both (PagesData) connects that one when SystemNow::takes_app says so. docs/SERVICE.md has the rules.
//
// One thread, which is there only while something is or is being connected, and one that unpacks pictures.
//
// In a test: MadeUpLibrary (tests/made-up-parts.h) is in the state that the test sets.
class TitleLibrary {
public:
	virtual ~TitleLibrary() = default;

	// The window's thread, and no other. None of these waits.

	// `kept`: the app's folder for pictures; empty: none are kept. This system's part of it is called by the mark of its lasting key (MarkOf(by.host)), which stays when its address changes and is a
	// name for a folder everywhere; SystemInfo::id is neither. By a secret there is no such key, and nothing is kept. Lost without a word it is looked for again: every two seconds for half a
	// minute, and then, with `Stay`, every ten. Once there was a service, one that is Missing counts as not there yet: a title has the door meanwhile. `again`: as Session::Connect.
	virtual void Connect(const Address& to, const Introduction& by, const std::filesystem::path& kept, bool again = false) = 0;
	virtual void Disconnect()                                                                                              = 0;
	virtual void Stay(bool while_a_title_is_seen)                                                                          = 0;

	virtual const LibraryStatus&           Status() = 0; // as of now; the reference stays good until the next call
	virtual const std::vector<TitleFacts>& Titles() = 0; // in the host's order; as of the last Status()

	// False: there is no connection. What comes of it is in Status().
	virtual bool Start(const TitleId& title, PlayOn on, uint32_t ends) = 0;
	virtual bool CloseTitle(uint32_t run, bool outside)                = 0;

	// As AppData::Picture: false: not there yet, or there is none; asked again in the next frame. It looks into the folder first, by the stamp in TitleFacts, and asks the system only for
	// what is not there. The title in focus goes before all others.
	virtual bool Picture(const TitleId& title, ArtKind kind, int width, int height, TitlePicture& picture) = 0;
	virtual bool Lacks(const TitleId& title, ArtKind kind, int width, int height)                          = 0; // as AppData::Lacks
	// A system was unpaired: what was kept of it goes. SystemList::WayTo has its key, before SystemList::Unpair.
	virtual void Forget(const std::filesystem::path& kept, const PublicKey& system) = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_LIBRARY_H_
