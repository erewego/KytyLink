// A program whose files go away while it runs (app/system/programInMemory.h). A library is cut off behind its back: without the change the next piece of it ends the
// program, which is looked at as well, or this would test nothing.
#include "app/system/programInMemory.h"

#include "own-name.h"
#include "pads-check.h"

#include <dlfcn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace KytyLink;

namespace {

// How a program of its own ends: its answer, or 1000 and the signal.
template <typename Do>
int Apart(Do what) {
	const pid_t child = fork();
	if (child == 0) {
		constexpr rlimit NO_DUMP {0, 0};
		setrlimit(RLIMIT_CORE, &NO_DUMP);
		std::_Exit(what());
	}
	int how = 0;
	waitpid(child, &how, 0);
	return WIFSIGNALED(how) ? 1000 + WTERMSIG(how) : WEXITSTATUS(how);
}

// What may be done with the memory there: "r-xp" and so on. Empty: there is none.
std::string Rights(const void* at) {
	std::ifstream maps("/proc/self/maps");
	for (std::string line; std::getline(maps, line);) {
		unsigned long       begin = 0, end = 0;
		std::array<char, 5> rights = {};
		if (std::sscanf(line.c_str(), "%lx-%lx %4s", &begin, &end, rights.data()) == 3 && reinterpret_cast<unsigned long>(at) >= begin && reinterpret_cast<unsigned long>(at) < end) {
			return rights.data();
		}
	}
	return "";
}

// 0: all of the library is as it was. `file` is gone by then.
int AfterItsFile(const std::filesystem::path& file, bool taken) {
	void* const lib = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
	if (lib == nullptr) {
		return 1;
	}
	const auto code     = reinterpret_cast<int (*)(int)>(dlsym(lib, "far_code"));
	const auto constant = static_cast<const int*>(dlsym(lib, "far_constants"));
	const auto data     = static_cast<int*>(dlsym(lib, "far_data"));
	const auto text     = static_cast<const char* const*>(dlsym(lib, "far_pointers"));
	const auto count    = *static_cast<const int*>(dlsym(lib, "far_count"));
	if (code == nullptr || constant == nullptr || data == nullptr || text == nullptr) {
		return 2;
	}
	data[1] = 77; // what was written before stays
	const auto rights = [&] { return Rights(reinterpret_cast<const void*>(code)) + Rights(constant) + Rights(data) + Rights(text); };
	const auto before = rights();
	if (before != "r-xpr--prw-pr--p") {
		return 8;
	}
	if (taken) {
		std::string  why;
		const size_t bytes = TakeIntoMemory([&](const char* from) { return file == from; }, why);
		if (!why.empty() || bytes < std::filesystem::file_size(file) / 2) {
			return 3;
		}
		if (rights() != before) {
			return 9;
		}
	}
	if (truncate(file.c_str(), 0) != 0) {
		return 4;
	}
	if (code(20) != 41) {
		return 5;
	}
	for (int i = 0; i < count; i++) {
		if (constant[i] != i + 1 || data[i] != (i == 1 ? 77 : i + 1) || std::strcmp(text[i], "far") != 0) {
			return 6;
		}
		data[i] = -i;
	}
	return data[count - 1] == 1 - count ? 0 : 7;
}

// Which of this program's pieces are still read from its file.
int OfFile(const std::filesystem::path& file) {
	std::ifstream maps("/proc/self/maps");
	int           count = 0;
	for (std::string line; std::getline(maps, line);) {
		count += line.ends_with(" " + file.string()) ? 1 : 0;
	}
	return count;
}

struct AtTheEnd {
	~AtTheEnd() { *to = 5; }
	int* to;
};

int Itself() {
	const auto self = std::filesystem::read_symlink("/proc/self/exe");
	if (OfFile(self) == 0) {
		return 1;
	}
	std::string why;
	if (TakeIntoMemory([](const char* from) { return std::strcmp(from, "/proc/self/exe") == 0; }, why) == 0 || !why.empty()) {
		return 2;
	}
	if (OfFile(self) != 0) {
		return 3;
	}
	int ended = 0;
	try { // what the compiler has written down for this lies in the program as well
		const AtTheEnd object {&ended};
		throw std::runtime_error("thrown");
	} catch (const std::exception& e) {
		return ended == 5 && std::strcmp(e.what(), "thrown") == 0 ? 0 : 4;
	}
}

} // namespace

int main() {
	const auto folder = std::filesystem::absolute(OwnName("memory-tests"));
	std::filesystem::remove_all(folder);
	std::filesystem::create_directory(folder);
	const auto library = [&](const char* name) {
		std::filesystem::copy_file(FAR_LIBRARY, folder / name);
		return folder / name;
	};
	const int without = Apart([file = library("a.so")] { return AfterItsFile(file, false); });
	std::printf("a library whose file is cut off: %d without, ", without);
	CHECK(without == 1000 + SIGBUS);
	const int with = Apart([file = library("b.so")] { return AfterItsFile(file, true); });
	std::printf("%d with it in memory\n", with);
	CHECK(with == 0);
	const int itself = Apart(Itself);
	std::printf("the program itself: %d\n", itself);
	CHECK(itself == 0);
	CHECK(TakeIntoMemory().empty()); // from a disk: nothing is done
	std::filesystem::remove_all(folder);
	return Result();
}
