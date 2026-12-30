#include "session/keptArt.h"

#include "transport/codeExchange.h"
#include "transport/ownFile.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_surface.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <system_error>
#include <utility>

namespace KytyLink {

namespace {

namespace fs = std::filesystem;

constexpr auto LOOKED = std::chrono::hours(1); // a file that is read more often than that is not marked each time

constexpr std::array<std::pair<ArtKind, std::string_view>, ART_KINDS> KINDS = {{{ArtKind::Icon, "icon"}, {ArtKind::Background, "background"}, {ArtKind::Logo, "logo"}, {ArtKind::Start, "start"}}};
constexpr std::array<std::pair<ArtCoding, std::string_view>, 2> ENDINGS = {{{ArtCoding::Png, ".png"}, {ArtCoding::Jpeg, ".jpg"}}};
constexpr std::array<std::pair<ArtSize, std::string_view>, 2> SIZES = {{{ArtSize::Small, "small"}, {ArtSize::Large, "large"}}};

template <typename E, size_t N>
std::string_view WordOf(const std::array<std::pair<E, std::string_view>, N>& words, E what) {
	const auto at = std::ranges::find(words, what, &std::pair<E, std::string_view>::first);
	return at != words.end() ? at->second : std::string_view();
}

// The last piece of the name, which goes from it.
std::string_view TakeLast(std::string_view& name) {
	const auto at    = name.rfind('-');
	const auto piece = at == std::string_view::npos ? std::string_view() : name.substr(at + 1);
	name             = at == std::string_view::npos ? std::string_view() : name.substr(0, at);
	return piece;
}

// The last part of a path, if it is one that could be ours: else it is empty. (To make a string of any other may end the program on Windows.)
std::string Name(const fs::path& path) {
	const fs::path last = path.filename();
	std::string    name;
	for (const auto c: last.native()) {
		if (c < 0x20 || c > 0x7E) {
			return {};
		}
		name += static_cast<char>(c);
	}
	return name;
}

bool IsMark(const std::string& name) {
	return name.size() == 16 && std::ranges::all_of(name, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

template <typename Each>
void ForEach(const fs::path& folder, Each each) {
	std::error_code error;
	for (fs::directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) {
		each(*at);
	}
}

// All files in the systems' folders, and nothing that somebody else has put there.
template <typename Each>
void ForAll(const fs::path& folder, Each each) {
	ForEach(folder, [&](const fs::directory_entry& system) {
		if (!IsMark(Name(system.path()))) {
			return;
		}
		ForEach(system.path(), [&](const fs::directory_entry& file) {
			std::error_code error;
			if (const uint64_t bytes = file.file_size(error); !error && NameOf(Name(file.path()))) {
				each(file, bytes);
			}
		});
	});
}

uint32_t Number(std::span<const uint8_t, 4> bytes) {
	return uint32_t {bytes[0]} << 24u | uint32_t {bytes[1]} << 16u | uint32_t {bytes[2]} << 8u | bytes[3];
}

ArtCoding CodingOf(std::span<const uint8_t> bytes) {
	return bytes.size() > 2 && bytes[0] == 0xFF && bytes[1] == 0xD8 ? ArtCoding::Jpeg : ArtCoding::Png;
}

// As it stands in the file itself; nothing: it is no such file, or none that is whole at its two ends.
std::optional<PictureSize> SizeOfPng(std::span<const uint8_t> bytes) {
	constexpr std::array<uint8_t, 16> BEGINS = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
	if (bytes.size() < BEGINS.size() + 8 || !std::ranges::equal(bytes.first(BEGINS.size()), BEGINS)) {
		return std::nullopt;
	}
	return PictureSize {Number(bytes.subspan<16, 4>()), Number(bytes.subspan<20, 4>())};
}

std::optional<PictureSize> SizeOfJpeg(std::span<const uint8_t> bytes) {
	constexpr uint8_t MARK = 0xFF, END = 0xD9, FIRST_FRAME = 0xC0, LAST_FRAME = 0xC2; // a frame of one of the kinds that are unpacked: whole, or in several passes
	if (bytes.size() < 4 || bytes[bytes.size() - 2] != MARK || bytes.back() != END) { // (one that was cut would be unpacked as far as it goes)
		return std::nullopt;
	}
	for (size_t at = 2; at + 9 <= bytes.size() && bytes[at] == MARK;) { // from one part to the next: a mark, its kind, the size of the rest
		const uint8_t kind = bytes[at + 1];
		if (kind == MARK) { // (some are filled up with these)
			at++;
			continue;
		}
		const auto two = [&](size_t i) { return uint32_t {bytes[at + i]} << 8u | bytes[at + i + 1]; };
		if (kind >= FIRST_FRAME && kind <= LAST_FRAME) {
			return PictureSize {.width = two(7), .height = two(5)};
		}
		at += 2 + size_t {two(2)};
	}
	return std::nullopt;
}

bool ToRgba(std::span<const uint8_t> bytes, ArtCoding coding, PictureSize size, uint8_t* rgba) {
	const int width = static_cast<int>(size.width), height = static_cast<int>(size.height), row = width * 4;
	if (coding == ArtCoding::Jpeg) { // (a file of this kind has no rows: SDL takes the number of its bytes there)
		return SDL_ConvertPixels(width, height, SDL_PIXELFORMAT_MJPG, bytes.data(), static_cast<int>(bytes.size()), SDL_PIXELFORMAT_RGBA32, rgba, row);
	}
	SDL_IOStream* const from     = SDL_IOFromConstMem(bytes.data(), bytes.size());
	SDL_Surface* const  unpacked = from != nullptr ? SDL_LoadPNG_IO(from, true) : nullptr;
	SDL_Surface* const  whole    = unpacked != nullptr ? SDL_ConvertSurface(unpacked, SDL_PIXELFORMAT_RGBA32) : nullptr;
	const bool          right    = whole != nullptr && whole->w == width && whole->h == height;
	for (int y = 0; right && y < height; y++) {
		std::memcpy(rgba + static_cast<ptrdiff_t>(y) * row, static_cast<const uint8_t*>(whole->pixels) + static_cast<ptrdiff_t>(y) * whole->pitch, static_cast<size_t>(row));
	}
	SDL_DestroySurface(whole);
	SDL_DestroySurface(unpacked);
	return right;
}

} // namespace

PictureSize MostOf(ArtKind kind, ArtSize size) {
	const bool small = size == ArtSize::Small;
	if (kind == ArtKind::Icon) {
		return small ? PictureSize {256, 256} : PictureSize {512, 512};
	}
	return small ? PictureSize {1280, 720} : PictureSize {1920, 1080};
}

ArtSize SizeFor(ArtKind kind, int width, int height) {
	const auto small = MostOf(kind, ArtSize::Small);
	return width <= static_cast<int>(small.width) && height <= static_cast<int>(small.height) ? ArtSize::Small : ArtSize::Large;
}

std::string FileOf(const ArtName& name, ArtCoding coding) {
	std::array<char, 17> stamp;
	std::snprintf(stamp.data(), stamp.size(), "%016llx", static_cast<unsigned long long>(name.stamp));
	std::string file = name.title.data();
	file.append("-").append(WordOf(KINDS, name.kind)).append("-").append(WordOf(SIZES, name.size)).append("-").append(stamp.data()).append(WordOf(ENDINGS, coding));
	return file;
}

std::optional<ArtName> NameOf(const std::string& file) {
	std::string_view rest   = file;
	const auto       ending = std::ranges::find_if(ENDINGS, [&](const auto& e) { return rest.ends_with(e.second); });
	if (ending == ENDINGS.end()) {
		return std::nullopt;
	}
	rest.remove_suffix(ending->second.size());
	const auto stamp = TakeLast(rest);
	const auto size  = TakeLast(rest);
	const auto kind  = TakeLast(rest);
	ArtName    name;
	const auto at_kind = std::ranges::find(KINDS, kind, &std::pair<ArtKind, std::string_view>::second);
	const auto at_size = std::ranges::find(SIZES, size, &std::pair<ArtSize, std::string_view>::second);
	const auto read    = std::from_chars(stamp.data(), stamp.data() + stamp.size(), name.stamp, 16);
	if (at_kind == KINDS.end() || at_size == SIZES.end() || stamp.size() != 16 || read.ec != std::errc() || read.ptr != stamp.data() + stamp.size() || rest.size() >= name.title.size()) {
		return std::nullopt;
	}
	name.kind = at_kind->first;
	name.size = at_size->first;
	std::ranges::copy(rest, name.title.begin());
	return IsTitleId(name.title) ? std::optional(name) : std::nullopt;
}

bool UnpackArt(std::span<const uint8_t> bytes, PictureSize most, std::optional<PictureSize> said, TitlePicture& picture) {
	const auto coding = CodingOf(bytes);
	const auto size   = bytes.size() > MOST_ART_BYTES ? std::nullopt : coding == ArtCoding::Jpeg ? SizeOfJpeg(bytes) : SizeOfPng(bytes);
	picture           = {};
	if (!size || size->width == 0 || size->height == 0 || size->width > most.width || size->height > most.height || (said && *said != *size)) {
		return false;
	}
	std::vector<uint8_t> rgba(size_t {size->width} * size->height * 4);
	if (!ToRgba(bytes, coding, *size, rgba.data())) {
		return false;
	}
	picture = {.width = static_cast<int>(size->width), .height = static_cast<int>(size->height), .rgba = std::move(rgba)};
	return true;
}

fs::path KeptArt::FolderOf(const fs::path& folder, const PublicKey& system) {
	return folder / MarkOf(system).data();
}

bool KeptArt::Read(const fs::path& of, const ArtName& name, std::vector<uint8_t>& bytes) const {
	std::error_code error;
	fs::path        file;
	uint64_t        all = 0;
	for (const auto& [coding, ending]: ENDINGS) {
		file = of / FileOf(name, coding);
		all  = fs::file_size(file, error);
		if (!error) {
			break;
		}
	}
	if (error || all == 0 || all > MOST_ART_BYTES) {
		return false;
	}
	bytes.resize(static_cast<size_t>(all));
	size_t size = 0;
	Error  ignored;
	if (ReadOwnFile(file, bytes, size, ignored) != FileIs::Read || size != bytes.size()) {
		return false;
	}
	const auto now = fs::file_time_type::clock::now();
	if (const auto before = fs::last_write_time(file, error); !error && now - before > LOOKED) { // so MakeRoom knows
		fs::last_write_time(file, now, error);
	}
	return true;
}

void KeptArt::Store(const fs::path& of, const ArtName& name, std::span<const uint8_t> bytes) {
	const fs::path  folder = of.parent_path();
	const fs::path  file   = of / FileOf(name, CodingOf(bytes));
	std::error_code error;
	fs::create_directories(of, error);
	std::vector<fs::path> former;
	ForEach(of, [&](const fs::directory_entry& e) {
		const auto other = NameOf(Name(e.path()));
		if (other && other->title == name.title && other->kind == name.kind && other->size == name.size) {
			former.push_back(e.path());
		}
	});
	for (const auto& f: former) {
		if (const uint64_t gone = fs::file_size(f, error); !error && fs::remove(f, error)) {
			m_bytes -= std::min(m_bytes, gone);
		}
	}
	if (Error ignored; !WriteOwnFile(file, bytes, true, ignored)) { // (it comes over the network again, then)
		return;
	}
	if (m_counted != folder) {
		m_counted = folder;
		m_bytes   = 0;
		ForAll(folder, [&](const fs::directory_entry&, uint64_t size) { m_bytes += size; });
	} else {
		m_bytes += bytes.size();
	}
	if (m_bytes > m_most) {
		MakeRoom(folder);
	}
}

// A little more than needed, or each one that comes would go through all of them.
void KeptArt::MakeRoom(const fs::path& folder) {
	struct File {
		fs::file_time_type looked_at;
		uint64_t           bytes = 0;
		fs::path           path;
	};
	std::vector<File> all;
	std::error_code   error;
	m_bytes = 0;
	ForAll(folder, [&](const fs::directory_entry& e, uint64_t size) {
		all.push_back({e.last_write_time(error), size, e.path()});
		m_bytes += size;
	});
	std::ranges::sort(all, {}, &File::looked_at);
	for (size_t i = 0; i < all.size() && m_bytes > m_most - m_most / 16; i++) {
		m_bytes -= fs::remove(all[i].path, error) ? all[i].bytes : 0;
	}
}

void KeptArt::Remove(const fs::path& of, const ArtName& name) {
	for (const auto& [coding, ending]: ENDINGS) {
		const fs::path  file = of / FileOf(name, coding);
		std::error_code error;
		if (const uint64_t gone = fs::file_size(file, error); !error && fs::remove(file, error)) {
			m_bytes -= std::min(m_bytes, gone);
		}
	}
}

void KeptArt::Forget(const fs::path& of) {
	std::error_code ignored;
	if (IsMark(Name(of))) {
		fs::remove_all(of, ignored);
		m_counted.clear(); // to be counted anew
	}
}

} // namespace KytyLink
