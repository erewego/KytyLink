#include "app/system/steamAccount.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace KytyLink {

namespace {

enum class Token : uint8_t { Word, Open, Close, End };

Token Next(std::string_view text, size_t& at, std::string& word) {
	word.clear();
	at = std::min(text.find_first_not_of(" \t\r\n", at), text.size());
	if (at == text.size()) {
		return Token::End;
	}
	const char first = text[at++];
	if (first == '{' || first == '}') {
		return first == '{' ? Token::Open : Token::Close;
	}
	if (first != '"') {
		return Token::End; // (Steam puts every word in quotes)
	}
	for (; at < text.size(); at++) {
		if (text[at] == '"') {
			at++;
			return Token::Word;
		}
		at += text[at] == '\\' && at + 1 < text.size() ? 1 : 0;
		word += text[at];
	}
	return Token::End;
}

bool Is(std::string_view word, std::string_view small) {
	return std::ranges::equal(word, small, {}, [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
}

// 0: it is none, or too long.
uint64_t Number(std::string_view text) {
	uint64_t number = 0;
	for (const char c: text) {
		if (c < '0' || c > '9' || text.size() > 19) {
			return 0;
		}
		number = number * 10 + static_cast<uint64_t>(c - '0');
	}
	return number;
}

} // namespace

std::string SteamAccountOf(std::string_view login_users) {
	struct Account {
		uint32_t id     = 0;
		bool     recent = false;
		uint64_t time   = 0;
	};
	Account     best;
	Account     now;
	int         depth = 0;
	size_t      at    = 0;
	std::string name; // that waits for its value
	std::string word;
	for (Token token = Next(login_users, at, word); token != Token::End; token = Next(login_users, at, word)) {
		if (token == Token::Open) {
			depth++;
			now = depth == 2 ? Account {.id = static_cast<uint32_t>(Number(name))} : now; // the folder's name is the lower half
			name.clear();
		} else if (token == Token::Close) {
			if (depth-- == 2 && now.id != 0 && (best.id == 0 || (now.recent != best.recent ? now.recent : now.time > best.time))) {
				best = now;
			}
			name.clear();
		} else if (name.empty()) {
			name = word;
		} else {
			// Steam has not written the first of them for some time: then the last to sign in is the one with the latest time.
			now.recent = Is(name, "mostrecent") && depth == 2 ? word == "1" : now.recent;
			now.time   = Is(name, "timestamp") && depth == 2 ? Number(word) : now.time;
			name.clear();
		}
	}
	return best.id != 0 ? std::to_string(best.id) : "";
}

std::string NewestSteamAccount(const std::filesystem::path& userdata) {
	std::string                     best;
	std::filesystem::file_time_type best_time;
	std::error_code                 error;
	for (std::filesystem::directory_iterator at(userdata, error), end; !error && at != end; at.increment(error)) {
		const auto        text = at->path().filename().u8string();
		const std::string name(text.begin(), text.end());
		if (Number(name) == 0) { // (0 is nobody's)
			continue;
		}
		std::error_code none;
		const auto      time = std::filesystem::last_write_time(at->path() / "config" / "localconfig.vdf", none);
		if (!none && (best.empty() || time > best_time)) {
			best      = name;
			best_time = time;
		}
	}
	return best;
}

} // namespace KytyLink
