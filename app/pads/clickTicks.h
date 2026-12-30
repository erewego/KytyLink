#ifndef KYTYLINK_APP_PADS_CLICKTICKS_H_
#define KYTYLINK_APP_PADS_CLICKTICKS_H_

#include "app/pads/gripSounds.h"

#include <array>
#include <cstdint>
#include <memory>

struct SDL_Thread;

namespace KytyLink {

// The trackpads of Valve's controller of 2026 do not move when they are pressed, and it makes no click by itself: it is told to, with an output report for one side (SDL's
// hidapi/steam/controller_structs.h, MsgHapticCommand). A Steam Deck has another one, and there Steam makes the click.
//
// One thread for all of them, because a report takes up to some milliseconds until it is gone. It is there from the first click on. The pads' thread calls, and no other.
class ClickTicks {
public:
	static constexpr size_t REPORT = 4;

	explicit ClickTicks(std::shared_ptr<GripPorts> ports): m_ports(std::move(ports)) {}
	~ClickTicks() { End(); }

	// By the controller's USB numbers: by cable and by its receiver. By Bluetooth nobody has tried it.
	static bool Can(uint16_t maker, uint16_t product);
	// `percent`: of the controller's own strength, not 0. Letting go is felt less than pressing.
	static std::array<uint8_t, REPORT> Report(bool right, bool down, uint32_t percent);

	// `pad`: SDL_JoystickID. One that cannot be opened is not tried again.
	void Tick(uint8_t number, uint32_t pad, const GripPlace& place, const std::array<uint8_t, REPORT>& report);
	void Gone(uint8_t number); // that pad has left
	void End();

private:
	struct Work;

	static int Run(void* self);
	void       Give(uint8_t number, uint32_t pad, const GripPlace& place, const std::array<uint8_t, REPORT>& report);

	std::shared_ptr<GripPorts> m_ports;
	std::shared_ptr<Work>      m_work;
	SDL_Thread*                m_thread = nullptr;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_CLICKTICKS_H_
