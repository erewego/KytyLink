#ifndef KYTYLINK_APP_WINDOW_STEAMVRMENU_H_
#define KYTYLINK_APP_WINDOW_STEAMVRMENU_H_

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>

namespace KytyLink {

// A flat app is seen in SteamVR's menu. When it goes into the headset the menu may stay open before the title, and the player would have to press "Resume game" each time. So it is closed: once, right
// after the app has come in. What the player opens afterwards stays open.
class MenuInTheWay {
public:
	static constexpr uint64_t LOOKS_US = 15'000'000; // so long after the app has come in
	static constexpr uint64_t STAYS_US = 400'000;    // and so long it is open before it counts: at the start it is for a moment

	void Entered(uint64_t now_us);
	void Left() { m_until = 0; }
	// True: it is to be closed now. `focused`: the controllers are for the app.
	bool Close(bool worn, bool focused, uint64_t now_us);

private:
	uint64_t m_until = 0; // 0: nothing is looked for
	uint64_t m_since = 0; // it is open; 0: it is not
};

// SteamVR's own program for such wishes (bin/<system>/vrcmd in its folder), run beside the app. Linux only.
class SteamVrTool {
public:
	~SteamVrTool() { End(); }

	// `instead`: a folder in place of SteamVR's own; empty: that one. False: there is none, or SteamVR is not the headset's software.
	bool Find(const std::filesystem::path& instead);
	// `wish`: one word for it. Does not wait. False: the last one has not ended yet, or there is none.
	bool Ask(const char* wish);
	// How the last one ended, once; empty: nothing new.
	std::string News();
	void End();

private:
	std::filesystem::path m_tool;
	std::thread           m_thread;
	std::atomic<bool>     m_stop = false;
	std::atomic<bool>     m_ends = false; // it has
	std::string           m_news; // the thread's until then
};

// The folder that SteamVR has written into its list of paths (openvrpaths.vrpath). Empty: none that is there.
std::filesystem::path SteamVrFolder(const std::filesystem::path& list);

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_STEAMVRMENU_H_
