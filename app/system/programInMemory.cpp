#include "app/system/programInMemory.h"

#include <link.h>
#include <sys/mman.h>
#include <sys/vfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <vector>

namespace KytyLink {

namespace {

constexpr long FUSE = 0x65735546; // FUSE_SUPER_MAGIC of linux/magic.h

struct Piece {
	uintptr_t begin   = 0; // whole pages, and only those that have something of the file
	uintptr_t end     = 0;
	int       allowed = 0;
};

struct Asked {
	const std::function<bool(const char*)>& from;
	std::vector<Piece>                      pieces;
};

int Allowed(ElfW(Word) flags) {
	return ((flags & PF_R) != 0 ? PROT_READ : 0) | ((flags & PF_W) != 0 ? PROT_WRITE : 0) | ((flags & PF_X) != 0 ? PROT_EXEC : 0);
}

int Look(dl_phdr_info* info, size_t /*size*/, void* to) {
	auto&       asked = *static_cast<Asked*>(to);
	const char* file  = info->dlpi_name != nullptr && *info->dlpi_name != '\0' ? info->dlpi_name : "/proc/self/exe"; // (the program itself has no name here)
	if (!asked.from(file)) {
		return 0;
	}
	const auto page  = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
	const auto down  = [page](uintptr_t at) { return at & ~(page - 1); };
	const auto begin = [&](const ElfW(Phdr)& part) { return down(info->dlpi_addr + part.p_vaddr); };
	// What only the loader writes to can be read and no more when it is done (RELRO): it ends below the page in which something else begins.
	Piece fixed;
	for (size_t i = 0; i < info->dlpi_phnum; i++) {
		if (const auto& part = info->dlpi_phdr[i]; part.p_type == PT_GNU_RELRO) {
			fixed = {begin(part), down(info->dlpi_addr + part.p_vaddr + part.p_memsz), PROT_READ};
		}
	}
	for (size_t i = 0; i < info->dlpi_phnum; i++) {
		const auto& part = info->dlpi_phdr[i];
		if (part.p_type != PT_LOAD || part.p_filesz == 0) {
			continue;
		}
		const Piece all = {begin(part), down(info->dlpi_addr + part.p_vaddr + part.p_filesz + page - 1), Allowed(part.p_flags)};
		const Piece in  = {std::max(all.begin, fixed.begin), std::min(all.end, fixed.end), PROT_READ};
		if (in.begin >= in.end) {
			asked.pieces.push_back(all);
			continue;
		}
		for (const Piece& piece: {Piece {all.begin, in.begin, all.allowed}, in, Piece {in.end, all.end, all.allowed}}) {
			if (piece.begin < piece.end) {
				asked.pieces.push_back(piece);
			}
		}
	}
	return 0;
}

// Memory with the same in it comes into its place in one step: this may be the code that runs here. Between the two nothing here writes to what is copied, but for the places of the C library's
// functions, which the loader finds once more.
bool Replace(const Piece& piece) {
	const size_t size = piece.end - piece.begin;
	void* const  at   = reinterpret_cast<void*>(piece.begin);
	void* const  copy = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (copy == MAP_FAILED) {
		return false;
	}
	std::memcpy(copy, at, size);
	if (mprotect(copy, size, piece.allowed) == 0 && mremap(copy, size, size, MREMAP_MAYMOVE | MREMAP_FIXED, at) != MAP_FAILED) {
		return true;
	}
	const int error = errno;
	munmap(copy, size);
	errno = error;
	return false;
}

} // namespace

size_t TakeIntoMemory(const std::function<bool(const char* file)>& from, std::string& why) {
	Asked asked {from, {}};
	dl_iterate_phdr(Look, &asked);
	size_t bytes = 0;
	for (const Piece& piece: asked.pieces) {
		if ((piece.allowed & PROT_READ) == 0 || !Replace(piece)) {
			why = (piece.allowed & PROT_READ) == 0 ? "it cannot be read" : std::strerror(errno);
			continue;
		}
		bytes += piece.end - piece.begin;
	}
	return bytes;
}

std::string TakeIntoMemory() {
	const auto fuse = [](const char* file) {
		struct statfs about {};
		return statfs(file, &about) == 0 && static_cast<long>(about.f_type) == FUSE;
	};
	std::string  why;
	const size_t bytes = TakeIntoMemory(fuse, why);
	if (bytes == 0 && why.empty()) {
		return "";
	}
	return "the program is in memory, " + std::to_string((bytes + 512) >> 10u) + " KB: its files are given out by another process, which may end before it" + (why.empty() ? "" : "; not all of it: " + why);
}

} // namespace KytyLink
