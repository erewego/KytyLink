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
#include <tuple>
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
constexpr const char* NEXT_NAME   = "report-next.txt"; // for a moment: the one that takes its place
constexpr const char* STARTED     = "started";
constexpr const char* THE_END     = "the end";
constexpr const char* HANGS       = "hangs";
constexpr const char* GOES_ON     = "goes on";
constexpr const char* CRASHED     = "crashed: ";

// Empty, or to go on at the end of what is there.
intptr_t OpenRaw(const std::filesystem::path& file, bool goes_on = false) {
#ifdef _WIN32
	return reinterpret_cast<intptr_t>(
	    CreateFileW(file.c_str(), goes_on ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, goes_on ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
#else
	return open(file.c_str(), O_WRONLY | O_CLOEXEC | (goes_on ? O_APPEND : O_CREAT | O_TRUNC), 0644);
#endif
}

bool WriteRaw(intptr_t file, std::string_view text) {
#ifdef _WIN32
	DWORD written = 0;
	return WriteFile(reinterpret_cast<HANDLE>(file), text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != 0 && written == text.size();
#else
	return write(static_cast<int>(file), text.data(), text.size()) == static_cast<ssize_t>(text.size());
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

// `size` bytes from there on, or what there is of them.
std::string ReadPart(const std::filesystem::path& file, size_t from, size_t size) {
	std::ifstream in(file, std::ios::binary);
	std::string   text(size, '\0');
	in.seekg(static_cast<std::streamoff>(from));
	in.read(text.data(), static_cast<std::streamsize>(size));
	text.resize(static_cast<size_t>(std::max<std::streamsize>(in.gcount(), 0)));
	return text;
}

// What it says is that and nothing else, behind its time.
bool IsLine(std::string_view line, std::string_view says) {
	return line.ends_with(says) && line.substr(0, line.size() - says.size()).ends_with("  ");
}

// As it stands before a line.
std::string TimeOf(std::string_view line) {
	const size_t begins = std::min(line.find_first_not_of(' '), line.size());
	return std::string(line.substr(begins, line.find("  ", begins) - begins));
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
	std::error_code ignored;
	// It was ended just as the next file was to take the place of this one. What came of the program is then said in that, or in neither.
	if (const auto next = folder / NEXT_NAME; std::filesystem::exists(next, ignored)) {
		const std::string text = ReadPart(next, 0, MOST_ALL * 2);
		const bool        says = text.find(CRASHED) != std::string::npos || text.find(ASKED_TO_END) != std::string::npos || text.ends_with(std::string("  ") + THE_END + "\n");
		says ? std::filesystem::rename(next, m_path, ignored) : void(std::filesystem::remove(next, ignored));
	}
	const Ended before = HowEnded(m_path);
	m_broke_before     = before == Ended::Badly;
	if (before != Ended::Well) {
		std::filesystem::rename(m_path, folder / BEFORE_NAME, ignored);
	}
	m_file = OpenRaw(m_path);
	if (m_file == NO_FILE) {
		m_path.clear();
		return false;
	}
	m_bytes     = 0;
	m_no_room   = 0;
	m_long      = false;
	m_in_next   = false;
	m_turned_at = 0;
	m_beginning = m_told = 0;
	m_left_out  = 0;
	m_left_from.clear();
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
	if (m_in_next) {
		(void)TakesPlace(m_path.parent_path() / NEXT_NAME);
	}
	Write(THE_END, true);
	WatchCrashes(-1);
	CloseRaw(m_file.exchange(NO_FILE));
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
	std::string line = time.data() + std::string(text) + "\n";
	if (m_no_room != 0) {
		line = time.data() + std::to_string(m_no_room) + " lines before this had no room here\n" + line;
	}
	if (m_bytes + line.size() > (matters ? MOST_ALL : MOST_BYTES)) {
		m_no_room++;
		return;
	}
	m_no_room = 0;
	m_bytes += line.size();
	WriteRaw(m_file, line); // in one go: a crash in another thread writes into the same file
	if (m_bytes > TURNS_AT && !m_long.exchange(true)) {
		m_ends.notify_all(); // (should it not hear that, it looks by itself)
	}
}

// The beginning and the latest lines of it, and between them how much is left out, and those of that which HowEnded goes by.
std::string ReportFile::Shorter(std::string_view all) {
	if (m_beginning == 0) {
		m_beginning = all.rfind('\n', MOST_BEGINNING - 1) + 1;
	}
	const size_t from = m_beginning + m_told; // (what it said of this before is said anew)
	const size_t to   = all.find('\n', all.size() - std::min(all.size(), MOST_LATEST)) + 1;
	if (to <= from) {
		return {};
	}
	std::array<std::string, 4> last; // of each of these
	constexpr std::array       KINDS = {STARTED, HANGS, GOES_ON};
	const auto                 keep  = [&](std::string_view line) {
		for (size_t i = 0; i < KINDS.size(); i++) {
			if (IsLine(line, KINDS[i])) {
				last[i] = line;
			}
		}
		if (last.back().empty() && line.find(ASKED_TO_END) != std::string_view::npos) { // the first one counts
			last.back() = line;
		}
	};
	const auto each = [&all](size_t at, size_t end, const auto& look) {
		for (; at < end; at = all.find('\n', at) + 1) {
			look(all.substr(at, all.find('\n', at) - at));
		}
	};
	each(m_beginning, from, keep);
	std::string_view latest;
	each(from, to, [&](std::string_view line) {
		keep(line);
		latest      = line;
		m_left_from = m_left_out++ == 0 ? TimeOf(line) : m_left_from;
	});
	const std::string until = TimeOf(latest);
	std::string       told  = std::string(until.size() < 9 ? 9 - until.size() : 0, ' ') + until + "  " + std::to_string(m_left_out) + " lines are left out here, from " + m_left_from + " s on: a long report keeps its beginning and its latest lines\n";
	std::ranges::stable_sort(last, {}, [](const std::string& line) { return std::strtod(line.c_str(), nullptr); }); // as they came
	for (const auto& line: last) {
		told += line.empty() ? "" : line + "\n";
	}
	m_told = told.size();
	return std::string(all.substr(0, m_beginning)) + told + std::string(all.substr(to));
}

// The new file gets the old one's name.
bool ReportFile::TakesPlace(const std::filesystem::path& next) {
	std::error_code failed;
	if (!m_pretend_held) {
		std::filesystem::rename(next, m_path, failed);
	}
	m_in_next = m_in_next && (m_pretend_held || failed);
	if (m_pretend_held || failed) {
		return false;
	}
	m_long = false;
	return true;
}

// Writes it anew. Nobody waits for that: whoever has a line goes on writing into the old file, and then into the new one, and not even its change of name holds him up, which takes some milliseconds on a disk.
void ReportFile::Turn() {
	m_turned_at     = NowUs();
	const auto next = m_path.parent_path() / NEXT_NAME;
	if (m_in_next) { // all that is missing is its name
		(void)TakesPlace(next);
		return;
	}
	const Raw  old  = m_file;
	size_t     read = 0;
	{
		const std::lock_guard lock(m_mutex);
		read = m_bytes;
	}
	const auto        was     = std::tuple(m_beginning, m_told, m_left_out, m_left_from);
	const std::string all     = ReadPart(m_path, 0, read);
	const std::string shorter = all.size() == read ? Shorter(all) : ""; // (else somebody has done something to the file)
	const Raw         to      = shorter.empty() ? NO_FILE : OpenRaw(next);
	bool              done    = to != NO_FILE && WriteRaw(to, shorter);
	if (done) {
		const std::lock_guard lock(m_mutex);
		const std::string     rest = ReadPart(m_path, read, m_bytes - read); // that came meanwhile
		done                       = rest.size() == m_bytes - read && WriteRaw(to, rest) && MoveCrashes(old, to);
		if (done) {
			read += rest.size();
			m_bytes = shorter.size() + rest.size();
			m_file  = to;
		}
	}
	std::error_code failed;
	if (done) {
		CloseRaw(old); // (Windows puts nothing in the place of a file that is open)
		if (TakesPlace(next)) {
			return;
		}
		// Somebody else has it open. It goes on in the old one, and is tried again later; and if that is not to be had any more, in the new one, whatever its name is.
		const Raw again = m_pretend_held ? NO_FILE : OpenRaw(m_path, true);
		if (again == NO_FILE) {
			m_in_next = true;
			return;
		}
		const std::lock_guard lock(m_mutex);
		if (!MoveCrashes(to, again)) {
			CloseRaw(again);
			return;
		}
		const size_t          from = shorter.size() + (read - all.size());
		WriteRaw(again, ReadPart(next, from, m_bytes - from));
		m_bytes = read + m_bytes - from;
		m_file  = again;
	}
	std::tie(m_beginning, m_told, m_left_out, m_left_from) = was;
	if (to != NO_FILE) {
		CloseRaw(to);
		std::filesystem::remove(next, failed);
	}
}

// In a thread of its own.
void ReportFile::Watch() {
	constexpr uint64_t LOOK_US = 1000000;
	uint64_t           looked  = NowUs();
	bool               hangs   = false;
	std::unique_lock   lock(m_end_mutex);
	while (!m_end) {
		const uint64_t after = m_hangs_after;
		const auto     turns = [this] { return m_long && (m_turned_at == 0 || NowUs() - m_turned_at >= m_turns_again_after); };
		m_ends.wait_for(lock, std::chrono::microseconds(std::min(LOOK_US, after / 4)), [&] { return m_end || turns(); });
		if (!m_end && turns()) {
			Turn();
		}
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
