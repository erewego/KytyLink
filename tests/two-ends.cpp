// A tool to try the way between two processes or two machines: made-up pictures, sound and states, with the rate control, and what became of them as
// a table with a line each second and a summary. Not a part of the library.
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for fopen
#endif
#include "protocol/control.h"
#include "protocol/pictureReceiver.h"
#include "protocol/pictureSender.h"
#include "protocol/rate.h"
#include "protocol/sound.h"
#include "protocol/state.h"
#include "tests/acquaintance.h"
#include "transport/controlWay.h"
#include "transport/datagramWay.h"
#include "transport/door.h"
#include "transport/heartbeat.h"
#include "transport/pathSize.h"
#include "transport/sleeper.h"
#include "transport/tcpSocket.h"
#include "transport/udpSocket.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <sddl.h>
#else
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace KytyLink;

namespace {

constexpr char USAGE[] =
    "two-ends secret FILE    writes a new secret that only you can read; the other machine needs a copy of the file\n"
    "two-ends key FILE       writes a new lasting key of this machine that only you can read, and says what the other one needs to know of it\n"
    "two-ends host [...]     waits for the app, sends to it, and ends after --seconds\n"
    "two-ends app [...]      connects to the host\n"
    "two-ends alone [...]    both in one program, on this machine's own network\n"
    "\n"
    "  --at ADDRESS:PORT   host: where it waits, 127.0.0.1:47800 if not said; 0.0.0.0:47800 for other machines\n"
    "  --to ADDRESS:PORT   app: the host's address, [ADDRESS]:PORT when it is IPv6\n"
    "  --secret FILE       both know the same secret; not for alone\n"
    "  --key FILE          or this machine's lasting key, with --other; not for alone\n"
    "  --other KEY         what the other machine said when its key was made: 64 digits\n"
    "  --paired            alone: with lasting keys, not with a secret\n"
    "  --udp-port N        this end's port for datagrams; if not said, the system chooses one\n"
    "  --log FILE          everything also goes there, at its end\n"
    "  --wait N            seconds to wait for the other end, 120 if not said\n"
    "\n"
    "What is sent, for the host:\n"
    "  --seconds N         10 if not said\n"
    "  --bytes N           of a picture, 1220000 if not said, which is a race in VR: 590 Mbit/s with --rate 60\n"
    "  --rate N            pictures a second, 60 if not said\n"
    "  --even              packets of one size, which the system can send as one\n"
    "\n"
    "To try something, for either:\n"
    "  --chacha            not AES\n"
    "  --mark-video        this end's datagrams are marked as moving pictures (DSCP AF41)\n"
    "  --one-by-one        a call of the system for each datagram\n"
    "  --gather N          looks for datagrams each N us at most, 200 if not said; the app\n"
    "  --lose N            so many of 1000 that come are thrown away\n"
    "  --narrow N          datagrams of more than N bytes that come are thrown away, as if a VPN were in between\n";

constexpr uint32_t FACTS_BYTES = 18000; // the tables of two foveated eyes
constexpr uint32_t COARSE_PART = 12;    // of the packets one in so many
constexpr uint64_t SOUND_US    = 2500;
constexpr size_t   SOUND_BYTES = 480; // 48 kHz, two channels, 16 bits
constexpr uint64_t PAD_US      = 4000;
constexpr uint64_t HEAD_US     = 11111;
constexpr uint64_t EFFECTS_US  = 16000;
constexpr uint32_t MOST_PACKETS = 4096;
constexpr uint32_t NO_PORT      = UINT32_MAX;
constexpr uint64_t PATIENCE_US = 5000000; // for one who is there already

struct Options {
	std::string at       = "127.0.0.1:47800";
	std::string to       = "";
	std::string secret   = "";
	std::string key      = "";
	std::string other    = "";
	bool        paired   = false;
	std::string log      = "";
	uint32_t    udp_port = 0;
	uint32_t    wait     = 120;
	uint32_t    seconds  = 10;
	uint32_t    bytes    = 1220000;
	uint32_t    rate     = 60;
	uint32_t    lose     = 0;
	uint32_t    narrow   = MAX_DATAGRAM;
	uint32_t    gather   = 200;
	bool        even     = false;
	bool        one_by_one = false;
	bool        mark       = false;
	CipherSet   ciphers  = CiphersHere();
};

std::FILE* g_log = nullptr;

#ifndef _WIN32
__attribute__((format(printf, 1, 2)))
#endif
void Say(const char* format, ...) {
	std::array<char, 2000> text = {};
	va_list                more;
	va_start(more, format);
	std::vsnprintf(text.data(), text.size(), format, more);
	va_end(more);
	for (std::FILE* to: {stdout, g_log}) {
		if (to != nullptr) {
			std::fputs(text.data(), to);
			std::fflush(to);
		}
	}
}

uint64_t ProcessorUs() { // of this program, all threads
#ifdef _WIN32
	FILETIME   made, ended, kernel, user;
	const auto us = [](const FILETIME& t) { return (uint64_t {t.dwHighDateTime} << 32u | t.dwLowDateTime) / 10; };
	return GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user) ? us(kernel) + us(user) : 0;
#else
	timespec t = {};
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
	return static_cast<uint64_t>(t.tv_sec) * 1000000 + static_cast<uint64_t>(t.tv_nsec) / 1000;
#endif
}

// What both ends count. Each fills in its own part and tells the other one, so that both can show all of it.
enum Number : size_t {
	// The host's; all of these are added up.
	BEGUN, CODED_BYTES, LEFT_OUT, HOLES, FIRST_BYTES, EXTRA_BYTES, HOST_SENT, HOST_NOT_SENT, HOST_TOO_LARGE, HOST_CALLS, STATES, WOKE, WOKE_LATE_US,
	HOST_REFUSED, HOST_PROCESSOR_US, HOST_US,
	// The app's.
	FIRST_OF_APP,
	WHOLE = FIRST_OF_APP, LATE, WRONG, CAME, LOST, RUNS, // seven of them: runs of 1, 2 to 3, 4 to 7, ... 64 and more
	ASKED = RUNS + 7, TWICE, APP_CALLS, SOUND, MENDED, MISSING, APP_REFUSED, APP_NOT_SENT, APP_PROCESSOR_US, APP_US,
	// Not added up: the largest counts for the first two, the newest for the others.
	MOST_US, LONGEST_RUN, MIDDLE_US, NEARLY_ALL_US, APP_TRIP_US,
	NUMBERS
};
constexpr size_t RUN_KINDS = ASKED - RUNS;

