#ifndef KYTYLINK_APP_WINDOW_SETTINGSFILE_H_
#define KYTYLINK_APP_WINDOW_SETTINGSFILE_H_

#include "app/ui/data.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace KytyLink {

// What the player has set on this device, from one start to the next: a line for each, its name and its value. What is not known or cannot be is as if it were not
// there. Without the file, or when it cannot be read, all is as at the first start.
class SettingsFile {
public:
	// `file`: empty: nothing is kept. `settings` gets what is in it.
	void Open(const std::filesystem::path& file, Settings& settings);
	// In each refresh. Writes some time after the last change: the player goes through several values to get to one, and a disk may take its time.
	// False: it could not be written, said once.
	bool Keep(const Settings& settings, uint64_t now_us);
	// At the end, what was not written yet.
	void Close();

	// For tests.
	static std::string Text(const Settings& settings);
	static Settings    Read(const std::string& text);

private:
	static constexpr uint64_t LATER_US = 1000000;

	bool Write();

	std::filesystem::path m_file;
	std::string           m_written; // what is in it
	std::string           m_text;    // what is to be
	uint64_t              m_changed_at = 0; // 0: nothing is to be written
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_SETTINGSFILE_H_
