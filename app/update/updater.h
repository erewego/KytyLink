#ifndef KYTYLINK_APP_UPDATE_UPDATER_H_
#define KYTYLINK_APP_UPDATE_UPDATER_H_

#include "app/ui/data.h"
#include "app/update/fetcher.h"
#include "app/update/place.h"
#include "app/update/release.h"
#include "app/update/updateFile.h"
#include "session/thread.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace KytyLink {

// Where KytyLink's releases are, and the only address that the app ever calls in the internet: .../latest/download/<file> leads to the newest one's, .../download/v<version>/<file> to those of a certain one.
inline constexpr const char* RELEASES = "https://github.com/erewego/KytyLink/releases";

struct UpdaterSettings {
	std::vector<ReleaseKey>   keys;                  // KeysHere()
	std::string               releases = RELEASES;
	AppVersion                own;
	std::filesystem::path     folder;                // for UpdateFile; it has to be there
	std::function<uint64_t()> now_s;                 // the system's clock, seconds since 1970. None: that one
	uint64_t                  first_us = 5'000'000;  // after the start: the app has better things to do, and who switches it off at the first start is in time
	uint64_t                  again_us = 60'000'000; // so often it is looked whether the day is over
};

// Looks once a day for a newer KytyLink, and puts it in this one's place when the player wants it. All of that in a thread of its own: no other one waits for a network or a disk, but for the End.
class Updater {
public:
	Updater(UpdaterSettings settings, std::unique_ptr<Fetcher> fetcher, std::unique_ptr<UpdatePlace> place);
	~Updater() { End(); }
	Updater(const Updater&)            = delete;
	Updater& operator=(const Updater&) = delete;

	// False: there is no key, no way into the internet, or no thread, and State stays NotHere. It does nothing before Set has said that it may.
	bool Begin();
	void End(); // within some tenths of a second, whatever it is at

	// With each refresh. `looks`: the setting; when it is off nothing asks the internet for anything. `may`: UpdateState::may; while it is off neither, and a look that is due waits. A request that is on its way ends with
	// either. A look that ended so counts as the day's.
	void Set(bool looks, bool may);
	void Update(); // the player has pressed it

	[[nodiscard]] UpdateState State() const;
	// Once, when the newer one is in its place, no title is open and the player has asked for it: the app ends then, and StartInstead starts that program.
	[[nodiscard]] bool                  TakeStartsAgain();
	[[nodiscard]] std::filesystem::path Program() const { return m_place->Program(); }
	// For the log; empty: nothing new.
	std::string TakeNews();

private:
	enum class At : uint8_t { Nothing, Look, Download, Swap };

	void Run();
	void Look();
	void Install();
	UpdateFault Download(const Release& release, const ReleasePackage& package);
	// False: it may not be now. `m_stop` is for what begins.
	bool BeginAt(At at);
	void EndAt();
	void Show(UpdateStep step, UpdateFault fault = UpdateFault::None);
	void ShowFound(const std::optional<Release>& found);
	void Tell(const std::string& news);
	[[nodiscard]] UpdateFile Read() const;
	bool                     Write(const UpdateFile& file) const;
	[[nodiscard]] bool       IsNewer(const std::optional<Release>& found) const; // than this one, and it has something for this system
	[[nodiscard]] uint64_t   Clock() const;

	const UpdaterSettings              m_settings;
	const std::unique_ptr<Fetcher>     m_fetcher;
	const std::unique_ptr<UpdatePlace> m_place;
	Thread                             m_thread;
	std::atomic<bool>                  m_stop = false; // what it is at

	mutable std::mutex      m_mutex; // for all below
	std::condition_variable m_wake;
	bool                    m_ends   = false;
	bool                    m_looks  = false;
	bool                    m_may    = false;
	bool                    m_wanted = false; // the player has pressed it, and the thread has not seen it yet
	bool                    m_again  = false; // and wants the app to start again as the new one
	At                      m_at     = At::Nothing;
	UpdateState             m_state;
	std::string             m_news;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_UPDATER_H_
