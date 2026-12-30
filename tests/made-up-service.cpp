// The service without an emulator, to try the app's library with: a made-up list, pictures that it draws, and made_up_host as the title that it starts.
#include "made-up-library.h"
#include "session/announcer.h"
#include "session/linkService.h"
#include "transport/sleeper.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

using namespace KytyLink;

namespace {

constexpr char USAGE[] =
    "made_up_service --keys FOLDER --titles N [...]    has a list of titles and starts made_up_host for one, until Ctrl+C\n"
    "\n"
    "  --keys FOLDER       for this host's key, the paired devices and the sockets; it has to be there. A code is written here\n"
    "  --titles N          so many, 12 if not said\n"
    "  --at ADDRESS:PORT   where it listens, 127.0.0.1:47800 if not said; [ADDRESS]:PORT when it is IPv6. Twice for one of each\n"
    "  --name TEXT         for the apps\n"
    "  --tells-at ADDRESS:PORT   only there it says where it is, UDP: for a test on one machine, and \"kytylink --asks-at\" with the same\n"
    "  --host PROGRAM      made_up_host; the one beside this program if not said\n"
    "  --host-word WORD    one more word for that, as often as there are: --host-word --hdr\n"
    "  --does WORD         what each title does: slow (10 s until its first picture), crash (after 5 s), memory (the same, for want of it), stop (hangs after 5 s), no-answer (does not\n"
    "                      end when it is asked to), absent (never attaches), other (another title attaches), away (its files are not there), not-yet (the one before is put away for 8 s),\n"
    "                      tv-only (runs without the apps)\n"
    "  --each              the first titles each do one of these, in this order, and are called so\n"
    "  --off-at-end        it was switched off when it ends; else it is back in a moment\n"
    "\n"
    "Typed here: \"devices\", \"unpair [NAME]\", \"may NAME\" and \"may-not NAME\" start and close, \"start ID\" and \"quit\" as a player at the system would,\n"
    "\"stop\" ends the title from outside, \"now\", \"add\" one title more,\n"
    "\"allow\" new devices again after too many wrong codes, \"off\" ends it as when it is switched off, \"end\" as if it were back in a moment\n";

constexpr std::array DOES = {"slow", "crash", "memory", "stop", "no-answer", "absent", "other", "away", "not-yet", "", "", "tv-only"}; // (two that do nothing of the kind: one in VR, and one flat)

std::atomic<int> g_end {0}; // 1: back in a moment, 2: switched off

class Screen final: public PairingScreen {
public:
	void ShowCode(const char* code, const char* device, uint32_t seconds) override { Say("code %s, good for %u s\n  asked for by a device that calls itself \"%s\"\n", code, seconds, device); }
	void TakeAway(CodeGone /*why*/) override { Say("the code is gone\n"); }
	void Paired(const KnownDevice& device) override { Say("paired with \"%s\"\n", device.name.data()); }
	void Unpaired(const KnownDevice& device) override { Say("unpaired by \"%s\"\n", device.name.data()); }
	void Shut() override { Say("New devices: Blocked\n"); }

private:
	template <typename... T>
	static void Say(const char* format, const T&... what) {
		if constexpr (sizeof...(what) == 0) {
			std::fputs(format, stdout);
		} else {
			std::printf(format, what...);
		}
		std::fflush(stdout);
	}
};

// Its titles are programs of their own.
class Titles final: public MadeUpTitles {
public:
	std::vector<std::string> words;   // for made_up_host
	std::string              program;
	std::string              does;
	bool                     each = false;

	Titles(const std::filesystem::path& folder, size_t count): MadeUpTitles(folder, count) {}
	~Titles() override {
		if (m_process > 0) { // it goes on, as a title does when the service ends
			std::printf("%s runs on: process %d\n", m_title.data(), static_cast<int>(m_process));
		}
	}

	void Name() {
		Change([&](std::vector<TitleFacts>& titles) {
			for (size_t i = 0; i < titles.size(); i++) {
				if (each && i < DOES.size() && DOES[i][0] != '\0') {
					SetText(titles[i].name, (std::string("Made-up: ") + DOES[i]).c_str());
				}
				titles[i].files = What(titles[i].id) == "away" ? TitleFiles::Away : TitleFiles::Here;
			}
		});
	}

