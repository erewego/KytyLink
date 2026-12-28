#ifndef KYTYLINK_APP_PADS_SOUNDPLACES_H_
#define KYTYLINK_APP_PADS_SOUNDPLACES_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// Which box of the player's something is a part of, if the system says it: on Windows the container id, the same for a pad and for its sound devices, and
// another one for each pad. All zero: not known.
using BoxId = std::array<uint8_t, 16>;

struct SoundDevice {
	uint32_t id        = 0; // SDL_AudioDeviceID
	bool     recording = false;
	int      channels  = 0;
	bool     like_pad  = false; // it is named as a DualSense's are
	BoxId    box       = {};
};

inline constexpr int PAD_SOUND_CHANNELS = 4; // speaker or headphones left and right, then the left and the right actuator

// The device of one of the DualSenses that may be on a cable, 0: there is none, or it cannot be told which one it is. Where the system does not say which
// belong together, that is clear only when there is one of each. Never a guess: another pad would shake, or the player's loudspeakers would play it.
uint32_t DeviceOf(size_t pad, std::span<const BoxId> pads, std::span<const SoundDevice> devices, bool recording);

// What the system knows. In a test another one. One thread.
class SoundPlaces {
public:
	static constexpr size_t MOST = 64;

	virtual ~SoundPlaces() = default;

	virtual size_t Devices(std::span<SoundDevice> into) = 0; // how many
	virtual BoxId  BoxOf(uint32_t pad)                  = 0; // SDL_JoystickID
	// Whether headphones are plugged into it. Asked a few times a second; only for a DualSense on a cable. After Done it is not asked for that one again.
	virtual bool HasHeadphones(uint32_t pad) = 0;
	virtual void Done(uint32_t pad)          = 0;
};

// The system's part of it, for SystemSoundPlaces.
BoxId SystemBoxOfPad(const char* path);
void  SystemBoxesOfDevices(std::span<SoundDevice> devices); // fills in `box`

// The real one. Never sends anything to a pad.
class SystemSoundPlaces final: public SoundPlaces {
public:
	~SystemSoundPlaces() override;

	size_t Devices(std::span<SoundDevice> into) override;
	BoxId  BoxOf(uint32_t pad) override;
	bool   HasHeadphones(uint32_t pad) override;
	void   Done(uint32_t pad) override;

private:
	struct Ear {
		uint32_t pad    = 0; // 0: free
		void*    device = nullptr;
		bool     has    = false;
	};

	std::array<Ear, 16> m_ears;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_SOUNDPLACES_H_
