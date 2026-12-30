// The report: what is in it after a start that went well, one that failed, one that hung and one that crashed. For the last two the program starts itself
// again: "report_tests crash FOLDER" and "report_tests hang FOLDER".
#include "app/report/reportFile.h"
#include "app/system/thisSystem.h"
#include "transport/sleeper.h"

#include "own-name.h"
#include "pads-check.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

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
	{
		ReportFile report;
		CHECK(report.Open(folder) && !report.BrokeBefore());
		const std::string much(300, 'x');
		for (int i = 0; i < 1000; i++) {
			report.Line("%s", much.c_str());
		}
		CHECK(std::filesystem::file_size(file) < 100000);
		report.Fault("the last words"); // there is always room for them
		report.Close();
		CHECK(Has(Read(file), "the last words") && Has(Read(file), "  the end\n") && std::filesystem::file_size(file) < 100000);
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
	Broken(argv[0], folder);
	Places();
	Systems();
	std::filesystem::remove_all(folder);
	return Result();
}