using Numbers = std::array<uint64_t, NUMBERS>;

void Add(Numbers& all, const Numbers& some) {
	for (size_t i = 0; i < NUMBERS; i++) {
		all[i] = i < MOST_US ? all[i] + some[i] : i <= LONGEST_RUN ? std::max(all[i], some[i]) : some[i];
	}
}

double Share(uint64_t part, uint64_t of) { // in percent
	return of == 0 ? 0 : 100.0 * static_cast<double>(part) / static_cast<double>(of);
}

double Ms(uint64_t us) {
	return static_cast<double>(us) / 1000;
}

double Mbit(const Numbers& n) {
	return n[HOST_US] == 0 ? 0 : static_cast<double>((n[FIRST_BYTES] + n[EXTRA_BYTES]) * 8) / static_cast<double>(n[HOST_US]);
}

// How many pictures took how long, in steps of 0.1 ms.
class Times {
public:
	void Add(uint64_t us) {
		m_counts[std::min<size_t>(us / 100, m_counts.size() - 1)]++;
		m_all++;
		m_most = std::max(m_most, us);
	}
	void Fill(Numbers& n) const {
		n[MIDDLE_US]     = Part(50);
		n[NEARLY_ALL_US] = Part(99);
		n[MOST_US]       = m_most;
	}

private:
	[[nodiscard]] uint64_t Part(uint32_t percent) const {
		uint64_t so_far = 0;
		size_t   i      = 0;
		while (i < m_counts.size() && (so_far += m_counts[i]) * 100 < m_all * percent) {
			i++;
		}
		return m_all == 0 ? 0 : std::min<uint64_t>(i * 100 + 100, m_most);
	}

	std::array<uint32_t, 5000> m_counts = {};
	uint64_t                   m_all    = 0;
	uint64_t                   m_most   = 0;
};

// Which of the host's datagrams did not come, by their numbers, and how many in a row.
class Losses {
public:
	void Came(uint64_t number, Numbers& n) {
		if (number < m_next) { // so late that it was given up
			return;
		}
		if (number >= m_next + m_here.size()) {
			Judge(number - LATE, n);
		}
		m_here.set(number % m_here.size());
		m_newest = std::max(m_newest, number);
		Judge(m_newest - std::min(m_newest, LATE), n);
	}
	void Finish(Numbers& n) { Judge(m_newest + 1, n); }

private:
	static constexpr uint64_t LATE = 1024; // one that so many others overtook does not count any more

	void Judge(uint64_t up_to, Numbers& n) {
		for (; m_next < up_to; m_next++) {
			if (!m_here.test(m_next % m_here.size())) {
				m_run++;
				continue;
			}
			m_here.reset(m_next % m_here.size());
			if (m_run != 0) {
				n[LOST] += m_run;
				n[RUNS + std::min<size_t>(static_cast<size_t>(std::bit_width(m_run)) - 1, RUN_KINDS - 1)]++;
				n[LONGEST_RUN] = std::max(n[LONGEST_RUN], m_run);
				m_run          = 0;
			}
		}
	}

	std::bitset<8192> m_here;
	uint64_t          m_next   = 1;
	uint64_t          m_newest = 0;
	uint64_t          m_run    = 0;
};

// The table: `n` is of the last second, the app's part of it as it came last.
void PrintLine(uint32_t second, const Numbers& n, size_t datagram_bytes, uint32_t trip_us) {
	if (second % 20 == 1) {
		Say("\n    s | pictures    KB  Mbit/s | whole  late holes   out | extra | done after ms: half    99%%   most | lost    %% longest | trip ms  packet | "
		    "processor %%: host   app\n");
	}
	Say("%5u | %8llu %5llu %7.1f | %5llu %5llu %5llu %5llu | %4.1f%% | %19.1f %6.1f %6.1f | %6.2f %7llu | %7.2f %7zu | %17.1f %5.1f\n", second,
	    static_cast<unsigned long long>(n[BEGUN]), static_cast<unsigned long long>(n[BEGUN] != 0 ? n[CODED_BYTES] / n[BEGUN] / 1000 : 0), Mbit(n),
	    static_cast<unsigned long long>(n[WHOLE]), static_cast<unsigned long long>(n[LATE]), static_cast<unsigned long long>(n[HOLES]),
	    static_cast<unsigned long long>(n[LEFT_OUT]), Share(n[EXTRA_BYTES], n[FIRST_BYTES]), Ms(n[MIDDLE_US]), Ms(n[NEARLY_ALL_US]), Ms(n[MOST_US]),
	    Share(n[LOST], n[LOST] + n[CAME]), static_cast<unsigned long long>(n[LONGEST_RUN]), Ms(trip_us), datagram_bytes,
	    Share(n[HOST_PROCESSOR_US], n[HOST_US]), Share(n[APP_PROCESSOR_US], n[APP_US]));
}