	RunAnswer Start(const TitleId& title, PlayOn on, const TitleId& /*before*/, LibraryText& text) override {
		const std::lock_guard lock(m_mutex);
		const std::string     what = What(title);
		if (m_process > 0 && !Look()) { // it has said that it ends, or never came
			return RunAnswer::NotYet;
		}
		if (what == "not-yet" && NowUs() < (m_clear_at = m_clear_at == 0 ? NowUs() + 8000000 : m_clear_at)) {
			return RunAnswer::NotYet;
		}
		m_clear_at = 0;
		std::vector<std::string> all = {program, "--service", socket.string(), "--title", what == "other" ? "OTHER00001" : title.data(), "--title-name", what == "other" ? "Another one" : title.data()};
		all.insert(all.end(), words.begin(), words.end());
		if (on == PlayOn::InHeadset) {
			all.insert(all.end(), {"--headset", "--eyes", "3200x1600"});
		}
		if (!what.empty()) {
			all.insert(all.end(), {"--does", what == "tv-only" ? "absent" : what});
		}
		std::vector<char*> pointers;
		for (auto& word: all) {
			pointers.push_back(word.data());
		}
		pointers.push_back(nullptr);
		posix_spawn_file_actions_t files;
		posix_spawn_file_actions_init(&files);
		posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0); // else it would read what is typed here
		const int code = posix_spawn(&m_process, program.c_str(), &files, nullptr, pointers.data(), environ);
		posix_spawn_file_actions_destroy(&files);
		if (code != 0) {
			m_process = 0;
			SetText(text, "No made_up_host");
			return RunAnswer::Failed;
		}
		m_title = title;
		m_how.reset();
		m_stopped = false;
		return RunAnswer::Accepted;
	}
	std::optional<Ended> HasEnded(const TitleId& title) override {
		const std::lock_guard lock(m_mutex);
		if (m_process > 0 && !Look()) {
			return std::nullopt;
		}
		return title == m_title && m_how ? m_how : std::optional(Ended {.why = RunEnd::Crashed}); // (one that was there before this service, and is gone)
	}
	std::optional<Begun> Alone() override {
		const std::lock_guard lock(m_mutex);
		return m_process > 0 && !Look() && What(m_title) == "tv-only" ? std::optional(Begun {.title = m_title}) : std::nullopt;
	}
	void EndFromOutside(const TitleId& title, int process) override {
		const std::lock_guard lock(m_mutex);
		std::printf("%s is ended from outside%s\n", title.data(), process >= 0 ? "" : ", though it was never there");
		if (process >= 0) {
			syscall(SYS_pidfd_send_signal, process, SIGKILL, nullptr, 0);
		} else if (title == m_title && m_process > 0) {
			kill(m_process, SIGKILL);
		}
	}
	// The title that runs, by somebody at the system: its player, or from outside.
	void End(bool by_player) {
		const std::lock_guard lock(m_mutex);
		if (m_process > 0) {
			m_stopped = !by_player;
			kill(m_process, by_player ? SIGTERM : SIGKILL);
		}
	}
	bool MayStart(const PublicKey& device) override {
		const std::lock_guard lock(m_mutex);
		return std::find(may_not.begin(), may_not.end(), device) == may_not.end();
	}
	void MaySet(const PublicKey& device, bool may) {
		const std::lock_guard lock(m_mutex);
		std::erase(may_not, device);
		if (!may) {
			may_not.push_back(device);
		}
	}

	std::filesystem::path socket;

private:
	[[nodiscard]] std::string What(const TitleId& title) const {
		const size_t number = std::strtoul(title.data() + std::min<size_t>(4, std::string(title.data()).size()), nullptr, 10);
		return each ? (number >= 1 && number <= DOES.size() ? DOES[number - 1] : "") : does;
	}
	// True: it has ended by now.
	bool Look() {
		int status = 0;
		if (waitpid(m_process, &status, WNOHANG) != m_process) {
			return false;
		}
		m_how     = Ended {.why = m_stopped ? RunEnd::Stopped : WIFSIGNALED(status) || WEXITSTATUS(status) == 1 ? RunEnd::Crashed : WEXITSTATUS(status) == 12 ? RunEnd::OutOfMemory : RunEnd::Quit};
		m_process = 0;
		return true;
	}

	std::mutex             m_mutex;
	pid_t                  m_process = 0;
	TitleId                m_title   = {};
	std::optional<Ended>   m_how;
	bool                   m_stopped = false; // End, from outside
	uint64_t               m_clear_at = 0;
	std::vector<PublicKey> may_not;
};

void Obey(LinkService& service, OwnFolder& own, Titles& titles) {
	for (std::string line; std::getline(std::cin, line);) {
		const auto        space = line.find(' ');
		const std::string word  = line.substr(0, space), rest = space == std::string::npos ? "" : line.substr(space + 1);
		const auto        now   = service.Status();
		const std::lock_guard lock(own.mutex);
		if (word == "devices" || word == "unpair" || word == "may" || word == "may-not") {
			for (const auto& device: own.Pairing() != nullptr ? own.Pairing()->Devices() : std::vector<PairedDevice>()) {
				Error error;
				if (word == "devices") {
					std::printf("device \"%s\"%s%s\n", device.name.data(), device.connected ? ", connected" : "", titles.MayStart(device.key) ? "" : ", may not start");
				} else if (rest == device.name.data() || (word == "unpair" && rest.empty())) {
					word == "unpair" ? static_cast<void>(own.Pairing()->Remove(device.key, error)) : titles.MaySet(device.key, word == "may");
					service.RightsChanged();
				}
			}
		} else if (word == "start") {
			LibraryText text = {};
			titles.Start(IdOf(rest), PlayOn::AsSet, {}, text);
		} else if (word == "quit" || word == "stop") {
			titles.End(word == "quit");
		} else if (word == "now") {
			std::printf("step %d, run %u, title %s, %u apps, door %s\n", static_cast<int>(now.now.step), now.now.run, now.now.title.data(), now.apps, now.listens ? "open" : "shut");
		} else if (word == "add") {
			titles.Change([](auto& all) { all.push_back(MadeUpTitles::Made(all.size())); });
		} else if (word == "allow" && own.Pairing() != nullptr) {
			own.Pairing()->AllowAgain();
		} else if (word == "off" || word == "end") {
			g_end = word == "off" ? 2 : 1;
		}
		std::fflush(stdout);
	}
}

} // namespace

