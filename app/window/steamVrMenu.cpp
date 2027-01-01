#include "app/window/steamVrMenu.h"

#include "app/headset/json.h"
#include "app/headset/mayBeThere.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "app/update/child.h"

#include <cstdlib>
#endif

#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

namespace KytyLink {

void MenuInTheWay::Entered(uint64_t now_us) {
	m_until = now_us + LOOKS_US;
	m_since = 0;
}

bool MenuInTheWay::Close(bool worn, bool focused, uint64_t now_us) {
	if (m_until == 0) {
		return false;
	}
	if (focused || now_us >= m_until) { // it is closed: the next one that opens is the player's
		m_until = 0;
		return false;
	}
	if (!worn) {
		m_since = 0;
		return false;
	}
	if (m_since == 0) {
		m_since = now_us;
	}
	if (now_us < m_since + STAYS_US) {
		return false;
	}
	m_until = 0;
	return true;
}

std::filesystem::path SteamVrFolder(const std::filesystem::path& list) {
	std::ifstream     file(list, std::ios::binary);
	const std::string text(std::istreambuf_iterator<char>(file), {});
	Json              json;
	if (!json.Read(text)) {
		return {};
	}
	for (const auto& one: json.Root()["runtime"].All()) {
		std::error_code             error;
		const std::filesystem::path folder = one.Text();
		if (folder.is_absolute() && std::filesystem::is_directory(folder, error)) {
			return folder;
		}
	}
	return {};
}

#if defined(__linux__) && !defined(__ANDROID__)

bool SteamVrTool::Find(const std::filesystem::path& instead) {
	m_tool.clear();
	auto folder = instead;
	if (folder.empty() && IsSteamVr(NamedRuntime())) {
		const char* const own  = std::getenv("XDG_CONFIG_HOME");
		const char* const home = std::getenv("HOME");
		if (own == nullptr && home == nullptr) {
			return false;
		}
		folder = SteamVrFolder((own != nullptr && *own != 0 ? std::filesystem::path(own) : std::filesystem::path(home != nullptr ? home : "") / ".config") / "openvr/openvrpaths.vrpath");
	}
	if (folder.empty()) {
		return false;
	}
#if defined(__aarch64__)
	constexpr const char* SYSTEM = "linuxarm64";
#else
	constexpr const char* SYSTEM = "linux64";
#endif
	const auto      tool = folder / "bin" / SYSTEM / "vrcmd";
	std::error_code error;
	if (std::filesystem::is_regular_file(tool, error)) {
		m_tool = tool;
	}
	return !m_tool.empty();
}

namespace {
// Without Steam's word which app this is. With it SteamVR takes its program for that app, and it waits two seconds each time.
std::vector<std::string> VariablesForIt() {
	auto all = OwnVariables();
	std::erase_if(all, [](const std::string& one) {
		for (const char* const name: {"SteamApp", "SteamGame", "SteamOverlay", "SteamClient"}) {
			if (one.starts_with(name)) {
				return true;
			}
		}
		return false;
	});
	return all;
}
} // namespace

bool SteamVrTool::Ask(const char* wish) {
	if (m_tool.empty() || (m_thread.joinable() && !m_ends)) {
		return false;
	}
	End();
	m_thread = std::thread([this, wish = std::string(wish)] {
		constexpr uint32_t MOST_MS = 5000;
		Child child {.words = {m_tool.string(), wish}, .variables = VariablesForIt(), .most_ms = MOST_MS};
		const int code = child.Run(m_stop);
		m_news         = wish + (child.late ? ": no answer" : code == Child::NOT_STARTED ? ": not started" : ": ended with " + std::to_string(code));
		m_ends         = true;
	});
	return true;
}

#else

bool SteamVrTool::Find(const std::filesystem::path&) {
	return false;
}

bool SteamVrTool::Ask(const char*) {
	return false;
}

#endif

std::string SteamVrTool::News() {
	return m_ends ? std::exchange(m_news, {}) : std::string {};
}

void SteamVrTool::End() {
	if (m_thread.joinable()) {
		m_stop = true;
		m_thread.join();
	}
	m_stop = m_ends = false;
	m_news.clear();
}

} // namespace KytyLink