void PrintSummary(const Numbers& n, bool both) {
	const auto count = [&](size_t i) { return static_cast<unsigned long long>(n[i]); };
	Say("\nIn all%s\n", both ? "" : ", as far as the other end's numbers came");
	Say("  pictures       %llu sent, %llu left out for want of a faster network; %.1f a second, %llu KB each\n", count(BEGUN), count(LEFT_OUT),
	    n[HOST_US] == 0 ? 0 : static_cast<double>(n[BEGUN]) * 1e6 / static_cast<double>(n[HOST_US]),
	    static_cast<unsigned long long>(n[BEGUN] != 0 ? n[CODED_BYTES] / n[BEGUN] / 1000 : 0));
	Say("  became whole   %llu (%.2f %%), of these %llu late: later than when the next one began; %llu with holes; %llu wrong\n", count(WHOLE),
	    Share(n[WHOLE], n[BEGUN]), count(LATE), count(HOLES), count(WRONG));
	if (n[MIDDLE_US] != 0) {
		Say("  done after     %.1f ms for half of them, %.1f for 99 %%, %.1f at most: from the start of sending to whole in the app.\n"
		    "                 The two clocks were compared by pings that took %.2f ms there and back, so it is right to within %.2f\n",
		    Ms(n[MIDDLE_US]), Ms(n[NEARLY_ALL_US]), Ms(n[MOST_US]), Ms(n[APP_TRIP_US]), Ms(n[APP_TRIP_US]) / 2);
	}
	Say("  rate           %.1f Mbit/s, of it %.1f %% extra data: coarse parts sent twice, and what was asked for again (%llu pieces)\n", Mbit(n),
	    Share(n[EXTRA_BYTES], n[FIRST_BYTES] + n[EXTRA_BYTES]), count(ASKED));
	Say("  datagrams      %llu sent by the host, %llu came to the app, %llu lost (%.3f %%), the longest run %llu\n", count(HOST_SENT), count(CAME),
	    count(LOST), Share(n[LOST], n[LOST] + n[CAME]), count(LONGEST_RUN));
	Say("  lost in runs   of 1: %llu, 2-3: %llu, 4-7: %llu, 8-15: %llu, 16-31: %llu, 32-63: %llu, 64 and more: %llu\n", count(RUNS), count(RUNS + 1),
	    count(RUNS + 2), count(RUNS + 3), count(RUNS + 4), count(RUNS + 5), count(RUNS + 6));
	Say("  not sent       host %llu, app %llu: no room in the system; %llu too large for the host's network. The app counts them as lost\n",
	    count(HOST_NOT_SENT), count(APP_NOT_SENT), count(HOST_TOO_LARGE));
	Say("  refused        host %llu, app %llu: forged, changed on the way, or the same again\n", count(HOST_REFUSED), count(APP_REFUSED));
	Say("  sound          %llu pieces of 2.5 ms, %llu of them mended, %llu missing; states of pads and head: %llu came\n", count(SOUND), count(MENDED),
	    count(MISSING), count(STATES));
	Say("  processor      host %.1f %% of one core, app %.1f; the host woke %.0f us late; calls of the system: %llu to send, %llu to receive\n",
	    Share(n[HOST_PROCESSOR_US], n[HOST_US]), Share(n[APP_PROCESSOR_US], n[APP_US]),
	    n[WOKE] == 0 ? 0 : static_cast<double>(n[WOKE_LATE_US]) / static_cast<double>(n[WOKE]), count(HOST_CALLS), count(APP_CALLS));
}

template <typename T>
void Stamp(T number, uint8_t* to) {
	std::memcpy(to, &number, sizeof(number));
}

template <typename T = uint32_t>
T StampAt(std::span<const uint8_t> bytes, size_t at) {
	T number = 0;
	std::memcpy(&number, bytes.data() + at, sizeof(number));
	return number;
}

// This tool's own messages on the connection.
enum class Tell : uint16_t { Port = 0x7f00, Second = 0x7f01, Total = 0x7f02 };

size_t Write(Tell kind, std::span<const uint8_t> body, std::span<uint8_t> out) {
	return WriteControl(static_cast<ControlKind>(kind), out, [&](ByteWriter& w) { w.Bytes(body); });
}

bool Read(std::span<const uint8_t> message, Tell kind, std::span<uint8_t> body) {
	std::span<const uint8_t> entries;
	if (!ReadControl(message, static_cast<ControlKind>(kind), entries) || entries.size() != body.size()) {
		return false;
	}
	std::copy(entries.begin(), entries.end(), body.begin());
	return true;
}

// One end's network: the connection and its thread, the datagrams and their cipher.
class End {
public:
	End(Side side, const Options& options): m_options(options), m_side(side) {}
	~End() {
		m_over = true;
		if (m_talk.joinable()) {
			m_talk.join();
		}
		m_way.End(NowUs() + 500000);
	}

	// The app's: whether the host is the right one.
	bool Meet(TcpSocket connection, const Acquaintance& know, uint64_t until, Error& error) {
		return know.Begin(m_way, std::move(connection), m_options.ciphers, until, error);
	}
	// The host's: whoever may come in.
	Door::Got LetIn(Door& door, uint64_t until, Address& from, Error& error) { return door.Next(until, m_way, from, error); }

	// `to`: the host's address for the app, the caller's for the host.
	bool Begin(Address to) {
		Error       error;
		UdpSettings settings;
		settings.local                 = m_way.Local();
		settings.local.port            = static_cast<uint16_t>(m_options.udp_port);
		settings.in_groups             = !m_options.one_by_one;
		settings.marked                = m_options.mark;
		const uint64_t           until = NowUs() + PATIENCE_US;
		std::array<uint8_t, 2>   port  = {};
		std::array<uint8_t, 100> out   = {};
		std::span<const uint8_t> theirs;
		if (!socket.Open(settings, error)) {
			return Failed(error);
		}
		SessionKeys keys = m_side == Side::Host ? m_way.TakeKeys() : SessionKeys(); // before the port, so that the app has them when it reads that
		Stamp(socket.Local().port, port.data());
		if (!m_way.Send(std::span(out).first(Write(Tell::Port, port, out)), error) || m_way.Receive(until, theirs, error) != ControlWay::Got::Message ||
		    !Read(theirs, Tell::Port, port)) {
			error.Set(error.Any() ? error.Text() : "the other end does not say where it takes datagrams");
			return Failed(error);
		}
		to.port = StampAt<uint16_t>(port, 0);
		if (!socket.Connect(to, error)) {
			return Failed(error);
		}
		if (m_side == Side::App) {
			keys = m_way.TakeKeys();
		}
		if (!keys.Is()) {
			error.Set("the host did not say any keys");
			return Failed(error);
		}
		way = std::make_unique<DatagramWay>(std::move(keys));
		Say("%s: datagrams %s with %s, %s; receives into %zu KB, sends from %zu KB; %s, %s\n", Name(), AddressText(socket.Local()).data(),
		    AddressText(to).data(), CipherName(way->Cipher()), socket.Got().receive_bytes / 1024, socket.Got().send_bytes / 1024,
		    socket.Got().whole ? "never cut up" : "MAY BE CUT UP", socket.Got().marked ? "marked as video" : "not marked");
		m_talk = std::thread([this] { Talk(); });
		return true;
	}

