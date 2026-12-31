// The transport library on this machine's own network: addresses, both ciphers, datagrams, the encrypted connection and what somebody in
// between can do to it, and how exactly a thread wakes.
#include "tests/acquaintance.h"
#include "transport/controlWay.h"
#include "transport/datagramWay.h"
#include "transport/door.h"
#include "transport/heartbeat.h"
#include "transport/pathSize.h"
#include "transport/sleeper.h"
#include "transport/tcpSocket.h"
#include "transport/udpSocket.h"

#ifndef _WIN32
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <random>
#include <thread>
#include <type_traits>
#include <vector>

using namespace KytyLink;

namespace {

int g_failed = 0;

void Check(bool ok, const char* what) {
	if (!ok) {
		g_failed++;
		std::printf("FAILED: %s\n", what);
	}
}

using Bytes = std::vector<uint8_t>;

Bytes Rubbish(size_t size) {
	static std::mt19937 random {std::random_device {}()};
	Bytes               bytes(size);
	for (auto& b: bytes) {
		b = static_cast<uint8_t>(random());
	}
	return bytes;
}

Acquaintance NewSecret() {
	const auto secret = Acquaintance::BySecret();
	Check(secret.secret.Is(), "a random secret is taken");
	return secret;
}

uint64_t In(uint32_t ms) {
	return NowUs() + ms * uint64_t {1000};
}

void Addresses() {
	Address a;
	for (const char* text: {"127.0.0.1:5000", "[::1]:65535", "[2001:db8::7]:1", "0.0.0.0:0", "[fe80::7%3]:5"}) {
		Check(ReadAddress(text, a) && std::strcmp(AddressText(a).data(), text) == 0, text);
	}
	const auto is_short = [](const char* text, const char* wanted) {
		Address a;
		Check(ReadAddress(text, a) && std::strcmp(ShortAddressText(a).data(), wanted) == 0, wanted);
	};
	is_short("192.0.2.7:47800", "192.0.2.7");
	is_short("192.0.2.7:47801", "192.0.2.7:47801");
	is_short("[2001:db8::7]:47800", "2001:db8::7");
	is_short("[fe80::7%2]:47800", "fe80::7%2");
	is_short("[2001:db8::7]:5", "[2001:db8::7]:5");
	Check(std::strcmp(ShortAddressText({.port = DEFAULT_PORT}).data(), "no address") == 0, "no address");
	for (const char* text: {"", ":", "127.0.0.1", "127.0.0.1:", "127.0.0.1:65536", "127.0.0.1:5x", "::1:5000", "[::1]", "[::1:5000", "a.name:5000",
	                        "[127.0.0.1]:5", "127.0.0.1:123456", "1:5", "127.1:5", "127.0.1:5", "0x7f.0.0.1:5",
	                        " 127.0.0.1:5", "127.0.0.1 :5", "[::1%]:5", "[::1%0]:5", "[::1%1x]:5", "127.0.0.1%1:5"}) {
		Check(!ReadAddress(text, a) && a == Address {}, text);
	}
	Check(ReadAddress("127.0.0.1:7", a) && a == Address::Loopback(Family::V4, 7), "the machine itself, V4");
	Check(ReadAddress("[::1]:7", a) && a == Address::Loopback(Family::V6, 7), "the machine itself, V6");
}

void Secrets() {
	SessionSecret secret;
	Error         error;
	Check(!secret.Is(), "there is no secret from the start");
	Check(!secret.Set(Bytes(KEY_BYTES), error) && error.Any() && !secret.Is(), "zeros are no secret");
	Check(!secret.Set(Rubbish(KEY_BYTES - 1), error) && !secret.Set({}, error), "nor is a short one");
}

struct Pair { // two ends that agreed
	ControlWay host, app;
	Error      host_error, app_error;
	bool       host_ok = false, app_ok = false;
};

void Meet(Pair& pair, Family family, const Acquaintance& host_knows, const Acquaintance& app_knows, CipherSet app_ciphers = CiphersHere()) {
	Door          door;
	FirstMessages answered;
	Error         error;
	Check(door.Open(Address::Loopback(family, 0), host_knows.Admits(), answered, error), error.Text());
	std::thread host([&] {
		Address from;
		pair.host_ok = door.Next(In(5000), pair.host, from, pair.host_error) == Door::Got::App;
	});
	TcpSocket   connection;
	if (connection.Connect(door.Local(), In(5000), pair.app_error)) {
		pair.app_ok = app_knows.Begin(pair.app, std::move(connection), app_ciphers, In(5000), pair.app_error);
	}
	host.join();
}

// Both ends' keys of one connection.
struct TwoKeys {
	SessionKeys host, app;
};

// The app has its keys once it heard something that the host said after them.
void PassKeysOn(Pair& pair) {
	Error                    error;
	std::span<const uint8_t> message;
	Check(pair.host.Send(Bytes(1), error) && pair.app.Receive(In(5000), message, error) == ControlWay::Got::Message, error.Text());
}

TwoKeys KeysFor(const Acquaintance& secret, CipherSet ciphers) {
	Pair pair;
	Meet(pair, Family::V4, secret, secret, ciphers);
	Check(pair.host_ok && pair.app_ok, "two ends with one secret agree");
	TwoKeys keys;
	keys.host = pair.host.TakeKeys();
	Check(!pair.app.TakeKeys().Is(), "the app has none before it is told");
	PassKeysOn(pair);
	keys.app = pair.app.TakeKeys();
	Check(keys.host.Is() && keys.host.Session() != 0 && keys.host.Session() == keys.app.Session() && keys.host.Cipher() == keys.app.Cipher(),
	      "on the session and the cipher");
	Check(keys.host.Own() == Side::Host && keys.app.Own() == Side::App, "and each knows which side it is");
	return keys;
}

Bytes Seal(DatagramWay& way, const Bytes& body) {
	Bytes datagram(MAX_DATAGRAM);
	std::copy(body.begin(), body.end(), DatagramEnd::BodyOf(datagram).begin());
	datagram.resize(way.End().Seal(Channel::Picture, 7, datagram, body.size()));
	return datagram;
}

bool Opens(DatagramWay& way, Bytes datagram) {
	Opened opened;
	return way.End().Open(datagram, opened);
}

// One number used twice with one key gives away what both datagrams say. So the wrong use must not even compile.
static_assert(!std::is_copy_constructible_v<SessionKeys> && !std::is_copy_assignable_v<SessionKeys>, "keys are not copied");
static_assert(!std::is_constructible_v<DatagramWay, SessionKeys&> && !std::is_constructible_v<DatagramWay, const SessionKeys&>, "a way takes them away");
static_assert(!std::is_copy_constructible_v<DatagramWay> && !std::is_move_constructible_v<DatagramWay>, "a way with its count is there once");
static_assert(!std::is_constructible_v<DatagramCipher, SessionKeys, uint64_t> && !std::is_constructible_v<DatagramCipher, SessionKeys>,
              "nobody else makes a cipher");
static_assert(std::is_same_v<decltype(&DatagramWay::Cipher), CipherKind (DatagramWay::*)() const>, "or gets it from a way");

// What the check of the transport did to get the same number twice, as far as it can still be written.
void KeysOnce() {
	constexpr size_t SIZE = 32;
	const auto       same = [](const Bytes& one, const Bytes& other) { // nonce and key: then what they say falls out
		const Bytes first(SIZE, 'a'), second(SIZE, 'b');
		bool        all = one.size() == other.size() && one.size() == HEADER_BYTES + SIZE + TAG_BYTES;
		for (size_t i = 0; all && i < SIZE; i++) {
			all = (one[HEADER_BYTES + i] ^ other[HEADER_BYTES + i]) == (first[i] ^ second[i]);
		}
		return all;
	};
	Pair       pair;
	const auto secret = NewSecret();
	Meet(pair, Family::V4, secret, secret);
	SessionKeys keys = pair.host.TakeKeys();
	PassKeysOn(pair);
	DatagramWay app_first(pair.app.TakeKeys());
	Check(!pair.app.TakeKeys().Is(), "the app takes keys once");
	DatagramWay first(std::move(keys));
	Check(!keys.Is() && keys.Session() == 0, "what was given away is gone"); // NOLINT: that is the question
	DatagramWay from_the_same(std::move(keys));
	const auto  said = Seal(first, Bytes(SIZE, 'a'));
	Check(!said.empty() && Seal(from_the_same, Bytes(SIZE, 'b')).empty(), "a second way from the same keys sends nothing");

	DatagramWay set_up_again(pair.host.TakeKeys());
	const auto  said_again = Seal(set_up_again, Bytes(SIZE, 'b'));
	Check(!said_again.empty() && !same(said, said_again), "a way that is set up again has another key");
	Check(set_up_again.Session() != first.Session(), "and another session");
	PassKeysOn(pair);
	DatagramWay app_again(pair.app.TakeKeys());
	Check(Opens(app_first, said) && !Opens(app_first, said_again) && Opens(app_again, said_again) && !Opens(app_again, said),
	      "and the app's fit");

	pair.host.End(0);
	pair.app.End(0);
	Check(!pair.host.TakeKeys().Is() && !pair.app.TakeKeys().Is(), "after the end there are no keys");
	Check(!ControlWay().TakeKeys().Is(), "nor before the beginning");
}

void Ciphers(CipherKind kind) {
	const auto secret = NewSecret();
	auto       keys   = KeysFor(secret, static_cast<CipherSet>(kind));
	Check(keys.host.Cipher() == kind, "the cipher asked for");
	DatagramWay host(std::move(keys.host));
	DatagramWay app(std::move(keys.app));
	Opened      opened;
	for (const size_t size: {size_t {0}, size_t {1}, size_t {16}, size_t {333}, MAX_BODY}) {
		const auto body     = Rubbish(size);
		auto       datagram = Seal(host, body);
		Check(datagram.size() == HEADER_BYTES + size + TAG_BYTES, "its size");
		Check(size < 16 || std::search(datagram.begin(), datagram.end(), body.begin(), body.begin() + 8) == datagram.end(),
		      "what was said cannot be read in it");
		const auto as_sent = datagram;
		Check(app.End().Open(datagram, opened) && std::equal(opened.body.begin(), opened.body.end(), body.begin(), body.end()), "opened as it was sent");
		Check(!Opens(app, as_sent), "the same again is refused");
		Check(!Opens(host, as_sent), "one's own sent back is refused");
	}
	const auto as_sent = Seal(host, Rubbish(100));
	bool       refused = true;
	for (size_t i = 0; i < as_sent.size() * 8; i++) {
		auto altered = as_sent;
		altered[i / 8] ^= static_cast<uint8_t>(1u << (i % 8));
		refused = refused && !Opens(app, altered);
	}
	Check(refused, "one changed bit anywhere is refused");
	for (size_t size = 0; size < as_sent.size(); size++) {
		refused = refused && !Opens(app, Bytes(as_sent.begin(), as_sent.begin() + static_cast<ptrdiff_t>(size)));
	}
	Check(refused, "a shorter one is refused");
	Check(Opens(app, as_sent), "and after all that the real one is taken");
	Check(app.Refused() != 0, "what was refused is counted");

	for (const auto& other: {NewSecret(), secret}) {
		DatagramWay foreign(KeysFor(other, static_cast<CipherSet>(kind)).host);
		auto        datagram = Seal(foreign, Rubbish(100));
		std::copy_n(as_sent.begin(), 4, datagram.begin()); // even with the right number
		const uint64_t before = app.Refused();
		datagram[9]           = 1; // and one that was not here yet
		Check(!Opens(app, datagram) && app.Refused() == before + 1, "one of another secret, or of another session with the same, is refused");
	}

	std::vector<Bytes> late;
	for (uint64_t i = 0; i < DatagramEnd::WINDOW + 100; i++) {
		late.push_back(Seal(host, {}));
	}
	Check(Opens(app, late.back()) && !Opens(app, late.front()) && Opens(app, late[late.size() - 1000]), "one that is too old is refused");
}

void KeyChanges(CipherKind kind) {
	constexpr uint64_t N    = 1000; // datagrams with one key
	auto               keys = KeysFor(NewSecret(), static_cast<CipherSet>(kind));
	DatagramWay        host(std::move(keys.host), N);
	DatagramWay        app(std::move(keys.app), N);
	const Bytes        body(32);
	std::vector<Bytes> sent(1); // by number
	const auto         up_to = [&](uint64_t last) {
		while (sent.size() <= last) {
			sent.push_back(Seal(host, body));
		}
	};
	up_to(3 * N);
	Check(Opens(app, sent[N]) && Opens(app, sent[N - 1]), "the change of keys, the wrong way round");
	Check(!Opens(app, sent[3 * N]) && Opens(app, sent[2 * N]) && Opens(app, sent[3 * N]), "not further ahead than the next key");

	// Four threads that seal while the key changes, several times.
	std::vector<std::vector<Bytes>> sealed(4);
	std::vector<std::thread>        threads;
	for (auto& mine: sealed) {
		threads.emplace_back([&host, &mine] {
			for (int i = 0; i < 2000; i++) {
				mine.push_back(Seal(host, Bytes(32)));
			}
		});
	}
	for (auto& t: threads) {
		t.join();
	}
	std::vector<Bytes> all;
	for (auto& mine: sealed) {
		all.insert(all.end(), mine.begin(), mine.end());
	}
	const auto number = [](const Bytes& datagram) { return datagram[8] | datagram[9] << 8 | datagram[10] << 16; };
	std::sort(all.begin(), all.end(), [&](const Bytes& a, const Bytes& b) { return number(a) < number(b); });
	const auto twice = std::adjacent_find(all.begin(), all.end(), [&](const Bytes& a, const Bytes& b) { return number(a) == number(b); });
	const auto right = std::count_if(all.begin(), all.end(), [&](const Bytes& d) { return Opens(app, d); });
	Check(twice == all.end() && right == 8000, "sealed by four threads while the key changes");
}

// Two ends and a way between them that carries datagrams up to a size, with a delay. Its time is made up.
void PathSizes() {
	auto        keys = KeysFor(NewSecret(), CiphersHere());
	DatagramWay host_way(std::move(keys.host)), app_way(std::move(keys.app));
	PathSize    host, app;
	size_t      carries = MAX_DATAGRAM, local = MAX_DATAGRAM;
	uint32_t    lose = 0, sent = 0;
	uint64_t    now = 1000000;
	bool        dead = false, talks = true;
	struct OnWay {
		uint64_t at;
		bool     to_app;
		Bytes    bytes;
	};
	std::deque<OnWay> way;
	std::minstd_rand  random;
	const auto        run = [&](uint32_t ms) {
		for (const uint64_t until = now + ms * uint64_t {1000}; now < until; now += 1000) {
			while (!way.empty() && way.front().at <= now) {
				Opened opened;
				auto&  one = way.front();
				if ((one.to_app ? app_way : host_way).End().Open(one.bytes, opened)) {
					Check((one.to_app ? app : host).Receive(now, opened) == (opened.header.channel == Channel::Control), "it takes its own only");
				}
				way.pop_front();
			}
			for (const bool from_host: {true, false}) {
				const auto put = [&](Bytes bytes) {
					if (from_host && bytes.size() > local) {
						host.TooLarge(now, bytes.size());
					} else if (!dead && bytes.size() <= carries && random() % 1000 >= lose) {
						way.push_back({now + 3000, from_host, std::move(bytes)});
					}
				};
				if (talks && now % 4000 == 0) {
					put(Seal(from_host ? host_way : app_way, Bytes(60)));
				}
				for (Bytes room(MAX_DATAGRAM); const size_t size = (from_host ? host : app).Next(now, (from_host ? host_way : app_way).End(), room);) {
					sent += from_host;
					put(Bytes(room.begin(), room.begin() + static_cast<ptrdiff_t>(size)));
				}
			}
		}
	};
	Check(host.Bytes() == PathSize::LEAST, "it begins with the least");
	run(20);
	Check(host.Bytes() == MAX_DATAGRAM && app.Bytes() == MAX_DATAGRAM, "an ordinary network: the largest after one round trip");
	sent = 0;
	run(10000);
	Check(sent <= 45, "and then hardly anything is sent for it");
	std::printf("sizes: %u datagrams in 10 s once it is known", sent);

	carries           = 1372; // WireGuard over IPv6
	const uint64_t at = now;
	while (host.Bytes() > carries && now < at + 5000000) {
		run(1);
	}
	std::printf("; a narrower way noticed after %u ms", static_cast<unsigned>((now - at) / 1000));
	Check(now - at < 1500000, "a way that becomes narrower is noticed");
	run(5000);
	std::printf(", %zu of 1372 found\n", host.Bytes());
	Check(host.Bytes() <= carries && host.Bytes() + 8 >= carries, "and its size found");
	dead = true;
	run(5000);
	Check(host.Bytes() + 8 >= carries, "a way on which nothing at all comes is not taken for a narrow one");
	dead    = false;
	carries = MAX_DATAGRAM;
	run(65000);
	Check(host.Bytes() == MAX_DATAGRAM, "a way that becomes wider again, within a minute");
	lose        = 50;
	size_t down = 0;
	for (int i = 0; i < 600; i++) {
		run(1000);
		down += host.Bytes() != MAX_DATAGRAM;
	}
	Check(down < 120, "one of 20 lost for 10 minutes: hardly ever down");
	std::printf("sizes: one of 20 lost: in %zu of 600 s less than the largest\n", down);
	lose  = 0;
	local = 1392; // this machine's own network does not take them
	run(65000);
	Check(host.Bytes() <= local && host.Bytes() + 8 >= local, "what this machine does not send is not waited for");
	carries = 1100;
	run(5000);
	Check(host.Bytes() == PathSize::LEAST, "never less than the least");

	// An app without pads, and a host with nothing to show: only what these two send themselves.
	talks   = false;
	local   = MAX_DATAGRAM;
	carries = MAX_DATAGRAM;
	run(65000);
	Check(host.Bytes() == MAX_DATAGRAM && app.Bytes() == MAX_DATAGRAM, "the largest is found when nobody says anything else");
	carries                 = 1372;
	const uint64_t narrower = now;
	while ((host.Bytes() > carries || app.Bytes() > carries) && now < narrower + 300000000) {
		run(1);
	}
	std::printf("sizes: nobody says anything else, and a narrower way is noticed after %u ms\n", static_cast<unsigned>((now - narrower) / 1000));
	Check(now - narrower < 1700000, "and a narrower way is noticed");
	run(5000);
	Check(host.Bytes() <= carries && host.Bytes() + 8 >= carries && app.Bytes() <= carries && app.Bytes() + 8 >= carries, "and its size found");
	dead = true;
	run(5000);
	Check(host.Bytes() + 8 >= carries && app.Bytes() + 8 >= carries, "and a dead one is still not taken for a narrow one");
	dead = false;
	sent = 0;
	run(10000);
	Check(sent <= 60, "and hardly anything is sent for it");
}

void Heartbeats() {
	// The app's clock is 5 s ahead, the way takes 2 ms, and each tenth message has to wait 30.
	constexpr uint64_t AHEAD = 5000000;
	uint64_t           now   = 1000000;
	Heartbeat          host(now), app(now + AHEAD);
	struct OnWay {
		uint64_t at;
		bool     to_app;
		Bytes    bytes;
	};
	std::deque<OnWay> way;
	int               count = 0;
	bool              cut   = false;
	const auto        run   = [&](uint32_t ms) {
		for (const uint64_t until = now + ms * uint64_t {1000}; now < until; now += 1000) {
			for (; !way.empty() && way.front().at <= now; way.pop_front()) {
				const auto& one = way.front();
				Check((one.to_app ? app : host).Receive(now + (one.to_app ? AHEAD : 0), one.bytes), "a message for it");
			}
			for (const bool from_host: {true, false}) {
				for (Bytes room(100); const size_t size = (from_host ? host : app).Next(now + (from_host ? 0 : AHEAD), room);) {
					if (!cut) {
						way.push_back({now + (++count % 10 == 0 ? 30000 : 2000), from_host, Bytes(room.begin(), room.begin() + static_cast<ptrdiff_t>(size))});
					}
				}
			}
		}
	};
	Check(host.TheirClock(now) == 0, "the other clock is not known at first");
	run(10000);
	Check(host.TripUs() == 4000 && app.TripUs() == 4000, "the shortest way there and back");
	Check(host.TheirClock(now) == now + AHEAD && host.OurClock(now + AHEAD) == now && app.OurClock(now) == now + AHEAD, "the two clocks");
	Check(!host.Gone(now) && !app.Gone(now + AHEAD), "both are there");
	Check(!host.Receive(now, Bytes(20)), "another message is not for it");
	cut = true;
	run(3000);
	Check(!host.Gone(now), "a short silence is nothing");
	run(2000);
	Check(host.Gone(now) && app.Gone(now + AHEAD), "both notice that the other one is gone");

	// The connection stands still for long after a gap, and the datagrams are back at once.
	cut = false;
	run(1000);
	Check(!host.Gone(now), "there again");
	cut = true;
	run(3200);
	for (int i = 0; i < 100; i++) {
		host.Heard(now);
		host.Heard(now - 3000); // another thread, a little behind
		run(100);
		Check(!host.Gone(now), "whose datagrams come is there");
	}
	run(3800);
	Check(!host.Gone(now), "and for a while after the last one");
	run(300);
	Check(host.Gone(now), "but no longer");
	app.Heard(1);
	Check(app.Gone(now + AHEAD), "and an old one says nothing");
}

// What the way takes at best, on the two clocks, also when only the way here becomes longer and the clocks run apart. protocol/bestWay.h has more tests in
// pad-sound-tests.cpp; this is that Heartbeat hands it the right numbers.
void BestTrips() {
	constexpr uint64_t AHEAD = 777000000;
	uint64_t           now   = 1000000, to_app = 2000;
	Heartbeat          host(now), app(now + AHEAD);
	struct OnWay {
		uint64_t at;
		Bytes    bytes;
	};
	std::deque<OnWay> there, back;
	const auto        run = [&](uint32_t ms) {
		for (const uint64_t until = now + ms * uint64_t {1000}; now < until; now += 1000) {
			for (; !there.empty() && there.front().at <= now; there.pop_front()) {
				app.Receive(now + AHEAD, there.front().bytes);
			}
			for (; !back.empty() && back.front().at <= now; back.pop_front()) {
				host.Receive(now, back.front().bytes);
			}
			Bytes room(100);
			while (const size_t size = host.Next(now, room)) {
				there.push_back({now + to_app, Bytes(room.begin(), room.begin() + static_cast<ptrdiff_t>(size))});
			}
			while (const size_t size = app.Next(now + AHEAD, room)) {
				back.push_back({now + 3000, Bytes(room.begin(), room.begin() + static_cast<ptrdiff_t>(size))});
			}
		}
	};
	Check(!app.BestTrip() && !host.BestTrip(), "not known at first");
	run(2000);
	Check(app.BestTrip() == static_cast<int64_t>(AHEAD + 2000) && host.BestTrip() == 3000 - static_cast<int64_t>(AHEAD), "the way each has from the other");
	to_app = 60000;
	run(60000);
	const int64_t off = app.BestTrip().value_or(0) - static_cast<int64_t>(AHEAD + 2000);
	Check(off >= -1000 && off <= 1000, "and a longer way changes nothing about it");
}

// A network that takes smaller datagrams than ours, as far as a program without rights can make one: Linux lets a V6 socket do as if.
#ifdef _WIN32
void TooLarge(Family /*family*/, DatagramBatch& /*batch*/) {}
#else
void TooLarge(Family family, DatagramBatch& batch) {
	if (family != Family::V6) {
		return;
	}
	UdpSocket from, to;
	Error     error;
	Check(from.Open({.local = Address::Loopback(family, 0)}, error) && to.Open({.local = Address::Loopback(family, 0)}, error) &&
	          from.Connect(to.Local(), error),
	      error.Text());
	const int mtu   = 1400; // 1352 are left of it
	bool      found = false;
	for (int file = 3; file < 200 && !found; file++) { // the socket's number is its own secret
		sockaddr_in6 name = {};
		socklen_t    size = sizeof(name);
		found             = getsockname(file, reinterpret_cast<sockaddr*>(&name), &size) == 0 && name.sin6_family == AF_INET6 &&
		        ntohs(name.sin6_port) == from.Local().port && setsockopt(file, IPPROTO_IPV6, IPV6_MTU, &mtu, sizeof(mtu)) == 0;
	}
	Check(found, "a V6 socket for a smaller network");
	const auto send = [&](const std::vector<size_t>& sizes) {
		batch.Clear();
		for (const size_t size: sizes) {
			batch.Next();
			batch.Add(size);
		}
		const uint64_t calls = from.Counts().send_calls;
		const size_t   went  = from.Send(batch, error);
		size_t         came  = 0;
		Sleeper        sleeper;
		while (sleeper.Until(In(20), to)) {
			came += to.Receive(batch, error);
		}
		Check(came == went, "what went comes");
		std::printf("  %zu of %zu went, in %u calls\n", went, sizes.size(), static_cast<unsigned>(from.Counts().send_calls - calls));
		return went;
	};
	Check(send({500, 500, 1452, 100, 100, 100}) == 5 && !error.Any(), "one that is too large does not take those behind it along");
	Check(from.TakeTooLarge() == 1452 && from.TakeTooLarge() == 0, "and is told of");
	Check(send({1452, 1452, 1452, 1452, 1352}) == 1, "nor does a group of them");
	Check(send({1353, 1352}) == 1 && from.TakeTooLarge() == 1353, "to the byte");
	for (int i = 0; i < 10; i++) {
		send({1452, 1452, 1400});
	}
	const uint64_t calls = from.Counts().send_calls;
	Check(send(std::vector<size_t>(32, 1352)) == 32 && from.Counts().send_calls == calls + 1, "and groups are still sent as one after all that");
	Check(!error.Any(), error.Text());
}
#endif

void Datagrams(Family family) {
	auto        batch = std::make_unique<DatagramBatch>();
	UdpSocket   host, app, foreign;
	Error       error;
	UdpSettings settings;
	settings.local = Address::Loopback(family, 0);
	Check(host.Open(settings, error) && app.Open(settings, error) && foreign.Open(settings, error), error.Text());
	std::printf("UDP %s: receives into %zu KB, sends from %zu KB, %s\n", family == Family::V6 ? "V6" : "V4", host.Got().receive_bytes / 1024,
	            host.Got().send_bytes / 1024, host.Got().whole ? "never cut up" : "MAY BE CUT UP");
	Check(host.Got().whole, "datagrams stay whole");
	UdpSocket second;
	settings.local = host.Local();
	Check(!second.Open(settings, error) && error.Any(), "a port that is taken");
	std::printf("  a port that is taken: \"%s\"\n", error.Text());
	error.Clear();

	const auto put = [&](size_t size) {
		const auto bytes = Rubbish(size);
		std::copy(bytes.begin(), bytes.end(), batch->Next().begin());
		batch->Add(size);
		return bytes;
	};
	const auto collect = [&](UdpSocket& socket, size_t count) {
		std::vector<Bytes> all;
		Sleeper            sleeper;
		for (const uint64_t until = In(2000); all.size() < count && sleeper.Until(until, socket);) {
			do {
				socket.Receive(*batch, error);
				for (size_t i = 0; i < batch->Count(); i++) {
					all.emplace_back((*batch)[i].begin(), (*batch)[i].end());
				}
			} while (batch->Full());
		}
		return all;
	};

	std::vector<Bytes> sent {put(100)};
	const Address      to = host.Local();
	Check(foreign.SendTo(&to, *batch, error) == 1, "sent before it is connected");
	Sleeper sleeper;
	Check(sleeper.Until(In(1000), host) && host.Receive(*batch, error) == 1 && batch->From(0) == foreign.Local(), "from whom it came");
	Check(host.Connect(app.Local(), error) && app.Connect(host.Local(), error), error.Text());
	Check(!host.Got().marked && !app.Got().marked, "nothing is marked that was not asked for");
	UdpSocket marked;
	Check(marked.Open({.local = Address::Loopback(family, 0), .marked = true}, error) && marked.Connect(host.Local(), error), error.Text());
	std::printf("  marked as video when it is asked for: %s\n", marked.Got().marked ? "yes" : "no");

	for (const auto& sizes:
	     {std::vector<size_t>(32, MAX_DATAGRAM), std::vector<size_t> {1400, 1400, 1400, 700, 1400, 60, 61, 61, 1, 1452, 1452}, std::vector<size_t> {33}}) {
		sent.clear();
		batch->Clear();
		for (const size_t size: sizes) {
			sent.push_back(put(size));
		}
		const uint64_t calls = host.Counts().send_calls;
		Check(host.Send(*batch, error) == sizes.size(), error.Text());
		std::printf("  %zu datagrams in %u calls\n", sizes.size(), static_cast<unsigned>(host.Counts().send_calls - calls));
		Check(collect(app, sent.size()) == sent, "they come as they were sent");
	}

	batch->Clear();
	put(100);
	foreign.SendTo(&to, *batch, error);
	Check(!sleeper.Until(In(50), host), "one from somewhere else is not let in");
	batch->Clear();
	Check(app.Receive(*batch, error) == 0 && !error.Any(), "nothing there is no error");

	for (int round = 0; round < 5; round++) {
		sent.clear();
		batch->Clear();
		for (const size_t size: {500, 500, 500, 100, 100, 100}) {
			sent.push_back(put(size));
		}
		Check(host.Send(*batch, error) == sent.size() && collect(app, sent.size()) == sent, "again and again");
	}
	Check(host.TakeTooLarge() == 0, "none was too large");
	TooLarge(family, *batch);

	const Address gone = host.Local();
	host.Close();
	for (int i = 0; i < 3; i++) {
		batch->Clear();
		put(100);
		put(1000);
		app.Send(*batch, error);
		sleeper.Until(In(5));
		app.Receive(*batch, error);
	}
	Check(!error.Any(), "that nobody is there yet is no error");
	settings.local = gone;
	Check(host.Open(settings, error) && host.Connect(app.Local(), error), "and there it is");
	batch->Clear();
	put(100);
	Check(app.Send(*batch, error) == 1 && collect(host, 1).size() == 1, "from then on it hears");
}

// A thread that comes late finds what came in the meantime, and the system says when that was.
void WhenItCame(Family family) {
	auto        batch = std::make_unique<DatagramBatch>();
	UdpSocket   from, to;
	Error       error;
	UdpSettings settings;
	settings.local = Address::Loopback(family, 0);
	Check(from.Open(settings, error) && to.Open(settings, error) && from.Connect(to.Local(), error) && to.Connect(from.Local(), error), error.Text());
	Sleeper    sleeper;
	const auto send = [&] {
		batch->Clear();
		batch->Next()[0] = 1;
		batch->Add(1);
		from.Send(*batch, error);
	};
	bool all = false;
	for (int round = 0; round < 5 && !all; round++) { // the first has no times, nor has one in which something else had the processor between two looks at the clocks
		std::array<uint64_t, 3> before {}, after {};
		for (size_t i = 0; i < before.size(); i++) {
			before[i] = NowUs();
			send();
			after[i] = sleeper.Until(NowUs() + 10000);
		}
		sleeper.Until(NowUs() + 20000);
		Check(to.Receive(*batch, error) == before.size(), "all are there");
		all = batch->Count() == before.size();
		for (size_t i = 0; i < batch->Count(); i++) {
			const uint64_t came = batch->Came(i);
			all                 = all && came != 0;
			Check(came == 0 || (came + 100 >= before[i] && came <= after[i]), "when it came, and not when it was received");
		}
		if (!to.Got().stamped) {
			break;
		}
	}
	std::printf("  the system says when a datagram came: %s\n", all ? "yes" : "no");
	Check(all == to.Got().stamped && !error.Any(), "as it was promised");
	if (!to.Got().stamped) {
		return;
	}
	// And when it comes much too late, some have been thrown away. The next one that is received says how many.
	settings.receive_bytes = 20000;
	Check(to.Open(settings, error) && from.Open(settings, error) && from.Connect(to.Local(), error) && to.Connect(from.Local(), error), error.Text());
	const auto take = [&] {
		size_t count = 0;
		while (to.Receive(*batch, error) != 0) {
			count += batch->Count();
		}
		return count;
	};
	for (int i = 0; i < 200; i++) {
		send();
	}
	sleeper.Until(NowUs() + 20000);
	const size_t some = take();
	send();
	sleeper.Until(NowUs() + 20000);
	const size_t one = take();
	std::printf("  of 200 that nobody took %zu were kept, and it says that %zu were thrown away\n", some, static_cast<size_t>(to.Counts().dropped));
	Check(some < 200 && one == 1 && to.Counts().dropped == 200 - some && !error.Any(), "how many were thrown away");
}

void Connections(Family family) {
	const auto secret = NewSecret();
	Error      error;
	{
		Pair       pair;
		const auto paired = Acquaintance::Paired();
		Meet(pair, family, paired, paired);
		Check(pair.host_ok && pair.app_ok, "the two ends meet");
		std::printf("TCP %s: %s\n", family == Family::V6 ? "V6" : "V4", CipherName(pair.app.Cipher()));
		// Both ways at once, each message its own size.
		const auto talk = [](ControlWay& way, uint8_t say, uint8_t hear, bool& ok) {
			Error       e;
			std::thread sender([&] {
				for (size_t i = 1; i <= MAX_CONTROL; i += 3) {
					Error se;
					way.Send(Bytes(i, say), se);
				}
			});
			ok = true;
			for (size_t i = 1; i <= MAX_CONTROL; i += 3) {
				std::span<const uint8_t> message;
				ok = ok && way.Receive(In(3000), message, e) == ControlWay::Got::Message && message.size() == i &&
				     std::all_of(message.begin(), message.end(), [&](uint8_t b) { return b == hear; });
			}
			sender.join();
		};
		bool        host_ok = false;
		bool        app_ok  = false;
		std::thread host([&] { talk(pair.host, 1, 2, host_ok); });
		talk(pair.app, 2, 1, app_ok);
		host.join();
		Check(host_ok && app_ok, "messages of every size, both ways at once");
		std::span<const uint8_t> message;
		Check(pair.app.Receive(In(20), message, error) == ControlWay::Got::Nothing && !error.Any(), "nothing said is no error");
		Check(!pair.app.Send({}, error) && !pair.app.Send(Bytes(MAX_CONTROL + 1), error), "none and too much are refused");
		error.Clear();
		std::thread ending([&] { pair.host.End(In(1000)); });
		Check(pair.app.Receive(In(1000), message, error) == ControlWay::Got::Ended && !error.Any(), "the end is said");
		pair.app.End(In(1000));
		ending.join();
	}
	{ // Many threads that speak at once: each message whole, and those of one thread in their order.
		constexpr int THREADS = 6, MESSAGES = 3000;
		Pair          pair;
		Meet(pair, family, secret, secret);
		std::vector<std::thread> threads;
		std::atomic<int>         failed {0};
		for (int t = 0; t < THREADS; t++) {
			threads.emplace_back([&, t] {
				for (int i = 0; i < MESSAGES; i++) {
					Error e;
					Bytes message(static_cast<size_t>(3 + (i * 7 + t) % 300), static_cast<uint8_t>(t));
					message[1] = static_cast<uint8_t>(i);
					message[2] = static_cast<uint8_t>(i >> 8);
					failed += !pair.app.Send(message, e);
				}
			});
		}
		std::array<int, THREADS> next = {};
		bool                     ok   = true;
		for (int i = 0; ok && i < THREADS * MESSAGES; i++) {
			std::span<const uint8_t> m;
			ok = pair.host.Receive(In(3000), m, error) == ControlWay::Got::Message && m[0] < THREADS;
			if (ok) {
				const int n = next[m[0]]++;
				ok          = m.size() == static_cast<size_t>(3 + (n * 7 + m[0]) % 300) && (m[1] | m[2] << 8) == n &&
				     std::all_of(m.begin() + 3, m.end(), [&](uint8_t b) { return b == m[0]; });
			}
		}
		if (!ok) {
			pair.host.End(0);
		}
		for (auto& t: threads) {
			t.join();
		}
		Check(ok && failed == 0, "six threads that speak at once");
	}
	{
		Pair pair;
		Meet(pair, family, secret, secret);
		std::atomic<bool> stop {false};
		std::thread       talking([&] {
			const Bytes some(1400); // so that there is always more by the time one was read
			for (Error e; !stop && pair.app.Send(some, e);) {
			}
		});
		Sleeper sleeper;
		sleeper.Until(In(500)); // much is waiting by then
		const uint64_t at = NowUs();
		pair.host.End(In(50));
		const uint64_t took = NowUs() - at;
		stop                = true;
		talking.join();
		Check(took < 100000, "the end keeps to its time while the other one goes on talking");
		std::printf("  End within 50 ms, against one who goes on talking: %u ms\n", static_cast<unsigned>(took / 1000));
	}
	{
		Pair pair;
		Meet(pair, family, secret, NewSecret());
		Check(!pair.host_ok && !pair.app_ok, "two secrets do not meet");
		std::printf("  another secret: the host says \"%s\", the app \"%s\"\n", pair.host_error.Text(), pair.app_error.Text());
	}
	{
		Pair pair;
		Meet(pair, family, secret, Acquaintance {});
		Check(!pair.host_ok && !pair.app_ok, "without a secret nothing goes");
		std::printf("  no secret: \"%s\"\n", pair.app_error.Text());
	}
	{
		Pair pair;
		Meet(pair, family, secret, secret, 0);
		Check(!pair.host_ok && !pair.app_ok, "without a cipher nothing goes");
		std::printf("  no cipher: \"%s\"\n", pair.app_error.Text());
	}
	TcpSocket door;
	TcpSocket caller;
	Check(door.Listen(Address::Loopback(family, 0), error), error.Text());
	const Address closed = door.Local();
	{
		TcpSocket silent;
		Address   from;
		Check(caller.Connect(closed, In(1000), error) && door.Accept(In(1000), silent, from, error), error.Text());
		const Bytes some(4096);
		size_t      sent = 0;
		while (sent < 100000 && caller.Send(some, In(200), error)) {
			sent++;
		}
		Check(sent < 100000 && error.Any(), "one who takes nothing does not hold us up");
		std::printf("  takes nothing: \"%s\"\n", error.Text());
	}
	door.Close();
	error.Clear();
	Check(!caller.Connect(closed, In(4000), error) && error.Any(), "nobody listens");
	std::printf("  nobody listens: \"%s\"\n", error.Text());
}

// Stands between the two and may change one bit, cut the connection, or write down what is said.
struct Between {
	static constexpr size_t NOWHERE = SIZE_MAX;

