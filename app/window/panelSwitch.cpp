#include "app/window/panelSwitch.h"

#include "app/system/thisSystem.h"

#include <array>
#include <charconv>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <fstream>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace KytyLink {

namespace {
constexpr uint64_t SECOND_US = 1000000;
constexpr uint32_t MOST_S    = 60;
constexpr uint32_t USUAL     = 1;
constexpr size_t   MOST_TEXT = 16;

// The beginning of a plain file; empty: there is none. It never waits: not for whoever would write into a pipe, either.
std::string Beginning(const std::filesystem::path& file) {
	std::array<char, MOST_TEXT> text {};
#ifdef _WIN32
	std::error_code error;
	if (std::filesystem::symlink_status(file, error).type() != std::filesystem::file_type::regular) {
		return {};
	}
	std::ifstream in(file, std::ios::binary);
	in.read(text.data(), text.size());
	return {text.data(), static_cast<size_t>(in.gcount())};
#else
	const int in = open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
	if (in < 0) {
		return {};
	}
	struct stat   about = {};
	const ssize_t got   = fstat(in, &about) == 0 && S_ISREG(about.st_mode) ? read(in, text.data(), text.size()) : 0;
	close(in);
	return {text.data(), got > 0 ? static_cast<size_t>(got) : 0};
#endif
}
} // namespace

std::optional<uint32_t> PanelSwitch::Read(std::string_view text) {
	while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
		text.remove_suffix(1);
	}
	uint32_t   value = 0;
	const auto end   = text.data() + text.size();
	const auto r     = std::from_chars(text.data(), end, value);
	return !text.empty() && r.ec == std::errc() && r.ptr == end && value <= MOST_S ? std::optional(value) : std::nullopt;
}

void PanelSwitch::Begin(const std::filesystem::path& folder) {
	const std::string v = ThisSystem::Switch("KYTYLINK_PANEL");
	*this  = {};
	m_file = v == "file" && !folder.empty() ? folder / "panel" : std::filesystem::path();
	m_says = v == "0" ? 0 : USUAL;
}

bool PanelSwitch::Is(uint64_t now_us) {
	if (!m_file.empty() && now_us >= m_look_at) {
		m_look_at = now_us + SECOND_US;
		m_says    = Read(Beginning(m_file)).value_or(USUAL);
	}
	return m_says < 2 ? m_says == 1 : now_us / (m_says * SECOND_US) % 2 == 0;
}

} // namespace KytyLink
