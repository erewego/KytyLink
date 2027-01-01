#ifndef KYTYLINK_SESSION_HOSTOVERLAY_H_
#define KYTYLINK_SESSION_HOSTOVERLAY_H_

#include "protocol/overlay.h"
#include "protocol/room.h"
#include "session/line.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

namespace KytyLink {

// The emulator's menu, its messages and a title's dialogs, as protocol/overlay.h has them: 8 bits each of red, green, blue and alpha, the colour
// multiplied by alpha.
struct OverlayPicture {
	const uint8_t* rgba        = nullptr; // the first pixel of the whole, whatever has changed
	size_t         stride      = 0;       // bytes from one row to the next
	uint32_t       width       = 0;       // of the whole; 0: there is nothing to show
	uint32_t       height      = 0;
	uint32_t       x           = 0; // what has changed since the last one that was taken
	uint32_t       y           = 0;
	uint32_t       part_width  = 0; // 0: only wants_input or apart
	uint32_t       part_height = 0;
	bool           wants_input = false; // the pads are for it now
	OverlayArea    apart       = {};    // OverlayHead::apart, for an app that has AppCan::apart
};

enum class OverlayTaken : uint8_t {
	Yes,
	Nobody,
	Whole, // this app does not have the rest of it: the whole is needed
	Later, // the last one is being coded: again with the next picture, and what changes until then with it
	NoRoom,
	Wrong
};

// Keeps the whole of it while an app is there, and sends what has changed as fast as the network takes it, not each step in between. Set is the
// emulator's, from any thread, and does not wait for the coding of the one before.
class HostOverlay {
public:
	void Begin();
	void End();

	OverlayTaken Set(const OverlayPicture& picture);

	// The connection's thread: sends what is due, some messages at a time. True: there is more.
	bool Send(Line& line);

private:
	bool Code(); // what has changed

	std::mutex    m_mutex;
	bool          m_there   = false; // an app
	bool          m_nothing = true;  // is shown
	bool          m_due     = false; // something has changed since the last one that was coded
	OverlayHead   m_change;          // what
	Room<uint8_t> m_pixels;
	// The connection's thread alone:
	std::optional<OverlaySender> m_sender;
	Room<uint8_t>                m_coded;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTOVERLAY_H_
