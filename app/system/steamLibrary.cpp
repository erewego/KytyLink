#include "app/system/steamLibrary.h"

#include "app/system/steamAccount.h"
#include "app/system/steamShortcuts.h"
#include "transport/ownFile.h"

#include <array>
#include <fstream>
#include <span>
#include <vector>

// packages/steam-art (part.cmake)
extern const unsigned char STEAM_UPRIGHT[];
extern const size_t        STEAM_UPRIGHT_BYTES;
extern const unsigned char STEAM_WIDE[];
extern const size_t        STEAM_WIDE_BYTES;
extern const unsigned char STEAM_HERO[];
extern const size_t        STEAM_HERO_BYTES;
extern const unsigned char STEAM_LOGO[];
extern const size_t        STEAM_LOGO_BYTES;
extern const unsigned char STEAM_ICON[];
extern const size_t        STEAM_ICON_BYTES;

namespace KytyLink {

namespace {

constexpr const char* NAME      = "KytyLink";
constexpr const char* BACKUP    = "shortcuts-before-kytylink.vdf";
constexpr uint64_t    LOOK_US   = 1000000;
constexpr uint64_t    MOST_LIST = 32u << 20; // a list of some thousand entries is one or two
constexpr uint64_t    MOST_USER = 1u << 20;

std::string Text(const std::filesystem::path& path) {
	const auto text = path.u8string();
	return {text.begin(), text.end()};
}

bool IsThere(const std::filesystem::path& path) {
	std::error_code error;
	return std::filesystem::symlink_status(path, error).type() != std::filesystem::file_type::not_found;
}

// One that is not there is empty.
bool ReadFile(const std::filesystem::path& path, uint64_t most, std::string& bytes, Error& error) {
	bytes.clear();
	if (!IsThere(path)) {
		return true;
	}
	std::error_code none;
	const uint64_t  size = IsOwnFile(path) ? std::filesystem::file_size(path, none) : most + 1;
	if (none || size > most) {
		error.Set("Steam's file is a link, not this user's, or too large");
		return false;
	}
	bytes.resize(static_cast<size_t>(size));
	std::ifstream in(path, std::ios::binary);
	if (!in.read(bytes.data(), static_cast<std::streamsize>(size)) || in.peek() != std::ifstream::traits_type::eof()) {
		error.Set("Steam's file cannot be read");
		return false;
	}
	return true;
}

// It takes away what it has made, unless all went well.
class Pictures {
public:
	explicit Pictures(std::filesystem::path folder): m_folder(std::move(folder)) {}
	~Pictures() {
		std::error_code ignored;
		for (const auto& file: m_made) {
			std::filesystem::remove(file, ignored);
		}
	}
	Pictures(const Pictures&)            = delete;
	Pictures& operator=(const Pictures&) = delete;

	void               Keep() { m_made.clear(); }
	[[nodiscard]] bool AreNew() const { return !m_made.empty(); }

	// Without `anew` only those that are missing: the player may have others.
	bool Write(uint32_t number, bool anew, bool icon, Error& error) {
		if (!IsThere(m_folder)) {
			std::error_code failed;
			std::filesystem::create_directory(m_folder, failed);
			m_made.push_back(m_folder); // (removed last, and only if it is empty)
		}
		if (!IsOwnFolder(m_folder)) {
			error.Set("Steam's folder for pictures is a link, not this user's, or cannot be made");
			return false;
		}
		struct Picture {
			const char*              end;
			std::span<const uint8_t> bytes;
		};
		const std::array<Picture, 5> all = {{{"p.png", {STEAM_UPRIGHT, STEAM_UPRIGHT_BYTES}},
		                                     {".png", {STEAM_WIDE, STEAM_WIDE_BYTES}},
		                                     {"_hero.png", {STEAM_HERO, STEAM_HERO_BYTES}},
		                                     {"_logo.png", {STEAM_LOGO, STEAM_LOGO_BYTES}},
		                                     {"_icon.png", {STEAM_ICON, STEAM_ICON_BYTES}}}};
		for (const auto& picture: std::span(all).first(icon ? 5 : 4)) {
			const auto file  = m_folder / (std::to_string(number) + picture.end);
			const bool there = IsThere(file);
			if (there && !anew) {
				continue;
			}
			if (!WriteOwnFile(file, picture.bytes, true, error)) {
				return false;
			}
			if (!there) {
				m_made.insert(m_made.begin(), file);
			}
		}
		return true;
	}

private:
	std::filesystem::path              m_folder;
	std::vector<std::filesystem::path> m_made;
};

class Library final: public SteamLibrary {
public:
	explicit Library(SteamHere here): m_here(std::move(here)) {
		if (m_here.from_it) {
			m_entry = SteamEntry::There;
			m_news  = "it has started this app";
			return;
		}
		SteamShortcuts list;
		uint32_t       number = 0;
		Error          why;
		Look(list, number, why);
		m_news = why.Any()                       ? why.Text()
		         : m_entry == SteamEntry::There ? "this app is in its library"
		         : m_entry == SteamEntry::Moved ? "this app is in its library, from another place"
		                                        : "this app is not in its library";
	}

