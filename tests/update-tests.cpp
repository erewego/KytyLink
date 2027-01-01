// Looking for a newer version and putting it in place, without any network but this machine's own. "update_tests swap ..." and the like: this program once more, as the one that is ended in the middle of it.
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for getenv
#endif
#include "app/update/disk.h"
#include "app/update/place.h"
#include "app/update/releaseKeys.h"
#include "app/update/updateFile.h"
#include "app/update/updater.h"
#include "tests/made-up-releases.h"
#include "tests/own-name.h"
#include "tests/pads-check.h"
#include "transport/sleeper.h"

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

#ifdef _WIN32
#include "app/update/placeWindows.h"

#include <process.h>
#else
#include "app/system/install.h"
#include "app/update/child.h"
#include "app/update/placeLinux.h"

#include <arpa/inet.h>
#include <csignal>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace KytyLink;
namespace fs = std::filesystem;
using MadeUp::NotedPlace;
using MadeUp::Page;
using MadeUp::Signer;

namespace {

constexpr uint64_t NOON = 1'800'000'000; // some day
constexpr uint64_t DAY  = UpdateFile::DAY_S;

std::string g_self;

std::string ReadAll(const fs::path& file) {
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

void WriteAll(const fs::path& file, const std::string& bytes) {
	std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes;
}

// A folder of this test's, away when it is over.
struct Folder {
	fs::path at;
	explicit Folder(const char* name): at(fs::absolute(OwnName(name))) { fs::create_directories(at); }
	~Folder() {
		std::error_code ignored;
#ifndef _WIN32
		fs::permissions(at, fs::perms::owner_all, ignored);
#endif
		fs::remove_all(at, ignored);
	}
};

template <typename F>
bool Waits(const F& until, int ms = 4000) {
	for (const uint64_t end = NowUs() + static_cast<uint64_t>(ms) * 1000; NowUs() < end; std::this_thread::sleep_for(std::chrono::milliseconds(1))) {
		if (until()) {
			return true;
		}
	}
	return until();
}

struct World {
	static inline int     g_made = 0;
	Folder                folder {("update-world-" + std::to_string(g_made++)).c_str()};
	Signer                signer, spare;
	Page                  page;
	NotedPlace::Notes     notes;
	std::atomic<uint64_t> now_s = NOON;
	AppVersion            own   = *ReadVersion("0.1.2");

	std::unique_ptr<Updater> Make(std::unique_ptr<UpdatePlace> place = nullptr) {
		UpdaterSettings s {.keys = {signer.Shown(), spare.Shown()}, .releases = "r", .own = own, .folder = folder.at, .now_s = [this] { return now_s.load(); }, .first_us = 1000, .again_us = 2000};
		return std::make_unique<Updater>(std::move(s), std::make_unique<MadeUp::PageFetcher>(page), place != nullptr ? std::move(place) : std::make_unique<NotedPlace>(notes));
	}
	std::unique_ptr<Updater> Start(bool looks = true, bool may = true) {
		auto updater = Make();
		CHECK(updater->Begin());
		updater->Set(looks, may);
		return updater;
	}
	// Looks once and says what is offered; empty: nothing.
	std::string Looked() {
		const auto updater = Start();
		const auto before  = page.Asked();
		CHECK(Waits([&] { return page.Asked() > before && !updater->TakeNews().empty(); }));
		return updater->State().version;
	}
};

void Versions() {
	for (const char* wrong: {"", "1", "1.2", "1.2.3.4", "1.2.", "1..3", ".2.3", "01.2.3", "1.2.3 ", " 1.2.3", "1.2.x", "-1.2.3", "+1.2.3", "1.2.4294967296", "1.2.3\n"}) {
		CHECK(!ReadVersion(wrong));
	}
	const auto is = [](const char* text) { return *ReadVersion(text); };
	CHECK(TextOf(is("0.10.3")) == "0.10.3" && is("0.10.0") > is("0.9.9") && is("1.0.0") > is("0.99.99") && is("0.1.2") == is("0.1.2") && is("0.1.10") > is("0.1.9"));
}

void Texts() {
	const std::string good = MadeUp::TextOf("0.2.0", "a package");
	const auto        r    = ReadRelease(good);
	CHECK(r && TextOf(r->version) == "0.2.0" && r->packages.size() == 4 && r->For(PackageFor::Frame)->file == "kytylink-0.2.0-frame.tar.gz" && r->For(PackageFor::Linux)->bytes == 9);
	// What a later version adds under the same number is left out: other lines, and packages for other systems.
	const auto later = ReadRelease(good + "notes https://somewhere\n\npackage toaster kytylink.bin 5 x\nsince 2027\n");
	CHECK(later && later->packages.size() == 4);
	CHECK(ReadRelease("kytylink-release 1\nversion 0.2.0\n") && ReadRelease("kytylink-release 1\nversion 0.2.0\n")->For(PackageFor::Linux) == nullptr);
	const auto with = [&](const std::string& from, const std::string& to) {
		std::string text = good;
		const auto  at   = text.find(from);
		CHECK(at != std::string::npos);
		return text.replace(at, from.size(), to);
	};
	const std::vector<std::string> wrong = {
		"", "\n", "kytylink-release 1\n", with("release 1", "release 2"), with("release 1", "release 1 "), with("version 0.2.0", "version 0.2"), with("version 0.2.0", "version 0.2.0\nversion 0.3.0"),
		with("version 0.2.0\n", ""), good.substr(0, good.size() - 1), with("-frame.tar.gz", "-frame.zip"), with("kytylink-0.2.0-linux", "../kytylink-0.2.0-linux"), with("kytylink-0.2.0-linux", "kytylink-0.1.0-linux"),
		with(" 9 ", " 0 "), with(" 9 ", " 09 "), with(" 9 ", " -9 "), with(" 9 ", " 268435457 "), with(" 9 ", "  9 "), with(" 9 ", " 9x "), with("package frame", "package  frame"), good + MadeUp::LineOf(PackageFor::Linux, "0.2.0", "a package"),
		with("version", "ver\tsion"), with("version", "version\r"), good + std::string(300, 'x') + "\n", good + std::string(MOST_RELEASE_BYTES, '\n'), with("package frame", std::string("package\0frame", 13)),
	};
	for (const auto& text: wrong) {
		CHECK(!ReadRelease(text));
	}
	std::string capitals = good;
	std::ranges::transform(capitals.end() - 65, capitals.end(), capitals.end() - 65, [](char c) { return static_cast<char>(std::toupper(c)); });
	CHECK(!ReadRelease(capitals) && !ReadRelease(good.substr(0, good.size() - 3) + "\n"));
	// Cut off or changed anywhere it is never a worse crash than "no".
	for (size_t i = 0; i < good.size(); i++) {
		ReadRelease(good.substr(0, i));
		std::string odd = good;
		odd[i]          = static_cast<char>(odd[i] ^ 0x15);
		ReadRelease(odd);
	}
}

void Signatures() {
	const Signer      first, second, stranger;
	const std::string text = MadeUp::TextOf("0.2.0", "a package");
	const std::vector keys = {first.Shown(), second.Shown()};
	const auto        sign = [&](const Signer& by) { return by.Sign(text); };
	const auto        good = [&](const std::string& what, const std::string& signature) { return IsSigned(what, MadeUp::BytesOf(signature), keys); };
	CHECK(good(text, sign(first)) && good(text, sign(second)) && !good(text, sign(stranger)));
	CHECK(!good(text + " ", sign(first)) && !good(text.substr(1), sign(first)) && !good("", sign(first)) && !good(text, "") && !good(text, sign(first).substr(1)) && !good(text, sign(first) + "x") && !good(text, std::string(64, '\0')));
	CHECK(!IsSigned(text, MadeUp::BytesOf(sign(first)), {}));
	for (size_t i = 0; i < SIGNATURE_BYTES; i++) {
		auto wrong = sign(first);
		wrong[i]   = static_cast<char>(wrong[i] ^ 1);
		CHECK(!good(text, wrong));
	}
	// The same key for the bare text, as for something else it might sign one day, is none for a release.
	std::array<uint8_t, 64> bare;
	std::array<uint8_t, 32> shown;
	std::array<uint8_t, 64> secret;
	crypto_sign_seed_keypair(shown.data(), secret.data(), first.seed.bytes.data());
	crypto_sign_detached(bare.data(), nullptr, MadeUp::BytesOf(text).data(), text.size(), secret.data());
	CHECK(!good(text, {bare.begin(), bare.end()}));
	size_t in = 0;
	for (const auto key: RELEASE_KEYS) {
		in += key.empty() ? 0 : 1;
	}
	CHECK(KeysHere().size() == in);
}

void Days() {
	UpdateFile f;
	CHECK(f.IsDue(NOON) && f.IsDue(0));
	f.Looks(NOON);
	CHECK(!f.Follow(NOON) && !f.IsDue(NOON) && !f.IsDue(NOON + DAY - 1) && f.IsDue(NOON + DAY));
	// Set back by a year: a day from when that is seen, and no more often when it is set back again.
	const uint64_t back = NOON - 365 * DAY;
	CHECK(!f.IsDue(back) && f.Follow(back) && !f.Follow(back + 100) && !f.IsDue(back + DAY - 1) && f.IsDue(back + DAY));
	CHECK(f.Follow(back - DAY) && !f.IsDue(back - 1) && f.IsDue(back));
	f.Looks(back);
	CHECK(f.back_s == 0 && !f.IsDue(back + 5) && f.IsDue(NOON));
	// Right again before the day is over: it counts from the look.
	f.Looks(NOON);
	f.Follow(back);
	CHECK(f.Follow(NOON + 5) && f.back_s == 0 && !f.IsDue(NOON + 5) && f.IsDue(NOON + DAY));
	// As a file.
	const Signer by;
	f.Follow(back);
	f.text          = MadeUp::TextOf("0.2.0", "p");
	const auto sign = by.Sign(f.text);
	std::ranges::copy(MadeUp::BytesOf(sign), f.signature.begin());
	const auto again = UpdateFile::Read(f.Bytes());
	const std::vector keys = {by.Shown()};
	CHECK(again.looked_s == f.looked_s && again.back_s == f.back_s && again.text == f.text && again.Found(keys) && f.Bytes().size() <= MOST_RELEASE_BYTES + 512);
	for (const char* odd: {"", "looked", "looked x\n", "looked 5x\n", "release\n", "release\nkytylink-release 1\n", "signature 00\nrelease\nx", "\n\n\n", "looked 99999999999999999999999\n"}) {
		const auto read = UpdateFile::Read(odd);
		CHECK(read.looked_s == 0 && !read.Found(keys));
	}
	f.gone = true;
	CHECK(UpdateFile::Read(f.Bytes()).gone && !UpdateFile::Read(f.Bytes()).Offered(keys) && UpdateFile::Read(f.Bytes()).Found(keys) && !again.gone && again.Offered(keys) && f.Bytes().size() <= MOST_RELEASE_BYTES + 512);
	CHECK(UpdateFile::Read("looked 5\nlater 7\nback 3\n").looked_s == 5 && UpdateFile::Read("looked 5\nlater 7\nback 3\n").back_s == 3);
}

void WhatIsOffered() {
	World w;
	w.page.Put(w.signer, "0.1.2", "p");
	CHECK(w.Looked().empty()); // the same
	w.now_s += DAY;
	w.page.Put(w.signer, "0.1.1", "p");
	CHECK(w.Looked().empty()); // an older one
	w.now_s += DAY;
	w.page.Put(Signer(), "0.2.0", "p");
	CHECK(w.Looked().empty()); // somebody else's
	w.now_s += DAY;
	w.page.Put(w.signer, "0.2.0", "p");
	w.page.files["r/latest/download/kytylink-release.txt"][30] ^= 1;
	CHECK(w.Looked().empty()); // changed after it was signed
	w.now_s += DAY;
	w.page.PutText("kytylink-release 2\nversion 0.2.0\n", w.signer, "0.2.0", "p");
	CHECK(w.Looked().empty()); // a later format
	w.now_s += DAY;
	w.page.PutText("kytylink-release 1\nversion 0.2.0\n" + MadeUp::LineOf(PackageFor::Windows, "0.2.0", "p"), w.signer, "0.2.0", "p");
	CHECK(w.Looked().empty()); // nothing for this system
	w.now_s += DAY;
	w.page.PutText(MadeUp::TextOf("0.10.0", "p") + "more\n" + std::string(200, '\n'), w.spare, "0.10.0", "p"); // the second key, and lines of a later version
	CHECK(w.Looked() == "0.10.0");
	// An older one that was signed once takes nothing back, and neither does a page that is empty.
	for (const char* version: {"0.9.0", "0.1.0"}) {
		w.now_s += DAY;
		w.page.Put(w.signer, version, "p");
		CHECK(w.Looked() == "0.10.0");
	}
	w.now_s += DAY;
	w.page.files.clear();
	CHECK(w.Looked() == "0.10.0");
	w.now_s += DAY;
	w.page.Put(w.signer, "0.11.0", "p");
	CHECK(w.Looked() == "0.11.0");
	// Too large, and a signature that is.
	w.now_s += DAY;
	w.page.PutText(MadeUp::TextOf("0.12.0", "p") + std::string(MOST_RELEASE_BYTES, '\n'), w.signer, "0.12.0", "p");
	CHECK(w.Looked() == "0.11.0");
	w.now_s += DAY;
	w.page.Put(w.signer, "0.12.0", "p");
	w.page.files["r/latest/download/kytylink-release.sig"] += "x";
	CHECK(w.Looked() == "0.11.0");
	// Known at the next start without asking, and no more once this is that one, or the file was changed by somebody.
	const auto asked = w.page.Asked();
	{
		const auto updater = w.Start();
		CHECK(Waits([&] { return updater->State().step == UpdateStep::Offered; }) && updater->State().version == "0.11.0");
	}
	w.own = *ReadVersion("0.11.0");
	{
		const auto updater = w.Start();
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		CHECK(updater->State().step == UpdateStep::None);
	}
	w.own           = *ReadVersion("0.1.2");
	const auto file = w.folder.at / "update";
	auto       text = ReadAll(file);
	text.replace(text.find("version 0.11.0"), 14, "version 0.99.0");
	WriteAll(file, text);
	{
		const auto updater = w.Start();
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		CHECK(updater->State().step == UpdateStep::None && updater->State().version.empty());
	}
	CHECK(w.page.Asked() == asked);
}

void HowOften() {
	World w;
	w.page.Put(w.signer, "0.1.0", "p");
	// Off: not one request, at the start and later. On: one look, which is two of them.
	{
		const auto updater = w.Start(false);
		std::this_thread::sleep_for(std::chrono::milliseconds(60));
		CHECK(w.page.Asked() == 0 && updater->State().step == UpdateStep::None && !fs::exists(w.folder.at / "update"));
		updater->Set(true, true);
		CHECK(Waits([&] { return w.page.Asked() == 2; }));
		std::this_thread::sleep_for(std::chrono::milliseconds(60));
		CHECK(w.page.Asked() == 2);
		CHECK(w.page.asked[0] == "r/latest/download/kytylink-release.txt" && w.page.asked[1] == "r/latest/download/kytylink-release.sig");
		// The app goes on into the next day.
		w.now_s += DAY - 1;
		std::this_thread::sleep_for(std::chrono::milliseconds(40));
		CHECK(w.page.Asked() == 2);
		w.now_s += 1;
		CHECK(Waits([&] { return w.page.Asked() == 4; }));
	}
	// Before anybody has said whether it may: nothing.
	w.now_s += DAY;
	{
		const auto updater = w.Make();
		CHECK(updater->Begin());
		std::this_thread::sleep_for(std::chrono::milliseconds(40));
	}
	CHECK(w.page.Asked() == 4);
	// Ten starts, without a network: one look.
	w.page.away = true;
	for (int i = 0; i < 10; i++) {
		const auto updater = w.Start();
		CHECK(Waits([&] { return w.page.Asked() == 5; }));
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		CHECK(updater->State().step == UpdateStep::None);
	}
	CHECK(w.page.Asked() == 5);
	// The clock was set back by years: a day after that it goes on.
	w.page.away = false;
	w.now_s -= 1000 * DAY;
	{
		const auto updater = w.Start();
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		CHECK(w.page.Asked() == 5 && ReadAll(w.folder.at / "update").find("back ") != std::string::npos);
		w.now_s += DAY - 60;
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		CHECK(w.page.Asked() == 5);
		w.now_s += 60;
		CHECK(Waits([&] { return w.page.Asked() == 7; }));
	}
	// While a title is there none, however long that is, and the thread sleeps; after it the look that was due. One that is on its way ends, and was the day's.
	w.now_s += DAY;
	{
		const auto updater = w.Start(true, false);
		const auto before  = std::clock();
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
		CHECK(w.page.Asked() == 7 && !updater->State().may);
#ifndef _WIN32 // (there it is the time of the clock on the wall)
		CHECK(std::clock() - before < CLOCKS_PER_SEC / 20);
#endif
		static_cast<void>(before);
		w.page.stands = true;
		updater->Set(true, true);
		CHECK(Waits([&] { return w.page.Asked() == 8; }));
		updater->Set(true, false);
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		w.page.stands = false;
		updater->Set(true, true);
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		CHECK(w.page.Asked() == 8); // (neither its signature nor the text once more)
	}
	w.page.asked.pop_back(); // (so that the numbers below are those of whole looks)
	// Two copies at once.
	w.now_s += DAY;
	{
		const auto one = w.Start(), two = w.Start();
		CHECK(Waits([&] { return w.page.Asked() == 9; }));
		std::this_thread::sleep_for(std::chrono::milliseconds(60));
		CHECK(w.page.Asked() == 9);
	}
	// Where the day cannot be written down nobody is asked.
	w.now_s += DAY;
	fs::remove(w.folder.at / "update");
	fs::create_directory(w.folder.at / "update");
	WriteAll(w.folder.at / "update" / "x", "x");
	{
		const auto updater = w.Start();
		CHECK(Waits([&] { return !updater->TakeNews().empty(); }));
	}
	CHECK(w.page.Asked() == 9);
	// No key, no way out, no folder: there is nothing of it.
	CHECK(!Updater({.releases = "r", .own = w.own, .folder = w.folder.at}, std::make_unique<MadeUp::PageFetcher>(w.page), std::make_unique<NotedPlace>(w.notes)).Begin());
	CHECK(!Updater({.keys = {w.signer.Shown()}, .releases = "r", .own = w.own, .folder = w.folder.at}, nullptr, std::make_unique<NotedPlace>(w.notes)).Begin());
	CHECK(!Updater({.keys = {w.signer.Shown()}, .releases = "r", .own = w.own}, std::make_unique<MadeUp::PageFetcher>(w.page), std::make_unique<NotedPlace>(w.notes)).Begin());
}

void Pressed() {
	World             w;
	const std::string package(50'000, 'p');
	w.page.Put(w.signer, "0.2.0", package);
	const auto offered = [&](const Updater& u) { return Waits([&] { return u.State().step == UpdateStep::Offered; }); };
	const auto ends    = [&](const Updater& u) { return Waits([&] { return u.State().step == UpdateStep::Failed || u.State().step == UpdateStep::Ready; }); };
	{
		const auto u = w.Start();
		CHECK(offered(*u) && u->State().installs && u->State().may && w.notes.begun == 0); // by itself nothing comes
		u->Update();
		CHECK(ends(*u) && u->State().step == UpdateStep::Ready && w.notes.package == package && w.notes.swapped == 1);
		CHECK(w.page.asked.back() == "r/download/v0.2.0/kytylink-0.2.0-linux-x86_64.AppImage" && w.page.asked.size() == 3);
		CHECK(u->TakeStartsAgain() && !u->TakeStartsAgain() && u->Program() == "the new one");
	}
	// What can go wrong, and what is said of it. After each the next press is a new try.
	const auto u = w.Start();
	CHECK(offered(*u));
	const auto fails = [&](UpdateFault fault) {
		const int dropped = w.notes.dropped;
		u->Update();
		CHECK(u->State().step != UpdateStep::Offered);
		CHECK(ends(*u) && u->State().step == UpdateStep::Failed && u->State().fault == fault && w.notes.swapped == 1 && w.notes.dropped == dropped + 1 && !u->TakeStartsAgain() && !u->TakeNews().empty());
	};
	const std::string at    = "r/download/v0.2.0/kytylink-0.2.0-linux-x86_64.AppImage";
	auto&             there = w.page.files[at];
	there[49'999] ^= 1;
	fails(UpdateFault::WrongFile);
	there = package + "x";
	fails(UpdateFault::WrongFile);
	there = package.substr(1);
	fails(UpdateFault::WrongFile);
	there      = package;
	w.page.cut = 20'000;
	fails(UpdateFault::NoConnection);
	w.page.cut  = 0;
	w.page.away = true;
	fails(UpdateFault::NoConnection);
	w.page.away = false;
	for (const auto fault: {UpdateFault::DiskFull, UpdateFault::NotWritable}) {
		for (auto* when: {&w.notes.begin, &w.notes.take, &w.notes.unpack, &w.notes.swap}) {
			*when = fault;
			fails(fault);
			*when = UpdateFault::None;
		}
	}
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK(u->State().step == UpdateStep::Failed); // (it stays until the next press)
	// Another copy of the app is at it.
	{
		FileLock other;
		CHECK(Waits([&] { return other.Take(w.folder.at / "update.lock"); }));
		u->Update();
		CHECK(ends(*u) && u->State().fault == UpdateFault::Busy);
	}
	// A title begins: the download ends, and is offered again. While there is one a press does nothing.
	w.page.stands = true;
	u->Update();
	CHECK(Waits([&] { return w.page.asked.back() == at && u->State().step == UpdateStep::Downloading; }));
	u->Set(true, false);
	CHECK(offered(*u) && !u->State().may && w.notes.swapped == 1);
	const auto asked = w.page.Asked();
	u->Update();
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK(u->State().step == UpdateStep::Offered && w.page.Asked() == asked);
	w.page.stands = false;
	// It begins while the package is unpacked: the old one stays too.
	w.notes.unpacks_long = true;
	u->Set(true, true);
	u->Update();
	CHECK(Waits([&] { return u->State().step == UpdateStep::Installing; }));
	u->Set(true, false);
	CHECK(offered(*u) && w.notes.swapped == 1);
	w.notes.unpacks_long = false;
	// Switched off on the way.
	w.page.stands = true;
	u->Set(true, true);
	u->Update();
	CHECK(Waits([&] { return w.page.Asked() > asked + 1 && u->State().step == UpdateStep::Downloading; }));
	u->Set(false, true);
	CHECK(u->State().step == UpdateStep::None);
	w.page.stands = false;
	u->Update();
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK(w.notes.swapped == 1);
	u->Set(true, true);
	CHECK(offered(*u));
	// It is there, and a title began in that moment: the app does not start again by itself, but when it is pressed once more.
	u->Update();
	CHECK(ends(*u) && u->State().step == UpdateStep::Ready && w.notes.swapped == 2);
	u->Set(true, false);
	CHECK(!u->TakeStartsAgain());
	u->Set(true, true);
	CHECK(!u->TakeStartsAgain());
	u->Update();
	CHECK(u->TakeStartsAgain() && w.notes.swapped == 2);
	// Nor does that need the setting: there is nothing to ask the internet for any more.
	const auto before = w.page.Asked();
	u->Set(false, true);
	CHECK(u->State().step == UpdateStep::Ready && !u->TakeStartsAgain());
	u->Update();
	CHECK(u->TakeStartsAgain() && w.page.Asked() == before);
}

void TakenBack() {
	World w;
	w.page.Put(w.signer, "0.2.0", "p");
	const auto u = w.Start();
	CHECK(Waits([&] { return u->State().step == UpdateStep::Offered; }));
	w.page.files.erase("r/download/v0.2.0/kytylink-0.2.0-linux-x86_64.AppImage");
	u->Update();
	CHECK(Waits([&] { return u->State().step == UpdateStep::Failed; }) && u->State().fault == UpdateFault::NotThere);
	u->End();
	{
		const auto next = w.Start();
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		CHECK(next->State().step == UpdateStep::None);
	}
	// But nothing older comes after it, though that is newer than the app. The same one does when the page has it again, and so does a newer one.
	for (const auto& [version, offered]: {std::pair("0.1.9", ""), std::pair("0.2.0", "0.2.0"), std::pair("0.1.9", "0.2.0"), std::pair("0.2.1", "0.2.1")}) {
		w.now_s += DAY;
		w.page.Put(w.signer, version, "p");
		CHECK(w.Looked() == offered);
	}
	// Where it cannot install it only says so.
	World v;
	v.notes.installs = false;
	v.page.Put(v.signer, "0.2.0", "p");
	const auto says = v.Start();
	CHECK(Waits([&] { return says->State().step == UpdateStep::Offered; }) && !says->State().installs);
	says->Update();
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK(says->State().step == UpdateStep::Offered && v.page.Asked() == 2 && v.notes.begun == 0);
}

// The app ends, or the switch goes off, whatever the network is at.
void EndsAtOnce() {
	World w;
	w.page.Put(w.signer, "0.2.0", std::string(5000, 'p'));
	w.page.stands = true;
	{
		const auto u = w.Start();
		CHECK(Waits([&] { return w.page.Asked() == 1; }));
		const uint64_t from = NowUs();
		u->End();
		CHECK(NowUs() - from < 300'000);
	}
	w.now_s += DAY;
	const auto u = w.Start();
	CHECK(Waits([&] { return w.page.Asked() == 2; }));
	u->Set(false, true);
	w.page.stands = false;
	std::this_thread::sleep_for(std::chrono::milliseconds(30));
	CHECK(w.page.Asked() == 2); // (the signature was not asked for any more)
}

// ---- The places

ReleasePackage PackageOf(PackageFor system, const std::string& version, const std::string& bytes) {
	return *ReadRelease(MadeUp::TextOf(version, bytes))->For(system);
}

UpdateFault PutThere(UpdatePlace& place, const std::string& version, const std::string& bytes) {
	const std::atomic<bool> stop    = false;
	const auto              package = PackageOf(place.For(), version, bytes);
	auto                    fault   = place.Begin(package);
	for (size_t at = 0; fault == UpdateFault::None && at < bytes.size(); at += 65536) {
		fault = place.Take(MadeUp::BytesOf(bytes).subspan(at, std::min<size_t>(65536, bytes.size() - at)));
	}
	fault = fault == UpdateFault::None ? place.Unpack(*ReadVersion(version), stop) : fault;
	fault = fault == UpdateFault::None ? place.Swap(*ReadVersion(version), stop) : fault;
	fault != UpdateFault::None ? place.Drop() : void();
	return fault;
}

// This program once more puts `package` there and is ended, without any warning, before its step `at`. True: it came to its end.
constexpr int ENDED_BEFORE = 9;

int SwapAndEnd(std::unique_ptr<UpdatePlace> place, const std::string& package, int at) {
	int steps   = 0;
	place->step = [&] {
		if (++steps == at) {
#ifdef _WIN32
			TerminateProcess(GetCurrentProcess(), ENDED_BEFORE);
#else
			raise(SIGKILL);
#endif
		}
	};
	place->Clear(); // as at each start
	return PutThere(*place, "0.2.0", ReadAll(package)) == UpdateFault::None ? 0 : 3;
}

#ifdef _WIN32

bool RunAgain(const fs::path& program, const std::vector<std::string>& words) {
	std::vector<std::wstring> wide = {L"\"" + program.wstring() + L"\""};
	for (const auto& word: words) {
		wide.push_back(L"\"" + fs::path(word).wstring() + L"\"");
	}
	std::vector<const wchar_t*> all;
	for (const auto& word: wide) {
		all.push_back(word.c_str());
	}
	all.push_back(nullptr);
	const auto over = _wspawnv(_P_WAIT, program.c_str(), all.data());
	CHECK(over == 0 || over == ENDED_BEFORE);
	return over == 0;
}

// The folder of the .zip: the program in it is this one, and runs while it is replaced.
void WindowsFolder() {
	Folder     all("update windows");
	const auto app = all.at / "KytyLink app", packed = all.at / "kytylink-0.2.0-windows";
	const auto old = [&] {
		std::error_code ignored;
		fs::remove_all(app, ignored);
		fs::create_directories(app / "steam-art");
		fs::copy_file(g_self, app / "kytylink.exe");
		WriteAll(app / "library.dll", "old library");
		WriteAll(app / "README.txt", "old");
		WriteAll(app / "mine.txt", "the player's own");
	};
	old();
	CHECK(IsOurFolder(app) && !IsOurFolder(all.at));
	if (!ChangesAtOnce(app)) {
		std::printf("  this disk cannot change several files at once: the swap is not tried\n");
		return;
	}
	fs::create_directories(packed / "more" / "deep");
	const std::string program = ReadAll(g_self) + "and more"; // (it says yes to SELF_CHECK, and is another one)
	WriteAll(packed / "kytylink.exe", program);
	WriteAll(packed / "library.dll", "new library");
	WriteAll(packed / "more" / "deep" / "b", "new");
	const auto zip = all.at / "package.zip";
	const auto pack = [&] { CHECK(std::system(("cd /d \"" + all.at.string() + "\" && C:\\Windows\\System32\\tar.exe -a -cf package.zip kytylink-0.2.0-windows").c_str()) == 0); };
	pack();
	const auto size   = fs::file_size(g_self);
	const auto is_old = [&] { return fs::file_size(app / "kytylink.exe") == size && ReadAll(app / "library.dll") == "old library" && ReadAll(app / "README.txt") == "old" && !fs::exists(app / "more" / "deep" / "b"); };
	const auto is_new = [&] { return fs::file_size(app / "kytylink.exe") == program.size() && ReadAll(app / "library.dll") == "new library" && ReadAll(app / "README.txt") == "old" && ReadAll(app / "more" / "deep" / "b") == "new"; };
	int        olds = 0, news = 0;
	for (int at = 1; at < 100; at++) {
		old();
		const bool over = RunAgain(app / "kytylink.exe", {"swap", app.string(), zip.string(), std::to_string(at)});
		CHECK(is_old() != is_new() && ReadAll(app / "mine.txt") == "the player's own");
		olds += is_old();
		news += is_new();
		const auto place = MakeFolderPlace(app); // the next start
		place->Clear();
		CHECK(!fs::exists(app / "kytylink-update"));
		if (over) {
			CHECK(is_new());
			break;
		}
		CHECK(at < 99);
	}
	CHECK(olds >= 10 && news >= 2);
	std::printf("  ended before each step: %d times the old one was there, %d times the new one\n", olds, news);
	// Another copy of the old one still runs: it is in the way of nothing, and its files go later.
	old();
	const auto holds = CreateFileW((app / "kytylink.exe").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
	CHECK(PutThere(*MakeFolderPlace(app), "0.2.0", ReadAll(zip)) == UpdateFault::None && is_new());
	CloseHandle(holds);
	// What is no package, and one that is held so that it cannot be renamed.
	old();
	const auto place = MakeFolderPlace(app);
	CHECK(PutThere(*place, "0.2.0", "not a zip") == UpdateFault::WrongFile && is_old() && !fs::exists(app / "kytylink-update"));
	const auto fixed = CreateFileW((app / "library.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	CHECK(PutThere(*place, "0.2.0", ReadAll(zip)) == UpdateFault::NotWritable && is_old());
	CloseHandle(fixed);
	// Somebody has put another program there since the app was started: a newer one stays, and so does one that does not say what it is.
	const auto other = [&](const fs::path& from) {
		fs::remove(app / "kytylink.exe");
		fs::copy_file(from, app / "kytylink.exe");
		fs::last_write_time(app / "kytylink.exe", fs::file_time_type::clock::now());
		const auto size_there = fs::file_size(app / "kytylink.exe");
		const auto fault      = PutThere(*place, "0.2.0", ReadAll(zip));
		CHECK(fs::file_size(app / "kytylink.exe") == size_there && ReadAll(app / "library.dll") == "old library" && !fs::exists(app / "kytylink-update"));
		return fault;
	};
	CHECK(other("C:/Windows/System32/tar.exe") == UpdateFault::None); // (its version is 3 and more)
	WriteAll(all.at / "unknown.exe", ReadAll(g_self) + "x");
	CHECK(other(all.at / "unknown.exe") == UpdateFault::NotInstalled && !place->Why().empty());
	// What its own folder would be leads somewhere else: nothing there is touched, neither by clearing nor by an update.
	old();
	const auto again = MakeFolderPlace(app);
	WriteAll(all.at / "packed.zip", ReadAll(zip));
	fs::create_directories(all.at / "precious" / "deep");
	WriteAll(all.at / "precious" / "deep" / "file", "precious");
	const auto leads = [&](const fs::path& from) { CHECK(std::system(("mklink /J \"" + from.string() + "\" \"" + (all.at / "precious").string() + "\" >nul").c_str()) == 0); };
	const auto whole = [&] { return ReadAll(all.at / "precious" / "deep" / "file") == "precious" && std::distance(fs::directory_iterator(all.at / "precious"), fs::directory_iterator()) == 1; };
	leads(app / "kytylink-update");
	again->Clear();
	CHECK(whole() && PutThere(*again, "0.2.0", ReadAll(zip)) == UpdateFault::NotWritable && whole() && is_old());
	RemoveDirectoryW((app / "kytylink-update").c_str());
	fs::create_directory(app / "kytylink-update");
	leads(app / "kytylink-update" / "1");
	again->Clear();
	CHECK(whole() && !fs::exists(app / "kytylink-update"));
	// One that does not start here changes nothing: one that ends with something else, one of another version, and no program at all.
	const auto refused = [&](const char* says) { CHECK(PutThere(*again, "0.2.0", ReadAll(zip)) == UpdateFault::NotInstalled && is_old() && again->Why().find(says) != std::string::npos && !fs::exists(app / "kytylink-update")); };
	_putenv_s("REFUSES", "1");
	refused("ended with 53");
	_putenv_s("REFUSES", "");
	WriteAll(packed / "kytylink.exe", ReadAll("C:/Windows/System32/tar.exe"));
	pack();
	refused("says that it is 3.");
	WriteAll(packed / "kytylink.exe", "no program");
	pack();
	refused("error");
	CHECK(FaultOf(ERROR_DISK_FULL) == UpdateFault::DiskFull && RoomFor(app, uint64_t {1} << 60u) == UpdateFault::DiskFull);
}

// In place of a program, with the same words.
void StartsInstead() {
	Folder     all("update start");
	const auto said = all.at / "said";
	_putenv_s("SAID", said.string().c_str());
	CHECK(RunAgain(g_self, {"instead", "--fullscreen", "a b"}));
	CHECK(Waits([&] { return ReadAll(said) == "--fullscreen|a b|4"; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(50)); // (until it is gone, and its folder can go)
	_putenv_s("SAID", "");
}

#else

bool RunAgain(const fs::path& program, const std::vector<std::string>& words) {
	const pid_t child = fork();
	if (child == 0) {
		std::vector<char*> all = {const_cast<char*>(program.c_str())};
		for (const auto& word: words) {
			all.push_back(const_cast<char*>(word.c_str()));
		}
		all.push_back(nullptr);
		execv(program.c_str(), all.data());
		_exit(99);
	}
	int over = 0;
	waitpid(child, &over, 0);
	CHECK((WIFEXITED(over) && WEXITSTATUS(over) == 0) || (WIFSIGNALED(over) && WTERMSIG(over) == SIGKILL));
	return WIFEXITED(over);
}

std::string Image(const std::string& text) {
	return std::string("\x7f" "ELF\x02\x01\x01\0AI\x02", 11) + text;
}

// One that starts: what its runtime would do, is a script here. It wants to be started as an image of its own.
std::string Says(const std::string& version, const std::string& more = "") {
	return "#!/bin/sh\n[ \"$*\" = --self-check ] && [ \"${APPDIR-none} ${APPIMAGE-none} ${APPIMAGE_EXTRACT_AND_RUN-none}\" = \"none none ${WANTS-none}\" ] || { echo \"$*, $APPDIR\" >&2; exit 4; }\n" + more + "echo KytyLink " + version + "\nexit 0\n";
}

size_t CountIn(const fs::path& folder) {
	return static_cast<size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
}

void TheImage() {
	Folder            all("update image");
	const auto        image = all.at / "My KytyLink.AppImage", zip = all.at / "new";
	const std::string before = Image("old"), after = Says("0.2.0") + std::string(300'000, 'n');
	WriteAll(zip, after);
	const auto old = [&] {
		std::error_code ignored;
		fs::remove(image, ignored);
		WriteAll(image, before);
		chmod(image.c_str(), 0751);
	};
	const auto mode = [&] {
		struct stat about = {};
		stat(image.c_str(), &about);
		return about.st_mode & 07777u;
	};
	int olds = 0, news = 0;
	for (int at = 1; at < 100; at++) {
		old();
		const bool over = RunAgain(g_self, {"swap", image, zip, std::to_string(at)});
		const auto is   = ReadAll(image);
		CHECK((is == before || is == after) && mode() == 0751);
		olds += is == before;
		news += is == after;
		MakeImagePlace(image)->Clear();
		CHECK(CountIn(all.at) == 2);
		if (over) {
			CHECK(is == after);
			break;
		}
		CHECK(at < 99);
	}
	CHECK(olds >= 3 && news >= 2);
	std::printf("  ended before each step: %d times the old one was there, %d times the new one\n", olds, news);
	// By a link: what it leads to is replaced, and the link stays.
	old();
	const auto link = all.at / "link";
	fs::create_symlink(image, link);
	const auto mounted = all.at / "mounted";
	fs::create_directories(mounted / "usr/bin");
	CHECK(ImageOf(mounted / "usr/bin/kytylink", link.c_str(), mounted.c_str()) == image);
	CHECK(ImageOf("/usr/bin/kytylink", link.c_str(), mounted.c_str()).empty()); // started from another AppImage's terminal
	CHECK(ImageOf(mounted / "usr/bin/kytylink", zip.c_str(), nullptr).empty() && ImageOf(mounted / "usr/bin/kytylink", nullptr, mounted.c_str()).empty());
	WriteAll(all.at / "text", "no AppImage at all");
	CHECK(ImageOf(mounted / "usr/bin/kytylink", (all.at / "text").c_str(), mounted.c_str()).empty());
	CHECK(PutThere(*MakeImagePlace(image), "0.2.0", after) == UpdateFault::None && fs::is_symlink(link) && ReadAll(link) == after);
	// One that does not start here changes nothing: a library is missing, it says another version or nothing of a version, or it is not for this processor at all.
	old();
	const auto place = MakeImagePlace(image);
	for (const auto& [bytes, says]: {std::pair(std::string("#!/bin/sh\necho 'libc.so.6: version GLIBC_9.99 not found' >&2\nexit 1\n"), "GLIBC_9.99"), std::pair(std::string("#!/bin/sh\nexit 127\n"), "127"), std::pair(Says("0.1.9"), "0.1.9"), std::pair(std::string("#!/bin/sh\necho usage\n"), "does not start"), std::pair(Image("new"), "does not start")}) {
		CHECK(PutThere(*place, "0.2.0", bytes) == UpdateFault::NotInstalled && ReadAll(image) == before && mode() == 0751 && place->Why().find(says) != std::string::npos && CountIn(all.at) == 5);
	}
	// Where this one was unpacked because there is no FUSE, the new one has to be too.
	setenv("APPDIR", mounted.c_str(), 1);
	setenv("APPIMAGE", image.c_str(), 1);
	setenv("WANTS", "1", 1);
	CHECK(PutThere(*place, "0.2.0", after) == UpdateFault::None && ReadAll(image) == after);
	for (const char* name: {"APPDIR", "APPIMAGE", "WANTS"}) {
		unsetenv(name);
	}
	// It is asked for as long as somebody wants it.
	old();
	{
		const std::atomic<bool> now   = true;
		const auto              slow  = Says("0.2.0", "sleep 9\n");
		const auto              tries = MakeImagePlace(image);
		const uint64_t          from  = NowUs();
		CHECK(tries->Begin(PackageOf(PackageFor::Linux, "0.2.0", slow)) == UpdateFault::None && tries->Take(MadeUp::BytesOf(slow)) == UpdateFault::None && tries->Unpack(*ReadVersion("0.2.0"), now) != UpdateFault::None && NowUs() - from < 1'000'000);
		tries->Drop();
	}
	// Somebody has put another one there since the app was started: this version and a newer one stay, and so does one that says nothing of itself. An older one does not.
	const auto other = [&](const std::string& bytes) {
		old();
		const auto since = MakeImagePlace(image);
		WriteAll(image, bytes);
		const auto fault = PutThere(*since, "0.2.0", after);
		CHECK(CountIn(all.at) == 5);
		return fault;
	};
	CHECK(other(Says("0.3.0")) == UpdateFault::None && ReadAll(image) == Says("0.3.0"));
	CHECK(other(Says("0.2.0", "# by hand\n")) == UpdateFault::None && ReadAll(image) == Says("0.2.0", "# by hand\n"));
	CHECK(other(Image("another")) == UpdateFault::NotInstalled && ReadAll(image) == Image("another"));
	CHECK(other(Says("0.1.9")) == UpdateFault::None && ReadAll(image) == after);
	// A file of somebody's under the name of the new one is not written through.
	old();
	const auto beside = all.at / ".My KytyLink.AppImage.update";
	WriteAll(all.at / "precious", "precious");
	fs::create_symlink(all.at / "precious", beside);
	CHECK(PutThere(*MakeImagePlace(image), "0.2.0", after) != UpdateFault::None && ReadAll(all.at / "precious") == "precious" && ReadAll(image) == before);
	fs::remove(beside);
	// The disk is full: as far as the system lets a file grow here. And said before when there is not enough.
	rlimit usual = {};
	getrlimit(RLIMIT_FSIZE, &usual);
	const rlimit little = {100'000, usual.rlim_max};
	signal(SIGXFSZ, SIG_IGN);
	setrlimit(RLIMIT_FSIZE, &little);
	const auto full = PutThere(*MakeImagePlace(image), "0.2.0", after);
	setrlimit(RLIMIT_FSIZE, &usual);
	CHECK(full == UpdateFault::DiskFull && ReadAll(image) == before && !fs::exists(beside));
	CHECK(RoomFor(all.at, uint64_t {1} << 60u) == UpdateFault::DiskFull && RoomFor(all.at, 1000) == UpdateFault::None);
	// No right to write.
	if (geteuid() != 0) {
		fs::permissions(all.at, fs::perms::owner_read | fs::perms::owner_exec);
		CHECK(PutThere(*place, "0.2.0", after) == UpdateFault::NotWritable && !place->Why().empty() && ReadAll(image) == before);
		fs::permissions(all.at, fs::perms::owner_all);
	}
}

// Two copies of the app, both pressed at once.
void TwoAtOnce() {
	World             w;
	const auto        image = w.folder.at / "k.AppImage";
	const std::string after = Says("0.2.0") + std::string(400'000, 'n');
	WriteAll(image, Image("old"));
	w.page.Put(w.signer, "0.2.0", after);
	auto one = w.Make(MakeImagePlace(image)), two = w.Make(MakeImagePlace(image));
	for (auto* u: {one.get(), two.get()}) {
		CHECK(u->Begin());
		u->Set(true, true);
	}
	CHECK(Waits([&] { return one->State().step == UpdateStep::Offered && two->State().step == UpdateStep::Offered; }));
	one->Update();
	two->Update();
	const auto over = [](const UpdateState& s) { return s.step == UpdateStep::Ready || s.step == UpdateStep::Failed; };
	CHECK(Waits([&] { return over(one->State()) && over(two->State()); }));
	for (const auto& s: {one->State(), two->State()}) {
		CHECK(s.step == UpdateStep::Ready || s.fault == UpdateFault::Busy);
	}
	CHECK((one->State().step == UpdateStep::Ready || two->State().step == UpdateStep::Ready) && ReadAll(image) == after && !fs::exists(w.folder.at / ".k.AppImage.update"));
}

// What the program of a Steam Frame's package does when it is told "--install": without Steam and without a window.
int InstallFrom(const fs::path& package, const fs::path& own) {
	InstallPlaces places;
	places.package = package;
	places.own     = own;
	places.version = "0.2.0";
	Error error;
	return PutInPlace(places, error) ? 0 : 1;
}

void TheFrame() {
	Folder     all("update frame");
	const auto own = all.at / "own", packed = all.at / "kytylink-0.2.0-frame", tar = all.at / "package";
	const auto old = [&] {
		std::error_code ignored;
		fs::remove_all(own, ignored);
		fs::create_directories(own / "app" / "bin");
		WriteAll(own / "app" / "version", "0.1.2\n");
		WriteAll(own / "app" / "kytylink.sh", "old");
		WriteAll(own / "app" / "bin" / "kytylink", "old");
		WriteAll(own / "key", "the key");
	};
	const auto pack = [&](const std::string& program) {
		fs::create_directories(packed / "bin");
		WriteAll(packed / "kytylink.sh", "new");
		WriteAll(packed / "bin" / "kytylink", program);
		chmod((packed / "bin" / "kytylink").c_str(), 0755);
		CHECK(std::system(("tar -C '" + all.at.string() + "' -czf '" + tar.string() + "' kytylink-0.2.0-frame").c_str()) == 0);
	};
	const std::string installs = "#!/bin/sh\n[ \"$*\" = '--install --yes --files --hidden' ] || exit 7\nhere=$(dirname \"$(dirname \"$0\")\")\nexec '" + g_self + "' install-from \"$here\" '" + own.string() + "'\n";
	const auto        is       = [&] { return ReadAll(own / "app" / "version") + ReadAll(own / "app" / "kytylink.sh"); };
	pack(installs);
	int olds = 0, news = 0;
	for (int at = 1; at < 100; at++) {
		old();
		const bool over = RunAgain(g_self, {"swap-frame", own, tar, std::to_string(at)});
		CHECK((is() == "0.1.2\nold" || is() == "0.2.0\nnew") && ReadAll(own / "key") == "the key");
		olds += is() == "0.1.2\nold";
		news += is() == "0.2.0\nnew";
		MakeFramePlace(own)->Clear();
		CHECK(CountIn(own) == 3); // app, key, install.lock
		if (over) {
			CHECK(is() == "0.2.0\nnew");
			break;
		}
		CHECK(at < 99);
	}
	CHECK(olds >= 4 && news >= 2);
	std::printf("  ended before each step: %d times the old one was there, %d times the new one\n", olds, news);
	// The installer holds the lock: it goes first.
	old();
	const auto place = MakeFramePlace(own);
	{
		FileLock installer;
		CHECK(installer.Take(own / "install.lock"));
		fs::create_directory(own / "down.1.x");
		place->Clear();
		CHECK(fs::exists(own / "down.1.x") && PutThere(*place, "0.2.0", ReadAll(tar)) == UpdateFault::Busy);
	}
	CHECK(PutThere(*place, "0.2.0", "not a package") == UpdateFault::WrongFile && !place->Why().empty() && is() == "0.1.2\nold" && CountIn(own) == 3);
	CHECK(place->Program() == own / "app" / "kytylink.sh");
	// A new one that does not start changes nothing.
	pack("#!/bin/sh\necho no library >&2\nexit 127\n");
	CHECK(PutThere(*place, "0.2.0", ReadAll(tar)) == UpdateFault::NotInstalled && is() == "0.1.2\nold" && place->Why().find("no library") != std::string::npos && CountIn(own) == 3);
	// The app is closed while the new one is at it: that is not waited for, and comes to its end.
	pack("#!/bin/sh\nsleep 0.4\n" + installs.substr(10));
	const std::atomic<bool> none = false, now = true;
	const auto              bytes = ReadAll(tar);
	CHECK(place->Begin(PackageOf(PackageFor::Frame, "0.2.0", bytes)) == UpdateFault::None && place->Take(MadeUp::BytesOf(bytes)) == UpdateFault::None && place->Unpack(*ReadVersion("0.2.0"), none) == UpdateFault::None);
	const uint64_t from = NowUs();
	CHECK(place->Swap(*ReadVersion("0.2.0"), now) != UpdateFault::None && NowUs() - from < 300'000);
	place->Drop();
	CHECK(!FileLock().Take(own / "install.lock")); // it holds it itself
	CHECK(Waits([&] { return is() == "0.2.0\nnew"; }));
}

// ---- curl

// One file by HTTP, and what was asked.
class SmallServer {
public:
	explicit SmallServer(std::string answer): m_answer(std::move(answer)), m_socket(socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
		sockaddr_in at     = {};
		at.sin_family      = AF_INET;
		at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		socklen_t size     = sizeof(at);
		CHECK(bind(m_socket, reinterpret_cast<sockaddr*>(&at), size) == 0 && listen(m_socket, 4) == 0);
		getsockname(m_socket, reinterpret_cast<sockaddr*>(&at), &size);
		port     = ntohs(at.sin_port);
		m_thread = std::thread([this] { Serve(); });
	}
	~SmallServer() {
		m_ends = true;
		shutdown(m_socket, SHUT_RDWR);
		m_thread.join();
		close(m_socket);
	}
	[[nodiscard]] std::string Address() const { return "http://127.0.0.1:" + std::to_string(port) + "/file"; }

	uint16_t          port = 0;
	std::string       asked;
	std::atomic<bool> stands = false; // after the answer's half

private:
	void Serve() {
		while (!m_ends) {
			const int one = accept(m_socket, nullptr, nullptr);
			if (one < 0) {
				continue;
			}
			std::string request;
			char        room[2000];
			for (ssize_t got = 0; request.find("\r\n\r\n") == std::string::npos && (got = read(one, room, sizeof(room))) > 0;) {
				request.append(room, static_cast<size_t>(got));
			}
			asked += request;
			const size_t half = stands ? m_answer.size() / 2 : m_answer.size();
			for (size_t at = 0; at < half;) {
				const auto sent = send(one, m_answer.data() + at, half - at, MSG_NOSIGNAL);
				if (sent <= 0) {
					break;
				}
				at += static_cast<size_t>(sent);
			}
			while (stands && !m_ends) {
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			close(one);
		}
	}

	const std::string m_answer;
	const int         m_socket;
	std::atomic<bool> m_ends = false;
	std::thread       m_thread;
};

std::string Answer(const char* status, const std::string& body, const std::string& more = "") {
	return std::string("HTTP/1.1 ") + status + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n" + more + "\r\n" + body;
}

void ByCurl() {
	const auto fetcher = MakeFetcher({.plain = true});
	if (fetcher == nullptr) {
		std::printf("  there is no curl here: not tried\n");
		return;
	}
	CHECK(MakeFetcher({.plain = true, .program = "/nowhere/curl"}) != nullptr);
	for (const char* name: {"http_proxy", "all_proxy", "ALL_PROXY"}) {
		unsetenv(name);
	}
	std::atomic<bool> stop = false;
	std::string       came;
	const auto        get = [&](Fetcher& by, const std::string& address, uint64_t most) {
		came.clear();
		return by.Get(address, most, [&](std::span<const uint8_t> piece) {
			came.append(piece.begin(), piece.end());
			return true;
		}, stop);
	};
	const std::string body(200'000, 'b');
	{
		SmallServer server(Answer("200 OK", body, "Set-Cookie: who=you; Max-Age=99999\r\n"));
		CHECK(get(*fetcher, server.Address(), body.size()) == Fetcher::Got::All && came == body);
		const std::string one = "GET /file HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(server.port) + "\r\nUser-Agent: KytyLink\r\nAccept: */*\r\n\r\n";
		CHECK(server.asked == one); // these words and no others: no version, no device, no language
		CHECK(get(*fetcher, server.Address(), body.size()) == Fetcher::Got::All && server.asked == one + one); // and no cookie of the first time
		CHECK(get(*fetcher, server.Address(), body.size() - 1) == Fetcher::Got::TooLarge && came.size() < body.size());
		CHECK(fetcher->Get(server.Address(), body.size(), [](std::span<const uint8_t>) { return false; }, stop) == Fetcher::Got::NotTaken);
		// What an app is given speaks no HTTP.
		const auto real = MakeFetcher();
		const auto size = server.asked.size();
		CHECK(get(*real, server.Address(), body.size()) == Fetcher::Got::NoConnection && came.empty() && server.asked.size() == size);
	}
	{
		SmallServer server("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + body); // one that does not say how long it is
		CHECK(get(*fetcher, server.Address(), body.size()) == Fetcher::Got::All && came == body && get(*fetcher, server.Address(), 1000) == Fetcher::Got::TooLarge && came.size() <= 1000);
	}
	{
		SmallServer server(Answer("404 Not Found", "nothing"));
		CHECK(get(*fetcher, server.Address(), 100) == Fetcher::Got::NotThere && came.empty());
	}
	{
		SmallServer server(Answer("500 Oh", "nothing"));
		CHECK(get(*fetcher, server.Address(), 100) == Fetcher::Got::NoConnection && came.empty());
	}
	{
		SmallServer server(Answer("302 Found", "", "Location: /again\r\n")); // around and around: the first and three more
		CHECK(get(*fetcher, server.Address(), 100) == Fetcher::Got::NoConnection && std::ranges::count(server.asked, 'G') == 4);
	}
	{
		SmallServer server(Answer("200 OK", body));
		server.stands = true;
		uint64_t    since = 0;
		std::thread ends([&] {
			Waits([&] { return !came.empty(); });
			since = NowUs();
			stop  = true;
		});
		CHECK(get(*fetcher, server.Address(), body.size()) == Fetcher::Got::Stopped && NowUs() - since < 300'000);
		ends.join();
		stop = false;
	}
	CHECK(get(*fetcher, "http://127.0.0.1:1/file", 100) == Fetcher::Got::NoConnection);
}

void OtherPrograms() {
	const std::atomic<bool> none = false;
	Child                   c {.words = {"/bin/sh", "-c", "echo \"$1\"; echo bad >&2; env; exit 5", "sh", "a b'c\"$HOME"}, .variables = {"ONLY=this"}};
	std::string             out;
	c.out = [&](std::span<const uint8_t> piece) {
		out.append(piece.begin(), piece.end());
		return true;
	};
	CHECK(c.Run(none) == 5 && out.starts_with("a b'c\"$HOME\n") && out.find("ONLY=this") != std::string::npos && out.find("PATH=/home") == std::string::npos && c.says == "bad\n");
	CHECK(Child {.words = {"/nowhere"}}.Run(none) == Child::NOT_STARTED);
	// Nor does it get more time than it has, whether it goes on saying something or has closed all that it could say something by.
	for (const char* way: {"while :; do echo x; sleep 0.01; done", "exec > /dev/null 2>&1; sleep 9"}) {
		Child          slow {.words = {"/bin/sh", "-c", way}, .variables = {"PATH=/usr/bin:/bin"}, .most_ms = 100};
		const uint64_t from = NowUs();
		CHECK(slow.Run(none) == Child::NOT_STARTED && slow.late && !slow.stopped && NowUs() - from < 500'000);
	}
	CHECK(!c.late);
	// It gets none of this program's files but the one that is said.
	const int secret = open("/dev/zero", O_RDONLY); // (without O_CLOEXEC, as some library might have it)
	out.clear();
	c.words = {"/bin/sh", "-c", "ls /proc/self/fd | wc -l; exit 0"};
	CHECK(c.Run(none) == 0);
	const int usual = std::atoi(out.c_str());
	out.clear();
	c.keeps = secret;
	CHECK(c.Run(none) == 0 && usual == 4 && std::atoi(out.c_str()) == 5); // (0, 1, 2 and the folder that ls reads)
	close(secret);
}

// In place of a program, with the same words.
void StartsInstead() {
	Folder     all("update start");
	const auto script = all.at / "kytylink.sh", other = all.at / "k.AppImage", said = all.at / "said";
	for (const auto& file: {script, other}) {
		WriteAll(file, "#!/bin/sh\nprintf '%s|' \"$@\" \"$PPID\" \"${APPDIR-none}\" \"${APPIMAGE_EXTRACT_AND_RUN-none}\" > \"$SAID\"\nls /proc/$$/fd | wc -l >> \"$SAID\"\n");
		chmod(file.c_str(), 0755);
	}
	setenv("SAID", said.c_str(), 1);
	const std::string here = std::to_string(getpid());
	CHECK(RunAgain(g_self, {"instead", script, "--fullscreen", "a b", "--window"}));
	CHECK(ReadAll(said).starts_with("a b|--window|" + here + "|none|none|")); // (the script says --fullscreen itself)
	CHECK(RunAgain(g_self, {"instead", other, "--fullscreen", "a b"}));
	CHECK(ReadAll(said).starts_with("--fullscreen|a b|" + here + "|none|none|"));
	setenv("APPDIR", all.at.c_str(), 1); // unpacked, and not mounted
	setenv("APPIMAGE", other.c_str(), 1);
	CHECK(RunAgain(g_self, {"instead", other}));
	CHECK(ReadAll(said).starts_with(here + "|none|1|"));
	unsetenv("APPDIR");
	unsetenv("APPIMAGE");
	unsetenv("SAID");
}

#endif

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	const std::string does = argc > 1 ? argv[1] : "";
	if (does == SELF_CHECK) { // it stands for a new app
		std::printf("KytyLink 0.2.0\n");
		return std::getenv("REFUSES") != nullptr ? 53 : 0;
	}
#ifdef _WIN32
	g_self = (fs::path(argv[0]).has_extension() ? fs::absolute(argv[0]) : fs::absolute(std::string(argv[0]) + ".exe")).string();
	if (does == "swap") {
		return SwapAndEnd(MakeFolderPlace(argv[2]), argv[3], std::atoi(argv[4]));
	}
	if (does == "instead") { // the first time it starts itself, and that one says what it was given
		if (const char* said = std::getenv("SAID"); said != nullptr && *said == '+') {
			WriteAll(said + 1, std::string(argv[2]) + "|" + argv[3] + "|" + std::to_string(argc));
			return 0;
		}
		_putenv_s("SAID", ("+" + std::string(std::getenv("SAID"))).c_str());
		return StartInstead(g_self, argc, argv) ? 0 : 98;
	}
#else
	g_self = fs::read_symlink("/proc/self/exe").string();
	if (does == "swap") {
		return SwapAndEnd(MakeImagePlace(argv[2]), argv[3], std::atoi(argv[4]));
	}
	if (does == "swap-frame") {
		return SwapAndEnd(MakeFramePlace(argv[2]), argv[3], std::atoi(argv[4]));
	}
	if (does == "install-from") {
		return InstallFrom(argv[2], argv[3]);
	}
	if (does == "instead") {
		open("/dev/zero", O_RDONLY);
		return StartInstead(argv[2], argc - 2, argv + 2) ? 0 : 98;
	}
#endif
	if (does == "fetch" || does == "fetch-plain") { // update-https-tests.py: fetch ADDRESS MOST [CERTIFICATES]
		const auto              fetcher = MakeFetcher({.plain = does == "fetch-plain", .trusts = argc > 4 ? argv[4] : ""});
		const std::atomic<bool> stop    = false;
		std::string             came;
		const auto              got = fetcher == nullptr ? Fetcher::Got::NoConnection : fetcher->Get(argv[2], std::strtoull(argv[3], nullptr, 10), [&](std::span<const uint8_t> piece) {
			came.append(piece.begin(), piece.end());
			return true;
		}, stop);
		std::printf("%d %s\n", static_cast<int>(got), came.c_str());
		return 0;
	}
	if (does == "fetch-stop") { // the same: ADDRESS MS, and twenty times in a row it is not wanted any more after that time. The longest that one of them took
		const auto fetcher = MakeFetcher({.plain = true});
		uint64_t   most    = 0;
		for (int i = 0; i < 20; i++) {
			std::atomic<bool> stop = false;
			std::thread       ends([&] {
				std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(argv[3])));
				stop = true;
			});
			const uint64_t    from = NowUs();
			CHECK(fetcher != nullptr && fetcher->Get(argv[2], 1000, [](std::span<const uint8_t>) { return true; }, stop) == Fetcher::Got::Stopped);
			most = std::max(most, NowUs() - from);
			ends.join();
		}
		std::printf("%llu\n", static_cast<unsigned long long>(most / 1000));
		return Result();
	}
	if (Error error; !CryptoReady(error)) {
		return 1;
	}
	const std::pair<const char*, void (*)()> tests[] = {
		{"versions", Versions}, {"texts", Texts}, {"signatures", Signatures}, {"days", Days}, {"what is offered", WhatIsOffered}, {"how often", HowOften}, {"pressed", Pressed}, {"taken back", TakenBack}, {"ends at once", EndsAtOnce},
#ifdef _WIN32
		{"the folder", WindowsFolder}, {"starts instead", StartsInstead},
#else
		{"the AppImage", TheImage}, {"two at once", TwoAtOnce}, {"the Frame", TheFrame}, {"other programs", OtherPrograms}, {"curl", ByCurl}, {"starts instead", StartsInstead},
#endif
	};
	for (const auto& [name, test]: tests) {
		const uint64_t from = NowUs();
		test();
		std::printf("%s: %llu ms\n", name, static_cast<unsigned long long>((NowUs() - from) / 1000));
		std::fflush(stdout);
	}
	return Result();
}
