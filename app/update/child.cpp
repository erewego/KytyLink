#include "app/update/child.h"

#include "transport/sleeper.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace KytyLink {

namespace {

constexpr int    LOOK_MS   = 50;
constexpr size_t MOST_SAYS = 400;
constexpr int    FIRST_FREE = 10; // above the numbers that the child's own files get

struct File {
	int number = -1;

	File() = default;
	~File() { Close(); }
	File(const File&)            = delete;
	File& operator=(const File&) = delete;
	void Close() {
		number >= 0 ? close(number) : 0;
		number = -1;
	}
};

bool MakePipe(File& out, File& in) {
	std::array<int, 2> ends = {-1, -1};
	if (pipe2(ends.data(), O_CLOEXEC) != 0) {
		return false;
	}
	out.number = ends[0];
	in.number  = fcntl(ends[1], F_DUPFD_CLOEXEC, FIRST_FREE);
	close(ends[1]);
	return in.number >= 0;
}

std::vector<char*> Pointers(std::vector<std::string>& texts) {
	std::vector<char*> all;
	for (auto& text: texts) {
		all.push_back(text.data());
	}
	all.push_back(nullptr);
	return all;
}

} // namespace

int Child::Run(const std::atomic<bool>& stop) {
	says.clear();
	refused = stopped = late = false;
	File out_from, out_into, says_from, says_into, kept;
	if (words.empty() || !MakePipe(out_from, out_into) || !MakePipe(says_from, says_into)) {
		return NOT_STARTED;
	}
	if (keeps >= 0 && (kept.number = fcntl(keeps, F_DUPFD_CLOEXEC, FIRST_FREE)) < 0) {
		return NOT_STARTED;
	}
	posix_spawn_file_actions_t files;
	posix_spawnattr_t          how;
	posix_spawn_file_actions_init(&files);
	posix_spawnattr_init(&how);
	posix_spawn_file_actions_addopen(&files, 0, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_adddup2(&files, out_into.number, 1);
	posix_spawn_file_actions_adddup2(&files, says_into.number, 2);
	if (kept.number >= 0) {
		posix_spawn_file_actions_adddup2(&files, kept.number, 3);
	}
#if defined(__GLIBC_PREREQ) && __GLIBC_PREREQ(2, 34) // (before that a library that opens files without O_CLOEXEC would hand them on)
	posix_spawn_file_actions_addclosefrom_np(&files, kept.number >= 0 ? 4 : 3);
#endif
	// Signals as any program finds them, and a group of its own: so that those it starts end with it.
	sigset_t none, usual;
	sigemptyset(&none);
	sigemptyset(&usual);
	for (const int signal: {SIGPIPE, SIGTERM, SIGINT, SIGHUP, SIGCHLD, SIGXFSZ}) {
		sigaddset(&usual, signal);
	}
	posix_spawnattr_setsigmask(&how, &none);
	posix_spawnattr_setsigdefault(&how, &usual);
	posix_spawnattr_setpgroup(&how, 0);
	posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);
	auto      all       = words;
	auto      knows     = variables;
	pid_t     child     = -1;
	const int not_begun = posix_spawn(&child, words[0].c_str(), &files, &how, Pointers(all).data(), Pointers(knows).data());
	posix_spawn_file_actions_destroy(&files);
	posix_spawnattr_destroy(&how);
	out_into.Close();
	says_into.Close();
	if (not_begun != 0) {
		return NOT_STARTED;
	}

	std::vector<uint8_t> room(size_t {64} << 10u);
	bool                 ends = false;
	const uint64_t       end  = most_ms == 0 ? ~uint64_t {0} : NowUs() + uint64_t {most_ms} * 1000;
	while (!ends && (out_from.number >= 0 || says_from.number >= 0)) {
		std::array<pollfd, 2> from = {{{out_from.number, POLLIN, 0}, {says_from.number, POLLIN, 0}}}; // (one that is closed has the number -1, and is left out)
		const int             come = poll(from.data(), from.size(), LOOK_MS);
		if (stop) {
			ends = stopped = true;
			break;
		}
		if (NowUs() >= end) {
			ends = late = true;
			break;
		}
		if (come < 0 && errno != EINTR) {
			ends = true;
		}
		for (size_t i = 0; come > 0 && i < from.size() && !ends; i++) {
			if (from[i].revents == 0) {
				continue;
			}
			const ssize_t got = read(from[i].fd, room.data(), room.size());
			if (got < 0 && errno == EINTR) {
				continue;
			}
			if (got <= 0) {
				(i == 0 ? out_from : says_from).Close();
			} else if (i == 1) {
				says.append(reinterpret_cast<const char*>(room.data()), std::min(static_cast<size_t>(got), MOST_SAYS - std::min(says.size(), MOST_SAYS)));
			} else if (out && !out(std::span(room).first(static_cast<size_t>(got)))) {
				ends = refused = true;
			}
		}
	}
	// Both are closed when it has ended, but it may also have closed them and go on.
	for (;;) {
		if (!ends && stop) {
			ends = stopped = true;
		}
		if (!ends && NowUs() >= end) {
			ends = late = true;
		}
		if (ends && stopped && stays) {
			return NOT_STARTED; // (it is nobody's child once this program is over)
		}
		if (ends) {
			kill(-child, SIGKILL);
		}
		int         how_ended = 0;
		const pid_t over      = waitpid(child, &how_ended, ends ? 0 : WNOHANG);
		if (over == child) {
			return WIFEXITED(how_ended) ? WEXITSTATUS(how_ended) : NOT_STARTED;
		}
		if (over < 0 && errno != EINTR) {
			return NOT_STARTED;
		}
		poll(nullptr, 0, 5);
	}
}

std::vector<std::string> OwnVariables() {
	std::vector<std::string> all;
	for (char** at = environ; at != nullptr && *at != nullptr; at++) {
		all.emplace_back(*at);
	}
	return all;
}

} // namespace KytyLink
