#include "app/system/steamShortcuts.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

using namespace std::string_view_literals;

// Each value is a byte for its kind, its name with a zero at the end, and what it is. The whole file is one map without a name.
constexpr char MAP     = 0x00;
constexpr char WORD    = 0x01; // with a zero at its end
constexpr char NUMBER  = 0x02; // 4 bytes, the lowest first
constexpr char END     = 0x08; // of a map
constexpr int  DEEPEST = 16;   // of maps in each other; Steam's are 3

constexpr std::string_view NOTHING = "\0shortcuts\0\x08\x08"sv;

char Small(char c) {
	return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// Steam has written the same names in more than one way ("Exe", "exe").
bool SameName(std::string_view a, std::string_view b) {
	return std::ranges::equal(a, b, {}, Small, Small);
}

bool SamePath(std::string_view a, std::string_view b) {
#ifdef _WIN32
	const auto as = [](char c) { return c == '/' ? '\\' : Small(c); };
	return std::ranges::equal(a, b, {}, as, as);
#else
	return a == b;
#endif
}

// A program with a blank in its path is in quotes, and options may come after them.
std::string_view PathIn(std::string_view program) {
	return program.starts_with('"') ? program.substr(1, program.find('"', 1) - 1) : program;
}

std::string Quoted(const std::string& path) {
	return '"' + path + '"';
}

std::string Bytes4(uint32_t n) {
	std::string bytes;
	for (int i = 0; i < 4; i++) {
		bytes += static_cast<char>(n >> (8 * i) & 0xff);
	}
	return bytes;
}

std::string Start(char kind, std::string_view name) {
	return kind + std::string(name) + '\0';
}

std::string WordOf(std::string_view name, std::string_view value) {
	return Start(WORD, name) + std::string(value) + '\0';
}

std::string FourOf(std::string_view name, uint32_t value) {
	return Start(NUMBER, name) + Bytes4(value);
}

uint32_t Crc32(std::string_view bytes) {
	uint32_t crc = ~0u;
	for (const char c: bytes) {
		crc ^= static_cast<uint8_t>(c);
		for (int bit = 0; bit < 8; bit++) {
			crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1)));
		}
	}
	return ~crc;
}

} // namespace

bool SteamShortcuts::Word(size_t& at, Piece& word) const {
	const size_t zero = m_bytes.find('\0', at);
	if (zero == std::string::npos) {
		return false;
	}
	word = {at, zero - at};
	at   = zero + 1;
	return true;
}

bool SteamShortcuts::Value(char kind, size_t& at, int depth, Piece& value) const {
	size_t size = 0;
	switch (kind) {
		case MAP:
			if (depth == DEEPEST) {
				return false;
			}
			while (at < m_bytes.size()) {
				const char inner = m_bytes[at++];
				if (inner == END) {
					return true;
				}
				if (Piece ignored; !Word(at, ignored) || !Value(inner, at, depth + 1, ignored)) {
					return false;
				}
			}
			return false;
		case WORD: return Word(at, value);
		case NUMBER:
		case 0x03: // a fraction,
		case 0x04: // an address,
		case 0x06: // a colour
			size = 4;
			break;
		case 0x07: // and longer numbers
		case 0x0A: size = 8; break;
		default: return false;
	}
	if (m_bytes.size() - at < size) {
		return false;
	}
	value = {at, size};
	at += size;
	return true;
}

bool SteamShortcuts::ReadEntry(size_t& at, Entry& entry) const {
	entry = {};
	while (at < m_bytes.size()) {
		const char kind = m_bytes[at++];
		if (kind == END) {
			entry.end = at - 1;
			return true;
		}
		Piece name;
		Piece value;
		if (!Word(at, name) || !Value(kind, at, 1, value)) {
			return false;
		}
		const std::array<std::pair<std::string_view, Piece*>, 5> words = {
		    {{"appname", &entry.name}, {"exe", &entry.program}, {"startdir", &entry.starts_in}, {"icon", &entry.icon}, {"shortcutpath", &entry.from}}};
		for (const auto& [wanted, piece]: words) {
			if (kind == WORD && piece->at == 0 && SameName(Of(name), wanted)) {
				*piece = value;
			}
		}
		if (kind == NUMBER && entry.number.at == 0 && SameName(Of(name), "appid")) {
			entry.number = value;
		}
	}
	return false;
}

template <typename Each>
bool SteamShortcuts::Walk(Each each, size_t& end, uint32_t& next) const {
	size_t at = 1;
	Piece  name;
	next = 0;
	if (m_bytes.empty() || m_bytes[0] != MAP || !Word(at, name) || !SameName(Of(name), "shortcuts")) {
		return false;
	}
	while (at < m_bytes.size()) {
		const char kind = m_bytes[at++];
		if (kind == END) {
			end = at - 1;
			return at + 1 == m_bytes.size() && m_bytes[at] == END;
		}
		Entry entry;
		if (kind != MAP || !Word(at, name) || !ReadEntry(at, entry)) {
			return false;
		}
		uint32_t number = 0; // the entries are numbered from 0 on
		for (const char c: Of(name)) {
			if (c < '0' || c > '9' || number > 100'000'000) {
				return false;
			}
			number = number * 10 + static_cast<uint32_t>(c - '0');
		}
		next = std::max(next, number + 1);
		each(entry);
	}
	return false;
}

