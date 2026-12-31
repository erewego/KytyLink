#ifndef KYTYLINK_SESSION_HOSTPICTURES_H_
#define KYTYLINK_SESSION_HOSTPICTURES_H_

#include "protocol/agreement.h"
#include "protocol/figures.h"
#include "protocol/pictureFacts.h"
#include "protocol/pictureSender.h"
#include "protocol/rate.h"
#include "protocol/room.h"
#include "protocol/times.h"
#include "protocol/wishes.h"
#include "session/mediaEnd.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// Why one is not wanted.
enum class NotWanted : uint8_t {
	No,     // it is
	Nobody, // is there
	Spare,  // the app shows fewer than the title makes
	LeftOut // the network is still busy, or there was no memory
};

// How the next picture is to be coded.
struct PictureWanted {
	uint32_t connection  = 0; // 0: none is wanted, because nobody is there, the network is still busy, or the app shows fewer than the title makes
	uint32_t width       = 0; // of what is shown, both eyes side by side with `eyes`
	uint32_t height      = 0;
	bool     eyes        = false;
	Codec    codec       = Codec::PyroWave1; // PyroWave1Full only when HostOffer::full_colour is said
	Colour   colour      = Colour::Sdr709;
	SdrLook  look        = {}; // where it is SDR and the title's picture is not
	bool     fine        = false; // an SDR picture may have more than USUAL_BITS a colour: the app can show them. Else it gets it with these whatever Send is told
	bool     due_times   = false; // the app can use PictureFacts::due_us. Else it is not told, whatever Send is
	uint32_t bytes       = 0; // at most
	// Bytes of one packet of the coder's: what gets through as one datagram. At first and in a VPN it is less than PIECE_BYTES. PyroWave makes a few larger ones
	// in nearly every picture: these are cut here and joined by the app.
	uint32_t most_packet = 0;
	NotWanted why        = NotWanted::Nobody;
};

// The coder's packets, each decodable alone.
struct CoderOutput {
	std::span<const uint8_t>     bytes;
	std::span<const PacketPlace> packets;    // places in `bytes`
	uint32_t                     coarse = 0; // so many of the first are the coarse parts
};

enum class PictureSent : uint8_t {
	Yes,
	Nobody, // the app it was coded for is gone
	NoRoom, // no memory for one of this size or with so many packets, here or in the app: the next one that is wanted is smaller
	Wrong   // the facts or the packets are not what they have to be
};

// A picture that was given before this one and waited for its turn: this one has taken its place, and it is not sent.
struct Replaced {
	uint64_t frame      = 0;     // PictureFacts::frame; 0: there was none
	bool     by_network = false; // or because the title was uneven (HostStatus::crowded)
};

// The pictures of all connections, one after the other. NextPicture and Send are the emulator's, from any thread; the others are the session's.
class HostPictures {
public:
	// `a_second`: CeilingBytes. When a title is suddenly quicker, its pictures are smaller from the next one on, and not only when another size was agreed on.
	void Begin(uint32_t connection, MediaEnd& media, const Agreement& agreed, uint64_t a_second, const SdrLook& look, bool fine = false, bool due_times = false);
	// Another size or speed for the same app. When it is none, nothing that is known of the network is forgotten.
	void Change(const Agreement& agreed, uint64_t a_second);
	void Change(const SdrLook& look, bool fine, bool due_times);
	// Whether the network carries them in full colour, before it runs and while it has too few bytes (RateControl::Try).
	void TryFullColour(bool on);
	void End();

	// `again`: the last one, which was not wanted, once more: it counts only once.
	PictureWanted Next(uint64_t now_us, bool again);
	PictureSent   Send(uint64_t now_us, const PictureWanted& wanted, const PictureFacts& facts, std::span<const uint16_t> tables, const CoderOutput& coded, Replaced* replaced = nullptr);

	void                   Receive(uint64_t now_us, const Opened& message);
	[[nodiscard]] uint64_t NextDue(uint64_t now_us);
	// What is due now, into the media's batch. True: it is full, and there may be more.
	bool Fill(uint64_t now_us, MediaEnd& media);
	// That was sent only now, much later than Fill was told.
	void Left(uint64_t now_us);
	// There has been no memory for even the smallest picture for a while.
	[[nodiscard]] bool Hopeless(uint64_t now_us);

