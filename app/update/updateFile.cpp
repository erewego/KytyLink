#include "app/update/updateFile.h"

#include <algorithm>
#include <charconv>

namespace KytyLink {

namespace {
constexpr std::string_view LOOKED    = "looked ";
constexpr std::string_view BACK      = "back ";
constexpr std::string_view GONE      = "gone 1";
constexpr std::string_view SIGNATURE = "signature ";
constexpr std::string_view TEXT      = "release\n"; // and all behind it

bool ReadTime(std::string_view text, uint64_t& time) {
	uint64_t   is   = 0;
	const auto read = std::from_chars(text.data(), text.data() + text.size(), is);
	const bool good = read.ec == std::errc() && read.ptr == text.data() + text.size();
	time            = good ? is : time;
	return good;
}
} // namespace

UpdateFile UpdateFile::Read(std::string_view bytes) {
	UpdateFile file;
	bool       has_signature = false;
	while (!bytes.empty()) {
		if (bytes.starts_with(TEXT)) {
			bytes.remove_prefix(TEXT.size());
			if (has_signature && bytes.size() <= MOST_RELEASE_BYTES) {
				file.text = bytes;
			}
			break;
		}
		const auto line = bytes.substr(0, bytes.find('\n'));
		bytes.remove_prefix(std::min(line.size() + 1, bytes.size()));
		if (line.starts_with(LOOKED)) {
			ReadTime(line.substr(LOOKED.size()), file.looked_s);
		} else if (line.starts_with(BACK)) {
			ReadTime(line.substr(BACK.size()), file.back_s);
		} else if (line == GONE) {
			file.gone = true;
		} else if (line.starts_with(SIGNATURE)) {
			has_signature = ReadHex(line.substr(SIGNATURE.size()), file.signature);
		}
	}
	return file;
}

std::string UpdateFile::Bytes() const {
	std::string bytes = std::string(LOOKED) + std::to_string(looked_s) + "\n";
	if (back_s != 0) {
		bytes += std::string(BACK) + std::to_string(back_s) + "\n";
	}
	if (!text.empty()) {
		bytes += gone ? std::string(GONE) + "\n" : "";
		constexpr char DIGITS[] = "0123456789abcdef";
		bytes += SIGNATURE;
		for (const uint8_t byte: signature) {
			bytes += DIGITS[byte >> 4u];
			bytes += DIGITS[byte & 15u];
		}
		bytes += "\n" + std::string(TEXT) + text;
	}
	return bytes;
}

bool UpdateFile::Follow(uint64_t now_s) {
	const uint64_t before = back_s;
	if (now_s >= looked_s) {
		back_s = 0;
	} else if (back_s == 0 || now_s < back_s) {
		back_s = std::max<uint64_t>(now_s, 1);
	}
	return back_s != before;
}

bool UpdateFile::IsDue(uint64_t now_s) const {
	return now_s >= looked_s ? looked_s == 0 || now_s - looked_s >= DAY_S : back_s != 0 && now_s >= back_s && now_s - back_s >= DAY_S;
}

void UpdateFile::Looks(uint64_t now_s) {
	looked_s = std::max<uint64_t>(now_s, 1);
	back_s   = 0;
}

std::optional<Release> UpdateFile::Found(std::span<const ReleaseKey> keys) const {
	return !text.empty() && IsSigned(text, signature, keys) ? ReadRelease(text) : std::nullopt;
}

} // namespace KytyLink
