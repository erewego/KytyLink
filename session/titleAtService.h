#ifndef KYTYLINK_SESSION_TITLEATSERVICE_H_
#define KYTYLINK_SESSION_TITLEATSERVICE_H_

#include "protocol/local.h"
#include "transport/controlWay.h"
#include "transport/error.h"
#include "transport/handOver.h"
#include "transport/keys.h"

#include <cstdint>
#include <filesystem>
#include <memory>

namespace KytyLink {

struct AtServiceSettings {
	std::filesystem::path socket = {}; // ServiceSettings::socket
	Attach                attach = {}; // `handed` is filled in here
	// Called by this object's own thread. It has to return soon, and may not call Begin or End.
	void (*tell)(void* context) = nullptr; // Now(), HasDoor() or Asked() is another
	void* tell_context          = nullptr;
	uint64_t waits_us           = 10000000; // State::Waits: a test does not wait for that long
};

// The running title's end of the service: says that it is there and what goes on, and gets the apps that want to see it. HostSession takes them from here (HostSettings::service, which
// comes with this class) as it takes them from its own doors otherwise.
//
// One thread. It looks for the service every two seconds for as long as there is none, also after it was switched off, which costs one call of the system each time.
//
// What the emulator has to do when Now() is another, for a HostSession that has begun with this:
//   Alone      take the pairing's lock, begin a HostPairing, and open the door with it (HostSession::Listen)
//   Attached   HostSession::Listen without any door; then the HostPairing goes, and the lock
//   Waits, Off nothing. HostSession sends the app away by itself after Off
// The app that sees the title stays connected through all of it but Off.
class TitleAtService {
public:
	enum class State : uint8_t {
		Alone,   // there is no service: the title has its own door, pairs and is found, as if there was no such thing
		Attached, // the service has the door, or tries for it. The title must have none, not be found, and leave the files of the pairing alone
		Waits,   // it is gone without a word, or said that it is back in a moment. As Attached, for ten seconds (AtServiceSettings::waits_us), then Alone
		Off      // it said that KytyLink was switched off: the app goes, and nobody comes in any more
	};

	TitleAtService();
	~TitleAtService(); // as End, without a word
	TitleAtService(const TitleAtService&)            = delete;
	TitleAtService& operator=(const TitleAtService&) = delete;

	// Looks once before it returns, so that a title with a service there never opens a door.
	bool Begin(const AtServiceSettings& settings, Error& error);
	void End(const Ending& how);

	// Any thread.
	[[nodiscard]] State Now() const;
	// Attached, and the service has the door (Welcome::door). False: no app can come, and the title's menu says so.
	[[nodiscard]] bool HasDoor() const;
	// The title is to end, as if the player had chosen that in the emulator's menu. True once for each time that it is said. `who`: for the screen.
	bool Asked(LibraryText& who);
	void Say(const TitleNow& now); // at each change; `app` and `device` are HostSession's to fill in (Sees)

	// HostSession's. Whether an app sees the title, and which device it is; null: it came in by a secret.
	void Sees(bool app, const PublicKey* device);
	// The next app, until then. `way` is connected, and its greeting is in `caller`. This is where the service hears Taken, and not when the packet has come: from a session that
	// hangs it is not to hear it.
	bool Next(uint64_t until_us, ControlWay& way, HandOver::Caller& caller);
	// The service has taken this device off the list since it came.
	[[nodiscard]] bool IsDropped(const PublicKey& device) const;
	// It said that it is not paired any more.
	void Left(const PublicKey& device);

private:
	struct Inside;
	std::unique_ptr<Inside> m_inside;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_TITLEATSERVICE_H_
