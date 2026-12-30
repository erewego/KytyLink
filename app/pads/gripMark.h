#ifndef KYTYLINK_APP_PADS_GRIPMARK_H_
#define KYTYLINK_APP_PADS_GRIPMARK_H_

#include <cstdint>
#include <filesystem>
#include <mutex>

namespace KytyLink {

// A Steam Controller whose grips play a sound stays switched on when the program crashes, is killed or loses it, and one was seen that was silent on every device from then on until somebody
// switched it off. So there is a file for as long as that can be, and whoever finds it does so with the first such controller that comes. Which one it was is not kept: "off" does no harm to
// another one. Any thread.
class GripMark {
public:
	// Before the rest. Without a file nothing is known of an earlier start.
	void Open(const std::filesystem::path& file);
	// Removes the file if all are switched off.
	void End();

	[[nodiscard]] bool IsLeftOn(); // one of an earlier start, or of this one
	[[nodiscard]] bool HasCured(); // there was one, and it is off
	void               Cured();
	void               On();   // before one is switched on
	void               Off();  // that one is off again
	void               Lost(); // that one could not be switched off

private:
	std::mutex            m_mutex;
	std::filesystem::path m_file;
	bool                  m_there   = false; // the file
	bool                  m_left_on = false;
	bool                  m_cured   = false;
	uint32_t              m_on      = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_GRIPMARK_H_