	[[nodiscard]] bool        Over() const { return m_over; }
	[[nodiscard]] const char* Name() const { return m_side == Side::Host ? "host" : "app"; }
	[[nodiscard]] uint32_t    TripUs() const { return m_trip_us; }
	// The host's time in ours; 0: not known yet.
	[[nodiscard]] uint64_t OurClock(uint64_t their_us) const {
		const std::lock_guard lock(m_mutex);
		return m_heartbeat.OurClock(their_us);
	}

	void TellTheOther(Tell kind, const Numbers& numbers) {
		std::array<uint8_t, sizeof(Numbers)>       raw = {};
		std::array<uint8_t, sizeof(Numbers) + 100> out = {};
		Error                                      error;
		std::memcpy(raw.data(), numbers.data(), raw.size());
		m_way.Send(std::span(out).first(Write(kind, raw, out)), error);
	}
	// What the other end counted since the last call.
	Numbers TheirSecond() {
		const std::lock_guard lock(m_mutex);
		return std::exchange(m_their_second, {});
	}
	// And in all. False: that did not come yet, and it is only what its seconds add up to.
	bool TheirTotal(Numbers& numbers) const {
		const std::lock_guard lock(m_mutex);
		numbers = m_their_total;
		return m_total_came;
	}

	// Calls take(opened) for all that is there. Those of `size` are among them, so that the numbers have no gaps.
	template <typename Take>
	void Receive(Take take) {
		Error error;
		bool  heard = false;
		do {
			socket.Receive(m_in, error);
			for (size_t i = 0; i < m_in.Count(); i++) {
				Opened opened;
				if ((m_options.lose != 0 && m_random() % 1000 < m_options.lose) || m_in[i].size() > m_options.narrow) {
					continue;
				}
				if (!way->End().Open(m_in[i], opened)) {
					refused++;
				} else {
					heard = true;
					opened.came_us = m_in.Came(i);
					size.Receive(NowUs(), opened);
					take(opened);
				}
			}
		} while (m_in.Full());
		if (heard) { // the connection takes longer to come back after a gap
			const std::lock_guard lock(m_mutex);
			m_heartbeat.Heard(NowUs());
		}
		Note(error);
	}

	// write(room) seals one datagram there and returns its size, or 0.
	template <typename Write>
	bool Put(Write write) {
		if (m_out.Full()) {
			Flush();
		}
		const size_t bytes = write(m_out.Next());
		if (bytes != 0) {
			m_out.Add(bytes);
		}
		return bytes != 0;
	}
	void Flush() {
		if (m_out.Count() != 0) {
			Error error;
			socket.Send(m_out, error);
			m_out.Clear();
			if (const size_t too_large = socket.TakeTooLarge(); too_large != 0) {
				size.TooLarge(NowUs(), too_large);
			}
			Note(error);
		}
	}

	UdpSocket                    socket;
	std::unique_ptr<DatagramWay> way;
	PathSize                     size;
	uint64_t                     refused = 0;

private:
	bool Failed(const Error& error) {
		Say("%s: %s\n", Name(), error.Text());
		return false;
	}
	void Note(const Error& error) {
		if (error.Any() && std::strcmp(error.Text(), m_told.Text()) != 0) {
			m_told = error;
			Say("%s: %s\n", Name(), error.Text());
		}
	}

	// The connection's own thread.
	void Talk() {
		std::array<uint8_t, 64> out = {};
		Error                   error;
		while (!m_over) {
			for (;;) {
				size_t bytes = 0;
				{
					const std::lock_guard lock(m_mutex);
					bytes = m_heartbeat.Next(NowUs(), out);
				}
				if (bytes == 0) {
					break;
				}
				m_way.Send(std::span(out).first(bytes), error);
			}
			std::span<const uint8_t> message;
			const auto               got = m_way.Receive(NowUs() + 20000, message, error);
			const std::lock_guard    lock(m_mutex);
			if (got == ControlWay::Got::Message) {
				std::array<uint8_t, sizeof(Numbers)> raw = {};
				if (m_heartbeat.Receive(NowUs(), message)) {
					m_trip_us = m_heartbeat.TripUs();
				} else if (Read(message, Tell::Second, raw)) {
					Numbers second;
					std::memcpy(second.data(), raw.data(), raw.size());
					Add(m_their_second, second);
					Add(m_their_total, second);
				} else if (Read(message, Tell::Total, raw)) {
					std::memcpy(m_their_total.data(), raw.data(), raw.size());
					m_total_came = true;
				}
			} else if (got == ControlWay::Got::Ended) {
				m_over = true;
			} else if (got == ControlWay::Got::Broken) {
				Say("%s: %s\n", Name(), error.Text());
				m_over = true;
			} else if (m_heartbeat.Gone(NowUs())) {
				Say("%s: the other end has not been heard for %u s: it is gone\n", Name(), static_cast<unsigned>(Heartbeat::GONE_US / 1000000));
				m_over = true;
			}
		}
	}

	Options               m_options;
	Side                  m_side;
	ControlWay            m_way;
	std::thread           m_talk;
	std::atomic<bool>     m_over {false};
	std::atomic<uint32_t> m_trip_us {0};
	DatagramBatch         m_in;
	DatagramBatch         m_out;
	Error                 m_told;
	std::minstd_rand      m_random;

	mutable std::mutex m_mutex; // for what follows
	Heartbeat          m_heartbeat {NowUs()};
	Numbers            m_their_second = {};
	Numbers            m_their_total  = {};
	bool               m_total_came   = false;
};

// What the datagram takes besides a piece.
constexpr size_t AROUND_PIECE = MAX_DATAGRAM - PIECE_BYTES;

struct MadeUpPictures {
	std::vector<uint8_t>     facts = std::vector<uint8_t>(FACTS_BYTES);
	std::vector<uint8_t>     bytes;
	std::vector<PacketPlace> packets;
	uint32_t                 most_packet = 0;
	uint32_t                 frame       = 0;
	bool                     even;
	std::minstd_rand         random;

