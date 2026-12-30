#include "app/report/reportFile.h"

#include "app/report/crashes.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace KytyLink {

namespace {

constexpr const char* FILE_NAME   = "report.txt";
constexpr const char* BEFORE_NAME = "report-before.txt";
constexpr const char* STARTED     = "started";
constexpr const char* THE_END     = "the end";
constexpr const char* HANGS       = "hangs";
constexpr const char* GOES_ON     = "goes on";
constexpr const char* CRASHED     = "crashed: ";

intptr_t OpenRaw(const std::filesystem::path& file) {
#ifdef _WIN32
	return reinterpret_cast<intptr_t>(CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
#else
	return open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
#endif
}

void WriteRaw(intptr_t file, std::string_view text) {
#ifdef _WIN32
	DWORD written = 0;
	WriteFile(reinterpret_cast<HANDLE>(file), text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
#else
	[[maybe_unused]] const auto written = write(static_cast<int>(file), text.data(), text.size());
#endif
}

void CloseRaw(intptr_t file) {
#ifdef _WIN32
	CloseHandle(reinterpret_cast<HANDLE>(file));
#else
	close(static_cast<int>(file));
#endif
}

// Of four numbers with points between them, or with several colons in it.
bool IsAddress(std::string_view word) {
	const auto points = std::ranges::count(word, '.');
	const auto colons = std::ranges::count(word, ':');
	const auto digits = std::ranges::count_if(word, [](unsigned char c) { return std::isdigit(c) != 0; });
	return (points >= 3 && digits >= 4) || colons >= 2;
}

} // namespace

std::string WithoutPlaces(std::string_view text) {
	std::string out;
	const auto  of_address = [](unsigned char c) { return std::isxdigit(c) != 0 || c == '.' || c == ':'; };
	for (size_t at = 0; at < text.size();) {
		size_t end = at;
		while (end < text.size() && of_address(static_cast<unsigned char>(text[end]))) {
			end++;
		}
		if (end == at) {
			out += text[at++];
			continue;
		}
		out += IsAddress(text.substr(at, end - at)) ? "(address)" : text.substr(at, end - at);
		at = end;
	}
	for (const char* name: {"HOME", "USERPROFILE"}) {
#ifdef _WIN32
		std::array<char, 512> value = {};
		const DWORD           size  = GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
		const std::string     home  = size < value.size() ? value.data() : "";
#else
		const char*       value = std::getenv(name);
		const std::string home  = value != nullptr ? value : "";
#endif
		for (size_t at = 0; home.size() > 1 && (at = out.find(home)) != std::string::npos;) {
			out.replace(at, home.size(), "~");
		}
	}
	return out;
}

ReportFile::Ended ReportFile::HowEnded(const std::filesystem::path& file) {
	std::ifstream     in(file, std::ios::binary);
	const std::string text(std::istreambuf_iterator<char>(in), {});
	if (text.empty()) {
		return Ended::Well;
	}
	const auto last = [&](const char* line) { return text.rfind(std::string("  ") + line + "\n"); };
	const auto none = std::string::npos;
	const bool hung = last(HANGS) != none && (last(GOES_ON) == none || last(GOES_ON) < last(HANGS));
	const auto asked = text.find(ASKED_TO_END);
	if (const auto crashed = text.find(CRASHED); crashed != none) {
		return asked < crashed ? Ended::ByForce : Ended::Badly;
	}
	return last(THE_END) != none ? Ended::Well : asked != none ? Ended::ByForce : hung || last(STARTED) == none ? Ended::Badly : Ended::ByForce; // (whoever closes it while it runs does no harm)
}

bool ReportFile::Open(const std::filesystem::path& folder) {
	Close();
	if (folder.empty()) {
		return false;
	}
	m_path         = folder / FILE_NAME;
	const Ended before = HowEnded(m_path);
	m_broke_before     = before == Ended::Badly;
	std::error_code ignored;
	if (before != Ended::Well) {
		std::filesystem::rename(m_path, folder / BEFORE_NAME, ignored);
	}
	m_file = OpenRaw(m_path);
	if (m_file == NO_FILE) {
		m_path.clear();
		return false;
	}
	m_bytes = 0;
	m_began = NowUs();
	m_end   = false;
	m_asked = false;
	Beat();
	WatchCrashes(m_file);
	m_watch.Start<&ReportFile::Watch>(*this, "report"); // (without it only a hang is not told)
	return true;
}

void ReportFile::Close() {
	if (m_file == NO_FILE) {
		return;
	}
	{
		const std::lock_guard lock(m_end_mutex);
		m_end = true;
	}
	m_ends.notify_all();
	m_watch.Join();
	Write(THE_END, true);
	WatchCrashes(-1);
	CloseRaw(std::exchange(m_file, NO_FILE));
}

void ReportFile::Step(const char* what) {
	Beat();
	Write(std::string("step: ") + what, true);
}

void ReportFile::Started() {
	Write(STARTED, true);
}

void ReportFile::Asked(const char* why) {
	if (!std::exchange(m_asked, true)) {
		Write(std::string(ASKED_TO_END) + why, true);
	}
}

void ReportFile::Fault(std::string_view what) {
	Write("fault: " + WithoutPlaces(what), true);
}

void ReportFile::Beat() {
	m_beat = NowUs();
}

void ReportFile::Write(std::string_view text, bool matters) {
	if (m_file == NO_FILE) {
		return;
	}
	std::array<char, 24> time;
	const std::lock_guard lock(m_mutex);
	std::snprintf(time.data(), time.size(), "%9.3f  ", static_cast<double>(NowUs() - m_began) / 1e6);
	const std::string line = time.data() + std::string(text) + "\n";
	if (m_bytes + line.size() > (matters ? MOST_ALL : MOST_BYTES)) {
		return;
	}
	m_bytes += line.size();
	WriteRaw(m_file, line); // in one go: a crash in another thread writes into the same file
}

// In a thread of its own.
void ReportFile::Watch() {
	constexpr uint64_t LOOK_US = 1000000;
	uint64_t           looked  = NowUs();
	bool               hangs   = false;
	std::unique_lock   lock(m_end_mutex);
	while (!m_end) {
		const uint64_t after = m_hangs_after;
		m_ends.wait_for(lock, std::chrono::microseconds(std::min(LOOK_US, after / 4)), [this] { return m_end; });
		const uint64_t now = NowUs();
		if (now - looked > after / 2) { // the whole program stood still, as when the machine slept: that is nobody's fault
			Beat();
		}
		looked            = now;
		const uint64_t at = m_beat;
		const bool     is = now > at && now - at > after;
		if (is != hangs) {
			hangs = is;
			Write(is ? HANGS : GOES_ON, true);
		}
	}
}

} // namespace KytyLink