	struct Figures {
		uint32_t              begun     = 0; // pictures, since the last call
		uint32_t              left_out  = 0; // or given and not sent: the network or the memory did not allow it
		uint32_t              not_taken = 0; // of these, that were given: no memory
		uint32_t              crowded   = 0; // HostStatus's
		uint32_t              spare     = 0; // more than were agreed on
		uint32_t              quality   = 0; // HostStatus's
		RateControl::Tried    tried;
		std::optional<Times>  encode;
		std::optional<Times>  network;
		RateControl::Reason   why       = RateControl::Reason::AsAsked;
		uint64_t              bytes     = 0;
		uint32_t              not_whole = 0; // that the app got
		std::array<char, 128> rate      = {}; // RateControl::Describe

		// What is short here or in the app is no fault of the network's.
		[[nodiscard]] bool IsTheNetworks() const { return why != RateControl::Reason::AppRoom && why != RateControl::Reason::HostRoom; }
		// What was surely not sent because of the network.
		[[nodiscard]] uint32_t NetworkLeftOut() const { return IsTheNetworks() ? left_out - not_taken : 0; }
		// So many per cent of the bytes that were agreed on, or that the ceiling left it, did the network leave a picture.
		[[nodiscard]] uint32_t NetworksShare() const { return IsTheNetworks() && quality != 0 ? std::min(quality, 100u) : 100; }
		// For the app, of a picture with this codec. The share is always of what 4:2:0 asks for: with the same bytes full colour is not coarser because it asks for more.
		[[nodiscard]] NetworkFigures ForTheApp(Codec codec) const;
	};
	Figures TakeFigures();

private:
	static constexpr uint32_t MOST_PACKET = 65536; // no coder makes such a large one

	void                              Try();
	[[nodiscard]] RateSettings        Rate() const;
	uint32_t                          CeilingNow(uint64_t now_us);
	bool                              Cut(uint32_t most, size_t pieces, CoderOutput& coded);
	[[nodiscard]] uint32_t            MostPiece() const; // bytes that get through in one datagram
	PictureSent                       Begin(uint64_t now_us, uint32_t most_packet, const PictureFacts& facts, std::span<const uint16_t> tables, const CoderOutput& output);

	std::mutex                   m_mutex;
	uint32_t                     m_connection = 0;
	MediaEnd*                    m_media      = nullptr;
	Agreement                    m_agreed;
	uint64_t                     m_a_second   = 0; // the ceiling's bytes
	uint64_t                     m_unspent    = 0; // of these, that pictures did not take
	uint64_t                     m_unspent_at = 0; // as of then
	uint32_t                     m_may_us     = 0; // in so much time comes together what it leaves the last picture; 0: there is none
	SdrLook                      m_look;
	bool                         m_fine  = false; // PictureWanted::fine
	bool                         m_due_times = false; // PictureWanted::due_times
	bool                         m_tries = false; // TryFullColour
	std::optional<PictureSender> m_sender;
	std::optional<RateControl>   m_rate;
	Room<uint8_t>                m_facts;
	Room<PacketPlace>            m_cut;    // the packets, when one was too large
	std::array<uint16_t, MAX_JOINED> m_joined = {};
	uint32_t                     m_joined_count = 0;
	uint32_t                     m_most_packets = 0; // of one picture, for the app
	uint32_t                     m_packet_bytes = 0; // so well does the coder fill them lately
	uint64_t                     m_next_at      = 0; // when the app can use another one
	uint64_t                     m_begun_at     = 0; // the last one
	uint64_t                     m_no_room_at   = 0; // since when there is no memory at all; 0: there is
	Figures                      m_figures;
	uint64_t                     m_bytes_before = 0;
	uint64_t                     m_given      = 0; // PictureFacts::frame of the last one that was begun
	uint32_t*                    m_not_wanted   = nullptr; // where the last one was counted, unless it was wanted
	uint64_t                     m_shares       = 0;       // of what was asked, that pictures were allowed: added up, in 1000ths
	uint32_t                     m_share_count  = 0;
	TimesTaken                   m_encode, m_network;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTPICTURES_H_
