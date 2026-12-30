#ifndef KYTYLINK_APP_PLAYER_PICTUREDECODER_H_
#define KYTYLINK_APP_PLAYER_PICTUREDECODER_H_

#include "app/player/gpu.h"
#include "app/player/gpuMemory.h"
#include "app/playerFeed.h"

#include <array>
#include <cstdint>

namespace KytyLink {

inline constexpr uint64_t MOST_CODED_PIXELS = uint64_t {8192} * 4608; // what comes from the network must not take the whole card: this is about 0.8 GB. In full colour MOST_FULL_COLOUR_PIXELS takes as much

// PyroWave's two: which of them is quicker differs from card to card, and there are drivers with which only one is right (decoderChoice.h).
enum class DecoderWay : uint8_t { Compute, Fragment };

// Coded pictures to planes: brightness, and two of colour at half the size, or at the same in full colour.
class PictureDecoder {
public:
	void Begin(Gpu& gpu) { m_gpu = &gpu; }
	// SDR pictures that had more than 8 bits a colour (PictureFacts::bits) get planes of 16, for whoever shows more than 8 of them. False: planes of 8, as all others.
	void Fine(bool is) { m_fine = is; }
	void Set(DecoderWay way); // no frame may be out
	void End(); // no frame may be out

	enum class Got : uint8_t {
		Picture,
		Refused, // it cannot be shown. The planes are as they were, or not Filled
		Failed   // the card: `result` says why
	};
	// Whether it can be, room for one of this size, and its packets. Before the frame begins, and no other may be out: a new size takes new memory.
	Got Prepare(const PictureToShow& picture, VkResult& result);
	// Whether this card has what the planes of an HDR picture, or a fine one, need.
	[[nodiscard]] static bool CanHdr(const Gpu& gpu, DecoderWay way);
	// False from when there was no room for the planes of one in full colour until a smaller picture comes, or until TryFullColourAgain: the host is to be asked for 4:2:0.
	[[nodiscard]] bool HasRoomForFullColour() const { return m_no_room_full == 0; }
	void               TryFullColourAgain() { m_no_room_full = 0; }
	void PretendNoRoom() { m_pretend_no_room = true; } // for a test: for the next new planes
	// The one that was prepared, into the frame. After it the planes are for all shaders to read. Pieces that are missing make it soft in their places.
	Got Record();
	// Why the last one that was Refused was.
	[[nodiscard]] const char* Why() const { return m_why; }

	[[nodiscard]] bool                           Filled() const { return m_filled; } // the planes hold a picture
	[[nodiscard]] const std::array<GpuImage, 3>& Planes() const { return m_planes; }

private:
	Got Fit(const PictureFacts& facts, VkResult& result);
	Got Refuse(const char* why) {
		m_why = why;
		return Got::Refused;
	}

	Gpu*                    m_gpu     = nullptr;
	DecoderWay              m_way     = DecoderWay::Compute;
	pyrowave_decoder        m_decoder = nullptr;
	uint32_t                m_width   = 0;
	uint32_t                m_height  = 0;
	std::array<GpuImage, 3> m_planes;
	uint64_t                m_no_room_full = 0; // pixels of the one in full colour that there was no room for
	const char*             m_why    = "";
	bool                    m_full   = false;
	bool                    m_fine   = false;
	bool                    m_filled = false;
	bool                    m_pretend_no_room = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_PICTUREDECODER_H_
