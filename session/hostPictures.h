#ifndef KYTYLINK_SESSION_HOSTPICTURES_H_
#define KYTYLINK_SESSION_HOSTPICTURES_H_

#include "protocol/agreement.h"
#include "protocol/pictureFacts.h"
#include "protocol/pictureSender.h"
#include "protocol/rate.h"
#include "protocol/room.h"
#include "session/mediaEnd.h"

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// How the next picture is to be coded.
struct PictureWanted {
	uint32_t connection  = 0; // 0: none is wanted, because nobody is there, the network is still busy, or the app shows fewer than the title makes
	uint32_t width       = 0; // of what is shown, both eyes side by side with `eyes`
	uint32_t height      = 0;
	bool     eyes        = false;
	Colour   colour      = Colour::Sdr709;
	uint32_t bytes       = 0; // at most
	// Bytes of one packet of the coder's: what gets through as one datagram. At first and in a VPN it is less than PIECE_BYTES. PyroWave makes a few larger ones
	// in nearly every picture: these are cut here and joined by the app.
	uint32_t most_packet = 0;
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

// The pictures of all connections, one after the other. NextPicture and Send are the emulator's, from any thread; the others are the session's.
class HostPictures {
public:
	void Begin(uint32_t connection, MediaEnd& media, const Agreement& agreed);
	// Another size or speed for the same app.
	void Change(const Agreement& agreed);
	void End();

	PictureWanted Next(uint64_t now_us);
	PictureSent   Send(uint64_t now_us, const PictureWanted& wanted, const PictureFacts& facts, std::span<const uint16_t> tables, const CoderOutput& coded);

	void                   Receive(uint64_t now_us, const Opened& message);
	[[nodiscard]] uint64_t NextDue(uint64_t now_us);
	// What is due now, into the media's batch. True: it is full, and there may be more.
	bool Fill(uint64_t now_us, MediaEnd& media);
	// There has been no memory for even the smallest picture for a while.
	[[nodiscard]] bool Hopeless(uint64_t now_us);

	struct Figures {
		uint32_t              begun     = 0; // pictures, since the last call
		uint32_t              left_out  = 0;
		uint64_t              bytes     = 0;
		uint32_t              not_whole = 0; // that the app got
		std::array<char, 128> rate      = {}; // RateControl::Describe
	};
	Figures TakeFigures();

private:
	static constexpr uint32_t MOST_PACKET = 65536; // no coder makes such a large one

	[[nodiscard]] static RateSettings Rate(const Agreement& agreed);
	bool                              Cut(uint32_t most, size_t pieces, CoderOutput& coded);
	[[nodiscard]] uint32_t            MostPiece() const; // bytes that get through in one datagram

	std::mutex                   m_mutex;
	uint32_t                     m_connection = 0;
	MediaEnd*                    m_media      = nullptr;
	Agreement                    m_agreed;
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
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTPICTURES_H_