	void Add() override {
		if ((m_entry != SteamEntry::Missing && m_entry != SteamEntry::Moved) || m_step == SteamStep::Asked) {
			return;
		}
		if (m_here.ask == nullptr) {
			Write();
		} else if (m_entry == SteamEntry::Moved && m_here.lead != nullptr) {
			Lead();
		} else if (Error error; m_here.ask(m_here, error)) {
			m_step = SteamStep::Asked;
			m_news = "it runs and was asked to take this app";
		} else {
			Fail(error);
		}
	}

	void Follow(uint64_t now_us) override {
		if ((m_step != SteamStep::CloseFirst && m_step != SteamStep::Asked) || now_us < m_look_at) {
			return;
		}
		m_look_at = now_us + LOOK_US;
		if (m_step == SteamStep::Asked) {
			FollowAsked();
		} else if (!m_here.runs()) {
			Write();
		}
	}

	void AddPictures() override {
		SteamShortcuts list;
		uint32_t       number = 0;
		Error          error;
		if (Look(list, number, error) && m_entry == SteamEntry::There && !PicturesFor(number, error)) {
			m_news = std::string("no pictures: ") + error.Text();
		}
	}

private:
	void Fail(const Error& error) {
		m_step = SteamStep::Failed;
		m_news = std::string("nothing was changed: ") + error.Text();
	}

	// The list, and what of this app is in it. False: `error` says why there is no list; m_entry says whether that may change.
	bool Look(SteamShortcuts& list, uint32_t& number, Error& error) {
		m_entry             = SteamEntry::NoSteam;
		m_starts.clear();
		m_number = 0;
		const auto userdata = m_here.folder / "userdata";
		if (m_here.folder.empty() || !IsOwnFolder(userdata)) {
			error.Set("there is none of this user's");
			return false;
		}
		const std::string program = Text(m_here.program);
		if (program.empty() || program.find('"') != std::string::npos) {
			error.Set("this app lies where Steam could not start it the next time");
			return false;
		}
		std::string text;
		if (Error ignored; !ReadFile(m_here.folder / "config" / "loginusers.vdf", MOST_USER, text, ignored)) {
			text.clear();
		}
		std::string account = SteamAccountOf(text);
		account             = account.empty() ? NewestSteamAccount(userdata) : account;
		m_config            = userdata / account / "config";
		if (account.empty() || !IsOwnFolder(userdata / account) || !IsOwnFolder(m_config)) {
			error.Set("the account that signed in last has no folder of this user's");
			return false;
		}
		m_entry = SteamEntry::Missing;
		if (!ReadFile(m_config / "shortcuts.vdf", MOST_LIST, text, error)) {
			return false;
		}
		if (!list.Read(std::move(text))) {
			error.Set("its list of other programs is broken");
			return false;
		}
		const auto has = list.Look(NAME, program, number, &m_starts, Text(m_here.own));
		m_number       = number;
		m_entry        = has == SteamShortcuts::Has::Program || (has == SteamShortcuts::Has::Name && LeadsHere()) ? SteamEntry::There
		                 : has == SteamShortcuts::Has::Name                                                       ? SteamEntry::Moved
		                                                                                                          : SteamEntry::Missing;
		return true;
	}

	// The entry has another path, but starts this app all the same: there is a link to it, or Steam has written down another way than ours to start it: something else of the package, or the menu's entry
	// that it was given (AskSteam).
	[[nodiscard]] bool LeadsHere() const {
		std::error_code none;
		std::error_code neither;
		const auto      there   = m_here.lead != nullptr ? std::filesystem::canonical(m_starts, none) : std::filesystem::path();
		const auto      program = std::filesystem::canonical(m_here.program, neither);
		if (there.empty() || none || neither) {
			return false;
		}
		return there == program || Text(there).starts_with(Text(program.parent_path() / "")) || there == std::filesystem::canonical(m_here.own / "KytyLink.desktop", none);
	}

