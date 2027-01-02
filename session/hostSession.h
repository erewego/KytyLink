#ifndef KYTYLINK_SESSION_HOSTSESSION_H_
#define KYTYLINK_SESSION_HOSTSESSION_H_

#include "protocol/control.h"
#include "protocol/figures.h"
#include "protocol/rate.h"
#include "protocol/times.h"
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
class TitleAtService;

enum class HostNews : uint8_t {
	App,    // one has come or is gone, or wants something else of the pictures (HostSession::Status, HostPairing::Devices)
	Input,  // something new from its pads or its headset (HostSession::Pads)
	Covered // HostStatus::covered is another
};

struct HostSettings {
	// Where apps knock: one for each family, or only one. Port 0: the system chooses.
	std::array<Address, 2> doors         = {};
	uint16_t               datagram_port = 0;  // UDP; 0: the system chooses another one for each app
	bool                   marked        = false; // the datagrams as moving pictures (DSCP AF41), for networks that have a queue of their own for those. On some Wi-Fi more is lost with it: a player who
	                                              // wants to try it has to say so. It is only for what this end sends; the app has its own (AppSession::MarksVideo)
	SessionSecret          secret        = {};
	HostPairing*           pairing       = nullptr; // its devices may come in and new ones ask for a code (hostPairing.h). It stays longer than the session. Without
	                                                // this and a secret nobody gets in
	TitleAtService*        service       = nullptr; // begun, and it stays longer. While it has a service apps come from there, and no door is needed, no pairing and no secret (Listen)
	std::array<char, 64>   name          = {}; // for the app, UTF-8
	HostPlayers            players       = {}; // last 2: the emulator gives an app the place that its player has chosen (AppCan::player), and says in TitleNow::second how that stands.
	                                           // watch: with 0 it gives none, and nobody at the machine is disturbed (TitleNow::watch)
	// Called by the session's own threads, so that the emulator does not have to ask again and again, and needs no thread of its own while nobody is there. It has to
	// return soon, and may not call Begin or End.
	void (*tell)(void* context, HostNews what) = nullptr;
	void* tell_context                         = nullptr;
};

struct HostStatus {
	uint32_t               connection = 0;  // counts the apps that were let in; 0: nobody is there
	// Of this one. `app.rate` is the frame rate that it wants of the title, for the title's frame limit: in thousandths of a frame a second (59940 is 59.94), the lower of
	// its screen's and its player's; 0: nobody is there, or it does not say. Each change is HostNews::App. (`agreed.rate` is no limit: the title's own rate is in it.)
	AppCan                 app        = {};
	std::optional<PublicKey> device   = {}; // its lasting key, if it came in by that and not by the secret
	Agreement              agreed     = {};
	HalfColour             half_colour = HalfColour::Wanted; // why it is not in full colour
	bool                   covered    = false; // something of the app's own system lies over the title, and the app is a player: the title can be told what it is told when the emulator's own menu is
	                                            // open. Never of one that only watches, nor of one that is gone
	Close                  last       = {}; // how the one before ended. Other without a text: it was lost
	uint32_t               sent_away  = 0;  // so many came while another one was there
	uint32_t               refused    = 0;  // or did not get past the door: they knew no secret or are not paired, said nothing, or had to go because others came
	// Of the last second:
	uint32_t               pictures   = 0;
	uint32_t               left_out   = 0; // for want of a faster network, or of memory
	uint32_t               spare      = 0; // left out because the title makes more than the app's screen shows or its player wants: no fault
	uint32_t               crowded    = 0; // not sent because the next one came while they still waited for their turn: the title handed over several at once. No fault of the network's
	uint32_t               not_whole  = 0; // that the app got
	uint32_t               kbit       = 0;
	uint32_t               trip_us    = 0; // there and back, the shortest lately
	std::array<char, 128>  rate       = {}; // what is asked, what runs, why
	RateControl::Reason    why        = RateControl::Reason::AsAsked; // the last of these
	uint32_t               quality    = 0;  // so much of Agreement::picture_bytes, which is what the size asks for in this colour, was a picture allowed on average, in per cent; 0: there was none. What the app's ceiling does not allow is not missing
	RateControl::Tried     tried      = {}; // what the choice of full colour goes by, beside left_out and quality
	std::optional<Times>   input      = {}; // from the app hearing of a press or a move to the title reading it (HostPads::WasRead). The last ones, for five seconds
	std::optional<Times>   encode     = {}; // PictureFacts::code_us
	std::optional<Times>   network    = {}; // PictureReport::on_way_us, of those that became whole
	std::optional<AppFigures> app_says = {}; // its last word, for three seconds. None also from an app that never says any
	// Pictures that were not shown since it came. The first and the last are counted here, the others come from the app.
	struct NotShown {
		uint64_t left_out = 0;
		uint64_t lost     = 0;
		uint64_t late     = 0;
		uint64_t spare    = 0; // here and there
		uint64_t crowded  = 0; // here
	};
	NotShown               in_all     = {};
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
	// Other doors than those of Begin, with the pairing that belongs to them; the one before is not used any more when this returns. For a title whose service comes or goes: with no door
	// at all nobody comes in but through HostSettings::service. The app that is there stays. False: none of the doors is open now, and it can be tried again. Not beside Begin and End.
	bool Listen(const std::array<Address, 2>& doors, HostPairing* pairing, Error& error);
	// Where it listens, with the port that the system chose.
	[[nodiscard]] Address Door(size_t i) const;

