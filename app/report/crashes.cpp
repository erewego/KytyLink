#include "app/report/crashes.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace KytyLink {

namespace {

std::atomic<intptr_t> g_file = -1;

// In a program that has just broken nothing may be asked for but the simplest.
struct Words {
	std::array<char, 80> text = {};
	size_t               size = 0;

	void Put(const char* word) {
		while (*word != '\0' && size < text.size()) {
			text[size++] = *word++;
		}
	}
	void Put(uint64_t number, uint64_t base) {
		std::array<char, 24> digits = {};
		size_t               count  = 0;
		do {
			digits[count++] = "0123456789abcdef"[number % base];
			number /= base;
		} while (number != 0);
		while (count != 0 && size < text.size()) {
			text[size++] = digits[--count];
		}
	}
	void To(intptr_t file) const {
#ifdef _WIN32
		DWORD written = 0;
		WriteFile(reinterpret_cast<HANDLE>(file), text.data(), static_cast<DWORD>(size), &written, nullptr);
#else
		[[maybe_unused]] const auto written = write(static_cast<int>(file), text.data(), size);
#endif
	}
};

// The other threads go on meanwhile, with less and less under them: what breaks then is still written down.
void Exits() {
	if (const intptr_t file = g_file; file != -1) {
		Words words;
		words.Put(ASKED_TO_END);
		words.Put("exit\n");
		words.To(file);
	}
}

#ifdef _WIN32

LPTOP_LEVEL_EXCEPTION_FILTER g_before = nullptr;

LONG WINAPI Crashed(EXCEPTION_POINTERS* what) {
	if (const intptr_t file = g_file.exchange(-1); file != -1) {
		Words words;
		words.Put("crashed: ");
		words.Put(what->ExceptionRecord->ExceptionCode, 16);
		words.Put(" at ");
		// From the beginning of the module, which lies elsewhere at each start.
		const auto at     = reinterpret_cast<uint64_t>(what->ExceptionRecord->ExceptionAddress);
		const auto module = reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
		words.Put(at >= module ? at - module : at, 16);
		words.Put("\n");
		words.To(file);
	}
	return g_before != nullptr ? g_before(what) : EXCEPTION_CONTINUE_SEARCH;
}

#else

constexpr std::array SIGNALS = {SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE, SIGTRAP};

std::array<struct sigaction, SIGNALS.size()> g_before = {};

void Crashed(int signal, siginfo_t* info, void* /*context*/) {
	if (const intptr_t file = g_file.exchange(-1); file != -1) {
		Words words;
		words.Put("crashed: signal ");
		words.Put(static_cast<uint64_t>(signal), 10);
		words.Put("\n");
		words.To(file);
	}
	for (size_t i = 0; i < SIGNALS.size(); i++) { // it happens again when this returns, and the system writes its own report
		if (SIGNALS[i] == signal) {
			sigaction(signal, &g_before[i], nullptr);
		}
	}
	if (info->si_code <= 0) { // unless a program has sent it
		raise(signal);
	}
}

#endif

} // namespace

void WatchCrashes(intptr_t file) {
	const bool watched = g_file.exchange(file) != -1;
	if (watched == (file != -1)) {
		return;
	}
	if (static bool once = false; file != -1 && !std::exchange(once, true)) {
		std::atexit(Exits);
	}
#ifdef _WIN32
	if (file != -1) {
		g_before = SetUnhandledExceptionFilter(Crashed);
	} else {
		SetUnhandledExceptionFilter(g_before);
	}
#else
	static std::array<char, size_t {64} << 10u> stack; // a stack that is full has no room for the handler: this thread's
	if (stack_t now {}; file != -1 && sigaltstack(nullptr, &now) == 0 && (now.ss_flags & SS_DISABLE) != 0) {
		stack_t own {};
		own.ss_sp   = stack.data();
		own.ss_size = stack.size();
		sigaltstack(&own, nullptr);
	}
	for (size_t i = 0; i < SIGNALS.size(); i++) {
		if (file != -1) {
			struct sigaction action {};
			action.sa_sigaction = Crashed;
			action.sa_flags     = SA_SIGINFO | SA_ONSTACK;
			sigaction(SIGNALS[i], &action, &g_before[i]);
		} else {
			sigaction(SIGNALS[i], &g_before[i], nullptr);
		}
	}
#endif
}

bool MoveCrashes(intptr_t from, intptr_t to) {
	return g_file.compare_exchange_strong(from, to);
}

} // namespace KytyLink
