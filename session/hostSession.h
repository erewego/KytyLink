#ifndef KYTYLINK_SESSION_HOSTSESSION_H_
#define KYTYLINK_SESSION_HOSTSESSION_H_

#include "protocol/control.h"
#include "session/hostOverlay.h"
#include "session/hostPads.h"
#include "session/hostPictures.h"
#include "session/meeting.h"
#include "transport/address.h"
#include "transport/error.h"
#include "transport/keys.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace KytyLink {

class HostPairing;

enum class HostNews : uint8_t {
	App,  // one has come or is gone (HostSession::Status, HostPairing::Devices)
	Input // something new from its pads or its headset (HostSession::Pads)
};

struct HostSettings {
	// Where apps knock: one for each family, or only one. Port 0: the system chooses.
	std::array<Address, 2> doors         = {};
	uint16_t               datagram_port = 0;  // UDP; 0: the system chooses another one for each app
	SessionSecret          secret        = {};
	HostPairing*           pairing       = nullptr; // its devices may come in and new ones ask for a code (hostPairing.h). It stays longer than the session. Without
	                                                // this and a secret nobody gets in
	std::array<char, 64>   name          = {}; // for the app, UTF-8
	// Called by the session's own threads, so that the emulator does not have to ask again and again, and needs no thread of its own while nobody is there. It has to
	// return soon, and may not call Begin or End.
	void (*tell)(void* context, HostNews what) = nullptr;
	void* tell_context                         = nullptr;
};

struct HostStatus {
	uint32_t               connection = 0;  // counts the apps that were let in; 0: nobody is there
	AppCan                 app        = {}; // of this one
	std::optional<PublicKey> device   = {}; // its lasting key, if it came in by that and not by the secret
	Agreement              agreed     = {};
	Close                  last       = {}; // how the one before ended. Other without a text: it was lost
	uint32_t               sent_away  = 0;  // so many came while another one was there
	uint32_t               refused    = 0;  // or did not get past the door: they knew no secret or are not paired, said nothing, or had to go because others came
	// Of the last second:
	uint32_t               pictures   = 0;
	uint32_t               left_out   = 0; // for want of a faster network
	uint32_t               not_whole  = 0; // that the app got
	uint32_t               kbit       = 0;
	uint32_t               trip_us    = 0; // there and back, the shortest lately
	std::array<char, 128>  rate       = {}; // what is asked, what runs, why
};

// The emulator's end of KytyLink. One app at a time; another one is told so and may try again. With nobody there it has one thread, which
// listens, and holds no picture, menu or port for datagrams; two more come and go with the app.
//
// The calls of the emulator's threads never wait for the network: they copy or seal what they are given under a lock that this object's own threads hold
// for some ten microseconds, and those send it. Any thread may call any of them.
class HostSession {
public:
	HostSession();
	~HostSession(); // as End
	HostSession(const HostSession&)            = delete;
	HostSession& operator=(const HostSession&) = delete;

	bool Begin(const HostSettings& settings, const HostOffer& offer, Error& error);
	// Tells the app why, and waits until all threads have ended: some hundred ms, two seconds when somebody is just being let in.
	void End(const Close& why = {.reason = CloseReason::TitleEnded});
	// Where it listens, with the port that the system chose.
	[[nodiscard]] Address Door(size_t i) const;

	[[nodiscard]] HostStatus Status();
	// The title's size or speed changed. The app is told, and NextPicture says it from then on.
	void Offer(const HostOffer& offer);
	// The app goes, and may come again. Does not wait.
	void SendAway(const Close& why);

	// For each picture the title finishes, before it is coded. NowUs() is the clock.
	PictureWanted NextPicture(uint64_t now_us);
	// Copies it.
	PictureSent SendPicture(uint64_t now_us, const PictureWanted& wanted, const PictureFacts& facts, std::span<const uint16_t> tables,
	                        const CoderOutput& coded);

	// The title's sound as it was offered, as much of it as there is.
	void SendSound(std::span<const uint8_t> samples);

	// The menu. When another app has come, the whole of it is asked for (OverlayTaken::Whole).
	OverlayTaken SetOverlay(const OverlayPicture& picture);

	// The app's pads, by their numbers under MAX_PADS, its headset, and what goes back to them.
	[[nodiscard]] HostPads& Pads();

private:
	struct Inside;
	std::unique_ptr<Inside> m_inside;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTSESSION_H_
