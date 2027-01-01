// Linux, a Steam Deck and a Steam Frame: the system's own curl, as another program. So the system's certificates count, and its updates come without us.
#include "app/update/child.h"
#include "app/update/fetcher.h"

#include <cstdlib>
#include <string_view>
#include <unistd.h>
#include <utility>

namespace KytyLink {

namespace {

// Never the first one in PATH: who knows what that is. The last is where NixOS has it.
constexpr const char* PLACES[] = {"/usr/bin/curl", "/bin/curl", "/run/current-system/sw/bin/curl"};

class CurlFetcher final: public Fetcher {
public:
	explicit CurlFetcher(FetcherSettings settings): m_settings(std::move(settings)) {}

	Got Get(const std::string& address, uint64_t most, const Take& take, const std::atomic<bool>& stop) override {
		const char* const protocols = m_settings.plain ? "=http,https" : "=https";
		Child             curl;
		// As in packages/frame/install.sh. -q, the first: it reads no file of the user's with options. It keeps no cookies unless it is told to.
		curl.words = {m_settings.program, "-q", "--silent", "--fail", "--globoff", "--proto", protocols, "--location", "--proto-redir", protocols, "--max-redirs", "3", "--connect-timeout", "20", "--speed-limit", "1000",
		              "--speed-time", "30", "--max-filesize", std::to_string(most), "--user-agent", "KytyLink", "--write-out", "%{stderr}%{http_code}"};
		if (!m_settings.trusts.empty()) {
			curl.words.insert(curl.words.end(), {"--cacert", m_settings.trusts});
		}
		curl.words.insert(curl.words.end(), {"--", address});
		// Only how this network gets out. Steam and an AppImage have libraries of their own in the rest, which the system's program must not take.
		for (const char* name: {"http_proxy", "https_proxy", "HTTPS_PROXY", "all_proxy", "ALL_PROXY", "no_proxy", "NO_PROXY"}) {
			if (const char* is = std::getenv(name); is != nullptr) {
				curl.variables.push_back(std::string(name) + "=" + is);
			}
		}
		uint64_t all   = 0;
		bool     large = false;
		curl.out       = [&](std::span<const uint8_t> piece) {
			all += piece.size();
			large = all > most; // (it knows that before only when the server says how much it will be)
			return !large && take(piece);
		};
		const int over = curl.Run(stop);
		if (curl.stopped) {
			return Got::Stopped;
		}
		constexpr int TOO_LARGE = 63;
		if (large || over == TOO_LARGE) {
			return Got::TooLarge;
		}
		if (curl.refused) {
			return Got::NotTaken;
		}
		if (over == 0) {
			return Got::All;
		}
		const std::string_view answer = curl.says;
		return answer == "404" || answer == "410" ? Got::NotThere : Got::NoConnection;
	}

private:
	const FetcherSettings m_settings;
};

} // namespace

std::unique_ptr<Fetcher> MakeFetcher(const FetcherSettings& settings) {
	auto with = settings;
	for (const char* place: PLACES) {
		if (with.program.empty() && access(place, X_OK) == 0) {
			with.program = place;
		}
	}
	return with.program.empty() ? nullptr : std::make_unique<CurlFetcher>(std::move(with));
}

} // namespace KytyLink
