#ifndef KYTYLINK_APP_SYSTEM_STEAMSHORTCUTS_H_
#define KYTYLINK_APP_SYSTEM_STEAMSHORTCUTS_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace KytyLink {

struct SteamShortcut {
	std::string name;
	std::string program;   // its path, UTF-8 as all of this
	std::string starts_in; // the folder, with the slash at its end
	std::string icon;      // a file; empty: none
	std::string options;

};

// The bytes of Steam's shortcuts.vdf: what the player has in the library beside Steam's own. It is changed by cutting and putting in, and what belongs to other
// programs, known here or not, stays as it is, byte for byte.
class SteamShortcuts {
public:
	enum class Has : uint8_t {
		Nothing,
		Name,    // or that of our package's starter, or made of our menu's entry, or something in `own`, but it starts another program: this one has moved, or is a newer one
		Program,
	};

	// False: broken, or not such a file. No bytes at all are a list with nothing in it.
	bool Read(std::string bytes);

	// `number`: Steam's for it, by which its pictures are named; 0: it has none yet. `starts`: the path of what the entry that was found starts. `own`: our folder, if entries for what lies in it are ours
	// under any name.
	[[nodiscard]] Has Look(std::string_view name, std::string_view program, uint32_t& number, std::string* starts = nullptr, std::string_view own = {}) const;

	// In place of the one that Look finds (of which the options, the player's name for it, and all else that is not named here, stay), else as a new one at the end. It returns the number.
	uint32_t Put(const SteamShortcut& shortcut);

	[[nodiscard]] const std::string& Bytes() const { return m_bytes; }

private:
	struct Piece {
		size_t at   = 0; // 0: not there
		size_t size = 0;
	};
	struct Entry { // where its values are; the words without the zero at their end
		size_t end = 0; // its last byte
		Piece  number;
		Piece  name;
		Piece  program;
		Piece  starts_in;
		Piece  icon;
		Piece  from; // the menu's entry that it was made of
	};
	// `each` gets every entry. `end`: where another one would begin, `next`: its number in the list. False: broken.
	template <typename Each>
	bool Walk(Each each, size_t& end, uint32_t& next) const;
	bool Word(size_t& at, Piece& word) const;
	bool Value(char kind, size_t& at, int depth, Piece& value) const;
	bool ReadEntry(size_t& at, Entry& entry) const;
	Has  Find(std::string_view name, std::string_view program, std::string_view own, Entry& found) const;
	[[nodiscard]] std::string_view Of(const Piece& piece) const { return std::string_view(m_bytes).substr(piece.at, piece.size); }
	[[nodiscard]] uint32_t         NumberOf(const Entry& entry) const;
	[[nodiscard]] uint32_t         FreeNumber(const std::string& quoted, const std::string& name) const;

	std::string m_bytes;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_SYSTEM_STEAMSHORTCUTS_H_
