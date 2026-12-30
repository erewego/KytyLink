#include "app/window/panelSwitch.h"

#include <SDL3/SDL_stdinc.h>

#include <array>
#include <charconv>
#include <fstream>
#include <system_error>

namespace KytyLink {

namespace {
constexpr uint64_t SECOND_US = 1000000;
constexpr uint32_t MOST_S    = 60;
} // namespace

std::optional<uint32_t> PanelSwitch::Read(std::string_view text) {
	while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
		text.remove_suffix(1);
	}
	uint32_t   value = 1;
	const auto end   = text.data() + text.size();
	if (const auto r = std::from_chars(text.data(), end, value); !text.empty() && (r.ec != std::errc() || r.ptr != end)) {
		return std::nullopt;
	}
	return value <= MOST_S ? std::optional(value) : std::nullopt;
}

void PanelSwitch::Begin(const std::filesystem::path& folder) {
	const char* const v = SDL_getenv("KYTYLINK_PANEL");
	*this   = {};
	m_file  = folder.empty() ? folder : folder / "panel";
	m_usual = m_says = v != nullptr && std::string_view(v) == "1" ? 1 : 0;
}

bool PanelSwitch::Is(uint64_t now_us) {
	if (!m_file.empty() && now_us >= m_look_at) {
		m_look_at = now_us + SECOND_US;
		std::ifstream        in(m_file, std::ios::binary);
		std::array<char, 16> text {};
		m_says = m_usual;
		if (in) {
			in.read(text.data(), text.size());
			m_says = Read({text.data(), static_cast<size_t>(in.gcount())}).value_or(m_usual);
		}
	}
	return m_says < 2 ? m_says == 1 : now_us / (m_says * SECOND_US) % 2 == 0;
}

} // namespace KytyLink