	MadeUpPictures(uint32_t most_bytes, bool even_packets): bytes(most_bytes), even(even_packets) {
		for (auto& b: bytes) {
			b = static_cast<uint8_t>(random());
		}
	}

	// As the coder will have to: no packet that the network does not take. PyroWave's are as full as its blocks allow, 1,120 bytes in the middle for a
	// race.
	void Fit(size_t datagram_bytes) {
		const auto most = static_cast<uint32_t>(std::min(datagram_bytes - AROUND_PIECE, PIECE_BYTES));
		if (most == most_packet) {
			return;
		}
		most_packet = most;
		packets.clear();
		for (uint32_t at = 0;;) {
			const uint32_t size = even ? most : most - static_cast<uint32_t>(random() % 545);
			if (at + size > bytes.size()) {
				break;
			}
			packets.push_back({at, size});
			at += size;
		}
	}

	CodedPicture Next(uint32_t most_bytes) {
		frame++;
		Stamp(frame, facts.data());
		uint32_t count = 0;
		for (; count < packets.size() && packets[count].offset + packets[count].size <= most_bytes; count++) {
			Stamp(frame, bytes.data() + packets[count].offset);
			Stamp(count, bytes.data() + packets[count].offset + 4);
		}
		return {.facts = facts, .bytes = bytes, .packets = std::span(packets).first(count), .coarse = count / COARSE_PART, .facts_piece = most_packet};
	}
	// The host's time when it was begun, and when the next one will be.
	void StampTimes(uint64_t begun, uint32_t period) {
		Stamp(begun, facts.data() + 4);
		Stamp(period, facts.data() + 12);
	}

	static bool IsRight(const ReceivedPicture& picture) {
		if (picture.facts.size() < 16) {
			return false;
		}
		const uint32_t frame = StampAt(picture.facts, 0);
		bool           right = true;
		for (uint32_t i = 0; i < picture.packets; i++) {
			const auto packet = picture.Packet(i);
			right             = right && packet.size() >= 8 && StampAt(packet, 0) == frame && StampAt(packet, 4) == i;
		}
		return right;
	}
};

// Once a second and at the end: this end's own numbers go to the other one, and with its numbers into the table.
class Table {
public:
	Table(End& end, Side side, bool quiet): m_end(end), m_host(side == Side::Host), m_quiet(quiet) {}

	Numbers now = {};

	[[nodiscard]] uint64_t NextDue() const { return m_at; }
	[[nodiscard]] uint32_t Seconds() const { return m_seconds; }

	void Second(const Times& all_times) {
		const uint64_t time = NowUs(), processor = ProcessorUs();
		const auto&    socket = m_end.socket.Counts();
		const auto     since  = [](uint64_t& before, uint64_t is) { return is - std::exchange(before, is); };
		now[m_host ? HOST_US : APP_US]                     = since(m_time, time);
		now[m_host ? HOST_PROCESSOR_US : APP_PROCESSOR_US] = since(m_processor, processor);
		now[m_host ? HOST_CALLS : APP_CALLS]               = since(m_calls, m_host ? socket.send_calls : socket.receive_calls);
		now[m_host ? HOST_NOT_SENT : APP_NOT_SENT]         = since(m_not_sent, socket.not_sent);
		now[m_host ? HOST_REFUSED : APP_REFUSED]           = since(m_refused, m_end.refused);
		if (m_host) {
			now[HOST_SENT]      = since(m_sent, socket.sent);
			now[HOST_TOO_LARGE] = since(m_too_large, socket.too_large);
		}
		m_at += 1000000;
		m_seconds++;
		Add(m_all, now);
		all_times.Fill(m_all);
		m_end.TellTheOther(Tell::Second, now);
		Join(now, m_end.TheirSecond());
		if (!m_quiet) {
			PrintLine(m_seconds, now, m_end.size.Bytes(), m_end.TripUs());
			if (m_seconds == 3 && (m_host ? m_all[STATES] : m_all[CAME]) == 0) {
				Say("%s: no datagram has come so far, only the connection works: does a firewall hold back UDP?\n", m_end.Name());
			}
		}
		now = {};
	}