	void Lead() {
		SteamShortcuts list;
		uint32_t       number = 0;
		Error          error;
		m_step = SteamStep::None;
		if (!Look(list, number, error) || (m_entry == SteamEntry::Moved && !m_here.lead(m_starts, m_here, error))) {
			Fail(error);
		} else if (m_entry == SteamEntry::Moved) {
			m_entry = SteamEntry::There;
			m_news  = "the entry in its library leads to this app now";
			AddPictures();
		}
	}

	void Write() {
		if (m_here.runs()) {
			m_news = m_step == SteamStep::CloseFirst ? "" : "it runs, and this waits for its end";
			m_step = SteamStep::CloseFirst;
			return;
		}
		m_step = SteamStep::None;
		SteamShortcuts list;
		uint32_t       number = 0;
		Error          error;
		if (!Look(list, number, error)) { // (it may have changed since the start)
			Fail(error);
			return;
		}
		if (m_entry == SteamEntry::There) {
			m_news = "this app was in its library already";
			return;
		}
		const std::string   before = list.Bytes();
		const bool          moved  = m_entry == SteamEntry::Moved;
		const auto          grid   = m_config / "grid";
		const std::string   place  = Text(m_here.program.parent_path() / ""); // with the slash
		SteamShortcut       wanted {.name = NAME, .program = Text(m_here.program), .starts_in = place, .icon = Text(m_here.program), .options = m_here.options};
#ifndef _WIN32 // there the program has its icon in it
		// By its number, which is known only when it is in the list.
		{
			SteamShortcuts trial = list;
			wanted.icon          = Text(grid / (std::to_string(trial.Put(wanted)) + "_icon.png"));
		}
#endif
		number = list.Put(wanted);
		Pictures   pictures(grid);
		const auto file      = m_config / "shortcuts.vdf";
		const bool was_there = IsThere(file);
#ifdef _WIN32
		constexpr bool ICON = false;
#else
		constexpr bool ICON = true;
#endif
		const auto      bytes = [](const std::string& s) { return std::span(reinterpret_cast<const uint8_t*>(s.data()), s.size()); };
		std::error_code ignored;
		const auto      rights = std::filesystem::status(file, ignored).permissions();
		if (!pictures.Write(number, !moved, ICON, error) || (was_there && !WriteOwnFile(m_config / BACKUP, bytes(before), true, error))) {
			Fail(error);
			return;
		}
		if (m_here.runs()) { // it was started just now
			m_step = SteamStep::CloseFirst;
			return;
		}
		if (!WriteOwnFile(file, bytes(list.Bytes()), true, error)) {
			Fail(error);
			return;
		}
		pictures.Keep();
		if (was_there) {
			std::filesystem::permissions(file, rights, ignored);
		}
		if (m_here.runs()) { // and has perhaps read the list before: looked at again when it ends
			m_step = SteamStep::CloseFirst;
			return;
		}
		m_entry = SteamEntry::There;
		m_news  = moved ? "the entry in its library starts this app now" : "this app was put into its library";
	}

	// Whether and when a Steam that runs writes the new entry down is up to it.
	void FollowAsked() {
		SteamShortcuts list;
		uint32_t       number = 0;
		Error          error;
		if (!Look(list, number, error) || m_entry != SteamEntry::There) {
			m_entry = m_entry == SteamEntry::NoSteam ? SteamEntry::Missing : m_entry; // (it is there: it was asked)
			return;
		}
		m_step = SteamStep::None;
		m_news = PicturesFor(number, error) ? "it has taken this app into its library" : std::string("it has taken this app into its library, without pictures: ") + error.Text();
	}

	bool PicturesFor(uint32_t number, Error& error) {
		Pictures pictures(m_config / "grid");
		if (number == 0 || !pictures.Write(number, false, false, error)) {
			return false;
		}
		m_pictures_wait = m_pictures_wait || (pictures.AreNew() && m_here.runs());
		pictures.Keep();
		return true;
	}

	SteamHere             m_here;
	std::filesystem::path m_config; // of the account
	uint64_t              m_look_at = 0;
};

} // namespace

std::unique_ptr<SteamLibrary> MakeSteamLibrary(const SteamHere& here) {
	return std::make_unique<Library>(here);
}

} // namespace KytyLink
