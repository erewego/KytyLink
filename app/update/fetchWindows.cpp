// Windows: WinHTTP, which is a part of it. It takes the system's certificates and the way out of this network that the system has set.
#include "app/update/fetcher.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

constexpr DWORD LOOK_MS = 50;

// The asynchronous kind, because only there a request can be ended while it waits. What it has to say comes in threads of the system's, one at a time; the one that asks waits for it.
//
// The system writes into this until it has said that the request is closed, and nobody knows how long that takes, as with a name server that does not answer. Whoever asks does not wait for it: the last of the two
// that lets go of this deletes it.
struct Waits {
	HANDLE               news   = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	std::atomic<bool>    failed = false;
	std::atomic<DWORD>   bytes  = 0;
	std::atomic<int>     held   = 1; // by the one that asks, and by the system
	std::vector<uint8_t> room   = std::vector<uint8_t>(size_t {64} << 10u);

	Waits() = default;
	~Waits() { news != nullptr ? CloseHandle(news) : 0; }
	Waits(const Waits&)            = delete;
	Waits& operator=(const Waits&) = delete;
};

void LetGo(Waits* waits) {
	if (waits->held.fetch_sub(1) == 1) {
		delete waits;
	}
}

void CALLBACK Hear(HINTERNET, DWORD_PTR context, DWORD what, void*, DWORD bytes) {
	auto* const waits = reinterpret_cast<Waits*>(context);
	if (waits == nullptr) {
		return;
	}
	switch (what) {
		case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: waits->failed = true; SetEvent(waits->news); break;
		case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: waits->bytes = bytes; SetEvent(waits->news); break;
		case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
		case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: SetEvent(waits->news); break;
		case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: LetGo(waits); break; // the last one
		default: break;
	}
}

struct Handle {
	HINTERNET is = nullptr;

	explicit Handle(HINTERNET from): is(from) {}
	~Handle() { Close(); }
	Handle(const Handle&)            = delete;
	Handle& operator=(const Handle&) = delete;
	void Close() { is != nullptr ? WinHttpCloseHandle(std::exchange(is, nullptr)) : 0; }
};

class WindowsFetcher final: public Fetcher {
public:
	explicit WindowsFetcher(const FetcherSettings& settings): m_plain(settings.plain) {}

	Got Get(const std::string& address, uint64_t most, const Take& take, const std::atomic<bool>& stop) override {
		const std::wstring wide(address.begin(), address.end()); // (an address has ASCII only)
		URL_COMPONENTS     parts = {};
		parts.dwStructSize       = sizeof(parts);
		parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
		if (WinHttpCrackUrl(wide.c_str(), 0, 0, &parts) == 0 || (parts.nScheme != INTERNET_SCHEME_HTTPS && !m_plain)) {
			return Got::NoConnection;
		}
		const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
		const std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength + size_t {parts.dwExtraInfoLength});

		const std::unique_ptr<Waits, decltype(&LetGo)> waits(new Waits, LetGo);
		Handle session(WinHttpOpen(L"KytyLink", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC));
		if (session.is == nullptr || waits->news == nullptr) {
			return Got::NoConnection;
		}
		WinHttpSetTimeouts(session.is, 20000, 20000, 30000, 30000);
		Handle connection(WinHttpConnect(session.is, host.c_str(), parts.nPort, 0));
		Handle request(connection.is == nullptr ? nullptr : WinHttpOpenRequest(connection.is, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
		if (request.is == nullptr) {
			return Got::NoConnection;
		}
		DWORD      without  = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
		DWORD      sent_on  = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
		DWORD      times    = 3;
		auto       self     = reinterpret_cast<DWORD_PTR>(waits.get());
		const bool set      = WinHttpSetOption(request.is, WINHTTP_OPTION_DISABLE_FEATURE, &without, sizeof(without)) != 0 && WinHttpSetOption(request.is, WINHTTP_OPTION_REDIRECT_POLICY, &sent_on, sizeof(sent_on)) != 0 &&
		                 WinHttpSetOption(request.is, WINHTTP_OPTION_MAX_HTTP_AUTOMATIC_REDIRECTS, &times, sizeof(times)) != 0 && WinHttpSetOption(request.is, WINHTTP_OPTION_CONTEXT_VALUE, &self, sizeof(self)) != 0;
		if (!set) {
			return Got::NoConnection;
		}
		waits->held++;
		if (WinHttpSetStatusCallback(request.is, Hear, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK) {
			waits->held--;
			return Got::NoConnection;
		}
		return Ask(request.is, *waits, most, take, stop);
	}

private:
	// False: it failed, or `stop`.
	static bool Wait(Waits& waits, const std::atomic<bool>& stop) {
		while (!stop) {
			if (WaitForSingleObject(waits.news, LOOK_MS) == WAIT_OBJECT_0) {
				return !waits.failed;
			}
		}
		return false;
	}

	static Got Ask(HINTERNET request, Waits& waits, uint64_t most, const Take& take, const std::atomic<bool>& stop) {
		const auto broke = [&stop] { return stop ? Got::Stopped : Got::NoConnection; };
		if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, reinterpret_cast<DWORD_PTR>(&waits)) == 0 || !Wait(waits, stop) || WinHttpReceiveResponse(request, nullptr) == 0 || !Wait(waits, stop)) {
			return broke();
		}
		DWORD status = 0;
		DWORD size   = sizeof(status);
		if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) == 0 || status != HTTP_STATUS_OK) {
			return status == HTTP_STATUS_NOT_FOUND || status == HTTP_STATUS_GONE ? Got::NotThere : Got::NoConnection;
		}
		auto& room = waits.room;
		for (uint64_t all = 0;;) {
			if (WinHttpReadData(request, room.data(), static_cast<DWORD>(room.size()), nullptr) == 0 || !Wait(waits, stop)) {
				return broke();
			}
			const DWORD bytes = waits.bytes;
			if (bytes == 0) {
				return Got::All; // (one that was cut off is a failure when the server has said how long it is, and else the caller's to see)
			}
			all += bytes;
			if (all > most) {
				return Got::TooLarge;
			}
			if (!take(std::span(room).first(bytes))) {
				return Got::NotTaken;
			}
		}
	}

	const bool m_plain;
};

} // namespace

std::unique_ptr<Fetcher> MakeFetcher(const FetcherSettings& settings) {
	return std::make_unique<WindowsFetcher>(settings);
}

} // namespace KytyLink