int main(int argc, char** argv) {
	std::array<Address, 2>   doors;
	std::string              keys, name = "Made-up system", host, does;
	std::vector<std::string> words;
	Address                  tells_at;
	size_t                   count = 12;
	bool                     understood = true, each = false, off = false;
	for (int i = 1; i < argc; i++) {
		const std::string word = argv[i];
		if (word == "--each" || word == "--off-at-end") {
			(word == "--each" ? each : off) = true;
			continue;
		}
		const char* const value = ++i < argc ? argv[i] : "";
		if (word == "--keys") {
			keys = value;
		} else if (word == "--titles") {
			count = std::strtoul(value, nullptr, 10);
		} else if (word == "--name") {
			name = value;
		} else if (word == "--host") {
			host = value;
		} else if (word == "--host-word") {
			words.emplace_back(value);
		} else if (word == "--does") {
			does       = value;
			understood = understood && !does.empty() && std::find(DOES.begin(), DOES.end(), does) != DOES.end();
		} else if (word == "--tells-at") {
			understood = understood && ReadAddress(value, tells_at);
		} else if (word == "--at") {
			Address at;
			understood                              = understood && ReadAddress(value, at);
			doors[at.family == Family::V6 ? 1 : 0] = at;
		} else {
			understood = false;
		}
	}
	if (!understood || keys.empty() || count > MOST_TITLES) {
		std::printf("%s", USAGE);
		return 2;
	}
	if (doors[0].family == Family::None && doors[1].family == Family::None) {
		doors[0] = Address::Loopback(Family::V4, DEFAULT_PORT);
	}
	const auto      folder = std::filesystem::absolute(keys);
	std::error_code ignored;
	std::filesystem::create_directory(folder / "art", ignored);
	Titles titles(folder / "art", count);
	titles.program = host.empty() ? (std::filesystem::read_symlink("/proc/self/exe", ignored).parent_path() / "made_up_host").string() : host;
	titles.socket  = folder / "title";
	titles.words   = words;
	titles.words.insert(titles.words.end(), {"--keys", folder.string(), "--name", name}); // it has the door when the service is gone
	for (const auto& door: doors) {
		if (door.family != Family::None) {
			titles.words.insert(titles.words.end(), {"--at", AddressText(door).data()});
		}
	}
	titles.does = does;
	titles.each = each;
	titles.Name();

	Screen      screen;
	OwnFolder   own;
	LinkService service;
	Announcer   announcer;
	std::signal(SIGINT, [](int) { g_end = 1; });
	std::signal(SIGTERM, [](int) { g_end = 1; });
	std::signal(SIGTTIN, SIG_IGN);
	Sleeper     sleeper;
	std::string said;
	bool        begun = false, listens = false;
	std::thread(Obey, std::ref(service), std::ref(own), std::ref(titles)).detach();
	while (g_end == 0) {
		Error error;
		begun   = begun || service.Begin({.titles = &titles, .socket = titles.socket}, error);
		listens = listens || (begun && own.Take(folder, name.c_str(), screen, error) && service.Listen(doors, own.Pairing(), error));
		if (const std::string now = listens ? "waits at " + std::string(AddressText(doors[doors[0].family != Family::None ? 0 : 1]).data()) : std::string("not yet: ") + error.Text(); now != said) {
			said = now;
			std::printf("%s\n", said.c_str());
			std::fflush(stdout);
			const bool far = std::any_of(doors.begin(), doors.end(), [](const Address& at) { return at.family != Family::None && at.bytes != Address::Loopback(at.family, 0).bytes; });
			if (listens && (tells_at.family != Family::None || far)) {
				AnnouncerSettings tells {.key = own.Pairing()->Shown(), .port = service.Status().ports[doors[0].family != Family::None ? 0 : 1], .only = tells_at};
				SetText(tells.name, name.c_str());
				if (!announcer.Begin(tells, error)) {
					std::printf("apps do not find it: %s\n", error.Text());
				}
			}
		}
		sleeper.Until(NowUs() + (listens ? 100000 : 1000000));
	}
	announcer.End();
	service.End(off || g_end == 2);
	std::fflush(stdout);
	std::_Exit(0); // somebody may still wait for what is typed
}
