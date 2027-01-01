#ifndef KYTYLINK_APP_REPORT_REPORTFILE_H_
#define KYTYLINK_APP_REPORT_REPORTFILE_H_

#include "session/thread.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

namespace KytyLink {

// report.txt: what somebody sends who cannot say why it does not work. Each start writes it anew, each line at once, so that after a crash the last one says
// where it was. One that never came to its end stays as report-before.txt until the next one of these: also when the system or the player has just closed the
// app, since whoever starts it again before he sends the file would have nothing to send.
//
// It may run for days, and the file stays small enough to be sent: when it has grown to TURNS_AT it is written anew with its beginning, which says what device that is and how the start went, and with the
// latest lines. What lay between is left out, and a line says how much that was. That is done beside all else, in the thread that looks for hangs, in a second file that then takes the place of the first:
// whenever the program breaks, one of the two is whole. Where it cannot be done the file is full at some time, and only says so.
//
// Nothing in it says whose it is: no names, no addresses, no networks, no serial numbers, no titles. Whoever writes into it keeps to that; what comes from
// elsewhere goes through Fault, which takes addresses and the user's folder out.
class ReportFile {
public:
	ReportFile() = default;
	~ReportFile() { Close(); }
	ReportFile(const ReportFile&)            = delete;
	ReportFile& operator=(const ReportFile&) = delete;

	// Without a folder, or one that cannot be written to, all else does nothing.
	bool Open(const std::filesystem::path& folder);
	void Close(); // it ended as it should
	[[nodiscard]] bool                         Is() const { return m_file != NO_FILE; }
	[[nodiscard]] const std::filesystem::path& File() const { return m_path; }
	// The start before this one crashed, hung, or was ended by force before it had begun; and nobody had asked it to end.
	[[nodiscard]] bool BrokeBefore() const { return m_broke_before; }

	// What is done next. It is the last line if that does not go well.
	void Step(const char* what);
	void Started(); // all steps of the start are done
	void Asked(const char* why); // somebody wants it to end: what goes wrong from here on is in the report, but is no crash for the player. The first one counts
	template <typename... T>
	void Line(const char* format, T... values) {
		std::array<char, 400> text;
		std::snprintf(text.data(), text.size(), format, values...);
		Write(text.data(), false);
	}
	void Line(const char* text) { Write(text, false); }
	void Last(const char* text) { Write(text, true); } // of something that is over: there is room for it also when the ordinary lines have used up theirs
	void Fault(std::string_view what);

	// The app is not stuck. When this does not come for long, the report says so, and again when it goes on.
	void Beat();

	static constexpr uint64_t HANGS_US = 10000000;
	void                      HangsAfter(uint64_t us) { m_hangs_after = us; } // for a test
	static constexpr uint64_t TURNS_AGAIN_US = 60000000; // whoever writes without end does not keep the disk busy
	void                      TurnsAgainAfter(uint64_t us) { m_turns_again_after = us; } // the same
	void                      PretendHeld(bool is) { m_pretend_held = is; } // somebody else has report.txt open, as on Windows, and nothing can be done with it

	static constexpr size_t MOST_BEGINNING = size_t {32} << 10u; // that stays,
	static constexpr size_t MOST_LATEST    = size_t {256} << 10u; // and of what was written last: some hours
	static constexpr size_t TURNS_AT       = size_t {384} << 10u;
	static constexpr size_t MOST_BYTES     = size_t {448} << 10u; // of ordinary lines, should it not turn, and
	static constexpr size_t MOST_ALL       = size_t {480} << 10u; // of all

private:
	using Raw                    = intptr_t;
	static constexpr Raw NO_FILE = -1;

	void        Write(std::string_view text, bool matters);
	void        Watch();
	void        Turn();
	bool        TakesPlace(const std::filesystem::path& next);
	[[nodiscard]] std::string Shorter(std::string_view all);
	enum class Ended : uint8_t { Well, ByForce, Badly };
	static Ended HowEnded(const std::filesystem::path& file);

	std::atomic<Raw>        m_file = NO_FILE;
	std::filesystem::path   m_path;
	bool                    m_broke_before = false;
	bool                    m_asked        = false;
	uint64_t                m_began        = 0;
	std::mutex              m_mutex; // for the lines
	size_t                  m_bytes = 0;
	uint32_t                m_no_room = 0; // lines that had none, since the last one that had
	std::atomic<bool>       m_long    = false; // it is to be written anew,
	uint64_t                m_turned_at = 0; // and was, or was tried
	bool                    m_in_next   = false; // it is, and goes on there, but has not got its name yet
	size_t                  m_beginning = 0; // so much of it stays; 0: it was never written anew
	size_t                  m_told      = 0; // behind that, what it says of the rest,
	uint64_t                m_left_out  = 0; // and so many lines that was
	std::string             m_left_from;     // the time of the first
	std::atomic<uint64_t>   m_beat  = 0;
	std::atomic<uint64_t>   m_hangs_after = HANGS_US;
	std::atomic<uint64_t>   m_turns_again_after = TURNS_AGAIN_US;
	std::atomic<bool>       m_pretend_held = false;
	std::mutex              m_end_mutex;
	std::condition_variable m_ends;
	bool                    m_end = false;
	Thread                  m_watch;
};

// Without what tells where somebody is: addresses in it, and the path to the user's own folder.
std::string WithoutPlaces(std::string_view text);

} // namespace KytyLink

#endif // KYTYLINK_APP_REPORT_REPORTFILE_H_
