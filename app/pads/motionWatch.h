#ifndef KYTYLINK_APP_PADS_MOTIONWATCH_H_
#define KYTYLINK_APP_PADS_MOTIONWATCH_H_

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace KytyLink {

// Whether a pad's motion sensor is on, by what comes from it. One that is on never says 0 for everything: it feels its own weight.
//
// On a Steam Deck Steam switches it off when none of its layouts wants it, and for its own menus on and off again; SDL (3.4.22) takes it to be always on, and hands on the zeros. So while a
// title is played it is switched on here, and again each time it was switched off. Nothing is written while it is on, whoever has done that: that would get into the way of Steam's own use.
class MotionWatch {
public:
	enum class Wish : uint8_t { Nothing, On, Off };
	// Who has it now. Later: a title is played, but something else is in front. That may be one of Steam's menus, which has just switched the sensor on for itself: then nothing is written, either way.
	enum class Need : uint8_t { None, Later, Now };

	static constexpr uint32_t ZEROS     = 10;      // so many reports with nothing in them, and
	static constexpr uint64_t OFF_US    = 100000;  // for so long: it is off
	static constexpr uint64_t AGAIN_US  = 500000;  // between two tries, whoever switches it off meanwhile
	static constexpr uint32_t TRIES     = 4;       // without anything from it after that: this pad has none that works,
	static constexpr uint64_t LATER_US  = 5000000; // and it is tried more seldom
	static constexpr uint64_t SILENT_US = 2000000; // one that cannot be switched from here has none that works after so long

	// What came: rates or acceleration, each time.
	void Heard(const std::array<float, 3>& values);
	// The next report is another beginning: it was not listened to. That nothing came the last time is still known.
	void Restart();
	// To be called often. `can`: it can be switched from here. What is to be done about it.
	Wish Next(uint64_t now_us, bool can, Need need);

	[[nodiscard]] bool Moves() const { return m_moved || m_moves; } // something comes, or did until a moment ago
	[[nodiscard]] bool IsSilent() const { return m_silent && !m_moved; } // nothing but zeros, and nothing helps
	[[nodiscard]] bool WasSwitchedOn() const { return m_ours; } // from here, and it has not been off since

private:
	bool     m_moved    = false; // since the last Next
	bool     m_moves    = false;
	bool     m_ours     = false;
	bool     m_silent   = false;
	uint32_t m_zeros    = 0;
	uint32_t m_tries    = 0;
	uint64_t m_since    = 0; // of the zeros
	uint64_t m_again_at = 0;
};

// Of the controller that is part of a Steam Deck: its sensor has a switch that this app may use beside SDL and Steam.
bool HasMotionSwitch(uint16_t maker, uint16_t product);

// The report that does it (HID feature report 0, with its number before it): one setting and nothing else. Numbers and names are those of SDL's copy of Valve's list (controller_constants.h, Zlib):
// ID_SET_SETTINGS_VALUES, SETTING_IMU_MODE, SETTING_GYRO_MODE_SEND_RAW_ACCEL and _RAW_GYRO.
inline constexpr size_t MOTION_REPORT = 65;
std::array<uint8_t, MOTION_REPORT> MotionReport(bool on);

// How it gets there. Another one in a test.
class MotionSwitch {
public:
	virtual ~MotionSwitch() = default;
	virtual bool Send(const std::string& path, uint16_t maker, uint16_t product, const std::array<uint8_t, MOTION_REPORT>& report) = 0; // `path`: SDL_GetGamepadPath's
};
class SystemMotionSwitch final: public MotionSwitch {
public:
	bool Send(const std::string& path, uint16_t maker, uint16_t product, const std::array<uint8_t, MOTION_REPORT>& report) override;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_MOTIONWATCH_H_
