#ifndef KYTYLINK_APP_PADS_PADEVENTS_H_
#define KYTYLINK_APP_PADS_PADEVENTS_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>

union SDL_Event;

namespace KytyLink {

struct PadEvent {
	enum class Kind : uint8_t {
		Button,        // `code` is SDL's, as with all of these; `down`
		Touch,         // `code` touchpad, `finger`; x and y from 0 to 1
		Gyro,          // x, y, z
		Acceleration,
		Key,           // `code`
		MouseButton,   // `code`; x and y where it is, in the window's measure
		MouseMoved,    // x, y: so far; at_x, at_y: to there, `down`: with the left button
		Finger,        // on the screen: `pad` its number, `code` ScreenFingers::Phase; x and y in parts of the window
		PadsChanged,   // one came or went
		SoundsChanged, // the same with a sound device
	};

	Kind     kind   = Kind::PadsChanged;
	bool     down   = false;
	uint8_t  finger = 0;
	uint16_t code   = 0;
	uint32_t pad    = 0; // SDL's id
	uint64_t at_us  = 0; // Gyro, Acceleration: the pad's clock; mouse and fingers: SDL's
	float    x      = 0;
	float    y      = 0;
	float    z      = 0;
	float    at_x   = 0;
	float    at_y   = 0;
};

// Looks at SDL's events as they come about, in whichever thread that is, and keeps what belongs to pads for the pads' own thread. So that one misses
// no press, however short, and takes nothing away from the window's loop, which is the one that takes the events.
//
// SDL calls it while it holds locks of its own. So nothing in here calls SDL.
class PadEvents {
public:
	static constexpr size_t MOST = 2048; // a pad sends some thousand in a second, and they are taken each few milliseconds

	~PadEvents() { End(); }

	bool Begin();
	void End();

	// All since the last call, until the next one. `lost`: there were more than it holds, and the last ones are missing.
	std::span<const PadEvent> Take(bool& lost);

private:
	static bool Watch(void* self, SDL_Event* event);
	void        Put(const PadEvent& event);

	std::mutex                                m_mutex;
	std::array<std::array<PadEvent, MOST>, 2> m_events;
	size_t                                    m_filling = 0; // which of the two
	size_t                                    m_count   = 0;
	bool                                      m_lost    = false;
	bool                                      m_watches = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_PADEVENTS_H_
