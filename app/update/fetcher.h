#ifndef KYTYLINK_APP_UPDATE_FETCHER_H_
#define KYTYLINK_APP_UPDATE_FETCHER_H_

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace KytyLink {

// Gets a file from the internet, by HTTPS and with what the system has for it: one file for each system. A request has the address, the host's name, "KytyLink" as the program's name, and what HTTP itself
// needs; no version, nothing of the device or the user, and no cookies, which are not kept either. It may be sent on three times, and only to HTTPS.
class Fetcher {
public:
	enum class Got : uint8_t {
		All,
		NoConnection, // or it broke off, or whoever answered has no good certificate
		NotThere,     // the server is, and has no such file
		TooLarge,     // more than `most`
		NotTaken,     // `take` said no
		Stopped
	};
	using Take = std::function<bool(std::span<const uint8_t> piece)>;

	virtual ~Fetcher() = default;
	// In the thread that asks, until all of it is here; `take` is called there too. `stop` ends it within a tenth of a second.
	virtual Got Get(const std::string& address, uint64_t most, const Take& take, const std::atomic<bool>& stop) = 0;
};

struct FetcherSettings {
	// For tests alone, and nothing outside of the program can set them.
	bool        plain = false; // HTTP as well, for a server on this machine
	std::string trusts;        // Linux: a file with the certificates that count, in place of the system's
	std::string program;       // Linux: in place of the system's curl
};

// Null: this system has nothing for it (on Linux: no curl).
std::unique_ptr<Fetcher> MakeFetcher(const FetcherSettings& settings = {});

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_FETCHER_H_
