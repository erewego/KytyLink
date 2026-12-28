// A network that loses datagrams, between two programs on this machine: relay.h by itself.
//
// Start it first. It says which port the host has to take for its datagrams and where the app has to connect to.
#include "relay.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace KytyLink;

namespace {
constexpr char USAGE[] = "bad_network HOST:PORT [...]   HOST has to be 127.0.0.1\n"
                         "\n"
                         "  --lose N      of 1000 datagrams\n"
                         "  --run N       so many in a row\n"
                         "  --delay US    each way\n"
                         "  --uneven US   and up to so much more\n"
                         "  --narrow N    larger datagrams do not pass, as with a VPN\n"
                         "  --seconds N   ends after that\n";
std::atomic<bool> g_over {false};
} // namespace

int main(int argc, char** argv) {
	Relay    relay;
	Address  host;
	Error    error;
	uint32_t seconds    = 0;
	bool     understood = argc >= 2 && argc % 2 == 0 && ReadAddress(argv[1], host);
	for (int i = 2; understood && i < argc; i += 2) {
		const std::string word  = argv[i];
		const auto        value = static_cast<uint32_t>(std::strtoul(argv[i + 1], nullptr, 10));
		if (word == "--lose") {
			relay.lose = value;
		} else if (word == "--run") {
			relay.lose_run = value;
		} else if (word == "--delay") {
			relay.delay_us = value;
		} else if (word == "--narrow") {
			relay.narrow = value;
		} else if (word == "--uneven") {
			relay.uneven_us = value;
		} else if (word == "--seconds") {
			seconds = value;
		} else {
			understood = false;
		}
	}
	if (!understood) {
		std::printf("%s", USAGE);
		return 2;
	}
	if (!relay.Listen(error)) {
		std::printf("%s\n", error.Text());
		return 1;
	}
	std::printf("host: --datagram-port %u\napp: --connect %s\n", static_cast<unsigned>(relay.DatagramPort()), AddressText(relay.Door()).data());
	std::fflush(stdout);
	std::signal(SIGINT, [](int) { g_over = true; });
	std::signal(SIGTERM, [](int) { g_over = true; });
	relay.Begin(host);
	Sleeper        sleeper;
	const uint64_t begin = NowUs();
	while (!g_over && (seconds == 0 || NowUs() < begin + seconds * uint64_t {1000000})) {
		sleeper.Until(NowUs() + 100000);
	}
	std::printf("lost %llu of %llu\n", static_cast<unsigned long long>(relay.Lost()), static_cast<unsigned long long>(relay.Lost() + relay.Passed()));
	return 0;
}