	// The last line's numbers are added, and the other end's asked for.
	Numbers Finish() {
		Add(m_all, now);
		m_end.TellTheOther(Tell::Total, m_all);
		Numbers theirs = {};
		bool    came   = false;
		for (const uint64_t until = NowUs() + 2000000; !(came = m_end.TheirTotal(theirs)) && !m_end.Over() && NowUs() < until;) {
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		Join(m_all, theirs);
		if (!m_quiet) {
			PrintSummary(m_all, came);
		}
		return m_all;
	}

private:
	void Join(Numbers& ours, const Numbers& theirs) const {
		for (size_t i = 0; i < NUMBERS; i++) {
			ours[i] = (i < FIRST_OF_APP) == m_host ? ours[i] : theirs[i];
		}
	}

	End&     m_end;
	bool     m_host;
	bool     m_quiet;
	uint64_t m_time = NowUs(), m_processor = ProcessorUs(), m_calls = 0, m_not_sent = 0, m_refused = 0, m_sent = 0, m_too_large = 0;
	uint64_t m_at      = m_time + 1000000;
	uint32_t m_seconds = 0;
	Numbers  m_all     = {};
};

bool RunHost(End& end, const Options& options) {
	const uint32_t period = 1000000 / options.rate;
	MadeUpPictures pictures(options.bytes, options.even);
	PictureSender  sender({.most_packets = MOST_PACKETS});
	RateControl    rate({.least_bytes = std::min(60000u, options.bytes), .most_bytes = options.bytes, .period_us = period});
	SoundSender    sound;
	StateReceiver  pad(Channel::Input, 0);
	StateReceiver  head(Channel::Input, 64);
	Sleeper        sleeper;
	Table          table(end, Side::Host, false);
	Numbers&       n           = table.now;
	auto           sent_before = sender.Counts();
	RateControl::Reason why_before = RateControl::Reason::AsAsked;

	std::array<uint8_t, SOUND_BYTES> piece      = {};
	std::array<uint8_t, 20>          effects    = {};
	const uint64_t                   start      = NowUs();
	uint64_t                         picture_at = start, sound_at = start, effects_at = start;
	uint32_t                         pieces     = 0;
	uint64_t                         not_before = 0; // NEVER: there are no more pictures

	while (!end.Over() && table.Seconds() < options.seconds) {
		const uint64_t due       = std::min({sender.NextDue(), std::max(picture_at, not_before), sound_at, effects_at, table.NextDue(), end.size.NextDue()});
		const uint64_t before    = NowUs();
		const bool     something = sleeper.Until(due, end.socket);
		uint64_t       now       = NowUs();
		if (!something && due > before) {
			n[WOKE]++;
			n[WOKE_LATE_US] += now - due;
		}
		if (something) {
			end.Receive([&](const Opened& opened) {
				std::span<const uint8_t> state;
				sender.Receive(now, opened);
				n[STATES] += pad.Receive(now, opened, state) || head.Receive(now, opened, state);
			});
			for (PictureReport report; sender.TakeReport(report);) {
				rate.Reported(now, report);
				n[HOLES] += !report.whole;
			}
		}
		const bool last = table.Seconds() + 1 == options.seconds && now + period > table.NextDue(); // it would not be done before the end
		if (last) {
			not_before = NEVER;
		} else if (now >= picture_at) {
			picture_at = std::max(picture_at + period, now - std::min<uint64_t>(now, period));
			rate.RoomIs(sender.RoomNow());
			if (rate.LeaveOut(now)) {
				n[LEFT_OUT]++;
			} else {
				pictures.Fit(end.size.Bytes());
				const auto picture = pictures.Next(rate.Bytes());
				uint32_t   bytes   = 0;
				for (const auto& p: picture.packets) {
					bytes += p.size;
				}
				pictures.StampTimes(NowUs(), period);
				const auto begun = sender.Begin(picture, now, rate.NextPace());
				if (begun == Begun::NoRoom || begun == Begun::AppNoRoom) { // the next one is as small as RoomNow says
					Say("host: no memory %s for a picture of %u KB\n", begun == Begun::AppNoRoom ? "in the app" : "here", bytes / 1000);
				}
				if (begun == Begun::Yes) {
					rate.Sent(now, sender.Number(), bytes, static_cast<uint32_t>(picture.facts.size()));
					n[BEGUN]++;
					n[CODED_BYTES] += bytes;
				}
			}
		}
		if (now >= sound_at) {
			sound_at += SOUND_US;
			Stamp(++pieces, piece.data());
			end.Put([&](std::span<uint8_t> room) { return sound.Send(piece, end.way->End(), room); });
		}
		if (now >= effects_at) {
			effects_at += EFFECTS_US;
			end.Put([&](std::span<uint8_t> room) { return SendState(Channel::Effects, 0, effects, end.way->End(), room); });
		}
		now = NowUs();
		while (end.Put([&](std::span<uint8_t> room) { return end.size.Next(now, end.way->End(), room); })) {
		}
		while (end.Put([&](std::span<uint8_t> room) { return sender.Next(now, end.way->End(), room); })) {
		}
		end.Flush();
		if (now >= table.NextDue()) {
			const auto& sent = sender.Counts();
			n[FIRST_BYTES] += sent.first_bytes - sent_before.first_bytes;
			n[EXTRA_BYTES] += sent.second_bytes + sent.again_bytes - sent_before.second_bytes - sent_before.again_bytes;
			sent_before = sent;
			table.Second({});
			if (rate.Why() != why_before) {
				why_before                = rate.Why();
				std::array<char, 200> why = {};
				rate.Describe(why);
				Say("      | %s\n", why.data());
			}
		}
	}
	const auto all = table.Finish();
	return all[WHOLE] != 0 && all[WRONG] == 0 && all[STATES] != 0;
}

bool RunApp(End& end, const Options& options, bool quiet) {
	PictureReceiver receiver({.most_packets = MOST_PACKETS});
	SoundReceiver   sound(5000);
	StateReceiver   effects(Channel::Effects, 0);
	Sleeper         sleeper(options.gather);
	Table           table(end, Side::App, quiet);
	Numbers&        n = table.now;
	Losses          losses;
	Times           times, all_times;
	uint64_t        pad_at = NowUs(), head_at = pad_at;
	auto            before       = receiver.Counts();
	auto            sound_before = sound.Counts();
	uint32_t        effects_came = 0;

	std::array<uint8_t, 60>  pad  = {};
	std::array<uint8_t, 200> head = {};
	const auto               take_counts = [&] {
		const auto& c = receiver.Counts();
		const auto& s = sound.Counts();
		n[ASKED] += c.asked - before.asked;
		n[TWICE] += c.doubled - before.doubled;
		n[SOUND] += s.pieces - sound_before.pieces;
		n[MENDED] += s.mended - sound_before.mended;
		n[MISSING] += s.missing - sound_before.missing;
		before       = c;
		sound_before = s;
	};
	Numbers ignored;
	while (!end.Over() && !end.TheirTotal(ignored)) {
		// (the host says when it is over, which wakes nobody here: the pads do, each 4 ms)
		const bool     something = sleeper.Until(std::min({receiver.NextDue(), pad_at, head_at, table.NextDue(), end.size.NextDue()}), end.socket);
		const uint64_t now       = NowUs();
		if (something) {
			end.Receive([&](const Opened& opened) {
				std::span<const uint8_t> state;
				n[CAME]++;
				losses.Came(opened.header.sequence, n);
				if (opened.header.channel == Channel::Picture) {
					receiver.Receive(now, opened);
				} else if (opened.header.channel == Channel::Sound) {
					sound.Receive(now, opened);
				} else {
					effects_came += effects.Receive(now, opened, state);
				}
			});
		}
		if (const auto* picture = receiver.TakeWhole(); picture != nullptr) {
			n[WHOLE]++;
			if (!MadeUpPictures::IsRight(*picture)) {
				n[WRONG]++;
			} else if (const uint64_t begun = end.OurClock(StampAt<uint64_t>(picture->facts, 4)); begun != 0) {
				const uint64_t took = now - std::min(now, begun);
				times.Add(took);
				all_times.Add(took);
				n[LATE] += took > StampAt(picture->facts, 12);
			}
		}
		for (SoundPiece piece; sound.Take(now, piece);) {
			n[WRONG] += piece.bytes.size() != SOUND_BYTES;
		}
		if (now >= pad_at) {
			pad_at += PAD_US;
			end.Put([&](std::span<uint8_t> room) { return SendState(Channel::Input, 0, pad, end.way->End(), room); });
		}
		if (now >= head_at) {
			head_at += HEAD_US;
			end.Put([&](std::span<uint8_t> room) { return SendState(Channel::Input, 64, head, end.way->End(), room); });
		}
		while (end.Put([&](std::span<uint8_t> room) { return end.size.Next(now, end.way->End(), room); })) {
		}
		while (end.Put([&](std::span<uint8_t> room) { return receiver.Next(now, end.way->End(), room); })) {
		}
		end.Flush();
		if (now >= table.NextDue()) {
			take_counts();
			times.Fill(n);
			n[APP_TRIP_US] = end.TripUs();
			table.Second(all_times);
			times = {};
		}
	}
	take_counts();
	losses.Finish(n);
	all_times.Fill(n);
	n[APP_TRIP_US] = end.TripUs();
	const auto all = table.Finish();
	return all[WHOLE] != 0 && all[WRONG] == 0 && effects_came != 0;
}

// Waits until somebody comes who may come in.
bool Host(const Address& at, const Acquaintance& know, const Options& options, std::atomic<uint32_t>* port) {
	Door          door;
	FirstMessages answered;
	Error         error;
	const bool    open = door.Open(at, know.Admits(), answered, error, options.ciphers);
	if (port != nullptr) {
		*port = open ? door.Local().port : NO_PORT;
	}
	if (!open) {
		Say("host: %s\n", error.Text());
		return false;
	}
	Say("host: waits at %s\n", AddressText(door.Local()).data());
	End end(Side::Host, options);
	for (const uint64_t until = NowUs() + options.wait * uint64_t {1000000}; NowUs() < until;) {
		Address from;
		error.Clear();
		switch (end.LetIn(door, until, from, error)) {
			case Door::Got::App: door.Close(); return end.Begin(from) && RunHost(end, options);
			case Door::Got::Refused:
				Say("host: %s was not let in: %s (%llu so far)\n", AddressText(from).data(), error.Text(), static_cast<unsigned long long>(door.SentAway()));
				break;
			case Door::Got::Asks: // (not open here)
			case Door::Got::Nothing:
				if (error.Any()) {
					Say("host: %s\n", error.Text());
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
				}
				break;
		}
	}
	Say("host: nobody came\n");
	return false;
}

bool App(const Address& to, const Acquaintance& know, const Options& options, bool quiet) {
	TcpSocket connection;
	Error     error;
	for (const uint64_t until = NowUs() + options.wait * uint64_t {1000000}; !connection.Connect(to, std::min(until, NowUs() + PATIENCE_US), error);) {
		if (NowUs() >= until) {
			Say("app: %s\n", error.Text());
			return false;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(300)); // the host may be started after us
	}
	End end(Side::App, options);
	error.Clear();
	const uint64_t before = NowUs();
	if (!end.Meet(std::move(connection), know, before + PATIENCE_US, error)) {
		Say("app: %s\n", error.Text());
		return false;
	}
	Say("app: the two know each other %s; that took %.2f ms\n", know.by == Handshake::Way::Paired ? "by their lasting keys" : "by a secret", Ms(NowUs() - before));
	return end.Begin(to) && RunApp(end, options, quiet);
}

std::array<uint8_t, KEY_BYTES> RandomBytes() {
	std::array<uint8_t, KEY_BYTES> bytes = {};
	std::random_device             random;
	for (auto& b: bytes) {
		b = static_cast<uint8_t>(random());
	}
	return bytes;
}

// A new file that nobody but its owner can open.
bool WriteOwnersFile(const char* file, const std::string& text) {
#ifdef _WIN32
	HANDLE token = nullptr;
	alignas(TOKEN_USER) std::array<uint8_t, sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE> user = {};
	DWORD                                                                               size = 0;
	char*                                                                               sid  = nullptr;
	SECURITY_ATTRIBUTES                                                                 only = {sizeof(only), nullptr, FALSE};
	bool                                                                                ok   = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) != 0;
	ok = ok && GetTokenInformation(token, TokenUser, user.data(), static_cast<DWORD>(user.size()), &size) != 0;
	ok = ok && ConvertSidToStringSidA(reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid, &sid) != 0;
	if (ok) { // "P": nothing is taken over from the folder
		const std::string rights = std::string("D:P(A;;FA;;;") + sid + ")";
		ok = ConvertStringSecurityDescriptorToSecurityDescriptorA(rights.c_str(), SDDL_REVISION_1, &only.lpSecurityDescriptor, nullptr) != 0;
	}
	HANDLE out = ok ? CreateFileA(file, GENERIC_WRITE, 0, &only, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr) : INVALID_HANDLE_VALUE;
	ok         = out != INVALID_HANDLE_VALUE && WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &size, nullptr) != 0 && size == text.size();
	if (out != INVALID_HANDLE_VALUE) {
		CloseHandle(out);
	}
	LocalFree(only.lpSecurityDescriptor);
	LocalFree(sid);
	if (token != nullptr) {
		CloseHandle(token);
	}
	return ok;