	std::array<size_t, 2> flip = {NOWHERE, NOWHERE}; // the byte, of what the host says and of what the app says
	std::array<size_t, 2> cut  = {NOWHERE, NOWHERE};
	std::array<Bytes, 2>  said;

	void Run(TcpSocket& door, const Address& host) {
		std::array<TcpSocket, 2> ends; // by side
		Address                  from;
		Error                    error;
		if (!door.Accept(In(2000), ends[1], from, error) || !ends[0].Connect(host, In(2000), error)) {
			return;
		}
		std::atomic<bool> over {false};
		const auto        pass = [&](size_t side) {
			Bytes some(5000);
			Error e;
			while (!over) {
				const size_t got = ends[side].Receive(some, In(10), e);
				for (size_t i = 0; i < got; i++) {
					const size_t at = said[side].size();
					said[side].push_back(some[i]);
					some[i] ^= at == flip[side] ? 0x10 : 0;
					if (at == cut[side]) {
						over = true;
						return;
					}
				}
				if (e.Any() || (got != 0 && !ends[1 - side].Send(std::span(some).first(got), In(1000), e))) {
					over = true;
				}
			}
		};
		std::thread other([&] { pass(0); });
		pass(1);
		other.join();
	}
};

void MeetThrough(Pair& pair, Between& between, const Acquaintance& know, uint32_t ms, CipherSet app_ciphers = CiphersHere()) {
	Door          door;
	FirstMessages answered;
	TcpSocket     middle, there;
	Error         error;
	Check(door.Open(Address::Loopback(Family::V4, 0), know.Admits(), answered, error) && middle.Listen(Address::Loopback(Family::V4, 0), error), error.Text());
	std::thread between_thread([&] { between.Run(middle, door.Local()); });
	std::thread host([&] {
		Address from;
		pair.host_ok = door.Next(In(2000), pair.host, from, pair.host_error) == Door::Got::App;
		// The app cannot tell the host whom it did not believe, only hang up: so one more look.
		std::span<const uint8_t> message;
		pair.host_ok = pair.host_ok && pair.host.Receive(In(ms), message, pair.host_error) == ControlWay::Got::Message;
		if (!pair.host_ok) {
			pair.host.End(0);
		}
	});
	pair.app_ok = there.Connect(middle.Local(), In(2000), pair.app_error) &&
	              know.Begin(pair.app, std::move(there), app_ciphers, In(ms), pair.app_error) && pair.app.Send(Bytes(10, 3), pair.app_error);
	if (!pair.app_ok) {
		pair.app.End(0);
	}
	host.join();
	pair.app.End(0);
	pair.host.End(0);
	between_thread.join();
}

void InBetween(const Acquaintance& know) {
	const bool paired = know.by == Handshake::Way::Paired;
	Between    listening;
	{
		Pair pair;
		MeetThrough(pair, listening, know, 2000);
		Check(pair.host_ok && pair.app_ok, "one who only listens changes nothing");
	}
	// What each side says before it says something of its own.
	const std::array<size_t, 2> beginning = {Handshake::ANSWER_BYTES, (paired ? Handshake::PAIRED_ASKS : Handshake::SECRET_ASKS) + Record::HERE_BYTES};
	Check(listening.said[0].size() >= beginning[0] && listening.said[1].size() >= beginning[1], "the beginning is as long as it should be");
	std::printf("%s: the app says %zu bytes, the host %zu, the app %zu\n", paired ? "paired" : "by a secret", beginning[1] - Record::HERE_BYTES, beginning[0],
	            Record::HERE_BYTES);
	size_t believed = 0;
	for (size_t side = 0; side < 2; side++) {
		for (size_t at = 0; at < beginning[side]; at++) {
			Pair    pair;
			Between between;
			between.flip[side] = at;
			MeetThrough(pair, between, know, 300);
			believed += side == 0 ? pair.app_ok : pair.host_ok; // the one that heard the changed byte
		}
	}
	Check(believed == 0, "a changed byte anywhere at the beginning is found");
	for (size_t at = 0; at < Record::HERE_BYTES + 10; at++) {
		Pair    pair;
		Between between;
		between.flip[1] = beginning[1] + at;
		MeetThrough(pair, between, know, 200);
		Check(!pair.host_ok, "a changed message is found, whichever byte");
		if (at == 12) {
			std::printf("a changed message: \"%s\"\n", pair.host_error.Text());
		}
	}
	for (const size_t at: {size_t {0}, beginning[1] / 2, beginning[1] + 12}) {
		Pair    pair;
		Between between;
		between.cut[1] = at;
		MeetThrough(pair, between, know, 500);
		Check(!pair.host_ok && pair.host_error.Any(), "a cut connection is told from an ended one");
		std::printf("cut after %zu bytes: \"%s\"\n", at, pair.host_error.Text());
	}

	if (CiphersHere() != static_cast<CipherSet>(CipherKind::ChaCha20Poly1305)) {
		Pair    pair;
		Between between;
		MeetThrough(pair, between, know, 500, static_cast<CipherSet>(CipherKind::ChaCha20Poly1305));
		Check(pair.app_ok && pair.host.Cipher() == CipherKind::ChaCha20Poly1305, "an app without AES gets the other one");
	}
}

void Sleeping() {
	{ // Without the system's exact timer.
		UdpSocket     from, to;
		DatagramBatch batch;
		Error         error;
		Sleeper       sleeper(0, false);
		Check(from.Open({.local = Address::Loopback(Family::V4, 0)}, error) && to.Open({.local = Address::Loopback(Family::V4, 0)}, error) &&
		          from.Connect(to.Local(), error),
		      error.Text());
		const uint64_t at    = NowUs();
		const uint64_t until = at + 30000;
		Check(!sleeper.Until(until, to) && NowUs() >= until && sleeper.Until(NowUs() + 3000) > until, "it sleeps without an exact timer as well");
		std::thread sender([&] {
			Sleeper other;
			other.Until(NowUs() + 30000);
			batch.Next();
			batch.Add(100);
			from.Send(batch, error);
		});
		const uint64_t before = NowUs();
		const bool     woke   = sleeper.Until(before + 2000000, to);
		const uint64_t took   = NowUs() - before;
		sender.join();
		Check(woke && took < 500000, "and wakes for a datagram");
	}
	for (const bool with_socket: {false, true}) {
		UdpSocket socket;
		Error     error;
		socket.Open({.local = Address::Loopback(Family::V4, 0)}, error);
		Sleeper               sleeper;
		std::vector<uint64_t> late;
		uint64_t              at    = NowUs() + 1000;
		bool                  early = false;
		for (int i = 0; i < 8000; i++) {
			at += 125;
			if (with_socket) {
				sleeper.Until(at, socket);
			} else {
				sleeper.Until(at);
			}
			const uint64_t now = NowUs();
			early              = early || now < at;
			late.push_back(now - std::min(now, at));
			at = std::max(at, now / 125 * 125); // one that was missed is not made up for
		}
		std::sort(late.begin(), late.end());
		Check(!early, "it never wakes early");
		std::printf("each 125 us%s: woke %u us late in the middle, 99 %% within %u, at most %u\n", with_socket ? " or for a datagram" : "",
		            static_cast<unsigned>(late[late.size() / 2]), static_cast<unsigned>(late[late.size() * 99 / 100]), static_cast<unsigned>(late.back()));
	}
}

} // namespace

int main() {
	std::printf("AES-256-GCM here: %s\n", (CiphersHere() & static_cast<CipherSet>(CipherKind::Aes256Gcm)) != 0 ? "yes" : "no");
	Addresses();
	Secrets();
	KeysOnce();
	PathSizes();
	Heartbeats();
	BestTrips();
	for (const auto kind: {CipherKind::Aes256Gcm, CipherKind::ChaCha20Poly1305}) {
		if ((CiphersHere() & static_cast<CipherSet>(kind)) != 0) {
			Ciphers(kind);
			KeyChanges(kind);
		}
	}
	for (const auto family: {Family::V4, Family::V6}) {
		Datagrams(family);
		WhenItCame(family);
		Connections(family);
	}
	InBetween(Acquaintance::BySecret());
	InBetween(Acquaintance::Paired());
	Sleeping();
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
