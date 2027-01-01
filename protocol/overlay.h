#ifndef KYTYLINK_PROTOCOL_OVERLAY_H_
#define KYTYLINK_PROTOCOL_OVERLAY_H_

#include "protocol/control.h"
#include "protocol/room.h"

#include <cstddef>
#include <cstdint>
#include <span>

// The emulator's own menu, its messages, and a title's dialogs and keyboard: a picture with transparency that the app shows over the title's. 8 bits
// each of red, green, blue and alpha, in this order, as a screen of 8 bits takes them (Colour::Sdr709), the colour already multiplied by alpha.
//
// Only what changed is sent, and the app keeps the rest. So every change has to arrive, in order: they go over the connection that keeps it, each as
// one OverlayHead and then its coded bytes (overlayCode.h) in pieces, because no message is larger than MAX_CONTROL. Other messages may come in between,
// but no other change. The host waits with the next one until all of this one is with the system, and then sends what has changed since as one.
namespace KytyLink {

inline constexpr uint32_t MAX_OVERLAY_SIZE    = 4096; // one way
inline constexpr uint64_t MAX_OVERLAY_PIXELS  = uint64_t {4096} * 2304;
inline constexpr size_t   OVERLAY_PIECE_BYTES = 4064;
inline constexpr float    FIGURES_AWAY_M      = 1.5f;
inline constexpr uint32_t MAX_FIGURES_MM      = 2000;

// Where the emulator's performance figures hang: in front of the title, below a controller, on a wrist, or at an edge or a corner of what the player sees of the title.
enum class OverlayAt : uint8_t { InView, LeftHand, RightHand, LeftSleeve, RightSleeve, TopLeft, TopCenter, TopRight, BottomRight, BottomCenter, BottomLeft, Count };
constexpr bool IsOnArm(OverlayAt at) { return at >= OverlayAt::LeftHand && at <= OverlayAt::RightSleeve; }

// Their rectangle in the picture; without a width: none.
struct OverlayArea {
	uint32_t x      = 0;
	uint32_t y      = 0;
	uint32_t width  = 0;
	uint32_t height = 0;
	OverlayAt at    = OverlayAt::InView;
	uint32_t width_mm = 0; // how wide they are there, as the player has chosen: at a corner as seen from FIGURES_AWAY_M. 0: the app's own

	bool operator==(const OverlayArea&) const = default;
};

struct OverlayHead {
	uint32_t number      = 0; // counts the changes of a connection, from 1
	uint32_t width       = 0; // of the whole; 0: there is nothing to show, and all else is 0 too
	uint32_t height      = 0;
	uint32_t x           = 0; // what changed. The first one, that after nothing and that with a new size are the whole
	uint32_t y           = 0;
	uint32_t part_width  = 0; // 0: only wants_input changed
	uint32_t part_height = 0;
	uint32_t coded_bytes = 0;
	bool     wants_input = false; // a menu or a dialog is open that takes the pads: they are for it and not for the title
	// The performance figures alone stand there, and all else is above it: for an app that can hang them somewhere else (Capability::Apart). None: they are among the rest, or not shown.
	OverlayArea apart = {};

	bool operator==(const OverlayHead&) const = default;
};

struct OverlayPiece {
	uint32_t                 number = 0;
	uint32_t                 offset = 0; // in the coded bytes
	std::span<const uint8_t> bytes; // inside the message
};

// Each writes a whole message, or gives 0: something in it cannot be, or it does not fit. Reading refuses the same.
size_t WriteOverlayHead(const OverlayHead& head, std::span<uint8_t> out);
bool   ReadOverlayHead(std::span<const uint8_t> message, OverlayHead& head);
size_t WriteOverlayPiece(const OverlayPiece& piece, std::span<uint8_t> out);
bool   ReadOverlayPiece(std::span<const uint8_t> message, OverlayPiece& piece);

// The host's end: one change as messages. The coded bytes have to stay until Done.
class OverlaySender {
public:
	// False: the last one is not done, or this one cannot be. The number is given here.
	bool Begin(OverlayHead head, std::span<const uint8_t> coded);
	// The next message, 0: none.
	size_t             Next(std::span<uint8_t> out);
	[[nodiscard]] bool Done() const { return !m_head_due && m_at == m_coded.size(); }

private:
	OverlayHead              m_head;
	std::span<const uint8_t> m_coded;
	size_t                   m_at       = 0;
	bool                     m_head_due = false;
};

// What is different since the last time it was taken.
struct OverlayChange {
	uint32_t width       = 0; // of the whole; 0: show nothing
	uint32_t height      = 0;
	bool     wants_input = false;
	uint32_t x           = 0; // the pixels that are new; after another size it is the whole
	uint32_t y           = 0;
	uint32_t part_width  = 0; // 0: none
	uint32_t part_height = 0;
	OverlayArea apart    = {}; // OverlayHead::apart

	[[nodiscard]] size_t Bytes() const { return size_t {part_width} * part_height * 4; }
	bool                 operator==(const OverlayChange&) const = default;
};

// The app's end: keeps the whole picture. Its memory, up to twice MAX_OVERLAY_PIXELS * 4 bytes, mostly little more than the picture itself, is there only
// while something is shown. One caller at a time.
class OverlayReceiver {
public:
	enum class Got : uint8_t {
		Nothing, // not a message of the overlay, or not all of a change is here yet
		Change,
		NoRoom,  // no memory for it: nothing is shown until the next one that is the whole
		Broken   // the other end sent what cannot be, and the connection is to end
	};
	Got Receive(std::span<const uint8_t> message);

	// True: something is different since the last call that gave true. `change` says what, and its pixels are in `room`, row after row without gaps. When
	// `room` is smaller than change.Bytes() nothing is written or taken: call again with more. The first call gives true and that there is nothing.
	bool Take(std::span<uint8_t> room, OverlayChange& change);
	// The one who takes them has lost what it had: the next change is the whole.
	void TakeAllAgain();

	[[nodiscard]] size_t MemoryBytes() const { return m_pixels.Bytes() + m_coded.Bytes(); }

private:
	Got  Begin(const OverlayHead& head);
	Got  Finish();
	void ShowNothing();
	void Changed(uint32_t x, uint32_t y, uint32_t width, uint32_t height);

	Room<uint8_t> m_pixels;
	Room<uint8_t> m_coded;
	OverlayHead   m_arriving;       // number 0: none
	size_t        m_here    = 0;    // of its coded bytes
	bool          m_no_room = false; // for the last whole one: the changes to it are counted and not kept
	uint32_t      m_number  = 0;    // of the last change
	uint32_t      m_width   = 0;    // of what is shown
	uint32_t      m_height  = 0;
	OverlayChange m_change;
	bool          m_due = true; // of the connection before nothing is to be left
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_OVERLAY_H_