#else
	const int out = open(file, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
	const bool ok = out >= 0 && write(out, text.data(), text.size()) == static_cast<ssize_t>(text.size());
	return (out < 0 || close(out) == 0) && ok;
#endif
}

int WriteSecret(const char* file) {
	std::string text;
	for (const uint8_t b: RandomBytes()) {
		std::array<char, 3> hex = {};
		std::snprintf(hex.data(), hex.size(), "%02x", b);
		text += hex.data();
	}
	if (!WriteOwnersFile(file, text + "\n")) {
		std::printf("%s was not written: is it there already?\n", file);
		return 1;
	}
	std::printf("%s: only you can read it. Copy it to the other machine by a way that nobody else can read, and delete both after the test\n", file);
	return 0;
}

bool ReadSecret(const char* file, SessionSecret& secret) {
	std::ifstream                  in(file);
	std::string                    text;
	std::array<uint8_t, KEY_BYTES> bytes = {};
	Error                          error;
	in >> text;
#ifndef _WIN32
	struct stat about = {};
	if (stat(file, &about) == 0 && (about.st_mode & 077) != 0) {
		Say("others on this machine can read %s: chmod 600 %s\n", file, file);
	}
#endif
	if (text.size() != KEY_BYTES * 2 || text.find_first_not_of("0123456789abcdef") != std::string::npos) {
		Say("no secret in %s: make one with \"two-ends secret FILE\"\n", file);
		return false;
	}
	for (size_t i = 0; i < bytes.size(); i++) {
		bytes[i] = static_cast<uint8_t>(std::strtoul(text.substr(i * 2, 2).c_str(), nullptr, 16));
	}
	if (!secret.Set(bytes, error)) {
		Say("%s\n", error.Text());
	}
	return secret.Is();
}

