#include "app/window/settingsFile.h"

#include "app/ui/sizes.h"
#include "transport/ownFile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <span>
#include <utility>

namespace KytyLink {

namespace {
constexpr size_t MOST_BYTES = 4096;
constexpr const char* FIGURES_HAND   = "figures-at-hand";
constexpr const char* FIGURES_SLEEVE = "figures-on-sleeve";
constexpr long   MOST_SIZE  = 16384;
constexpr float  TENTHS     = 10000; // of a millimetre in a metre; and the steps of a turn's numbers

std::string PlaceLine(const char* name, const std::optional<Pose>& place) {
	if (!place) {
		return {};
	}
	std::string line = name;
	for (const float v: place->position) {
		line += " " + std::to_string(std::lround(v * TENTHS));
	}
	for (const float v: place->orientation) {
		line += " " + std::to_string(std::lround(v * TENTHS));
	}
	return line + "\n";
}

std::optional<Pose> ReadPlace(const char* text) {
	std::array<float, 7> v = {};
	for (float& x: v) {
		char*      after = nullptr;
		const long n     = std::strtol(text, &after, 10);
		if (after == text || n < -static_cast<long>(TENTHS) || n > static_cast<long>(TENTHS)) {
			return std::nullopt;
		}
		x    = static_cast<float>(n) / TENTHS;
		text = after;
	}
	const Pose place = {{v[3], v[4], v[5], v[6]}, {v[0], v[1], v[2]}};
	if ((*text != '\0' && *text != '\r') || !IsRight(place) || std::hypot(v[0], v[1], v[2]) > FigurePlaces::REACH_M + 0.001f) {
		return std::nullopt;
	}
	return place;
}
} // namespace

std::string SettingsFile::Text(const Settings& s) {
	const auto line = [](const char* name, long value) { return std::string(name) + " " + std::to_string(value) + "\n"; };
	return line("steam-input", s.controllers == Controllers::SteamInput) + line("swap-buttons", s.swaps_buttons) + line("controllers-in-background", s.pads_behind) + line("one-trackpad", s.one_trackpad) + line("gyro-aim", static_cast<long>(s.gyro)) + line("gyro-hand", static_cast<long>(s.gyro_hand)) + line("trackpad-click", static_cast<long>(s.click)) + line("width", static_cast<long>(s.picture.width)) + line("height", static_cast<long>(s.picture.height)) + line("full-screen", s.fullscreen) + (s.fullscreen_chosen ? line("full-screen-chosen", 1) : "") + line("mute-in-background", s.mute_behind) + line("connection-warning", s.warns) +
	       line("frame-rate", static_cast<long>(s.frame_rate)) + (s.mbit_chosen || s.most_mbit != KYTYLINK_USUAL_MBIT ? line("mbit", static_cast<long>(s.most_mbit)) : "") + line("hdr", s.hdr) + line("full-colour", s.full_colour) + (s.pacing_chosen || s.pacing != Settings().pacing ? line("frame-pacing", static_cast<long>(s.pacing)) : "") + line("brightness", s.brightness) + line("vr-brightness", s.vr_brightness) + line("tone", static_cast<long>(s.tone)) + line("eyes", s.eyes) + line("update-check", s.looks_for_updates) + PlaceLine(FIGURES_HAND, s.figures.hand) + PlaceLine(FIGURES_SLEEVE, s.figures.sleeve);
}

Settings SettingsFile::Read(const std::string& text) {
	Settings s;
	for (size_t at = 0; at < text.size();) {
		const size_t      end  = std::min(text.find('\n', at), text.size());
		const std::string line = text.substr(at, end - at);
		at                     = end + 1;
		const size_t space     = line.find(' ');
		if (space == std::string::npos) {
			continue;
		}
		const std::string name  = line.substr(0, space);
		if (name == FIGURES_HAND || name == FIGURES_SLEEVE) {
			(name == FIGURES_HAND ? s.figures.hand : s.figures.sleeve) = ReadPlace(line.c_str() + space);
			continue;
		}
		char*             after = nullptr;
		const long        value = std::strtol(line.c_str() + space + 1, &after, 10);
		if (after == line.c_str() + space + 1 || (*after != '\0' && *after != '\r')) {
			continue;
		}
		const bool flag = value == 0 || value == 1;
		if (name == "steam-input" && flag) {
			s.controllers = value != 0 ? Controllers::SteamInput : Controllers::Direct;
		} else if (name == "swap-buttons" && flag) {
			s.swaps_buttons = value != 0;
		} else if (name == "controllers-in-background" && flag) {
			s.pads_behind = value != 0;
		} else if (name == "one-trackpad" && flag) {
			s.one_trackpad = value != 0;
		} else if (name == "gyro-aim" && value >= 0 && value < static_cast<long>(GyroAim::Count)) {
			s.gyro = static_cast<GyroAim>(value);
		} else if (name == "gyro-hand" && flag) {
			s.gyro_hand = static_cast<GyroHand>(value);
		} else if (name == "trackpad-click" && std::ranges::find(CLICKS, static_cast<uint32_t>(value)) != CLICKS.end()) {
			s.click = static_cast<uint32_t>(value);
		} else if (name == "width" && value >= 0 && value <= MOST_SIZE) {
			s.picture.width = static_cast<uint32_t>(value);
		} else if (name == "height" && value >= 0 && value <= MOST_SIZE) {
			s.picture.height = static_cast<uint32_t>(value);
		} else if (name == "full-screen" && flag) {
			s.fullscreen        = value != 0;
			s.fullscreen_chosen = s.fullscreen_chosen || s.fullscreen; // (0.1.0 wrote "Off" with every change of another row: there it is no choice)
		} else if (name == "full-screen-chosen" && flag) {
			s.fullscreen_chosen = s.fullscreen_chosen || value != 0;
		} else if (name == "mute-in-background" && flag) {
			s.mute_behind = value != 0;
		} else if (name == "connection-warning" && flag) {
			s.warns = value != 0;
		} else if (name == "frame-rate" && std::ranges::find(FRAME_RATES, static_cast<uint32_t>(value)) != FRAME_RATES.end()) {
			s.frame_rate = static_cast<uint32_t>(value);
		} else if (name == "mbit" && std::ranges::find(BITRATES, static_cast<uint32_t>(value)) != BITRATES.end()) {
			s.most_mbit   = static_cast<uint32_t>(value);
			s.mbit_chosen = true;
		} else if (name == "hdr" && flag) {
			s.hdr = value != 0;
		} else if (name == "full-colour" && flag) {
			s.full_colour = value != 0;
		} else if (name == "frame-pacing" && value >= 0 && value <= static_cast<long>(FramePacing::Even)) {
			s.pacing        = static_cast<FramePacing>(value);
			s.pacing_chosen = true;
		} else if (name == "brightness" && value >= -BRIGHTNESS_STEPS && value <= BRIGHTNESS_STEPS) {
			s.brightness = static_cast<int>(value);
		} else if (name == "vr-brightness" && value >= -BRIGHTNESS_STEPS && value <= BRIGHTNESS_STEPS) {
			s.vr_brightness = static_cast<int>(value);
		} else if (name == "tone" && value >= 0 && value < static_cast<long>(ToneStyle::Count)) {
			s.tone = static_cast<ToneStyle>(value);
		} else if (name == "eyes" && flag) {
			s.eyes = value != 0;
		} else if (name == "update-check" && flag) {
			s.looks_for_updates = value != 0;
		}
	}
	if (s.picture.width == 0 || s.picture.height == 0) {
		s.picture = {};
	}
	return s;
}

void SettingsFile::Open(const std::filesystem::path& file, Settings& settings) {
	*this  = {};
	m_file = file;
	if (file.empty()) {
		return;
	}
	std::array<uint8_t, MOST_BYTES> bytes;
	size_t                          size = 0;
	Error                           ignored;
	const FileIs                    is = ReadOwnFile(file, bytes, size, ignored);
	if (is == FileIs::Read) {
		settings = Read(std::string(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size)));
	} else if (is == FileIs::Unusable) { // the player may have switched it off in there
		settings.looks_for_updates = false;
	}
	m_written = m_text = Text(settings); // (a file is made only when something is changed)
}

bool SettingsFile::Keep(const Settings& settings, uint64_t now_us) {
	if (m_file.empty()) {
		return true;
	}
	if (std::string text = Text(settings); text != m_text) {
		m_text       = std::move(text);
		m_changed_at = now_us;
	}
	return m_changed_at == 0 || now_us < m_changed_at + LATER_US || Write();
}

bool SettingsFile::Write() {
	m_changed_at = 0;
	if (m_text == m_written) {
		return true;
	}
	Error ignored;
	m_written = m_text; // (one that cannot be written is not tried again with each refresh)
	return WriteOwnFile(m_file, {reinterpret_cast<const uint8_t*>(m_text.data()), m_text.size()}, true, ignored);
}

void SettingsFile::Close() {
	if (!m_file.empty() && m_changed_at != 0) {
		Write();
	}
	*this = {};
}

} // namespace KytyLink