	[[nodiscard]] HostStatus Status();
	// The title's size, colour or speed changed. The app is told, and NextPicture says it from then on.
	void Offer(const HostOffer& offer);
	// The app goes, and may come again. Does not wait.
	void SendAway(const Close& why);

	// For each picture the title finishes, before it is coded. NowUs() is the clock.
	// `again`: the one before was not wanted, and this is the same: the title stands still.
	PictureWanted NextPicture(uint64_t now_us, bool again = false);
	// Copies it.
	PictureSent SendPicture(uint64_t now_us, const PictureWanted& wanted, const PictureFacts& facts, std::span<const uint16_t> tables,
	                        const CoderOutput& coded, Replaced* replaced = nullptr);

	// How many channels of sound the app takes now: 2, or 6 or 8 when its device has so many loudspeakers; 0: nobody hears anything. It may be another number at any time. The
	// sound's thread may ask each time: it waits for nothing.
	[[nodiscard]] uint8_t SoundChannels() const;
	// The title's sound as it was offered, as much of it as there is. With `channels` 6 or 8 it is in the order of protocol/sound.h and in the rate of the offer; no more of them
	// than SoundChannels, and it can be another number each time. An emulator that always gives two has nothing to do with this.
	void SendSound(std::span<const uint8_t> samples, uint8_t channels = 2);

	// The menu. When another app has come, the whole of it is asked for (OverlayTaken::Whole).
	OverlayTaken SetOverlay(const OverlayPicture& picture);

	// Which player the app is now, 0: none. It is told that once it is said, and each time that it is another. Often said again is cheap. For the app that is there: said anew for the next one.
	void AppIs(uint8_t player);

	// What the TV shows while the app's player sees a title with two eyes: the setting is the emulator's, and the app shows it and lets him change it. Said as AppIs is, as often as one likes; never said:
	// the app has nothing to offer.
	void TvIs(TvShows shows);
	// What he has chosen there, once, after HostNews::App. The emulator takes it and says TvIs before it returns from that, or the app gets what was before.
	std::optional<TvShows> TakeTvWish();

	// The app's pads, by their numbers under MAX_PADS, its headset, and what goes back to them.
	[[nodiscard]] HostPads& Pads();

private:
	struct Inside;
	std::unique_ptr<Inside> m_inside;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTSESSION_H_
