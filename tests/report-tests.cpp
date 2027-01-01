// The report: what is in it after a start that went well, one that failed, one that was long, one that hung and one that crashed. For the last two the program starts itself
// again: "report_tests crash FOLDER" and "report_tests hang FOLDER".
#include "app/report/reportFile.h"
#include "app/system/thisSystem.h"
#include "transport/sleeper.h"

#include "own-name.h"
#include "pads-check.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

using namespace KytyLink;

namespace {

std::string Read(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

bool Has(const std::string& text, const char* what) {
	return text.find(what) != std::string::npos;
}

void Wait(uint64_t us) {
	Sleeper sleeper;
	sleeper.Until(NowUs() + us);
}

int Break(const char* how, const std::filesystem::path& folder) {
	static ReportFile report; // (nothing of it may be ended in order)
	if (!report.Open(folder)) {
		return 3;
	}
	report.Step("something bad");
	if (std::strcmp(how, "exit") == 0) { // as a library does it
		std::exit(0);
	}
	if (std::strcmp(how, "long") == 0) {
		report.TurnsAgainAfter(0);
		report.Started();
		std::thread([] {
			const std::string much(200, 'x');
			for (int i = 0;; i++) {
				report.Line("line %d %s whole", i, much.c_str());
			}
		}).detach();
		Wait(30000 + NowUs() % 20000); // (at any time)
		volatile int* nowhere = nullptr;
		*nowhere              = 1;
	}
	if (std::strcmp(how, "asked") == 0) {
		report.Asked("it was closed");
		report.Asked("once more");
	}
	if (std::strcmp(how, "crash") == 0 || std::strcmp(how, "asked") == 0) {
		volatile int* nowhere = nullptr;
		*nowhere              = 1;
	}
	report.HangsAfter(200000);
	Wait(3000000); // the first look comes after a second
	std::_Exit(0);
}

void Lines(const std::filesystem::path& folder) {
	const auto file   = folder / "report.txt";
	const auto before = folder / "report-before.txt";
	{
		ReportFile report;
		CHECK(!report.Open({}) && !report.Is() && !report.Open(folder / "nowhere"));
		report.Step("nothing");
		report.Line("nothing");
		report.Fault("nothing");
		CHECK(report.Open(folder) && report.Is() && !report.BrokeBefore() && report.File() == file);
		report.Step("one");
		report.Line("%s has %d", "it", 5);
		report.Line("100 %");
		CHECK(Has(Read(file), "step: one\n") && Has(Read(file), "  it has 5\n") && Has(Read(file), "  100 %\n")); // at once
		report.Started();
	}
	CHECK(Has(Read(file), "  started\n") && Has(Read(file), "  the end\n"));
	{
		ReportFile report; // one that failed, and said so
		CHECK(report.Open(folder) && !report.BrokeBefore() && !std::filesystem::exists(before));
		report.Fault("no way to 192.0.2.7:47800");
	}
	CHECK(!Has(Read(file), "step: one") && Has(Read(file), "fault: no way to (address)\n"));
	const auto text = [&](const char* what) { std::ofstream(file, std::ios::binary) << what; };
	{ // Closed by the system or the player while it ran: nothing is said of that, but what it wrote is not lost.
		text("    0.000  step: one\n    1.000  started\n    9.000  put away\n");
		ReportFile report;
		CHECK(report.Open(folder) && !report.BrokeBefore() && Has(Read(before), "  put away\n") && !Has(Read(file), "put away"));
	}
	{ // It came to its end: the one before is still that.
		ReportFile report;
		CHECK(report.Open(folder) && !report.BrokeBefore() && Has(Read(before), "  put away\n"));
	}
}

// So many lines that begin with `kind` and their number, in order. False: one of them is not whole, or a number comes twice or too soon.
bool AreWhole(const std::string& text, const std::string& kind, std::vector<int>& numbers) {
	for (size_t at = 0, end = 0; (end = text.find('\n', at)) != std::string::npos; at = end + 1) {
		const std::string line = text.substr(at, end - at);
		if (const auto is = line.find("  " + kind + " "); is != std::string::npos) {
			const int number = std::atoi(line.c_str() + is + 3 + kind.size());
			if (!line.ends_with(" whole") || (!numbers.empty() && number <= numbers.back())) {
				return false;
			}
			numbers.push_back(number);
		}
	}
	return text.empty() || text.back() == '\n';
}

// It runs for days: the beginning stays, the latest lines too, and what goes is told.
void Long(const std::filesystem::path& folder) {
	const auto file = folder / "report.txt";
	const auto next = folder / "report-next.txt";
	const auto size = [&] { return static_cast<size_t>(std::filesystem::file_size(file)); };
	const auto turned = [&] { // and waits for it
		for (int i = 0; i < 200 && size() > ReportFile::TURNS_AT; i++) {
			Wait(10000);
		}
		return size() <= ReportFile::MOST_BEGINNING + ReportFile::MOST_LATEST + 2000 && !std::filesystem::exists(next);
	};
	const std::string much(200, 'x');
	std::vector<int>  numbers;
	{
		ReportFile report;
		report.TurnsAgainAfter(0);
		CHECK(report.Open(folder));
		report.Line("device: made up");
		report.Started();
		int      count = 0;
		uint64_t most  = 0;
		for (int round = 0; round < 5; round++) {
			while (size() <= ReportFile::TURNS_AT) {
				const uint64_t before = NowUs();
				report.Line("line %d %s whole", count++, much.c_str());
				most = std::max(most, NowUs() - before);
			}
			CHECK(turned());
			report.Line("line %d %s whole", count++, much.c_str()); // at once, and into the file that is there now
			CHECK(Has(Read(file), (std::to_string(count - 1) + " " + much + " whole\n").c_str()));
		}
		numbers.clear();
		const std::string text = Read(file);
		CHECK(text.starts_with("    0.0") && text.find("device: made up\n") < 100 && Has(text, "  started\n") && AreWhole(text, "line", numbers));
		size_t gaps = 0;
		for (size_t i = 1; i < numbers.size(); i++) {
			if (const int lost = numbers[i] - numbers[i - 1] - 1; lost != 0) {
				gaps++;
				CHECK(Has(text, ("  " + std::to_string(lost) + " lines are left out here, from ").c_str())); // all of them, of all five times
			}
		}
		CHECK(gaps == 1 && numbers.front() == 0 && numbers.back() == count - 1 && text.find(" are left out here") == text.rfind(" are left out here"));
		std::printf("%d lines: %zu are left, %zu KB; the longest wait for one %.3f ms\n", count, numbers.size(), text.size() / 1024, static_cast<double>(most) / 1000);
	}
	CHECK(Read(file).ends_with("  the end\n"));
	{ // it hung for a while, long ago, and is closed by force: that was no crash
		ReportFile report;
		report.TurnsAgainAfter(0);
		CHECK(report.Open(folder) && !report.BrokeBefore());
		report.Started();
		const auto fill = [&] {
			while (size() <= ReportFile::TURNS_AT) {
				report.Line("line 1 %s whole", much.c_str());
			}
			return turned();
		};
		for (int i = 0; i < 200; i++) {
			report.Line("line 1 %s whole", much.c_str());
		}
		report.Line("hangs"); // (as it says it itself)
		CHECK(fill());
		report.Line("goes on");
		CHECK(fill() && fill() && fill());
		const std::string text = Read(file);
		CHECK(text.find("  hangs\n") < text.find("  goes on\n") && Has(text, "  goes on\n"));
		std::filesystem::copy_file(file, folder / "copy");
	}
	{
		std::filesystem::rename(folder / "copy", file);
		ReportFile report;
		CHECK(report.Open(folder) && !report.BrokeBefore() && Has(Read(folder / "report-before.txt"), "  goes on\n"));
		// The other file cannot be made: it is full at some time, as it ever was, and says so; for the last words there is room.
		report.TurnsAgainAfter(0);
		std::filesystem::create_directory(next);
		for (int i = 0; i < 3000; i++) {
			report.Line("line %d %s whole", i, much.c_str());
		}
		CHECK(size() > ReportFile::TURNS_AT && size() <= ReportFile::MOST_BYTES);
		report.Fault("the last words");
		numbers.clear();
		CHECK(Has(Read(file), " lines before this had no room here\n") && Has(Read(file), "fault: the last words\n") && AreWhole(Read(file), "line", numbers) && size() <= ReportFile::MOST_ALL);
		std::filesystem::remove(next);
		CHECK(turned() && Has(Read(file), "fault: the last words\n")); // now it can
	}
	CHECK(Read(file).ends_with("  the end\n"));
	for (const bool until_the_end : {false, true}) { // somebody holds the old file for a while: nothing is lost, and the name comes when it can
		{
			ReportFile report;
			report.TurnsAgainAfter(0);
			report.PretendHeld(true);
			CHECK(report.Open(folder));
			int count = 0;
			while (size() <= ReportFile::TURNS_AT) {
				report.Line("line %d %s whole", count++, much.c_str());
			}
			for (int i = 0; i < 200 && !std::filesystem::exists(next); i++) {
				Wait(10000);
			}
			Wait(50000);
			report.Line("line %d %s whole", count++, much.c_str());
			CHECK(std::filesystem::exists(next) && Has(Read(next), (std::to_string(count - 1) + " " + much + " whole\n").c_str()));
			report.PretendHeld(false);
			if (!until_the_end) {
				report.Line("line %d %s whole", count++, much.c_str());
				for (int i = 0; i < 300 && std::filesystem::exists(next); i++) {
					Wait(10000);
				}
				CHECK(turned() && Has(Read(file), (std::to_string(count - 1) + " " + much + " whole\n").c_str()));
			}
		}
		numbers.clear();
		CHECK(!std::filesystem::exists(next) && Read(file).ends_with("  the end\n") && AreWhole(Read(file), "line", numbers));
	}
	// It broke just as one was to take the place of the other.
	const auto write = [](const std::filesystem::path& to, const char* what) { std::ofstream(to, std::ios::binary) << what; };
	for (const bool says : {true, false}) {
		write(file, "    0.000  one\n    1.000  started\n");
		write(next, says ? "    0.000  one\n    1.000  started\ncrashed: signal 11\n" : "    0.000  one\n    1.0");
		ReportFile report;
		CHECK(report.Open(folder) && report.BrokeBefore() == says && !std::filesystem::exists(next) && Has(Read(folder / "report-before.txt"), "crashed: ") == says && Has(Read(folder / "report-before.txt"), "  started\n"));
	}
}

// It crashes while lines are written from two threads and the file is written anew again and again: all that is left is whole, and it is known for a crash.
void BreaksWhileLong(const std::function<int(const char*)>& run, const std::filesystem::path& folder) {
	for (int i = 0; i < 5; i++) {
		CHECK(run("long") != 0);
		ReportFile       report;
		std::vector<int> numbers;
		CHECK(report.Open(folder) && report.BrokeBefore());
		const std::string text = Read(folder / "report-before.txt");
		const size_t      end  = text.find("crashed: ");
		CHECK(end != std::string::npos && AreWhole(text.substr(0, end), "line", numbers) && numbers.size() > 1000 && Has(text, "  started\n"));
	}
}

void Broken(const std::string& self, const std::filesystem::path& folder) {
	const auto run = [&](const char* how) {
#ifdef _WIN32
		return std::system(("\"\"" + self + "\" " + how + " \"" + folder.string() + "\"\"").c_str());
#else
		return std::system(("\"" + self + "\" " + how + " \"" + folder.string() + "\" 2>/dev/null").c_str());
#endif
	};
	const auto file   = folder / "report.txt";
	const auto before = folder / "report-before.txt";
	CHECK(run("crash") != 0);
	const std::string crashed = Read(file);
	CHECK(Has(crashed, "step: something bad\ncrashed: ") && crashed.back() == '\n' && !Has(crashed, "the end"));
	{
		ReportFile report;
		CHECK(report.Open(folder) && report.BrokeBefore() && Read(before) == crashed);
	}
	// It was asked to end, and broke on its way: that is kept, and the player is not told that it crashed.
	CHECK(run("asked") != 0);
	const std::string asked = Read(file);
	CHECK(Has(asked, "  asked to end: it was closed\ncrashed: ") && !Has(asked, "once more"));
	{
		ReportFile report;
		CHECK(report.Open(folder) && !report.BrokeBefore() && Read(before) == asked);
	}
	run("exit");
	CHECK(Has(Read(file), "step: something bad\nasked to end: exit\n"));
	{ // also when something breaks after that
		std::ofstream(file, std::ios::binary | std::ios::app) << "crashed: signal 7\n";
		ReportFile report;
		CHECK(report.Open(folder) && !report.BrokeBefore() && Has(Read(before), "signal 7"));
		report.Asked("it was closed");
	}
	{ // it came to its end: nothing is kept of it
		CHECK(!Has(Read(file), "asked to end: exit"));
		ReportFile report;
		CHECK(report.Open(folder) && !report.BrokeBefore() && Has(Read(before), "signal 7"));
	}
	run("hang");
	CHECK(Has(Read(file), "step: something bad\n") && Has(Read(file), "  hangs\n"));
	{
		ReportFile report;
		CHECK(report.Open(folder) && report.BrokeBefore() && Has(Read(before), "  hangs\n"));
		report.Started();
	}
	{
		ReportFile report; // the good one between them has not taken it away
		CHECK(report.Open(folder) && !report.BrokeBefore() && Has(Read(before), "  hangs\n"));
		report.HangsAfter(200000);
		Wait(1600000);
		report.Beat();
		Wait(300000);
	}
	CHECK(Has(Read(file), "  hangs\n") && Has(Read(file), "  goes on\n"));
	BreaksWhileLong(run, folder);
}

void Places() {
	CHECK(WithoutPlaces("to 192.0.2.7:47800, and [2001:db8::7]:5") == "to (address), and [(address)]:5");
	CHECK(WithoutPlaces("Vulkan 1.3.284, 60 pictures/s of 1920x1080, lost 0.1 %") == "Vulkan 1.3.284, 60 pictures/s of 1920x1080, lost 0.1 %");
	CHECK(WithoutPlaces("") == "" && WithoutPlaces("the end: a.b") == "the end: a.b");
#ifdef _WIN32
	const char* home = std::getenv("USERPROFILE");
#else
	const char* home = std::getenv("HOME");
#endif
	CHECK(home == nullptr || WithoutPlaces("in " + std::string(home) + "/x") == "in ~/x");
}

void Systems() {
	const std::string all = ThisSystem::Model() + "; " + ThisSystem::Version();
	std::printf("%s\n", all.c_str());
	CHECK(!ThisSystem::Version().empty() && !ThisSystem::DeviceName().empty());
	CHECK(ThisSystem::DeviceName() == "KytyLink" || !Has(all, ThisSystem::DeviceName().c_str()));
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc == 3) {
		return Break(argv[1], argv[2]);
	}
	const auto folder = std::filesystem::absolute(OwnName("report-tests"));
	std::filesystem::remove_all(folder);
	std::filesystem::create_directory(folder);
	Lines(folder);
	Long(folder);
	Broken(argv[0], folder);
	Places();
	Systems();
	std::filesystem::remove_all(folder);
	return Result();
}