int WriteKey(const char* file) {
	DeviceKey key;
	Error     error;
	if (!key.Make(error) || !key.Store(file, error)) {
		std::printf("%s: %s\n", file, error.Text());
		return 1;
	}
	std::printf("%s: only you can read it, and it stays on this machine. The other one is told: --other %s\n", file, TextOf(key.Shown()).data());
	return 0;
}

// What the files say. By is None when they are of no use.
Acquaintance ReadAcquaintance(const Options& options, bool host) {
	Acquaintance know;
	Error        error;
	if (options.key.empty()) {
		know.by = ReadSecret(options.secret.c_str(), know.secret) ? Handshake::Way::Secret : Handshake::Way::None;
		return know;
	}
	PublicKey other;
	if (!ReadKey(options.other, other)) {
		Say("--other is no key: it is what the other machine says after \"two-ends key FILE\"\n");
	} else if ((host ? know.host_key : know.app_key).Load(options.key, error) != FileIs::Read) {
		Say("%s: %s\n", options.key.c_str(), error.Any() ? error.Text() : "it is not there: make one with \"two-ends key FILE\"");
	} else if (!host || know.devices.Add(other, options.other, 0, error)) {
		know.host = other;
		know.by   = Handshake::Way::Paired;
	}
	return know;
}

} // namespace

int main(int argc, char** argv) {
	Options                  options;
	std::vector<const char*> words;
	bool                     understood = true;
	for (int i = 1; i < argc; i++) {
		const std::string word   = argv[i];
		const auto        number = [&](uint32_t& value, uint32_t least, uint32_t most) {
			value      = i + 1 < argc ? static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10)) : 0;
			understood = understood && value >= least && value <= most;
		};
		const auto text = [&](std::string& value) {
			value      = i + 1 < argc ? argv[++i] : "";
			understood = understood && !value.empty();
		};
		if (word == "--at") {
			text(options.at);
		} else if (word == "--to") {
			text(options.to);
		} else if (word == "--secret") {
			text(options.secret);
		} else if (word == "--key") {
			text(options.key);
		} else if (word == "--other") {
			text(options.other);
		} else if (word == "--paired") {
			options.paired = true;
		} else if (word == "--log") {
			text(options.log);
		} else if (word == "--udp-port") {
			number(options.udp_port, 1, 65535);
		} else if (word == "--wait") {
			number(options.wait, 1, 86400);
		} else if (word == "--seconds") {
			number(options.seconds, 1, 86400);
		} else if (word == "--bytes") {
			number(options.bytes, 2000, 2000000);
		} else if (word == "--rate") {
			number(options.rate, 1, 240);
		} else if (word == "--lose") {
			number(options.lose, 0, 1000);
		} else if (word == "--narrow") {
			number(options.narrow, PathSize::LEAST, MAX_DATAGRAM);
		} else if (word == "--gather") {
			number(options.gather, 0, 5000);
		} else if (word == "--even") {
			options.even = true;
		} else if (word == "--mark-video") {
			options.mark = true;
		} else if (word == "--one-by-one") {
			options.one_by_one = true;
		} else if (word == "--chacha") {
			options.ciphers = static_cast<CipherSet>(CipherKind::ChaCha20Poly1305);
		} else if (word.starts_with("--")) {
			understood = false;
		} else {
			words.push_back(argv[i]);
		}
	}
	const std::string what = words.empty() ? "" : words[0];
	if (understood && what == "secret" && words.size() == 2) {
		return WriteSecret(words[1]);
	}
	if (understood && what == "key" && words.size() == 2) {
		return WriteKey(words[1]);
	}
	if (understood && !options.log.empty()) {
		g_log = std::fopen(options.log.c_str(), "a");
		if (g_log == nullptr) {
			std::printf("%s cannot be written\n", options.log.c_str());
			return 1;
		}
		for (int i = 0; i < argc; i++) {
			std::fprintf(g_log, "%s%s", i == 0 ? "\n" : " ", i == 0 ? "two-ends" : argv[i]);
		}
		std::fputs("\n", g_log);
	}
	Address address;
	if (understood && what == "alone" && words.size() == 1) {
		const auto            know = options.paired ? Acquaintance::Paired() : Acquaintance::BySecret();
		std::atomic<uint32_t> port {0};
		bool                  host_ok = false;
		Options               app     = options;
		app.udp_port                  = 0;
		Say("(both ends are in this one program: each processor number is of both together)\n");
		std::thread host([&] { host_ok = Host(Address::Loopback(Family::V4, 0), know, options, &port); });
		while (port == 0) {
			std::this_thread::yield();
		}
		const bool app_ok = port != NO_PORT && App(Address::Loopback(Family::V4, static_cast<uint16_t>(port)), know, app, true);
		host.join();
		return host_ok && app_ok ? 0 : 1;
	}
	const bool host = what == "host";
	if (!understood || words.size() != 1 || (!host && what != "app") || options.paired || options.secret.empty() == options.key.empty() ||
	    options.key.empty() != options.other.empty() ||
	    !ReadAddress((host ? options.at : options.to).c_str(), address) || address.port == 0) {
		std::printf("%s", USAGE);
		return 2;
	}
	const auto know = ReadAcquaintance(options, host);
	if (know.by == Handshake::Way::None) {
		return 1;
	}
	return (host ? Host(address, know, options, nullptr) : App(address, know, options, false)) ? 0 : 1;
}
