#ifndef KYTYLINK_PROTOCOL_PICTUREFACTS_H_
#define KYTYLINK_PROTOCOL_PICTUREFACTS_H_

#include "protocol/pictureMessages.h"
#include "protocol/pose.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// What goes with each coded picture: CodedPicture::facts and ReceivedPicture::facts.
namespace KytyLink {

// The number stands for one form of the bytes: another one that a coder's author makes gets another number.
enum class Codec : uint16_t {
	PyroWave1     = 1, // PyroWave's bitstream version 1, 4:2:0
	PyroWave1Full = 2  // the same in full colour, 4:4:4
};
// Colour at every pixel, and not only at every second one each way.
constexpr bool IsFullColour(Codec codec) {
	return codec == Codec::PyroWave1Full;
}

// Whichever it is, the picture's pixels are what a screen of that kind takes, not linear light.
enum class Colour : uint16_t {
	Sdr709 = 1, // 8 bits, BT.709, full range
	Hdr10  = 2  // 10 bits, BT.2020, PQ, full range; in light 1 is 10,000 nits
};

inline constexpr uint32_t MAX_PICTURE_SIZE = 16384; // one way, as coded: PyroWave has 14 bits for it
// PyroWave counts its blocks with 16 bits while it makes a picture as small as it has to be: as much as this in full colour, and twice that in 4:2:0. Both take the same memory.
inline constexpr uint64_t MOST_FULL_COLOUR_PIXELS = uint64_t {8192} * 2304;
inline constexpr uint32_t MAX_TABLE        = 8192;  // places of one eye's columns, or rows
inline constexpr uint32_t USUAL_BITS       = 8;     // a colour. HDR always has 10, and its facts say nothing of it
inline constexpr uint32_t MOST_BITS        = 16;

// What is shown begins in the upper left corner of the coded picture, which can be larger. It is one picture for a screen (`flat`) or
// both eyes side by side (`eye`). Neither: there is nothing to show, and black is right.
//
// A title that draws foveated squeezes the edges of its eyes, and its pictures go out like that. The app spreads them out with the tables
// that follow the entries: `columns` and `rows` places from 0 to 65535 over the eye, one for each pixel of an evenly spaced picture, first
// the left eye's columns and rows, then the right one's.
struct PictureFacts {
	uint64_t frame        = 0; // the emulator's count, to follow one picture from end to end
	Codec    codec        = Codec::PyroWave1;
	Colour   colour       = Colour::Sdr709;
	uint32_t coded_width  = 0;
	uint32_t coded_height = 0;
	uint32_t flat_width   = 0;
	uint32_t flat_height  = 0;
	uint32_t eye_width    = 0;
	uint32_t eye_height   = 0;
	// What the title drew the eyes for: a head pose of the app's and which HeadsetState it came with.
	uint64_t              headset_state = 0;
	std::optional<Pose>   head    = {};
	std::optional<Lenses> lenses  = {};
	uint32_t              columns = 0; // 0: evenly spaced already
	uint32_t              rows    = 0;
	uint32_t              code_us = 0; // from the title's picture being ready to the coded one
	uint32_t              bits    = USUAL_BITS; // a colour, of an SDR picture before it was coded: with more than the usual ones planes of 16 bits show them
	std::optional<uint32_t> due_us = {}; // when the host gave this picture to its own screen: the lowest 32 bits of its clock, as PieceHead::started_us. None: it had not yet, or does not say

	[[nodiscard]] size_t Tables() const { return (size_t {columns} + rows) * 2; } // places that follow
	bool                 operator==(const PictureFacts&) const = default;
};
static_assert(MAX_TABLE * 4 * 2 + 1024 <= MAX_FACTS_BYTES);

// A coder cannot always keep to the size of a packet: PyroWave does not divide a block, and in the coarsest parts of a picture one alone may take more than
// PIECE_BYTES. Such a packet goes as several pieces, and `joined` are those that belong to the one before them, in order. Only together they are decodable.
inline constexpr size_t MAX_JOINED = 512;

// The size, or 0: something in it cannot be, `tables` has another length than it says, or it does not fit.
size_t WritePictureFacts(const PictureFacts& facts, std::span<const uint16_t> tables, std::span<uint8_t> out, std::span<const uint16_t> joined = {});
// False: broken, and `facts` is empty. `tables` and `joined` are inside `in`; TablePlace reads them. A codec or colour that this build does not know is
// handed on for the caller to refuse. That `joined` ends within the picture is for the caller to check.
bool     ReadPictureFacts(std::span<const uint8_t> in, PictureFacts& facts, std::span<const uint8_t>& tables, std::span<const uint8_t>* joined = nullptr);
uint16_t TablePlace(std::span<const uint8_t> tables, size_t i);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_PICTUREFACTS_H_