uint32_t SteamShortcuts::NumberOf(const Entry& entry) const {
	uint32_t number = 0;
	for (size_t i = 0; i < entry.number.size; i++) {
		number |= static_cast<uint32_t>(static_cast<uint8_t>(m_bytes[entry.number.at + i])) << (8 * i);
	}
	return number;
}

bool SteamShortcuts::Read(std::string bytes) {
	m_bytes       = bytes.empty() ? std::string(NOTHING) : std::move(bytes);
	size_t   end  = 0;
	uint32_t next = 0;
	if (Walk([](const Entry&) {}, end, next)) {
		return true;
	}
	m_bytes = NOTHING;
	return false;
}

SteamShortcuts::Has SteamShortcuts::Find(std::string_view name, std::string_view program, std::string_view own, Entry& found) const {
	Has      has  = Has::Nothing;
	size_t   end  = 0;
	uint32_t next = 0;
	found         = {};
	Walk(
	    [&](const Entry& entry) {
		    const auto path  = PathIn(Of(entry.program));
		    const bool below = !own.empty() && path.size() > own.size() && path.starts_with(own) && path[own.size()] == '/';
		    const bool ours  = SameName(Of(entry.name), name) || path.ends_with("/kytylink.sh") || Of(entry.from).ends_with("/KytyLink.desktop") || below; // (its player may call it as he likes)
		    const Has  is    = SamePath(path, program) ? Has::Program : ours ? Has::Name : Has::Nothing;
		    if (is > has) {
			    has   = is;
			    found = entry;
		    }
	    },
	    end, next);
	return has;
}

SteamShortcuts::Has SteamShortcuts::Look(std::string_view name, std::string_view program, uint32_t& number, std::string* starts, std::string_view own) const {
	Entry     found;
	const Has has = Find(name, program, own, found);
	number        = NumberOf(found);
	if (has != Has::Nothing && starts != nullptr) {
		*starts = PathIn(Of(found.program));
	}
	return has;
}

// As Steam reckons it itself; the highest bit says that it is none of Steam's own titles.
uint32_t SteamShortcuts::FreeNumber(const std::string& quoted, const std::string& name) const {
	std::vector<uint32_t> taken;
	size_t                end  = 0;
	uint32_t              next = 0;
	Walk([&](const Entry& entry) { taken.push_back(NumberOf(entry)); }, end, next);
	uint32_t number = Crc32(quoted + name) | 0x80000000u;
	while (std::ranges::find(taken, number) != taken.end()) {
		number = (number + 1) | 0x80000000u;
	}
	return number;
}

uint32_t SteamShortcuts::Put(const SteamShortcut& s) {
	const std::string program   = Quoted(s.program);
	const std::string starts_in = Quoted(s.starts_in);
	Entry             old;
	size_t            end  = 0;
	uint32_t          next = 0;
	Walk([](const Entry&) {}, end, next);
	Find(s.name, s.program, {}, old);
	uint32_t number = NumberOf(old);
	number          = number != 0 ? number : FreeNumber(program, s.name);
	if (old.end == 0) {
		m_bytes.insert(end, Start(MAP, std::to_string(next)) + FourOf("appid", number) + WordOf("AppName", s.name) + WordOf("Exe", program) + WordOf("StartDir", starts_in) +
		                        WordOf("icon", s.icon) + WordOf("ShortcutPath", "") + WordOf("LaunchOptions", s.options) + FourOf("IsHidden", 0) + FourOf("AllowDesktopConfig", 1) +
		                        FourOf("AllowOverlay", 1) + FourOf("OpenVR", 0) + FourOf("Devkit", 0) + WordOf("DevkitGameID", "") + FourOf("DevkitOverrideAppID", 0) +
		                        FourOf("LastPlayTime", 0) + WordOf("FlatpakAppID", "") + Start(MAP, "tags") + END + END);
		return number;
	}
	struct Change {
		Piece       where;
		std::string value;
		std::string whole; // with its name, when there is none
	};
	std::vector<Change> changes = {{old.number, Bytes4(number), FourOf("appid", number)},
	                               {old.program, program, WordOf("Exe", program)},
	                               {old.starts_in, starts_in, WordOf("StartDir", starts_in)},
	                               {old.icon, s.icon, WordOf("icon", s.icon)}};
	for (auto& c: changes) {
		if (c.where.at == 0) {
			c.where = {old.end, 0};
			c.value = c.whole;
		}
	}
	std::ranges::stable_sort(changes, std::ranges::greater(), [](const Change& c) { return c.where.at; }); // from behind: the places before stay right
	for (const auto& c: changes) {
		m_bytes.replace(c.where.at, c.where.size, c.value);
	}
	return number;
}

} // namespace KytyLink
