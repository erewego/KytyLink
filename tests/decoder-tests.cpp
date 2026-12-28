// The choice between PyroWave's two ways, on the graphics card that is here; without one that has Vulkan 1.3 it is skipped (77). First what needs none: that a
// broken picture is seen to be one.
#include "app/player/decoderChoice.h"
#include "app/player/knownPicture.h"
#include "app/report/reportFile.h"

#include "pads-check.h"

#include <algorithm>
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

void Spots() {
	using namespace KnownPicture;
	const auto right = Planes();
	CHECK(right.size() == BYTES && Compare(right, right).Right());
	auto seen = right;
	for (uint8_t& p: seen) {
		p = static_cast<uint8_t>(p + 1); // the last place of a rounding is nobody's fault
	}
	CHECK(Compare(seen, right).Right());
	for (const size_t from: {size_t {0}, size_t {WIDTH} * HEIGHT, size_t {WIDTH} * HEIGHT * 5 / 4}) { // one spot in each plane
		seen               = right;
		const size_t width = from == 0 ? WIDTH : WIDTH / 2;
		for (size_t y = 320; y < 352; y++) {
			for (size_t x = 640; x < 672; x++) {
				seen[from + y * width + x] ^= 16u;
			}
		}
		const auto close = Compare(seen, right);
		CHECK(!close.Right() && close.planes[0] > 45);
	}
	CHECK(!Compare({}, right).Right());
}

// Until it is through. False: the card is lost.
bool Through(DecoderChoice& choice) {
	for (int i = 0; i < 1000 && choice.Looks(); i++) {
		if (choice.Look() != VK_SUCCESS) {
			return false;
		}
	}
	return !choice.Looks();
}

void Choice(Gpu& gpu, const std::filesystem::path& folder) {
	const auto kept = folder / "decoder.txt";
	{
		DecoderChoice none; // nobody has asked for it
		none.Begin(gpu);
		none.LookAgain();
		CHECK(!none.Looks() && none.Way() == DecoderWay::Compute);
	}
	ReportFile report;
	CHECK(report.Open(folder));
	DecoderChoice choice;
	choice.Use(&report, folder);
	choice.Begin(gpu);
	CHECK(choice.Looks() && Through(choice));
	const std::string found = Read(kept);
	std::printf("%s%s", found.c_str(), Read(report.File()).c_str());
	CHECK(Has(found, gpu.Name()) && Has(found, "\ncompute right ") && Has(found, "\nfragment right "));
	CHECK(Has(Read(report.File()), "pictures are unpacked by "));
	const auto way = choice.Way();
	choice.End();
	choice.Begin(gpu); // it is known now
	CHECK(!choice.Looks() && choice.Way() == way);
	{ // and each report says all that was measured, also that of a later start
		choice.End();
		const auto other = folder / "later";
		std::filesystem::create_directory(other);
		ReportFile later;
		CHECK(later.Open(other));
		choice.Use(&later, folder);
		choice.Begin(gpu);
		const std::string says = Read(later.File());
		CHECK(!choice.Looks() && Has(says, "unpacking by compute, found out at an earlier start: right, 3840x1920: ") && Has(says, "unpacking by fragment, found out at an earlier start: right"));
		CHECK(Has(says, " dB, worst spot ") && Has(says, " ms, 95 of 100 within "));
		choice.Use(&report, folder);
	}
	choice.LookAgain();
	CHECK(choice.Looks() && choice.Look() == VK_SUCCESS && Has(Read(kept), "\ncompute broke "));
	choice.End(); // the player leaves in the middle
	CHECK(Has(Read(kept), "\ncompute unknown "));

	const auto write = [&](const char* rest) {
		std::string first = found.substr(0, found.find('\n') + 1);
		std::ofstream(kept, std::ios::binary) << first << rest;
		choice.Begin(gpu);
	};
	write("compute broke 0\nfragment right 900\n"); // it did not survive the first
	CHECK(!choice.Looks() && choice.Way() == DecoderWay::Fragment);
	write("compute wrong 100\nfragment right 900\n");
	CHECK(!choice.Looks() && choice.Way() == DecoderWay::Fragment);
	write("compute right 900\nfragment cannot 0\n");
	CHECK(!choice.Looks() && choice.Way() == DecoderWay::Compute);
	write("compute right 900\nfragment right 300\n");
	CHECK(choice.Way() == DecoderWay::Fragment);
	write("compute right 300\nfragment right 900\n");
	CHECK(choice.Way() == DecoderWay::Compute);
	write("compute wrong 1\nfragment wrong 1\n");
	CHECK(!choice.Looks() && Has(Read(report.File()), "unpacks no picture right"));
	write("rubbish");
	CHECK(choice.Looks());
	std::ofstream(kept, std::ios::binary) << "another card\ncompute broke 0\nfragment broke 0\n";
	choice.Begin(gpu);
	CHECK(choice.Looks());
	gpu.PretendLost();
	choice.Look();
	CHECK(choice.Look() == VK_ERROR_DEVICE_LOST && !choice.Looks());
	vkDeviceWaitIdle(gpu.Device()); // (it is not really lost, and still works on that picture)
	choice.End();
	CHECK(Has(Read(kept), "\ncompute broke "));
}

} // namespace

int main() {
	NoErrorWindows();
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	Spots();
	Gpu   gpu;
	Error error;
	if (!gpu.Begin(nullptr, error)) {
		std::printf("skipped: %s\n", error.Text());
		return g_failed == 0 ? 77 : 1;
	}
	std::printf("%s, %s\n", gpu.Name(), gpu.Driver().c_str());
	const auto folder = std::filesystem::absolute("decoder-tests");
	std::filesystem::remove_all(folder);
	std::filesystem::create_directory(folder);
	Choice(gpu, folder);
	// A driver that refuses to do all at once: PyroWave does with little.
	gpu.End();
	gpu.PretendRefuses();
	CHECK(gpu.Begin(nullptr, error));
	std::filesystem::remove(folder / "decoder.txt");
	DecoderChoice little;
	little.Use(nullptr, folder);
	little.Begin(gpu);
	CHECK(little.Looks() && Through(little));
	const std::string found = Read(folder / "decoder.txt");
	std::printf("with little: %s", found.c_str());
	CHECK(Has(found, "\ncompute right ") && Has(found, "\nfragment right "));
	little.End();
	gpu.End();
	std::filesystem::remove_all(folder);
	return Result();
}
