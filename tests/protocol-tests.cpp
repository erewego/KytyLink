// The protocol library: its parts one by one, rubbish from the network, and whole runs over a made-up network in simulated time.
#include "protocol/agreement.h"
#include "protocol/control.h"
#include "protocol/datagram.h"
#include "protocol/greeting.h"
#include "protocol/headsetState.h"
#include "protocol/figures.h"
#include "protocol/library.h"
#include "protocol/local.h"
#include "protocol/pads.h"
#include "protocol/unread.h"
#include "protocol/pictureFacts.h"
#include "protocol/pictureReceiver.h"
#include "protocol/pictureSender.h"
#include "protocol/rate.h"
#include "protocol/sound.h"
#include "protocol/state.h"

#include "made-up-network.h"
#include "pass-through-cipher.h"
#include "some-of-them.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <new>
#include <string>
#include <thread>
#include <vector>

using namespace KytyLink;

namespace {
std::atomic<uint64_t> g_allocations {0};
std::atomic<int64_t>  g_room {INT64_MAX}; // bytes that may still be asked for by those who take a no; what they give back counts again

constexpr size_t BEFORE = 16; // bytes in front of each piece of memory: how much of g_room it is

void* Get(size_t size, int64_t of_room) {
	auto* p = static_cast<unsigned char*>(std::malloc(size + BEFORE));
	if (p == nullptr) {
		std::abort();
	}
	std::memcpy(p, &of_room, sizeof(of_room));
	return p + BEFORE;
}

void Free(void* p) {
	if (p != nullptr) {
		auto*   all     = static_cast<unsigned char*>(p) - BEFORE;
		int64_t of_room = 0;
		std::memcpy(&of_room, all, sizeof(of_room));
		g_room += g_room != INT64_MAX ? of_room : 0;
		std::free(all);
	}
}
void (*volatile g_free)(void*) = Free; // called through this: g++ warns of a mismatch, not seeing that both ends are replaced
}

// Counted, to show that nothing is asked for while pictures flow.
void* operator new(size_t size) {
	g_allocations++;
	return Get(size, 0);
}
void* operator new[](size_t size) {
	return operator new(size);
}
void* operator new(size_t size, const std::nothrow_t& /*tag*/) noexcept {
	if (static_cast<int64_t>(size) > g_room) {
		return nullptr;
	}
	g_room -= g_room != INT64_MAX ? static_cast<int64_t>(size) : 0;
	g_allocations++;
	return Get(size, static_cast<int64_t>(size));
}
void* operator new[](size_t size, const std::nothrow_t& tag) noexcept {
	return operator new(size, tag);
}
void operator delete(void* p) noexcept {
	g_free(p);
}
void operator delete(void* p, size_t /*size*/) noexcept {
	g_free(p);
}
void operator delete[](void* p) noexcept {
	g_free(p);
}
void operator delete[](void* p, size_t /*size*/) noexcept {
	g_free(p);
}

namespace {

int g_failed = 0;

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

using Buffer = std::array<uint8_t, MAX_DATAGRAM>;

constexpr uint32_t SESSION = 0x12345678;

// Pictures that can be made again from their number, to compare with what arrived.
class MadeUpPictures {
public:
	MadeUpPictures(): m_noise(NOISE + 4u * 1024u * 1024u) {
		Dice dice(7);
		for (size_t i = 0; i + 8 <= m_noise.size(); i += 8) {
			const uint64_t v = dice.Next();
			std::memcpy(&m_noise[i], &v, 8);
		}
	}
	CodedPicture Make(uint32_t number, uint32_t coded_bytes, uint32_t facts_bytes, uint32_t coarse_percent = 8) {
		Dice dice(number);
		m_packets.clear();
		for (uint32_t at = 0; at < coded_bytes;) {
			const uint32_t size = std::min(1300 + dice.Below(93), coded_bytes - at);
			m_packets.push_back({at, size});
			at += size;
		}
		CodedPicture p;
		p.facts   = std::span<const uint8_t>(m_noise).subspan(number * 131u % NOISE, facts_bytes);
		p.bytes   = std::span<const uint8_t>(m_noise).subspan(number * 7919u % NOISE, coded_bytes);
		p.packets = m_packets;
		p.coarse  = static_cast<uint32_t>(m_packets.size()) * coarse_percent / 100;
		return p;
	}
	// What is there is as it was sent, and what must be there is. `made`: when that is not the sender's number.
	bool Same(const ReceivedPicture& got, uint32_t coded_bytes, uint32_t facts_bytes, uint32_t made = 0) {
		const auto want = Make(made != 0 ? made : got.number, coded_bytes, facts_bytes);
		if (got.packets != want.packets.size() || got.coarse != want.coarse || got.facts.size() != want.facts.size() ||
		    !std::equal(got.facts.begin(), got.facts.end(), want.facts.begin())) {
			return false;
		}
		uint32_t missing = 0;
		for (uint32_t i = 0; i < got.packets; i++) {
			const auto packet = got.Packet(i);
			if (packet.empty()) {
				missing++;
				if (i < got.coarse) {
					return false;
				}
				continue;
			}
			const auto& place = want.packets[i];
			if (packet.size() != place.size || std::memcmp(packet.data(), want.bytes.data() + place.offset, place.size) != 0) {
				return false;
			}
		}
		return missing == got.missing;
	}

	std::vector<PacketPlace>& Packets() { return m_packets; } // of the last one that was made

private:
	static constexpr size_t  NOISE = 1000000;
	std::vector<uint8_t>     m_noise;
	std::vector<PacketPlace> m_packets;
};

MadeUpPictures& Pictures() {
	static MadeUpPictures pictures;
	return pictures;
}

bool Begins(PictureSender& sender, const CodedPicture& picture, uint64_t now, uint32_t period_us, uint32_t first_percent = 72) {
	return sender.Begin(picture, now, {.period_us = period_us, .first_percent = first_percent}) == Begun::Yes;
}

// ---------------------------------------------------------------- the parts

void Datagrams() {
	PassThroughCipher cipher;
	DatagramEnd       host(SESSION, Side::Host, cipher);
	DatagramEnd       app(SESSION, Side::App, cipher);
	DatagramEnd       other(SESSION + 1, Side::App, cipher);
	Buffer            buffer {};
	Opened            got;

	const auto body = DatagramEnd::BodyOf(buffer);
	CHECK(body.size() == MAX_BODY);
	std::memset(body.data(), 0x5a, 100);
	const size_t size = host.Seal(Channel::Sound, 3, buffer, 100);
	CHECK(size == HEADER_BYTES + 100 + TAG_BYTES);
	CHECK(buffer[0] == 0x78 && buffer[3] == 0x12 && buffer[8] == 1); // little endian, the first number is 1
	const auto datagram = std::span<uint8_t>(buffer).first(size);
	buffer[size - 1] = 1;
	CHECK(!app.Open(datagram, got)); // the tag is wrong
	buffer[size - 1] = 0;
	CHECK(app.Open(datagram, got) && got.header.sequence == 1 && got.header.channel == Channel::Sound && got.header.kind == 3);
	CHECK(got.body.size() == 100 && got.body[99] == 0x5a);
	CHECK(!app.Open(datagram, got));   // it was here
	CHECK(!host.Open(datagram, got));  // our own, sent back
	CHECK(!other.Open(datagram, got)); // another session's
	CHECK(!app.Open(datagram.first(HEADER_BYTES + TAG_BYTES - 1), got));

	// Each number once, also over channels, and a full datagram.
	CHECK(host.Seal(Channel::Picture, 0, buffer, MAX_BODY) == MAX_DATAGRAM && app.Open(buffer, got) && got.header.sequence == 2);
	CHECK(host.Seal(Channel::Picture, 0, buffer, MAX_BODY + 1) == 0);
	CHECK(host.Seal(Channel::Picture, 0, std::span<uint8_t>(buffer).first(20), 0) == 0);
	CHECK(host.Seal(Channel::Input, 0, buffer, 0) == HEADER_BYTES + TAG_BYTES);
	CHECK(app.Open(std::span<uint8_t>(buffer).first(HEADER_BYTES + TAG_BYTES), got) && got.header.sequence == 3 && got.body.empty());

	// A cipher that fails uses the number up.
	class Fails final: public Cipher {
	public:
		bool Seal(const Header&, std::span<const uint8_t, HEADER_BYTES>, std::span<uint8_t>, std::span<uint8_t, TAG_BYTES>) override { return ok; }
		bool Open(const Header&, std::span<const uint8_t, HEADER_BYTES>, std::span<uint8_t>, std::span<const uint8_t, TAG_BYTES>) override { return ok; }
		bool ok = false;
	} fails;
	DatagramEnd failing(SESSION, Side::Host, fails);
	CHECK(failing.Seal(Channel::Sound, 0, buffer, 1) == 0);
	fails.ok = true;
	CHECK(failing.Seal(Channel::Sound, 0, buffer, 1) != 0 && buffer[8] == 2);
}

// Whatever order datagrams come in, each is opened once; what is too old to know is refused.
void Replays() {
	PassThroughCipher cipher;
	DatagramEnd       host(SESSION, Side::Host, cipher);
	DatagramEnd       app(SESSION, Side::App, cipher);
	Dice              dice(5);
	Opened            opened;
	constexpr size_t  SIZE = HEADER_BYTES + TAG_BYTES;
	constexpr size_t  ALL  = 100000;

	std::vector<std::array<uint8_t, SIZE>> all(ALL);
	for (auto& d: all) {
		CHECK(host.Seal(Channel::Input, 0, d, 0) == SIZE);
	}
	std::vector<uint8_t> times(ALL);
	uint32_t             in_time = 0, wrong = 0;
	size_t               newest = 0;
	for (size_t i = 0; i < 4 * ALL; i++) {
		// Mostly onward, a little back and forth, sometimes a step ahead, sometimes from long ago.
		const size_t at    = std::min(i / 4 + dice.Below(dice.Happens(0.01) ? 5000 : 50), ALL - 1);
		const size_t which = at - std::min<size_t>(at, dice.Below(dice.Happens(0.01) ? 100000 : 300));
		const bool   ok    = app.Open(all[which], opened);
		times[which] += ok ? 1 : 0;
		wrong += ok && which + DatagramEnd::WINDOW < newest ? 1 : 0;
		wrong += !ok && which + DatagramEnd::WINDOW - 64 > newest && times[which] == 0 ? 1 : 0;
		in_time += ok ? 1 : 0;
		newest = std::max(newest, which);
	}
	CHECK(wrong == 0 && in_time > ALL / 2 && *std::max_element(times.begin(), times.end()) == 1);

	// Two threads that send on one end never use a number twice.
	std::array<std::vector<uint64_t>, 2> numbers;
	const auto                           send = [&](size_t t) {
		std::array<uint8_t, SIZE> d {};
		for (int i = 0; i < 200000; i++) {
			uint64_t number = 0;
			if (host.Seal(Channel::Sound, 0, d, 0) != 0) {
				std::memcpy(&number, &d[8], 8);
			}
			numbers[t].push_back(number);
		}
	};
	std::thread other(send, 1);
	send(0);
	other.join();
	numbers[0].insert(numbers[0].end(), numbers[1].begin(), numbers[1].end());
	std::sort(numbers[0].begin(), numbers[0].end());
	CHECK(std::adjacent_find(numbers[0].begin(), numbers[0].end()) == numbers[0].end());
}

// Host and app joined without a network: the test decides what arrives.
struct Joined {
	PassThroughCipher cipher;
	DatagramEnd       host_end {SESSION, Side::Host, cipher};
	DatagramEnd       app_end {SESSION, Side::App, cipher};
	PictureSender     sender {{.most_packets = 1024}};
	PictureReceiver   receiver {{.most_packets = 1024}};

	struct Datagram {
		Buffer buffer;
		size_t size;
		Opened opened;
	};
	// All that is due by then, opened at the other end.
	std::vector<Datagram> FromHost(uint64_t now) {
		std::vector<Datagram> all;
		Buffer                buffer;
		while (const size_t size = sender.Next(now, host_end, buffer)) {
			all.push_back({buffer, size, {}});
		}
		for (auto& d: all) {
			CHECK(app_end.Open(std::span<uint8_t>(d.buffer).first(d.size), d.opened));
		}
		return all;
	}
	// A whole picture's time.
	std::vector<Datagram> AllFromHost(uint64_t from) {
		std::vector<Datagram> all;
		for (uint64_t t = from; t < from + 17000; t += 500) {
			for (const auto& d: FromHost(t)) {
				all.push_back(d);
			}
		}
		Reopen(all);
		return all;
	}
	// The opened body points into the datagram, which has moved.
	static void Reopen(std::vector<Datagram>& all) {
		for (auto& d: all) {
			d.opened.body = std::span<uint8_t>(d.buffer).subspan(HEADER_BYTES, d.size - HEADER_BYTES - TAG_BYTES);
		}
	}
	std::vector<Datagram> FromApp(uint64_t now) {
		std::vector<Datagram> all;
		Buffer                buffer;
		while (const size_t size = receiver.Next(now, app_end, buffer)) {
			all.push_back({buffer, size, {}});
		}
		for (auto& d: all) {
			CHECK(host_end.Open(std::span<uint8_t>(d.buffer).first(d.size), d.opened));
		}
		return all;
	}
};

PieceHead HeadOf(const Joined::Datagram& d) {
	PieceHead                head;
	std::span<const uint8_t> data;
	CHECK(ReadPieceHead(d.opened.body, head, data));
	return head;
}

void Sending() {
	Joined j;
	Buffer buffer;
	// Refused, and nothing is sent.
	std::vector<uint8_t>     bytes(5000);
	std::vector<PacketPlace> places {{0, 1392}, {1392, 1393}};
	CHECK(!Begins(j.sender, {{}, bytes, places, 0}, 0, 16667)); // a packet too big
	places[1] = {4000, 1001};
	CHECK(!Begins(j.sender, {{}, bytes, places, 0}, 0, 16667)); // past the end
	places[1] = {UINT32_MAX, 2};
	CHECK(!Begins(j.sender, {{}, bytes, places, 0}, 0, 16667)); // and with a sum that wraps
	places[1] = {4000, 1000};
	CHECK(!Begins(j.sender, {{}, bytes, places, 3}, 0, 16667)); // more coarse ones than there are
	CHECK(!Begins(j.sender, {}, 0, 16667));
	CHECK(!Begins(j.sender, {std::vector<uint8_t>(MAX_FACTS_BYTES + 1), {}, {}, 0}, 0, 16667));
	for (const uint32_t piece: {0u, static_cast<uint32_t>(LEAST_FACTS_PIECE) - 1, static_cast<uint32_t>(PIECE_BYTES) + 1}) {
		CHECK(!Begins(j.sender, {std::vector<uint8_t>(5000), {}, {}, 0, piece}, 0, 16667));
	}
	CHECK(j.sender.Number() == 0 && j.sender.NextDue() == NEVER && j.sender.Next(1000000, j.host_end, buffer) == 0);
	CHECK(Begins(j.sender, {std::vector<uint8_t>(MAX_FACTS_BYTES), {}, {}, 0}, 0, 16667)); // facts alone, as many as may be: show black
	j.sender.End();

	// Evenly over 72 % of the time in groups of about 10, never late, then facts and coarse packets once more by 90 %.
	const auto picture = Pictures().Make(2, 400000, 3000);
	CHECK(Begins(j.sender, picture, 1000000, 16667));
	const uint32_t pieces = 3 + static_cast<uint32_t>(picture.packets.size());
	uint32_t       next = 0, second = 0, most_at_once = 0;
	bool           in_order = true;
	for (uint64_t t = 0; t <= 16600; t += 100) {
		const auto     out     = j.FromHost(1000000 + t);
		const uint32_t planned = static_cast<uint32_t>(std::min<uint64_t>(pieces, t * pieces / 12000 + 1));
		const uint32_t ahead   = static_cast<uint32_t>(std::min<uint64_t>(pieces, (t + 250) * pieces / 12000 + 1));
		most_at_once           = std::max(most_at_once, static_cast<uint32_t>(out.size()));
		for (const auto& d: out) {
			const auto head = HeadOf(d);
			if (d.opened.header.kind == static_cast<uint8_t>(PictureKind::First)) {
				in_order = in_order && head.piece == next && head.sent_so_far == next + 1;
				next++;
			} else {
				in_order = in_order && d.opened.header.kind == static_cast<uint8_t>(PictureKind::Second) && head.piece == second && t >= 12000 && t <= 15100;
				second++;
			}
		}
		in_order = in_order && next >= planned && next <= ahead;
	}
	CHECK(in_order && next == pieces && second == 3 + picture.coarse && most_at_once <= 14);
	CHECK(j.sender.NextDue() == NEVER);

	// Asked for: only what was sent before the app asked, each once, and nothing of an older picture.
	CHECK(Begins(j.sender, picture, 2000000, 16667));
	size_t gone = 0;
	uint64_t now  = 2000000;
	for (; now < 2005000; now += 100) {
		gone += j.FromHost(now).size();
	}
	CHECK(gone > 100);
	const auto ask = [&](uint32_t number, uint32_t echo, std::vector<PieceRange> ranges) {
		Ask a;
		a.stamp_us = 77;
		a.echo_us  = echo;
		a.picture  = number;
		a.count    = static_cast<uint8_t>(ranges.size());
		std::copy(ranges.begin(), ranges.end(), a.ranges.begin());
		const size_t size = j.app_end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Ask), buffer, WriteAsk(a, DatagramEnd::BodyOf(buffer)));
		Opened       opened;
		CHECK(j.host_end.Open(std::span<uint8_t>(buffer).first(size), opened));
		j.sender.Receive(now += 100, opened);
		const auto out = j.FromHost(now);
		return std::count_if(out.begin(), out.end(), [](const auto& d) { return d.opened.header.kind == static_cast<uint8_t>(PictureKind::Again); });
	};
	CHECK(ask(2, 2005001, {{0, 5}}) == 0);
	CHECK(ask(3, 1999999, {{0, 5}, {5, 2}}) == 0); // sent after what the app had seen
	CHECK(ask(3, 2005001, {{0, 5}, {3, 4}}) == 0); // ranges that overlap are refused: 255 of them would be 255 times the work
	CHECK(ask(3, 2005001, {{3, 4}, {0, 3}}) == 0);
	CHECK(ask(3, 2005001, {{0, 5}, {5, 2}}) == 7);
	CHECK(ask(3, 2005001, {{static_cast<uint16_t>(pieces - 1), 1}}) == 0); // not sent at all yet
	CHECK(ask(3, 2005001, {{0, 1}, {static_cast<uint16_t>(pieces - 1), 2}}) == 0);
	CHECK(ask(3, 2005001, {{65535, 65535}}) == 0);
	CHECK(ask(3, 2005001, {{0, 100}}) <= 11); // no burst
	// A caller that comes late does not send all at once either.
	CHECK(Begins(j.sender, picture, 3000000, 16667) && j.sender.Counts().left_out == 1); // the one before is long overdue: it does not wait
	CHECK(j.FromHost(3011000).size() < 80);
	j.sender.End();

	// A thread that sleeps until NextDue wakes once for each group.
	CHECK(Begins(j.sender, picture, 4000000, 16667));
	int wakes = 0;
	for (; j.sender.NextDue() != NEVER && wakes < 1000; wakes++) {
		CHECK(!j.FromHost(j.sender.NextDue()).empty());
	}
	CHECK(wakes > 40 && wakes <= 62);
}

void Answering() {
	Buffer     buffer;
	const auto ask = [&](Joined& j, uint64_t now, uint32_t picture, uint16_t first, uint16_t count) {
		Ask a;
		a.stamp_us        = 1;
		a.picture         = picture;
		a.count           = 1;
		a.ranges[0]       = {first, count};
		const size_t size = j.app_end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Ask), buffer, WriteAsk(a, DatagramEnd::BodyOf(buffer)));
		Opened       opened;
		CHECK(j.host_end.Open(std::span<uint8_t>(buffer).first(size), opened));
		j.sender.Receive(now, opened);
	};
	{ // Nobody gets the same piece for ever: all of it again and again for 10 s, and no newer picture.
		Joined     j;
		const auto picture = Pictures().Make(1, 400000, 3000);
		CHECK(Begins(j.sender, picture, 0, 16667));
		const uint64_t pieces = 3 + picture.packets.size();
		for (uint64_t t = 0; t < 10000000; t += 250) {
			if (t % 5000 == 0 && t > 20000) {
				ask(j, t, 1, 0, static_cast<uint16_t>(pieces));
			}
			while (j.sender.Next(t, j.host_end, buffer) != 0) {
			}
		}
		const auto& counts = j.sender.Counts();
		CHECK(counts.again > pieces * 10 && counts.first + counts.second + counts.again <= pieces * 18);
	}
	{ // Answers to a picture that was to last 1 s do not hold up those to the next ones.
		Joined j;
		CHECK(Begins(j.sender, Pictures().Make(1, 1000, 0), 0, 1000000));
		uint64_t t = 0;
		for (; t < 1000000; t += 5000) {
			ask(j, t, 1, 0, 1);
			j.FromHost(t);
		}
		for (uint32_t number = 2; number < 10; number++, t += 16667) {
			CHECK(Begins(j.sender, Pictures().Make(number, 400000, 0), t, 16667));
			j.FromHost(t + 1);
			const uint64_t before = j.sender.Counts().again;
			ask(j, t + 2, number, 0, 5);
			j.FromHost(t + 1000);
			CHECK(j.sender.Counts().again == before + 5);
			for (uint64_t u = 2000; u < 16000; u += 500) {
				j.FromHost(t + u);
			}
		}
	}
}

// Titles do not draw evenly. A picture goes out to its end before the next one begins, and at most one waits.
void Waiting() {
	Joined               j;
	std::array<int, 7>   pieces {};
	std::vector<uint32_t> order;
	const auto           flow = [&](uint64_t from, uint64_t to) {
		for (uint64_t t = from; t < to; t += 250) {
			for (const auto& d: j.FromHost(t)) {
				if (d.opened.header.kind == static_cast<uint8_t>(PictureKind::First)) {
					const uint32_t number = HeadOf(d).picture;
					pieces[number]++;
					if (order.empty() || order.back() != number) {
						order.push_back(number);
					}
				}
			}
		}
	};
	const auto picture = Pictures().Make(1, 400000, 0);
	const int  all     = static_cast<int>(picture.packets.size());
	CHECK(Begins(j.sender, picture, 0, 16667));
	flow(0, 8000);
	CHECK(Begins(j.sender, picture, 8000, 16667) && j.sender.Number() == 2);
	flow(8000, 10000);
	CHECK(pieces[2] == 0);
	CHECK(Begins(j.sender, picture, 10000, 16667) && j.sender.Number() == 2); // instead of the one that waits
	flow(10000, 40000);
	CHECK(pieces[1] == all && pieces[2] == all && order == std::vector<uint32_t>({1, 2}));
	CHECK(j.sender.Counts().left_out == 1 && j.sender.Counts().pictures == 3);
	// A slow title that is quick now: the slow picture would hold up more than one.
	CHECK(Begins(j.sender, picture, 40000, 1000000) && j.sender.Number() == 3);
	flow(40000, 100000);
	CHECK(Begins(j.sender, picture, 100000, 16667) && j.sender.Number() == 4);
	flow(100000, 101000);
	CHECK(pieces[3] < all && pieces[4] > 0 && j.sender.Counts().left_out == 2);
	j.sender.End();
	CHECK(j.sender.NextDue() == NEVER);
}

void Receiving() {
	const uint32_t bytes = 100000, facts = 5000;
	Dice           dice(3);
	// In any order, each twice: whole, once.
	{
		Joined j;
		CHECK(Begins(j.sender, Pictures().Make(1, bytes, facts), 1000, 16667));
		auto all = j.AllFromHost(1000);
		auto two = all;
		all.insert(all.end(), two.begin(), two.end());
		for (size_t i = all.size() - 1; i > 0; i--) {
			std::swap(all[i], all[dice.Below(static_cast<uint32_t>(i + 1))]);
		}
		j.Reopen(all);
		for (const auto& d: all) {
			j.receiver.Receive(20000, d.opened);
		}
		const auto* got = j.receiver.TakeWhole();
		CHECK(got != nullptr && got->number == 1 && got->missing == 0 && Pictures().Same(*got, bytes, facts));
		CHECK(j.receiver.TakeWhole() == nullptr && j.receiver.TakeAtDeadline(20000, 36667) == nullptr);
		CHECK(j.receiver.Counts().doubled + j.receiver.Counts().old > two.size() / 2);
	}
	// A way that does not carry the largest datagrams: the facts are cut smaller, and also so many of them arrive as they were.
	for (const auto& [piece, size]: {std::pair {1140u, facts}, {static_cast<uint32_t>(LEAST_FACTS_PIECE), MAX_FACTS_BYTES}, {1140u, 1140u * 3}, {1140u, 1u}}) {
		Joined j;
		auto   picture = Pictures().Make(1, bytes, size);
		for (auto& packet: Pictures().Packets()) {
			packet.size = std::min(packet.size, piece);
		}
		picture.facts_piece = piece;
		CHECK(Begins(j.sender, picture, 1000, 16667));
		auto   all  = j.AllFromHost(1000);
		size_t most = 0;
		for (size_t i = all.size(); i-- > 0;) {
			most = std::max(most, all[i].size);
			j.receiver.Receive(20000, all[i].opened);
		}
		const auto* got = j.receiver.TakeWhole();
		CHECK(got != nullptr && got->missing == 0 && std::ranges::equal(got->facts, picture.facts) && most <= MAX_DATAGRAM - PIECE_BYTES + piece);
		for (uint32_t i = 0; got != nullptr && i < got->packets; i++) {
			CHECK(std::ranges::equal(got->Packet(i), picture.bytes.subspan(picture.packets[i].offset, picture.packets[i].size)));
		}
	}
	// Gaps are asked for in ranges, once; the answer makes it whole.
	{
		Joined     j;
		const auto picture = Pictures().Make(1, bytes, facts);
		CHECK(Begins(j.sender, picture, 1000, 16667));
		size_t asks = 0, asked = 0;
		for (uint64_t t = 1000; t < 17000; t += 50) {
			for (const auto& d: j.FromHost(t)) {
				const auto head = HeadOf(d);
				const bool gap  = (head.piece >= 20 && head.piece < 30) || head.piece == 40;
				if (d.opened.header.kind != static_cast<uint8_t>(PictureKind::First) || !gap) {
					j.receiver.Receive(t, d.opened);
				}
			}
			for (const auto& d: j.FromApp(t)) {
				Ask ask;
				if (d.opened.header.kind == static_cast<uint8_t>(PictureKind::Ask) && ReadAsk(d.opened.body, ask)) {
					asks++;
					for (size_t i = 0; i < ask.count; i++) {
						asked += ask.ranges[i].count;
					}
				}
				j.sender.Receive(t, d.opened);
			}
		}
		std::printf("  asked for %zu in %zu\n", asked, asks);
		CHECK(asked >= 11 && asked <= 22 && asks <= 22);
		const auto* got = j.receiver.TakeWhole();
		CHECK(got != nullptr && Pictures().Same(*got, bytes, facts));
		PictureReport report;
		CHECK(j.sender.TakeReport(report) && report.picture == 1 && report.whole && report.lost == 11 && report.asked == 11);
		CHECK(!j.sender.TakeReport(report));
	}
	// The end is lost: noticed by time. Not answered: asked again, less and less often, and given up.
	{
		Joined j;
		CHECK(Begins(j.sender, Pictures().Make(1, bytes, facts), 1000, 16667));
		for (uint64_t t = 1000; t <= 7000; t += 100) {
			for (const auto& d: j.FromHost(t)) {
				if (HeadOf(d).piece != 5) {
					j.receiver.Receive(t, d.opened);
				}
			}
			j.FromApp(t);
		}
		size_t asks = 0;
		for (uint64_t t = 8000; t < 3000000; t += 100) {
			asks += j.FromApp(t).size();
		}
		CHECK(asks >= 3 && asks <= 300 && j.receiver.NextDue() == NEVER);
	}
	// The host itself is late in the middle of a picture. Nothing is lost, and hardly anything is asked for.
	{
		Joined     j;
		const auto picture = Pictures().Make(1, 1220000, facts);
		CHECK(Begins(j.sender, picture, 1000, 16667));
		for (uint64_t t = 1000; t < 40000; t += 50) {
			if (t <= 6000 || t >= 16000) {
				for (const auto& d: j.FromHost(t)) {
					j.receiver.Receive(t, d.opened);
				}
			}
			for (const auto& d: j.FromApp(t)) {
				j.sender.Receive(t, d.opened);
			}
		}
		PictureReport report;
		std::printf("  the host stops for 10 ms: %llu pieces asked for\n", static_cast<unsigned long long>(j.receiver.Counts().asked));
		CHECK(j.sender.TakeReport(report) && report.whole && report.lost == 0 && j.receiver.Counts().asked <= 64 && j.sender.Counts().again == 0);
	}
	// At the deadline: with holes when facts and coarse packets are there, not while it is still coming, never an older one.
	{
		Joined     j;
		const auto picture = Pictures().Make(1, bytes, facts);
		const auto facts_n = FactsPieces(facts);
		const auto send    = [&](uint64_t now, uint32_t number, const std::function<bool(uint32_t)>& arrives) {
			CHECK(Begins(j.sender, Pictures().Make(number, bytes, facts), now, 16667));
			auto all = j.AllFromHost(now);
			for (const auto& d: all) {
				if (arrives(HeadOf(d).piece)) {
					j.receiver.Receive(now + 12000, d.opened);
				}
			}
			return all;
		};
		send(1000, 1, [&](uint32_t p) { return p < facts_n + picture.coarse || p % 3 != 0; });
		const auto* got = j.receiver.TakeAtDeadline(13000, 29667);
		CHECK(got != nullptr && got->number == 1 && got->missing > 10 && Pictures().Same(*got, bytes, facts));
		auto second = send(20000, 2, [&](uint32_t p) { return p != facts_n; }); // one coarse packet is missing
		CHECK(j.receiver.TakeAtDeadline(32000, 48667) == nullptr && got->number == 1);       // the one before stays
		send(40000, 3, [](uint32_t) { return true; });
		got = j.receiver.TakeAtDeadline(52000, 68667);
		CHECK(got != nullptr && got->number == 3 && got->missing == 0 && Pictures().Same(*got, bytes, facts));
		j.Reopen(second);
		for (const auto& d: second) {
			j.receiver.Receive(52001, d.opened);
		}
		CHECK(j.receiver.TakeWhole() == nullptr && j.receiver.TakeAtDeadline(60000, 76667) == nullptr);
		CHECK(Begins(j.sender, Pictures().Make(4, bytes, facts), 60000, 16667));
		for (uint64_t t = 60000; t <= 66000; t += 500) { // half of it has not come yet
			for (const auto& d: j.FromHost(t)) {
				j.receiver.Receive(t, d.opened);
			}
		}
		CHECK(j.receiver.TakeAtDeadline(66001, 82668) == nullptr);
		CHECK(j.receiver.TakeAtDeadline(70000, 78000) == nullptr); // it was asked for, and there is time for another try
		got = j.receiver.TakeAtDeadline(70000, 100000);            // by then the one after it will be whole
		CHECK(got != nullptr && got->number == 4 && Pictures().Same(*got, bytes, facts));
	}
	// A picture that says something else about itself in each piece, and one that is too big.
	{
		Joined j;
		Buffer buffer;
		const auto piece = [&](PieceHead head, size_t size) {
			const auto   body = DatagramEnd::BodyOf(buffer);
			const size_t at   = WritePieceHead(head, body);
			std::memset(body.data() + at, 1, size);
			Opened       opened;
			const size_t all = j.host_end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::First), buffer, at + size);
			CHECK(j.app_end.Open(std::span<uint8_t>(buffer).first(all), opened));
			j.receiver.Receive(1000, opened);
			return j.receiver.Counts().refused;
		};
		CHECK(piece({.picture = 1, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1}, 100) == 0);
		CHECK(piece({.picture = 1, .piece = 1, .packets = 11, .coarse = 2, .sent_so_far = 2}, 100) == 1);
		CHECK(piece({.picture = 1, .piece = 10, .packets = 10, .coarse = 2, .sent_so_far = 2}, 100) == 2);
		CHECK(piece({.picture = 1, .piece = 2, .packets = 10, .coarse = 11, .sent_so_far = 2}, 100) == 3);
		CHECK(piece({.picture = 1, .piece = 2, .packets = 10, .coarse = 2, .sent_so_far = 11}, 100) == 4);
		CHECK(piece({.picture = 1, .piece = 2, .packets = 10, .coarse = 2, .sent_so_far = 3}, 0) == 5);
		CHECK(piece({.picture = 2, .piece = 0, .packets = 1025, .coarse = 2, .sent_so_far = 1}, 100) == 6);
		CHECK(piece({.picture = 0, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1}, 100) == 7);
		CHECK(piece({.picture = 2, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = MAX_FACTS_BYTES + 1}, 100) == 8);
		CHECK(piece({.picture = 2, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = 200}, 100) == 9);
		CHECK(piece({.picture = 2, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = 100}, 100) == 9);
		CHECK(piece({.picture = 3, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = 100, .facts_piece = 1023}, 100) == 10);
		CHECK(piece({.picture = 3, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = 100, .facts_piece = 1393}, 100) == 11);
		CHECK(piece({.picture = 3, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = 3000, .facts_piece = 1200}, 1392) == 12);
		CHECK(piece({.picture = 3, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = 3000, .facts_piece = 1200}, 1200) == 12);
		CHECK(piece({.picture = 3, .piece = 2, .packets = 10, .coarse = 2, .sent_so_far = 3, .facts_bytes = 3000, .facts_piece = 1200}, 600) == 12);
		CHECK(piece({.picture = 3, .piece = 0, .packets = 10, .coarse = 2, .sent_so_far = 1, .facts_bytes = 3000, .facts_piece = 1392}, 1392) == 13); // now other ones
	}
}

// Another sender in the same session, a receiver that comes late, and a count that is wrong once: the channel goes on.
void OtherSenders() {
	const uint32_t bytes = 100000, facts = 5000;
	Joined         j;
	uint64_t       now    = 0;
	const auto     whole  = [&](PictureSender& sender, PictureReceiver& receiver) { // the next picture arrives and is handed out
		const uint32_t number = sender.Number() + 1;
		CHECK(Begins(sender, Pictures().Make(number, bytes, facts), now, 16667));
		Buffer buffer;
		Opened opened;
		for (const uint64_t end = now + 16667; now < end; now += 250) {
			while (const size_t size = sender.Next(now, j.host_end, buffer)) {
				CHECK(j.app_end.Open(std::span<uint8_t>(buffer).first(size), opened));
				receiver.Receive(now, opened);
			}
		}
		const auto* got = receiver.TakeWhole();
		return got != nullptr && got->number == number && Pictures().Same(*got, bytes, facts);
	};
	const auto one = [&](PictureReceiver& receiver, PieceHead head) { // a piece from nowhere
		Buffer       buffer {};
		Opened       opened;
		const size_t size = WritePieceHead(head, DatagramEnd::BodyOf(buffer)) + 100;
		CHECK(j.app_end.Open(std::span<uint8_t>(buffer).first(j.host_end.Seal(Channel::Picture, 1, buffer, size)), opened));
		receiver.Receive(now, opened);
	};
	for (int i = 0; i < 20; i++) {
		CHECK(whole(j.sender, j.receiver));
	}
	PictureSender   second({.most_packets = 512});
	for (int i = 0; i < 20; i++) {
		CHECK(whole(second, j.receiver));
	}
	CHECK(second.Number() == 20);
	// Numbers from far away, one of a picture that is whole at once and one of a picture that stays open.
	for (const uint32_t far: {1u << 20u, UINT32_MAX - 30}) {
		one(j.receiver, {.picture = 20 + far, .piece = 0, .packets = 1, .coarse = 1, .sent_so_far = 1});
		CHECK(j.receiver.TakeWhole() != nullptr);
		CHECK(whole(second, j.receiver) && whole(second, j.receiver));
		one(j.receiver, {.picture = 20 + far, .piece = 0, .packets = 2, .coarse = 1, .sent_so_far = 1});
		CHECK(whole(second, j.receiver) && whole(second, j.receiver));
	}
	// What the host hears about it are reports of its own pictures.
	for (const auto& d: j.FromApp(now)) {
		second.Receive(now, d.opened);
	}
	PictureReport report;
	uint32_t      last = 0;
	while (second.TakeReport(report)) {
		CHECK(report.whole && report.picture > last);
		last = report.picture;
	}
	CHECK(last == second.Number());

	PictureReceiver late({});
	one(late, {.picture = 3000000000u, .piece = 0, .packets = 1, .coarse = 1, .sent_so_far = 1});
	CHECK(late.Counts().refused == 0 && late.TakeWhole() != nullptr);

	// A piece that is refused, or of a picture that is over, says nothing about the clocks, whatever its stamps are.
	const uint32_t trip = j.receiver.RoundTripUs();
	const auto     low  = static_cast<uint32_t>(now);
	one(j.receiver, {.picture = second.Number(), .piece = 0, .packets = 2, .sent_so_far = 1, .sent_us = low + 1000000000u, .echo_us = low - 9000000u});
	CHECK(j.receiver.RoundTripUs() == trip);
	CHECK(whole(second, j.receiver));
	for (const auto& d: j.FromApp(now)) {
		second.Receive(now, d.opened);
	}
	CHECK(second.TakeReport(report) && report.waited_us < 1000 && report.on_way_us < 17000);

	// The rate goes on with another sender too: its reports count from the first one on.
	RateControl rate({});
	for (uint32_t i = 1; i <= 100; i++) {
		rate.Sent(i * 16667, i, 1220000, 0);
		rate.Reported(i * 16667 + 15000, {.picture = i, .whole = true, .pieces = 900, .here = 900, .arrived_us = 12000, .arrived_bytes = 1220000});
	}
	for (uint32_t i = 1; i <= 50; i++) {
		rate.Sent((100 + i) * 16667, i, 1220000, 0);
		rate.Reported((100 + i) * 16667 + 15000, {.picture = i, .whole = true, .pieces = 900, .here = 900, .arrived_us = 12000, .arrived_bytes = 1220000});
	}
	CHECK(rate.Why() == RateControl::Reason::AsAsked);
	rate.Sent(151 * 16667, 51, 1220000, 0);
	rate.Reported(151 * 16667 + 40000, {.picture = 51, .whole = true, .pieces = 900, .here = 900, .waited_us = 20000, .arrived_us = 32000, .arrived_bytes = 1220000});
	CHECK(rate.Bytes() < 600000);
}

void Rates() {
	const RateSettings s;
	RateControl        rate(s);
	std::array<char, 160> text {};
	CHECK(rate.Bytes() == s.most_bytes && rate.Why() == RateControl::Reason::AsAsked && rate.Describe(text) != 0);
	uint64_t   now    = 0;
	uint32_t   number = 0;
	const auto one    = [&](bool whole, uint32_t lost, uint32_t waited, uint32_t arrived_us, uint32_t arrived_bytes) {
		now += s.period_us;
		rate.Sent(now, ++number, rate.Bytes(), 0);
		rate.Reported(now + 15000, {.picture = number, .whole = whole, .pieces = 900, .here = 900, .lost = static_cast<uint16_t>(lost), .waited_us = waited,
		                            .arrived_us = arrived_us, .arrived_bytes = arrived_bytes, .queue_us = waited});
	};
	one(true, 11, 100, 12000, 1220000); // a few lost: no reason
	one(true, 0, 2000, 14000, 1220000); // one that waited: a hiccup
	one(true, 0, 100, 12000, 1220000);
	CHECK(rate.Bytes() == s.most_bytes);
	// Not a queue: all pieces waited alike, or only the clocks or some pieces say so.
	for (int i = 0; i < 20; i++) {
		rate.Sent(now += s.period_us, ++number, rate.Bytes(), 0);
		rate.Reported(now + 15000, {.picture = number, .whole = true, .pieces = 900, .here = 900, .waited_us = 5000, .behind_us = 5000, .arrived_us = 14000, .arrived_bytes = 1220000});
		one(true, 0, 2000, 12000, 1220000);
	}
	CHECK(rate.Bytes() == s.most_bytes);
	// Whether it would carry half as much again: as many bytes in two thirds of their time. What is asked for stays, also where that is too fast for the network.
	{
		RateControl two(s);
		uint64_t    at = 0;
		uint32_t    n  = 0;
		const auto  tried = [&](uint32_t mbit) {
			for (int i = 0; i < 60; i++) {
				const uint32_t first = s.period_us * two.NextPace().first_percent / 100, takes = std::max(first, s.most_bytes * 8 / mbit);
				two.Sent(at += s.period_us, ++n, two.Bytes(), 0);
				two.Reported(at + takes + 1000, {.picture = n, .whole = true, .pieces = 900, .here = 900, .waited_us = takes - first, .arrived_us = takes, .arrived_bytes = s.most_bytes, .queue_us = 0});
			}
			const auto all = two.TakeTried();
			CHECK(two.Bytes() == s.most_bytes && two.Why() == RateControl::Reason::AsAsked);
			return all;
		};
		CHECK(two.NextPace().first_percent == 65 && tried(5000).pictures == 0);
		two.Try(s.most_bytes / 2 * 3);
		CHECK(two.NextPace().first_percent == 43);
		const auto quick = tried(5000), slow = tried(1000); // (it takes 900 Mbit/s as it is and 1360 for this)
		CHECK(quick.pictures == 60 && quick.waited == 0 && slow.pictures == 60 && slow.waited == 60);
		two.Try(0);
		CHECK(two.NextPace().first_percent == 65);
		(void)tried(1000);
		two.Try(s.most_bytes / 2 * 3);
		for (int i = 0; i < 3; i++) { // one that has less than was asked for is not tried with
			two.Sent(at += s.period_us, ++n, two.Bytes(), 0);
			two.Reported(at + 40000, {.picture = n, .whole = true, .pieces = 900, .here = 900, .waited_us = 25000, .arrived_us = 40000, .arrived_bytes = s.most_bytes, .queue_us = 25000});
		}
		CHECK(two.Bytes() < s.most_bytes && two.NextPace().first_percent >= 55);
		two.Try(s.most_bytes); // but whether it still is that slow
		CHECK(two.Bytes() < s.most_bytes / 6 * 5 && two.NextPace().first_percent == 65ull * two.Bytes() / s.most_bytes);
		two.Try(0);
		// After a limit that was found once the way up is slow, but not when the new size was tried.
		RateSettings more = s;
		more.most_bytes   = s.most_bytes * 3 / 2;
		two.Change(more, true);
		CHECK(two.Bytes() == more.most_bytes && two.Why() == RateControl::Reason::AsAsked);
	}
	{ // The same report, once from a host that took 30 ms to send it, once from one that kept to its time; and pictures with holes that it did not get to, or was late with.
		for (const bool late: {true, false}) {
			RateControl   own(s);
			PictureReport slow {.whole = true, .pieces = 900, .here = 900, .waited_us = 15000, .arrived_us = 30000, .arrived_bytes = 1220000, .queue_us = 15000, .took_us = late ? 30000u : 10800u};
			PictureReport holed {.whole = false, .pieces = 900, .here = 500, .arrived_us = late ? 25000u : 10800u, .arrived_bytes = 600000, .took_us = late ? 25000u : 10800u, .cut = late};
			for (uint32_t i = 1; i <= 300; i++) {
				auto& report   = i <= 2 || i > 290 ? slow : holed;
				report.picture = i;
				if (i == 3 || i == 291) {
					CHECK((own.Bytes() == s.most_bytes) == late);
				}
				own.Sent(i * s.period_us, i, own.Bytes(), 0);
				own.Reported(i * s.period_us + 15000, report);
			}
			CHECK((own.Bytes() == s.most_bytes) == late);
		}
	}
	one(true, 0, 15000, 30000, 1220000); // the network gives 325 Mbit/s
	CHECK(rate.Bytes() < 440000 && rate.Why() == RateControl::Reason::Queue && rate.GetsThroughKbit() / 1000 == 325);
	rate.Describe(text);
	std::printf("  status line: %s\n", text.data());
	for (int i = 0; i < 5; i++) {
		one(true, 0, 50, 12000, rate.Bytes());
	}
	const uint32_t low = rate.Bytes();
	CHECK(low > 400000 && low < 440000);
	int            up  = 0;
	for (; rate.Bytes() < s.most_bytes && up < 2000; up++) {
		const uint32_t before = rate.Bytes();
		one(true, 0, 50, 12000, rate.Bytes());
		CHECK(rate.Bytes() - before <= s.most_bytes / 480 + 1 + before / 60); // the second when a bigger part of the time is used
	}
	CHECK(up > 200 && up < 600 && low < s.most_bytes);
	// Silence: half after 0.1 s, never below the least, and back when something is heard.
	for (int i = 0; i < 120; i++) {
		now += s.period_us;
		rate.Sent(now, ++number, rate.Bytes(), 0);
	}
	CHECK(rate.Bytes() == s.least_bytes && rate.Why() == RateControl::Reason::Silence);
	rate.Describe(text);
	std::printf("  status line: %s\n", text.data());
	for (up = 0; rate.Bytes() < s.most_bytes / 10 * 7 && up < 2000; up++) {
		one(true, 0, 50, 12000, rate.Bytes());
	}
	CHECK(up < 120);
	// Reports that make no sense change nothing.
	const uint32_t before = rate.Bytes();
	rate.Reported(now, {.picture = number + 10, .pieces = 10, .lost = 10, .waited_us = 100000, .arrived_us = 1});
	rate.Reported(now, {.picture = 1, .pieces = 10, .lost = 10, .waited_us = 100000, .arrived_us = 1});
	CHECK(rate.Bytes() == before);
	{ // At the least size pictures are left out while the network is busy, never for long, and not any more once it keeps up.
		auto small       = s;
		small.most_bytes = small.least_bytes;
		RateControl slow(small);
		uint32_t    n = 0, in_a_row = 0, longest = 0, out = 0, out_late = 0, reported = 0;
		uint64_t    free = 0, longest_way = 0;
		std::vector<std::array<uint64_t, 3>> sent {{}}; // when, how long it took, and when its report comes
		for (uint64_t t = 0; t < 600 * s.period_us; t += s.period_us) {
			for (; reported < n && sent[reported + 1][2] <= t; reported++) {
				const auto [at, took, back] = sent[reported + 1];
				const auto queue            = static_cast<uint32_t>(back - 3000 - std::max(at + 10833, at + took));
				slow.Reported(back, {.picture = reported + 1, .whole = true, .pieces = 50, .here = 50, .waited_us = queue + static_cast<uint32_t>(took) * 9 / 10,
				                     .behind_us = queue, .arrived_us = static_cast<uint32_t>(std::max<uint64_t>(took, 10833)), .arrived_bytes = 60000,
				                     .trip_us = 3000 + queue, .queue_us = queue});
			}
			if (slow.LeaveOut(t)) {
				longest = std::max(longest, ++in_a_row);
				out++;
				out_late += t > 500 * s.period_us ? 1 : 0;
				continue;
			}
			in_a_row            = 0;
			const uint64_t took = t < 400 * s.period_us ? 96000 : 5000;
			free                = std::max(free, t) + took;
			slow.Sent(t, ++n, slow.Bytes(), 0);
			sent.push_back({t, took, std::max(free, t + 10833) + 3000});
			longest_way = std::max(longest_way, free - t);
		}
		std::printf("  a picture takes 96 ms for 6.7 s: %u of 600 left out, %u in a row, the longest way %.0f ms\n", out, longest, static_cast<double>(longest_way) / 1000);
		CHECK(out > 300 && longest <= 30 && out_late == 0 && slow.Why() == RateControl::Reason::AsAsked && longest_way < 600000);
		// A report that says that a picture took more than an hour does not stop them for longer than 0.25 s either.
		uint64_t t = 20000000;
		slow.Sent(t, ++n, slow.Bytes(), 0);
		slow.Sent(t + 1, ++n, slow.Bytes(), 0);
		slow.Reported(t + 2, {.picture = n - 1, .whole = true, .pieces = 50, .here = 50, .waited_us = 9000000, .arrived_us = UINT32_MAX, .arrived_bytes = 60000, .queue_us = 9000000});
		CHECK(slow.LeaveOut(t + 16667) && !slow.LeaveOut(t + 260000));
	}
	{ // Holes: a little less, and taken back when it did not help. With what helps it stays.
		for (const bool helps: {false, true}) {
			RateControl two(s);
			uint32_t    least = s.most_bytes, n = 0;
			for (uint64_t t = 0; n < 600; t += s.period_us) {
				two.Sent(t, ++n, two.Bytes(), 0);
				const bool whole = n % 4 != 0 || (helps && two.Bytes() < s.most_bytes * 9 / 10);
				two.Reported(t + 15000, {.picture = n, .whole = whole, .pieces = 900, .here = 900, .arrived_us = 12000, .arrived_bytes = 1000000});
				least = std::min(least, two.Bytes());
				if (n == 200) {
					CHECK(two.Bytes() < s.most_bytes * 9 / 10);
				}
			}
			CHECK(least > s.most_bytes * 8 / 10 && (helps || two.Bytes() == s.most_bytes));
		}
	}
	{ // Short memory says nothing about the network: a dark scene, whose packets are small, costs nothing afterwards.
		RateControl three(s);
		for (uint32_t n = 1; n <= 300; n++) {
			three.RoomIs({.of = PictureRoom::Of::App, .bytes = n > 100 && n <= 200 ? 24000u : 600000u});
			CHECK(three.Bytes() == (n > 100 && n <= 200 ? 24000u : 600000u) && three.Why() == RateControl::Reason::AppRoom);
			three.Sent(n * s.period_us, n, three.Bytes(), 0);
			three.Reported(n * s.period_us + 15000, {.picture = n, .whole = true, .pieces = 440, .here = 440, .arrived_us = 10833, .arrived_bytes = three.Bytes()});
		}
		three.RoomIs({});
		CHECK(three.Bytes() == s.most_bytes && three.Why() == RateControl::Reason::AsAsked);
	}
	auto smaller       = s;
	smaller.most_bytes = 100000;
	rate.Change(smaller);
	CHECK(rate.Bytes() <= 100000);
	CHECK(rate.Describe(std::span<char>(text).first(5)) == 4 && rate.Describe({}) == 0);
}

void Sounds() {
	PassThroughCipher cipher;
	DatagramEnd       host(SESSION, Side::Host, cipher);
	DatagramEnd       app(SESSION, Side::App, cipher);
	Dice              dice(11);
	{ // What could not be sent is not lost, or at least known to be missing.
		SoundSender   sender;
		SoundReceiver receiver(5000);
		Buffer        buffer;
		Opened        opened;
		for (uint8_t n = 1; n <= 7; n++) {
			const std::array<uint8_t, 100> piece = {n};
			if (n == 3 || n == 5 || n == 6) {
				sender.LeftOut(piece);
				continue;
			}
			CHECK(app.Open(std::span<uint8_t>(buffer).first(sender.Send(piece, host, buffer)), opened));
			receiver.Receive(1000, opened);
		}
		std::string got;
		for (SoundPiece piece; receiver.Take(20000, piece);) {
			got += std::string(piece.missing, '-') + static_cast<char>('0' + piece.bytes[0]);
		}
		CHECK(got == "1234-67");
	}
	// 3 ms pieces over 20 s; which arrive is the test's.
	const auto run = [&](const std::function<bool(uint32_t)>& arrives, bool disorder) {
		SoundSender   sender;
		SoundReceiver receiver(5000);
		struct Way {
			uint64_t             at;
			std::vector<uint8_t> bytes;
		};
		std::vector<Way> way;
		Buffer           buffer;
		uint32_t         expected = 0, wrong = 0;
		uint64_t         missing  = 0;
		for (uint32_t n = 1; n <= 7001; n++) {
			const uint64_t now = n * 3000ull;
			if (n <= 6991) {
				std::array<uint8_t, 576> piece;
				piece.fill(static_cast<uint8_t>(n * 7));
				std::memcpy(piece.data(), &n, 4);
				const size_t size = sender.Send(piece, host, buffer);
				CHECK(size != 0);
				if (arrives(n)) {
					way.push_back({now + 1500 + (disorder ? dice.Below(8000) : 0), {buffer.begin(), buffer.begin() + static_cast<ptrdiff_t>(size)}});
					if (disorder && dice.Happens(0.1)) {
						way.push_back(way.back());
					}
				}
			}
			for (size_t i = 0; i < way.size();) {
				Opened opened;
				if (way[i].at <= now) {
					if (app.Open(way[i].bytes, opened)) { // not a second time
						receiver.Receive(way[i].at, opened);
					}
					way.erase(way.begin() + static_cast<ptrdiff_t>(i));
				} else {
					i++;
				}
			}
			SoundPiece got;
			while (receiver.Take(now, got)) {
				uint32_t inside = 0;
				std::memcpy(&inside, got.bytes.data(), 4);
				expected = expected == 0 ? got.number : expected;
				wrong += got.number != expected + got.missing || inside != got.number || got.bytes.size() != 576 ? 1 : 0;
				expected = got.number + 1;
				missing += got.missing;
			}
		}
		CHECK(wrong == 0 && expected == 6992 && receiver.Waiting() == 0 && missing == receiver.Counts().missing);
		return receiver.Counts();
	};
	CHECK(run([](uint32_t) { return true; }, false).missing == 0);
	const auto every_third = run([](uint32_t n) { return n % 3 != 0; }, false);
	CHECK(every_third.missing == 0 && every_third.mended == 2330);
	CHECK(run([](uint32_t n) { return n % 100 > 4; }, false).missing == 69 * 4); // five in a row: the last one is mended
	CHECK(run([](uint32_t) { return true; }, true).missing == 0);
	const auto dark = run([](uint32_t n) { return n < 3000 || n >= 3100; }, false); // 300 ms of nothing
	CHECK(dark.missing == 99);

	SoundSender sender;
	Buffer      buffer;
	CHECK(sender.Send({}, host, buffer) == 0 && sender.Send(std::vector<uint8_t>(MAX_SOUND_BYTES + 1), host, buffer) == 0);
	const std::vector<uint8_t> full(MAX_SOUND_BYTES);
	CHECK(sender.Send(full, host, buffer) != 0 && sender.Send(full, host, buffer) == MAX_DATAGRAM);
	// Nobody takes: the oldest go.
	SoundReceiver receiver(0);
	for (int i = 0; i < 100; i++) {
		const size_t size = sender.Send(full, host, buffer);
		Opened       opened;
		CHECK(app.Open(std::span<uint8_t>(buffer).first(size), opened));
		receiver.Receive(0, opened);
	}
	SoundPiece got;
	CHECK(receiver.Waiting() == SoundReceiver::PIECES && receiver.Take(0, got) && got.number == 71 && got.missing == 69);
	{ // When each came; one that was made up for came with the one after it.
		SoundSender   from;
		SoundReceiver at(1000);
		for (uint64_t i = 1; i <= 3; i++) {
			const size_t size = from.Send(full, host, buffer);
			Opened       opened;
			CHECK(app.Open(std::span<uint8_t>(buffer).first(size), opened));
			if (i != 2) {
				at.Receive(i * 100, opened);
			}
		}
		CHECK(at.Take(350, got) && got.at_us == 100 && at.Take(350, got) && got.number == 2 && got.at_us == 300 && at.Take(350, got) && got.at_us == 300);
	}
	{ // More than two channels: each piece says it, also the one before it; and from one kind to the other nothing is mended wrong.
		SoundSender                                      from;
		SoundReceiver                                    at(0);
		Opened                                           opened;
		const std::vector<uint8_t>                       plain(480, 1), six(size_t {SURROUND_FRAMES} * 6 * 2, 6), eight(size_t {SURROUND_FRAMES} * 8 * 2, 8);
		const auto                                       sends = [&](const std::vector<uint8_t>& piece, uint8_t surround, bool arrives) {
			CHECK(app.Open(std::span<uint8_t>(buffer).first(from.Send(piece, host, buffer, surround)), opened));
			CHECK(opened.header.kind == (surround != 0 ? 2 : 1)); // one of 0.1 throws 2 away
			if (arrives) {
				at.Receive(0, opened);
			}
		};
		sends(plain, 0, true);
		sends(eight, 8, true);
		sends(eight, 8, false); // mended
		sends(eight, 8, true);
		sends(six, 6, false); // there is no datagram that has it with it
		sends(plain, 0, true);
		sends(plain, 0, true);
		std::string said;
		for (SoundPiece piece; at.Take(0, piece);) {
			said += std::string(piece.missing, '-') + static_cast<char>('0' + piece.surround);
			CHECK(piece.bytes.size() == (piece.surround == 8 ? 640u : 480u) && piece.bytes[0] == (piece.surround == 0 ? 1 : piece.surround));
		}
		CHECK(said == "0888-00" && at.Counts().mended == 1 && at.Counts().refused == 0);
		// As much sound is kept as with two channels.
		for (int i = 0; i < 200; i++) {
			sends(eight, 8, true);
		}
		CHECK(at.Waiting() == SoundReceiver::SURROUND_PIECES && at.Take(0, got) && got.missing == 200 - SoundReceiver::SURROUND_PIECES);
		const auto refused = [&](uint8_t surround, size_t size, size_t before) {
			SoundReceiver one(0);
			ByteWriter    w(DatagramEnd::BodyOf(buffer));
			w.U32(5);
			w.U16(static_cast<uint16_t>(size));
			w.U16(static_cast<uint16_t>(before));
			w.U8(surround);
			w.Bytes(std::vector<uint8_t>(size + before));
			CHECK(app.Open(std::span<uint8_t>(buffer).first(host.Seal(Channel::Sound, 2, buffer, w.Written())), opened));
			one.Receive(0, opened);
			return one.Counts().refused == 1 && !one.Take(0, got);
		};
		CHECK(!refused(8, 640, 640) && !refused(6, 480, 0) && refused(8, 630, 0) && refused(8, 640, 8) && refused(2, 640, 0) && refused(0, 640, 0) && refused(7, 560, 0) && refused(255, 510, 0));
	}

	// Another sender, a number that is wrong once, a receiver that comes late, a long gap: each begins anew with nothing missing.
	SoundReceiver other(0);
	SoundPiece    piece;
	const auto    arrives = [&](SoundReceiver& at, SoundSender& from) {
		Opened opened;
		CHECK(app.Open(std::span<uint8_t>(buffer).first(from.Send(full, host, buffer)), opened));
		at.Receive(0, opened);
	};
	const auto plays = [&](SoundSender& from, uint32_t count) { // so many, and nothing missing; the one before the first may come too
		uint32_t good = 0;
		for (uint32_t i = 0; i < count; i++) {
			arrives(other, from);
			while (other.Take(0, piece)) {
				good += piece.missing == 0 ? 1 : 0;
			}
		}
		return good == count || good == count + 1;
	};
	const auto numbered = [&](uint32_t number) {
		ByteWriter w(DatagramEnd::BodyOf(buffer));
		w.U32(number);
		w.U16(4);
		w.U16(0);
		w.U32(0);
		Opened opened;
		CHECK(app.Open(std::span<uint8_t>(buffer).first(host.Seal(Channel::Sound, 1, buffer, w.Written())), opened));
		other.Receive(0, opened);
	};
	SoundSender first, next;
	CHECK(plays(first, 1000) && plays(next, 900));
	for (const uint32_t far: {900 + SoundReceiver::MOST_MISSING + 5, 1u << 20u, UINT32_MAX - 1}) {
		numbered(far);
		CHECK(other.Take(0, piece) && piece.number == far && piece.missing == 0 && !other.Take(0, piece));
		CHECK(plays(next, 100));
	}
	numbered(UINT32_MAX); // no sender uses it
	CHECK(other.Counts().refused == 1 && !other.Take(0, piece) && plays(next, 100));
	for (uint32_t i = 0; i < SoundReceiver::MOST_MISSING; i++) {
		next.Send(full, host, buffer);
	}
	arrives(other, next); // the piece before it is in it
	CHECK(other.Take(0, piece) && piece.missing == SoundReceiver::MOST_MISSING - 1 && other.Take(0, piece) && piece.missing == 0);
	for (uint32_t i = 0; i < SoundReceiver::MOST_MISSING * 5; i++) {
		next.Send(full, host, buffer);
	}
	arrives(other, next);
	CHECK(other.Take(0, piece) && piece.missing == 0 && other.Take(0, piece) && piece.missing == 0);
}

void States() {
	PassThroughCipher cipher;
	DatagramEnd       host(SESSION, Side::Host, cipher);
	DatagramEnd       app(SESSION, Side::App, cipher);
	StateReceiver     pads(Channel::Input, 1);
	Buffer            a, b, c, d;
	const std::array<uint8_t, 3> state {1, 2, 3};
	std::span<const uint8_t>     got;
	Opened                       opened;
	CHECK(pads.Age(5) == NEVER);
	const auto send = [&](uint8_t kind, std::span<const uint8_t> what, Buffer& buffer) { return SendState(Channel::Input, kind, what, app, buffer); };
	const size_t size = send(1, state, a);
	CHECK(size == HEADER_BYTES + 3 + TAG_BYTES);
	CHECK(send(1, state, b) == size && send(1, state, c) == size && send(2, state, d) == size);
	const auto arrive = [&](Buffer& buffer) {
		CHECK(host.Open(std::span<uint8_t>(buffer).first(size), opened));
		return pads.Receive(1000, opened, got);
	};
	CHECK(arrive(a) && got.size() == 3 && got[2] == 3 && !pads.Receive(1200, opened, got));
	CHECK(arrive(c) && !arrive(b) && !arrive(d) && pads.Age(1500) == 500);
	CHECK(send(1, {}, a) == 0 && send(1, std::vector<uint8_t>(MAX_STATE_BYTES + 1), a) == 0);
	CHECK(send(1, std::vector<uint8_t>(MAX_STATE_BYTES), a) == MAX_DATAGRAM);
	// However many were sent before: a receiver that comes late takes the first one it gets.
	for (uint32_t i = 0; i < (1u << 20u) + 1; i++) {
		send(3, state, a);
	}
	StateReceiver late(Channel::Input, 3);
	CHECK(host.Open(std::span<uint8_t>(a).first(size), opened) && late.Receive(0, opened, got));
}

void Greetings() {
	std::array<uint8_t, 512> memory {};
	GreetingWriter           w(memory);
	const std::string        name = "a\ndevice";
	const std::array<uint16_t, 2> codecs {1, 7};
	w.Bytes(static_cast<Capability>(60000), std::array<uint8_t, 5> {}); // of a later build
	w.Text(Capability::Name, name);
	w.List(Capability::Codecs, codecs);
	w.Number(Capability::PictureWidth, 4800);
	w.Bytes(Capability::PictureHeight, std::array<uint8_t, 2> {0xf8, 0x07});
	w.Bytes(Capability::PictureRate, std::array<uint8_t, 9> {});
	const size_t size = w.Finish();
	ControlHead  head;
	CHECK(size != 0 && ReadControlHead(memory, head) && head.size == size && head.kind == static_cast<uint16_t>(ControlKind::Greeting));
	GreetingReader r;
	CHECK(r.Read(std::span<const uint8_t>(memory).first(size)));
	std::array<char, 5>     text {};
	std::array<uint16_t, 4> list {};
	CHECK(r.Text(Capability::Name, text) == 4 && std::string(text.data()) == "adev");
	CHECK(r.List(Capability::Codecs, list) == 2 && list[1] == 7 && r.List(Capability::Colours, list) == 0);
	CHECK(r.Number(Capability::PictureWidth, 0) == 4800 && r.Number(Capability::PictureHeight, 0) == 2040);
	CHECK(r.Number(Capability::PictureRate, 60000) == 60000 && r.Number(Capability::Eyes, 3) == 3 && !r.Has(Capability::Eyes));
	// Broken ones: cut, a size that reaches past the end, too big, something else.
	CHECK(!r.Read(std::span<const uint8_t>(memory).first(size - 1)) && !r.Has(Capability::Name));
	auto bad = memory;
	bad[10]  = 0xff;
	CHECK(!r.Read(std::span<const uint8_t>(bad).first(size)));
	bad    = memory;
	bad[4] = 200; // of a later build: its size is known all the same
	CHECK(ReadControlHead(bad, head) && head.kind == 200 && head.size == size && !r.Read(std::span<const uint8_t>(bad).first(size)));
	bad[7] = 0x40;
	CHECK(!ReadControlHead(bad, head));
	bad    = memory;
	bad[0] = 0;
	CHECK(!ReadControlHead(bad, head) && !ReadControlHead(std::span<const uint8_t>(memory).first(7), head));
	// Text from the other side that would change the line it stands in: broken bytes, controls of 8 bits too, marks of direction.
	const auto shown = [](const std::string& in, size_t room) {
		std::array<uint8_t, GREETING_BYTES> bytes {};
		std::array<char, 100>               out {};
		GreetingWriter                      writer(bytes);
		GreetingReader                      reader;
		writer.Text(Capability::Name, in);
		CHECK(reader.Read(std::span<const uint8_t>(bytes).first(writer.Finish())));
		const size_t length = reader.Text(Capability::Name, std::span<char>(out).first(room));
		CHECK(length < room && out[length] == 0);
		return std::string(out.data());
	};
	CHECK(shown("A\xc2\x9b" "31mB\x9b" "2J\xe2\x80\xae" "C\x1b[0m", 100) == "A31mB2JC[0m");
	CHECK(shown("Gr\xc3\xbc\xc3\x9f" "e \xe6\x97\xa5 \xf0\x9f\x8e\xae", 100) == "Gr\xc3\xbc\xc3\x9f" "e \xe6\x97\xa5 \xf0\x9f\x8e\xae");
	CHECK(shown("ab\xc3\xbc", 4) == "ab" && shown("ab\xc3\xbc", 5) == "ab\xc3\xbc"); // no half characters
	CHECK(shown("\xc0\x80" "a\xed\xa0\x80" "b\xe6\x97", 100) == "ab");                // written longer than it has to be, half of a pair, cut
	CHECK(shown("a\xc3" "b\xe6\x97" "c", 100) == "abc");                                    // broken off by another character
	GreetingWriter none(std::span<uint8_t>(memory).first(3));
	CHECK(none.Finish() == 0);
	GreetingWriter small(std::span<uint8_t>(memory).first(GREETING_BYTES - 1));
	small.Number(Capability::Pads, 4);
	CHECK(small.Finish() == 0);
	// Its size says nothing about the name, also around a full one. 12 bytes are the head and the entry's own.
	for (size_t length = 0; length < 2 * GREETING_BYTES; length++) {
		std::array<uint8_t, 4 * GREETING_BYTES> bytes;
		bytes.fill(0xee); // what was in the memory before does not go out
		std::array<char, 2 * GREETING_BYTES>    back {};
		const std::string                       long_name(length, 'n');
		GreetingWriter                          writer(bytes);
		GreetingReader                          reader;
		writer.Text(Capability::Name, long_name);
		const size_t whole = writer.Finish();
		CHECK(whole % GREETING_BYTES == 0 && whole >= 12 + length && whole < 12 + length + 4 + GREETING_BYTES);
		CHECK(reader.Read(std::span<const uint8_t>(bytes).first(whole)) && reader.Text(Capability::Name, back) == length && long_name == back.data());
		CHECK(std::all_of(bytes.begin() + static_cast<std::ptrdiff_t>(std::min(12 + length + 4, whole)), bytes.begin() + static_cast<std::ptrdiff_t>(whole),
		                  [](uint8_t b) { return b == 0; }));
	}
}

// Random bytes, and real datagrams with some bytes changed, to every receiver. What counts is that nothing breaks (sanitizers)
// and that memory and work stay bounded.
void Rubbish() {
	Joined         j;
	Dice           dice(99);
	SoundReceiver  sound(1000);
	SoundSender    sounds;
	StateReceiver  state(Channel::Input, 1);
	RateControl    rate({});
	GreetingReader greeting;
	Buffer         buffer {};
	uint64_t       now = 1000, taken = 0, sent = 0;

	const std::array<uint8_t, 700> noise {};
	const auto     to_app = [&](std::span<uint8_t> datagram) {
		Opened opened;
		if (j.app_end.Open(datagram, opened)) {
			j.receiver.Receive(now, opened);
			sound.Receive(now, opened);
		}
	};
	const auto to_host = [&](std::span<uint8_t> datagram) {
		Opened                   opened;
		std::span<const uint8_t> got;
		if (j.host_end.Open(datagram, opened)) {
			j.sender.Receive(now, opened);
			(void)state.Receive(now, opened, got);
		}
	};
	const auto spoil = [&](size_t size) {
		// Behind the header, so that it gets past the door. In the first half only a few and never the picture's number, so that
		// pictures get through too: a number that is wrong and near is believed (that is what the cipher's tag is for).
		const bool     mild  = now < 1500000;
		const uint32_t first = mild ? 4 : 0;
		const auto     range = static_cast<uint32_t>(std::min<size_t>(size - HEADER_BYTES - TAG_BYTES, 48));
		for (uint32_t n = !mild || dice.Happens(0.02) ? dice.Below(4) : 0; n > 0 && range > first; n--) {
			buffer[HEADER_BYTES + first + dice.Below(range - first)] = static_cast<uint8_t>(dice.Next());
		}
	};
	CHECK(j.sender.Reserve(1024, MAX_FACTS_BYTES) && j.receiver.Reserve(1024, MAX_FACTS_BYTES));
	const uint64_t before = g_allocations;
	for (int round = 0; round < 3000; round++) {
		now += 1000;
		if (round % 16 == 0) {
			std::array<PacketPlace, 100> places;
			std::array<uint8_t, 4000>    bytes {};
			for (auto& p: places) {
				p = {dice.Below(2000), 1 + dice.Below(1392)};
			}
			CHECK(Begins(j.sender, {std::span<const uint8_t>(bytes).first(dice.Below(4000)), bytes, places, dice.Below(100)}, now, 16667));
			rate.Sent(now, j.sender.Number(), 50000, 0);
		}
		while (const size_t size = j.sender.Next(now, j.host_end, buffer)) {
			spoil(size);
			sent++;
			to_app(std::span<uint8_t>(buffer).first(size));
		}
		for (size_t n = 0; const size_t size = j.receiver.Next(now, j.app_end, buffer); n++) {
			CHECK(n < 100);
			spoil(size);
			to_host(std::span<uint8_t>(buffer).first(size));
			if (n >= 100) {
				break;
			}
		}
		{
			const size_t size = sounds.Send(std::span<const uint8_t>(noise).first(1 + dice.Below(700)), j.host_end, buffer);
			CHECK(size != 0);
			spoil(size);
			to_app(std::span<uint8_t>(buffer).first(size));
			SoundPiece piece;
			for (int n = 0; sound.Take(now, piece); n++) {
				CHECK(n < 40);
			}
		}
		for (int i = 0; i < 20; i++) { // nothing but dice, with a header that is let in
			const size_t size = HEADER_BYTES + TAG_BYTES + dice.Below(static_cast<uint32_t>(i % 2 == 0 ? 60 : MAX_BODY));
			for (size_t at = 0; at < size; at++) {
				buffer[at] = static_cast<uint8_t>(dice.Next());
			}
			(void)greeting.Read(std::span<const uint8_t>(buffer).first(size));
			const bool from_app = i % 4 >= 2;
			const auto kind     = static_cast<uint8_t>(from_app ? 16 + dice.Below(2) : 1 + dice.Below(3));
			auto&      end      = from_app ? j.app_end : j.host_end;
			const auto channel  = static_cast<Channel>(1 + dice.Below(5));
			const auto whole    = std::span<uint8_t>(buffer).first(end.Seal(channel, kind, buffer, size - HEADER_BYTES - TAG_BYTES));
			from_app ? to_host(whole) : to_app(whole);
		}
		PictureReport report;
		while (j.sender.TakeReport(report)) {
			rate.Reported(now, report);
			CHECK(rate.Bytes() >= 60000 && rate.Bytes() <= 1220000);
		}
		if (const auto* got = j.receiver.TakeAtDeadline(now, now + 1000); got != nullptr) {
			taken++;
			uint32_t missing = 0;
			for (uint32_t i = 0; i < got->packets; i++) {
				missing += got->Packet(i).empty() ? 1 : 0;
			}
			CHECK(missing == got->missing && got->Packet(got->packets).empty());
		}
	}
	CHECK(g_allocations == before);
	CHECK(sent > 10000 && j.receiver.Counts().refused > 5000 && taken > 20);
	std::printf("  rubbish: %llu pieces refused, %llu pictures still taken\n", static_cast<unsigned long long>(j.receiver.Counts().refused),
	            static_cast<unsigned long long>(taken));
}

// ---------------------------------------------------------------- what is said in messages

template <size_t N>
void SetText(std::array<char, N>& to, const std::string& text) {
	to = {};
	std::copy_n(text.begin(), std::min(text.size(), N - 1), to.begin());
}

Pose SomePose(float x) {
	return {.orientation = {0.5f, -0.5f, 0.5f, 0.5f}, .position = {x, 1.25f, -0.5f}};
}

// A message arrives as it was written; one that was cut, made longer or has something new in it is refused or read as far as it is known;
// and whatever bytes are changed, what is read is something that could have been written. `size_at`: where the size of the entries stands.
template <typename T, typename Write, typename Read>
void Message(const char* name, const T& good, size_t size_at, Write write, Read read) {
	std::vector<uint8_t> bytes(70000), again(70000);
	const size_t         size = write(good, std::span<uint8_t>(bytes));
	T                    back {};
	bytes.resize(size);
	const auto in = [&](const std::vector<uint8_t>& from, size_t count) { return std::span<const uint8_t>(from).first(count); };
	CHECK(size != 0 && read(in(bytes, size), back) && back == good);
	CHECK(write(good, std::span<uint8_t>(again).first(size - 1)) == 0 && write(good, std::span<uint8_t>(again).first(size)) == size);
	uint32_t wrong = 0, taken = 0, tried = 0;
	for (size_t cut = 0; cut < size; cut += size > 2000 && cut > 300 ? 97 : 1) {
		wrong += read(in(bytes, cut), back) || !(back == T {}) ? 1 : 0;
	}
	auto longer = bytes;
	longer.push_back(0);
	wrong += read(in(longer, longer.size()), back) ? 1 : 0;

	// Two entries that this build does not know, one with a number as this build could have it, before all others.
	auto                 newer = bytes;
	const std::vector<uint8_t> unknown {50, 0, 3, 0, 1, 2, 3, 0x60, 0xea, 0, 0};
	newer.insert(newer.begin() + static_cast<ptrdiff_t>(size_at) + 2, unknown.begin(), unknown.end());
	const size_t entries  = newer[size_at] + newer[size_at + 1] * 256u + unknown.size();
	newer[size_at]        = static_cast<uint8_t>(entries);
	newer[size_at + 1]    = static_cast<uint8_t>(entries >> 8u);
	CHECK(read(in(newer, newer.size()), back) && back == good);

	Dice dice(size);
	for (size_t at = 0; at < std::min<size_t>(size, 1000); at++) {
		for (uint32_t i = 0; i < 40; i++) {
			auto bad = bytes;
			bad[at] ^= static_cast<uint8_t>(i < 8 ? 1u << i : 1 + dice.Below(255));
			for (uint32_t more = i >= 24 ? dice.Below(4) : 0; more > 0; more--) {
				bad[dice.Below(static_cast<uint32_t>(size))] = static_cast<uint8_t>(dice.Next());
			}
			tried++;
			if (read(in(bad, size), back)) {
				taken++;
				T            same {};
				const size_t written = write(back, std::span<uint8_t>(again));
				wrong += written == 0 || !read(in(again, written), same) || !(same == back) ? 1 : 0;
			} else {
				wrong += !(back == T {}) ? 1 : 0;
			}
		}
	}
	for (int i = 0; i < 20000; i++) { // nothing but dice behind a size that is right
		std::vector<uint8_t> rubbish(bytes.begin(), bytes.begin() + static_cast<ptrdiff_t>(size_at) + 2);
		rubbish.resize(rubbish.size() + dice.Below(60));
		for (size_t at = size_at + 2; at < rubbish.size(); at++) {
			rubbish[at] = static_cast<uint8_t>(dice.Below(dice.Happens(0.5) ? 12 : 256));
		}
		rubbish[size_at]     = static_cast<uint8_t>(rubbish.size() - size_at - 2);
		rubbish[size_at + 1] = 0;
		if (read(in(rubbish, rubbish.size()), back)) {
			wrong += write(back, std::span<uint8_t>(again)) == 0 ? 1 : 0;
		}
	}
	CHECK(wrong == 0);
	std::printf("  %-16s %4zu bytes; %u of %u altered ones could still be something, all others refused\n", name, size, taken, tried);
}

// What the two ends settle on.
void Agreements() {
	Buffer    buffer {};
	Agreement flat {.session = SESSION, .width = 1280, .height = 800, .picture_bytes = 126000, .picture_pieces = 400};
	Agreement eyes {.session = 1, .colour = Colour::Hdr10, .width = 4800, .height = 2040, .eyes = true, .rate = 59940, .picture_bytes = 1220000,
	                .picture_pieces = MAX_FACTS_PIECES + MAX_PACKETS, .sound = SoundFormat {.frames = 144}, .title_hdr = false, .title_light = LightOfNits(981.1460f, 637.3190f, 0.1249f)};
	Message("agreement, flat", flat, 6, WriteAgreement, ReadAgreement);
	Message("agreement, eyes", eyes, 6, WriteAgreement, ReadAgreement);
	const auto not_agreed = [&](auto change) {
		auto bad = eyes;
		change(bad);
		CHECK(WriteAgreement(bad, buffer) == 0);
	};
	not_agreed([](Agreement& a) { a.session = 0; });
	not_agreed([](Agreement& a) { a.codec = Codec {}; });
	not_agreed([](Agreement& a) { a.width = 0; });
	not_agreed([](Agreement& a) { a.height = MAX_PICTURE_SIZE + 1; });
	not_agreed([](Agreement& a) { a.rate = 60; }); // meant in pictures a second
	not_agreed([](Agreement& a) { a.picture_pieces = 0; });
	not_agreed([](Agreement& a) { a.picture_pieces++; });
	not_agreed([](Agreement& a) { a.sound->frames = 178; }); // stereo, more than a piece holds
	not_agreed([](Agreement& a) { a.sound->frames = 0; });
	not_agreed([](Agreement& a) { a.sound->rate = 100; });
	not_agreed([](Agreement& a) { a.sound->channels = 0; });

	const AddressBytes ipv4 {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 192, 0, 2, 7};
	const AddressBytes ipv6 {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7};
	MediaWay      app {.session = SESSION, .port = 50000, .count = 1, .addresses = {ipv4}};
	MediaWay      host {.session = SESSION, .port = 1, .count = MediaWay::MAX_ADDRESSES};
	host.addresses.fill(ipv6);
	Message("media way, app", app, 6, WriteMediaWay, ReadMediaWay);
	Message("media way, host", host, 6, WriteMediaWay, ReadMediaWay);
	const auto no_way = [&](auto change) {
		auto bad = host;
		change(bad);
		CHECK(WriteMediaWay(bad, buffer) == 0);
	};
	no_way([](MediaWay& w) { w.session = 0; });
	no_way([](MediaWay& w) { w.port = 0; });
	no_way([](MediaWay& w) { w.count = 0; });
	no_way([](MediaWay& w) { w.count++; });
	no_way([](MediaWay& w) { w.addresses[7] = {}; });              // nowhere
	no_way([](MediaWay& w) { w.addresses[7] = {0xff, 0x02, 1}; }); // a whole group, and in IPv4: a group, everyone, nowhere
	for (const uint8_t first: {uint8_t {224}, uint8_t {255}, uint8_t {0}}) {
		no_way([&](MediaWay& w) {
			w.addresses[7]     = ipv4;
			w.addresses[7][12] = first;
		});
	}
}

// Entries that came with a later build, against one that does not have them. `now` has them all, `before` is the same without them.
template <typename T, typename Write, typename Read>
void OldAndNew(const char* name, const T& now, const T& before, size_t size_at, const std::vector<uint16_t>& added, Write write, Read read) {
	const auto written = [&](const T& what) {
		std::vector<uint8_t> bytes(2000);
		bytes.resize(write(what, std::span<uint8_t>(bytes)));
		return bytes;
	};
	const auto reads = [&](const std::vector<uint8_t>& bytes, const T& as) {
		T back {};
		return read(std::span<const uint8_t>(bytes), back) && back == as;
	};
	// Each entry with its head, one after the other.
	const auto entries = [&](const std::vector<uint8_t>& bytes) {
		std::vector<std::vector<uint8_t>> all;
		for (size_t at = size_at + 2; at + 4 <= bytes.size();) {
			const size_t size = 4 + bytes[at + 2] + bytes[at + 3] * size_t {256};
			all.emplace_back(bytes.begin() + static_cast<ptrdiff_t>(at), bytes.begin() + static_cast<ptrdiff_t>(at + size));
			at += size;
		}
		return all;
	};
	const auto newer = written(now);
	const auto older = written(before);
	const auto put   = [&](const std::vector<std::vector<uint8_t>>& all) {
		std::vector<uint8_t> bytes(newer.begin(), newer.begin() + static_cast<ptrdiff_t>(size_at) + 2);
		for (const auto& e: all) {
			bytes.insert(bytes.end(), e.begin(), e.end());
		}
		const size_t size   = bytes.size() - size_at - 2;
		bytes[size_at]      = static_cast<uint8_t>(size);
		bytes[size_at + 1]  = static_cast<uint8_t>(size >> 8u);
		return bytes;
	};
	const auto is_added = [&](const std::vector<uint8_t>& e) { return std::ranges::find(added, e[0] + e[1] * 256) != added.end(); };
	auto       all      = entries(newer);
	CHECK(static_cast<size_t>(std::ranges::count_if(all, is_added)) == added.size() && put(all) == newer);
	// What the older end sends says nothing of them, and what the newer one sends has all the old ones as they were: the rest is skipped there by its size.
	CHECK(std::ranges::none_of(entries(older), is_added) && reads(older, before));
	auto without = all;
	std::erase_if(without, is_added);
	CHECK(put(without) == older);
	uint32_t wrong = 0;
	for (size_t i = 0; i < all.size(); i++) {
		if (!is_added(all[i])) {
			continue;
		}
		for (const int off: {-1, 1, -static_cast<int>(all[i].size() - 4)}) { // a byte less, one more, none at all
			auto  bad = all;
			auto& e   = bad[i];
			e.resize(e.size() + static_cast<size_t>(off));
			e[2] = static_cast<uint8_t>(e.size() - 4);
			T back {};
			wrong += read(std::span<const uint8_t>(put(bad)), back) || !(back == T {}) ? 1 : 0;
		}
	}
	CHECK(wrong == 0);
	std::printf("  %s: old and new, %zu entries came later\n", name, added.size());
}

void Messages() {
	constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
	constexpr float ENDLESS      = std::numeric_limits<float>::infinity();
	Buffer          buffer {};

	Agreements();

	PadDescription pad {.pad = 3, .maker = 0x054c, .product = 0x0ce6, .type = 6, .can = PAD_TOUCHPAD | PAD_GYRO | PAD_TRIGGER_EFFECTS | PAD_HAPTICS | PAD_LIGHT_BAR | PAD_BATTERY};
	SetText(pad.name, "Gr\xc3\xbcner Controller");
	SetText(pad.profile, "/interaction_profiles/oculus/touch_controller");
	pad.can |= PAD_WAVEFORM | PAD_SPEAKER | PAD_HEADPHONES | PAD_PLAYER_LIGHTS | PAD_MUTE_LIGHT | PAD_MICROPHONE;
	pad.way = PadWay::SteamInput;
	Message("pad description", pad, 6, WritePadDescription, ReadPadDescription);
	{ // A headset's controllers.
		PadDescription hands {.pad = 4, .can = PAD_HAPTICS, .way = PadWay::Direct, .hand_buttons = {1u << 9u, 1u << 10u | 1u}, .hand_feels = {PART_TRIGGER | PART_TRACKPAD, PART_A},
		                      .hand_grips = {GripKind::TwoStages, static_cast<GripKind>(200)}}; // (one of a later build is handed on)
		Message("pad description, hands", hands, 6, WritePadDescription, ReadPadDescription);
		auto older = hands;
		older.hand_buttons = older.hand_feels = {};
		older.hand_grips                      = {};
		OldAndNew("pad description", hands, older, 6, {8, 9, 10}, WritePadDescription, ReadPadDescription);
	}
	auto shown = pad;
	SetText(shown.name, "a\nb\xe2\x80\xae");
	const size_t shown_size = WritePadDescription(shown, buffer);
	CHECK(ReadPadDescription(std::span<const uint8_t>(buffer).first(shown_size), shown) && std::string(shown.name.data()) == "ab");
	pad.pad = MAX_PADS;
	CHECK(WritePadDescription(pad, buffer) == 0 && WritePadGone(MAX_PADS, buffer) == 0);

	struct Gone {
		uint8_t pad = MAX_PADS;
		bool    operator==(const Gone&) const = default;
	};
	Message("pad gone", Gone {5}, 6, [](const Gone& g, std::span<uint8_t> out) { return WritePadGone(g.pad, out); },
	        [](std::span<const uint8_t> in, Gone& g) {
		        const bool ok = ReadPadGone(in, g.pad);
		        g             = ok ? g : Gone {};
		        return ok;
	        });
	Close close {.reason = CloseReason::NoRoom};
	SetText(close.text, "No memory for 4K beside this title");
	Message("close", close, 6, WriteClose, ReadClose);
	for (uint16_t reason = 0; reason <= static_cast<uint16_t>(CloseReason::Busy); reason++) {
		const size_t size = WriteClose({.reason = static_cast<CloseReason>(reason)}, buffer);
		CHECK(ReadClose(std::span<const uint8_t>(buffer).first(size), close) && static_cast<uint16_t>(close.reason) == reason);
	}
	{ // A reason of a later build.
		const size_t size = WriteClose({.reason = static_cast<CloseReason>(77)}, buffer);
		CHECK(ReadClose(std::span<const uint8_t>(buffer).first(size), close) && close.reason == CloseReason::Other && close.text[0] == 0);
	}
	struct Number {
		uint64_t number = 0;
		bool     operator==(const Number&) const = default;
	};
	for (const auto kind: {ControlKind::Ping, ControlKind::Pong}) {
		Message(kind == ControlKind::Ping ? "ping" : "pong", Number {0x123456789abcdef0ull}, 6,
		        [kind](const Number& n, std::span<uint8_t> out) { return WritePing(kind, n.number, out); },
		        [kind](std::span<const uint8_t> in, Number& n) {
			        const bool ok = ReadPing(in, kind, n.number);
			        n             = ok ? n : Number {};
			        return ok;
		        });
	}
	{ // With the clock of the one who answers, and one without it as an older build sends it.
		struct Answer {
			uint64_t                number = 0;
			std::optional<uint64_t> clock  = {};
			bool                    operator==(const Answer&) const = default;
		};
		const auto read = [](std::span<const uint8_t> in, Answer& a) { return ReadPing(in, ControlKind::Pong, a.number, &a.clock); };
		Message("pong with a clock", Answer {77, 0xfedcba9876543210ull}, 6,
		        [](const Answer& a, std::span<uint8_t> out) { return WritePing(ControlKind::Pong, a.number, out, a.clock); }, read);
		Answer back;
		CHECK(read(std::span<const uint8_t>(buffer).first(WritePing(ControlKind::Pong, 5, buffer)), back) && back == Answer {5});
	}
	{
		struct Covers {
			bool is                               = false;
			bool operator==(const Covers&) const = default;
		};
		for (const bool is: {true, false}) {
			Message("covered", Covers {is}, 6, [](const Covers& c, std::span<uint8_t> out) { return WriteCovered(c.is, out); }, [](std::span<const uint8_t> in, Covers& c) { return ReadCovered(in, c.is); });
		}
	}
	const size_t recentre = WriteRecentre(buffer);
	uint64_t     number   = 0;
	CHECK(recentre == CONTROL_HEAD_BYTES && ReadRecentre(std::span<const uint8_t>(buffer).first(recentre)) &&
	      !ReadPing(std::span<const uint8_t>(buffer).first(recentre), ControlKind::Ping, number));

	// The picture's facts: both eyes with tables, flat, and nothing to show.
	std::vector<uint16_t> tables((2400 + 2040) * 2);
	for (size_t i = 0; i < tables.size(); i++) {
		tables[i] = static_cast<uint16_t>(i * 7);
	}
	const PictureFacts eyes {.frame = 77, .coded_width = 4800, .coded_height = 2048, .eye_width = 2400, .eye_height = 2040, .headset_state = 123456, .head = SomePose(2),
	                         .lenses = Lenses {1.2f, 0.9f, 1.1f, 1.1f, 0.032f}, .columns = 2400, .rows = 2040, .code_us = 1500};
	const auto         write_facts = [&](const PictureFacts& f, std::span<uint8_t> out) {
		return WritePictureFacts(f, std::span<const uint16_t>(tables).first(std::min(f.Tables(), tables.size())), out);
	};
	std::span<const uint8_t> places;
	const auto               read_facts = [&](std::span<const uint8_t> in, PictureFacts& f) { return ReadPictureFacts(in, f, places); };
	Message("facts, two eyes", eyes, 0, write_facts, read_facts);
	auto fine = eyes; // with ten bits a colour
	fine.bits = 10;
	Message("facts, ten bits", fine, 0, write_facts, read_facts);
	auto due   = eyes; // and when it is due: any number is a time, 0 too
	due.due_us = 0;
	Message("facts, due", due, 0, write_facts, read_facts);
	Message("facts, flat", PictureFacts {.frame = 1, .coded_width = 1280, .coded_height = 800, .flat_width = 1280, .flat_height = 800}, 0, write_facts, read_facts);
	Message("facts, black", PictureFacts {.frame = 1}, 0, write_facts, read_facts);
	{
		std::vector<uint8_t> out(MAX_FACTS_BYTES);
		PictureFacts         back;
		const size_t         size = write_facts(eyes, out);
		CHECK(size > tables.size() * 2 && read_facts(std::span<const uint8_t>(out).first(size), back) && places.size() == tables.size() * 2);
		CHECK(TablePlace(places, 1) == 7 && TablePlace(places, tables.size() - 1) == tables.back() && TablePlace(places, tables.size()) == 0);
		const auto refused = [&](auto change) {
			auto bad = eyes;
			change(bad);
			CHECK(write_facts(bad, out) == 0);
		};
		refused([](PictureFacts& f) { f.eye_width = 2401; });                              // two of them are wider than what was coded
		refused([](PictureFacts& f) { f.flat_width = f.flat_height = 100; });              // both ways at once
		refused([](PictureFacts& f) { f.coded_width = MAX_PICTURE_SIZE + 1; });
		refused([](PictureFacts& f) { f.rows = 0; });
		refused([](PictureFacts& f) { f.columns = MAX_TABLE + 1; });
		refused([](PictureFacts& f) { f.codec = Codec {}; });
		refused([](PictureFacts& f) { f.bits = 7; });
		refused([](PictureFacts& f) { f.bits = MOST_BITS + 1; });
		refused([](PictureFacts& f) { f.head->orientation = {}; });                        // turned nowhere
		refused([](PictureFacts& f) { f.head->position[1] = NOT_A_NUMBER; });
		refused([](PictureFacts& f) { f.lenses->top = ENDLESS; });
		CHECK(WritePictureFacts(eyes, std::span<const uint16_t>(tables).first(100), out) == 0);

		// The usual bits are not said, so such a picture has the bytes that it always had; others are one entry more, which one who does not know it skips.
		const size_t longer = write_facts(fine, out);
		CHECK(longer == size + 4 + 1 && read_facts(std::span<const uint8_t>(out).first(longer), back) && back.bits == 10);
		CHECK(write_facts(eyes, out) == size && read_facts(std::span<const uint8_t>(out).first(size), back) && back.bits == USUAL_BITS && !back.due_us);
		// The same with the time that it is due. Without one these are the bytes of version 0.1, which did not know it.
		due.due_us = UINT32_MAX;
		const size_t with_due = write_facts(due, out);
		CHECK(with_due == size + 4 + 4 && read_facts(std::span<const uint8_t>(out).first(with_due), back) && back.due_us == UINT32_MAX);
		const PictureFacts flat {.frame = 0x1122, .colour = Colour::Hdr10, .coded_width = 1280, .coded_height = 736, .flat_width = 1280, .flat_height = 720, .code_us = 1500};
		const std::vector<uint8_t> as_before {0x34, 0x00, 0x01, 0x00, 0x08, 0x00, 0x22, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x04, 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x08, 0x00, 0x00, 0x05, 0x00, 0x00, 0xe0, 0x02, 0x00, 0x00, 0x04, 0x00, 0x08, 0x00, 0x00, 0x05, 0x00, 0x00, 0xd0, 0x02, 0x00, 0x00, 0x0a, 0x00, 0x04, 0x00, 0xdc, 0x05, 0x00, 0x00};
		CHECK(write_facts(flat, out) == as_before.size() && std::equal(as_before.begin(), as_before.end(), out.begin()));
		CHECK(read_facts(as_before, back) && back == flat);

		// Packets that were cut.
		const std::array<uint16_t, 3> pieces {1, 2, 700};
		const auto                    with = [&](std::span<const uint16_t> joined) {
			return WritePictureFacts(eyes, std::span<const uint16_t>(tables).first(eyes.Tables()), out, joined);
		};
		std::span<const uint8_t> joined;
		const size_t             more = with(pieces);
		const auto               read = std::span<const uint8_t>(out).first(more);
		CHECK(more == size + 4 + 6 && ReadPictureFacts(read, back, places, &joined) && back == eyes && joined.size() == 6 && TablePlace(joined, 2) == 700);
		CHECK(places.size() == tables.size() * 2 && read_facts(read, back)); // one who does not ask for them
		out[more - tables.size() * 2 - 2] = 2;                               // the last one is now the same as the one before
		out[more - tables.size() * 2 - 1] = 0;
		CHECK(!ReadPictureFacts(read, back, places, &joined) && joined.empty() && back == PictureFacts {});
		CHECK(with(std::array<uint16_t, 1> {0}) == 0 && with(std::array<uint16_t, 2> {3, 3}) == 0 && with(std::array<uint16_t, 1> {MAX_PACKETS}) == 0);
		std::vector<uint16_t> many(MAX_JOINED + 1);
		for (size_t i = 0; i < many.size(); i++) {
			many[i] = static_cast<uint16_t>(i + 1);
		}
		CHECK(with(many) == 0 && with(std::span<const uint16_t>(many).first(MAX_JOINED)) != 0);
	}

	// A pad.
	PadState state;
	state.Set(PadButton::South, true);
	state.Set(PadButton::Misc6, true);
	state.Set(PadButton::Misc6, false);
	state.SetTouch(1, true, 40000, 65535);
	state.sticks   = {-32768, 32767, 1, -1};
	state.triggers = {32767, 5};
	state.grips    = {7, 0};
	state.motion   = PadState::Motion {.at_us = 99, .gyro = {0.1f, -2, 3}, .acceleration = {0, 9.81f, 0}};
	state.battery  = PadState::Battery {.percent = 100, .charging = true};
	Message("pad state", state, 0, [](const PadState& s, std::span<uint8_t> out) { return WritePadState(s, out); }, [](std::span<const uint8_t> in, PadState& s) { return ReadPadState(in, s); });
	{ // A headset's controllers.
		auto hands          = state;
		hands.felt          = {PART_TRIGGER | PART_VIEW, 0x80000001u};
		hands.nearness      = std::array<uint8_t, 4> {0, 1, 200, 255};
		hands.second_stages = {32767, 1};
		const auto write    = [](const PadState& s, std::span<uint8_t> out) { return WritePadState(s, out); };
		const auto read     = [](std::span<const uint8_t> in, PadState& s) { return ReadPadState(in, s); };
		Message("pad state, hands", hands, 0, write, read);
		OldAndNew("pad state", hands, state, 0, {10, 11, 12}, write, read);
		// A resting finger is nothing that the player did; pressing the grip on is.
		auto rests     = state;
		rests.felt     = hands.felt;
		rests.nearness = hands.nearness;
		CHECK(!IsMoved(state, rests) && IsMoved(rests, hands));
		// Pressed further than there is: not written, and thrown away where it comes all the same. They are the last of the message.
		const size_t size = WritePadState(hands, buffer);
		PadState     back;
		CHECK(size != 0 && ReadPadState(std::span<const uint8_t>(buffer).first(size), back) && back.second_stages[0] == 32767);
		for (uint8_t& byte: std::span<uint8_t>(buffer).subspan(size - 4, 2)) { // 32767 becomes 32768
			byte = static_cast<uint8_t>(byte + 1);
		}
		CHECK(!ReadPadState(std::span<const uint8_t>(buffer).first(size), back) && back == PadState {});
		hands.second_stages[0] = 32768;
		CHECK(WritePadState(hands, buffer) == 0);
	}
	Message("pad state, least", PadState {}, 0, [](const PadState& s, std::span<uint8_t> out) { return WritePadState(s, out); }, [](std::span<const uint8_t> in, PadState& s) { return ReadPadState(in, s); });
	{
		auto bad        = state;
		bad.triggers[1] = 32768;
		CHECK(WritePadState(bad, buffer) == 0);
		bad                  = state;
		bad.motion->gyro[2]  = NOT_A_NUMBER;
		CHECK(WritePadState(bad, buffer) == 0);
		bad                           = state;
		bad.motion->acceleration[0]   = -ENDLESS;
		CHECK(WritePadState(bad, buffer) == 0);
		bad                  = state;
		bad.battery->percent = 101;
		CHECK(WritePadState(bad, buffer) == 0);
	}
	PadEffects effects {.low_motor = 65535, .high_motor = 1, .haptics = {{{0.5f, 160}, {1, 0}}}, .light = std::array<uint8_t, 3> {1, 2, 255},
	                    .player_lights = uint8_t {0b10101}, .mute_light = MuteLight::Breathing};
	effects.triggers[1] = {.size = 11, .bytes = {0x21, 0xfc, 3}};
	Message("pad effects", effects, 0, WritePadEffects, ReadPadEffects);
	for (const PadEffects::Haptic haptic: {PadEffects::Haptic {1.1f, 0}, {-0.1f, 0}, {NOT_A_NUMBER, 0}, {0, ENDLESS}}) {
		auto bad       = effects;
		bad.haptics[0] = haptic;
		CHECK(WritePadEffects(bad, buffer) == 0);
	}
	{
		auto bad          = effects;
		bad.player_lights = uint8_t {MOST_PLAYER_LIGHTS + 1};
		CHECK(WritePadEffects(bad, buffer) == 0);
		// A way for the mute light to shine that a later build has: the rest counts.
		const size_t size = WritePadEffects(effects, buffer);
		PadEffects   back;
		buffer[size - 1]  = 77;
		CHECK(ReadPadEffects(std::span<const uint8_t>(buffer).first(size), back) && !back.mute_light && back.player_lights == effects.player_lights);
	}
	effects.triggers[0].size = MAX_TRIGGER_EFFECT + 1;
	CHECK(WritePadEffects(effects, buffer) == 0);

	HeadsetState headset {.number = 5, .worn = true, .head = SomePose(0), .seat_in_room = SomePose(-3), .gaze = std::array<float, 3> {0, 0, -1}, .lenses = Lenses {1, 1, 1, 1, 0.03f}};
	headset.hands[1] = SomePose(0.25f);
	Message("headset state", headset, 0, WriteHeadsetState, ReadHeadsetState);
	{
		auto points = headset;
		points.aims = {SomePose(0.5f), SomePose(1)};
		Message("headset state, aims", points, 0, WriteHeadsetState, ReadHeadsetState);
		OldAndNew("headset state", points, headset, 0, {9, 10}, WriteHeadsetState, ReadHeadsetState);
		auto are      = points;
		are.hands_are = {HandIs::Unseen, HandIs::Seen};
		Message("headset state, controllers", are, 0, WriteHeadsetState, ReadHeadsetState);
		OldAndNew("headset state", are, points, 0, {11}, WriteHeadsetState, ReadHeadsetState);
		{ // One that a later build has says more than the last of ours.
			const size_t size = WriteHeadsetState(are, buffer);
			HeadsetState back;
			buffer[size - 2]  = 77;
			CHECK(ReadHeadsetState(std::span<const uint8_t>(buffer).first(size), back) && back.hands_are == (std::array {HandIs::Seen, HandIs::Seen}) && back.head == are.head);
		}
		// One that is no direction, of the length 2: not written, and thrown away where it comes all the same.
		points.aims[1]    = Pose {};
		const size_t size = WriteHeadsetState(points, buffer);
		HeadsetState back;
		CHECK(size != 0 && ReadHeadsetState(std::span<const uint8_t>(buffer).first(size), back) && back.aims[1] == Pose {});
		int changed = 0;
		for (uint8_t& byte: std::span<uint8_t>(buffer).subspan(size - 28, 28)) { // the last of the message: seven numbers, and 1 is the only one that is not 0
			changed += byte != 0 ? 1 : 0;
			byte = byte == 0x3f ? 0x40 : 0; // 1 becomes 2
		}
		CHECK(changed == 2 && !ReadHeadsetState(std::span<const uint8_t>(buffer).first(size), back) && back == HeadsetState {});
		points.aims[0]->orientation = {0, 0, 0, 2};
		CHECK(WriteHeadsetState(points, buffer) == 0);
	}
	headset.gaze = std::array<float, 3> {0, 0, 0};
	CHECK(WriteHeadsetState(headset, buffer) == 0 && WriteHeadsetState({}, buffer) == 0);
	headset.gaze.reset();
	headset.hands[1]->position[0] = -ENDLESS;
	CHECK(WriteHeadsetState(headset, buffer) == 0);
}

// Pressed and released between two states that arrive, with most states lost in between: seen all the same, and as often as it was. Also what
// was pressed before the first one arrived.
// How the title is seen at the app, and how long a press takes to the title.
void Figures() {
	std::printf("figures\n");
	Buffer           buffer {};
	const AppFigures some {.period_us = 1000123, .shown = 58, .damaged = 2, .display = Times {4000, 9000}, .total = Times {17000, 31000}, .longest_gap_us = 33400, .lost = 1, .late = 2,
	                       .spare = 3, .sound_gaps = 4, .headset = AppFigures::Headset {.frames = 90, .pose = Times {41000, 52000}}};
	Message("figures", some, 6, WriteAppFigures, ReadAppFigures);
	Message("figures, least", AppFigures {.period_us = 1}, 6, WriteAppFigures, ReadAppFigures);
	for (void (*spoil)(AppFigures&): {+[](AppFigures& f) { f.period_us = 0; }, +[](AppFigures& f) { f.damaged = f.shown + 1; }, +[](AppFigures& f) { f.lost = UINT32_MAX; },
	                                  +[](AppFigures& f) { f.display->worst_us = f.display->middle_us - 1; }, +[](AppFigures& f) { f.headset->pose->worst_us = UINT32_MAX; }}) {
		AppFigures bad = some;
		spoil(bad);
		CHECK(WriteAppFigures(bad, buffer) == 0);
	}
	Message("network", NetworkFigures {.share = 43, .pictures = 47, .left_out = 13}, 6, WriteNetworkFigures, ReadNetworkFigures);
	Message("network, least", NetworkFigures {.share = 0}, 6, WriteNetworkFigures, ReadNetworkFigures);
	CHECK(WriteNetworkFigures({.share = 101}, buffer) == 0 && WriteNetworkFigures({.left_out = UINT32_MAX}, buffer) == 0);
	Message("place", uint8_t {2}, 6, WritePlace, ReadPlace);
	Message("TV picture", TvShows::BothEyes, 6, WriteTvPicture, ReadTvPicture);
	for (const uint16_t none: {uint16_t {0}, uint16_t {4}, uint16_t {UINT16_MAX}}) {
		TvShows back = TvShows::Black;
		CHECK(!ReadTvPicture(std::span<const uint8_t>(buffer).first(WriteTvPicture(static_cast<TvShows>(none), buffer)), back) && back == TvShows::NotSaid);
	}

	// A pad's state with the moment, and one without it, as an app says it that does not know of it.
	PadState state, read;
	uint32_t heard = 7;
	state.Set(PadButton::South, true);
	size_t size = WritePadState(state, buffer, 0xfffffff0u);
	CHECK(ReadPadState(std::span<const uint8_t>(buffer).first(size), read, &heard) && read == state && heard == 0xfffffff0u);
	CHECK(ReadPadState(std::span<const uint8_t>(buffer).first(size), read) && read == state);
	size = WritePadState(state, buffer);
	CHECK(ReadPadState(std::span<const uint8_t>(buffer).first(size), read, &heard) && read == state && heard == 0);
	PadState moved = state;
	moved.motion.emplace().at_us = 5;
	moved.battery.emplace();
	CHECK(!IsMoved(state, moved));
	moved.sticks[3] = 1;
	CHECK(IsMoved(state, moved) && IsMoved(state, PadState {}));

	TimesTaken taken;
	CHECK(!taken.Take());
	for (uint32_t i = 1; i <= 101; i++) {
		taken.Note(i * 37 % 101);
	}
	CHECK(taken.Take() == (Times {50, 100}) && !taken.Take());
	taken.Note(1000000);
	for (size_t i = 0; i < TimesTaken::ROOM * 3; i++) {
		taken.Note(5);
	}
	CHECK(taken.Take() == (Times {5, 1000000})); // the worst one counts, also when there is no room left for it

	// Clocks that have nothing to do with each other, one of them about to begin anew in its lowest 32 bits, and set right by a second meanwhile.
	for (const uint64_t app_ahead: {uint64_t {0}, uint64_t {0xfffff000u - 5000000u}, uint64_t {1} << 45u, ~uint64_t {0} - 5010000}) {
		UnreadInput unread;
		uint64_t    ahead = app_ahead;
		for (uint64_t now = 5000000; now < 9000000; now += 16667) {
			ahead += now > 7000000 && ahead == app_ahead ? 1000000 : 0;
			const auto theirs = static_cast<uint32_t>(now + ahead);
			unread.Add(theirs - 9000);
			unread.Add(theirs - 3000);
			unread.Add(theirs + 1); // is still on its way to the title
			unread.Read(now, -static_cast<int64_t>(ahead), theirs - 3000, taken);
			const auto took = taken.Take();
			CHECK(took && took->worst_us <= 16667 + 1 && took->worst_us >= 9000 && took->middle_us >= 3000);
		}
	}
	{
		UnreadInput unread;
		for (uint32_t i = 0; i < 100; i++) {
			unread.Add(1000000 + i);
		}
		unread.Read(1000100, 0, 1000099, taken);
		CHECK(taken.Take() == (Times {17, 32})); // the last ones of too many
		unread.Read(1000200, 0, 1000099, taken);
		CHECK(!taken.Take()); // each once
		unread.Add(1000300);
		unread.Read(9000000, 0, 1000300, taken);
		CHECK(!taken.Take()); // the title was loading
	}
}

TitleId IdOf(const std::string& text) {
	TitleId id {};
	std::copy_n(text.begin(), std::min(text.size(), id.size()), id.begin());
	return id;
}

// The library's messages. Each with all in it, and with as little as there can be.
void Libraries() {
	std::printf("library\n");
	Message("enter", Enter {.instance = {1, 2, 3}}, 6, WriteEnter, ReadEnter);
	Message("library", LibraryHead {.list = 7, .titles = MOST_TITLES}, 6, WriteLibraryHead, ReadLibraryHead);
	Message("library, empty", LibraryHead {.list = 1}, 6, WriteLibraryHead, ReadLibraryHead);
	TitleFacts title {.list = 7, .id = IdOf("MADE-00_01"), .last_played_s = 1790000000, .vr = true, .files = TitleFiles::Away, .art = {1, UINT64_MAX, 3, 4}};
	SetText(title.name, "Made-up title \xc3\xa9");
	Message("title", title, 6, WriteTitleFacts, ReadTitleFacts);
	auto older = title; // a host or an app that does not know the picture of the start
	older.art[3] = 0;
	OldAndNew("title", title, older, 6, {9}, WriteTitleFacts, ReadTitleFacts);
	Message("title, least", TitleFacts {.list = 1, .id = IdOf("1")}, 6, WriteTitleFacts, ReadTitleFacts);
	Message("title, the system's screen", TitleFacts {.list = 1, .id = IdOf("SCREEN"), .screen = true}, 6, WriteTitleFacts, ReadTitleFacts);
	SystemNow now {.step = RunStep::Running, .run = 1790000001, .title = title.id, .name = title.name, .headset = true, .takes_app = true, .other_app = true, .may_start = true, .second = PlaceTwo::Taken,
	               .last = SystemNow::Last {.run = 1790000000, .why = RunEnd::OutOfMemory, .title = IdOf("MADE00002")}};
	SetText(now.last->text, "Memory ran out");
	Message("now", now, 6, WriteSystemNow, ReadSystemNow);
	Message("now, nothing", SystemNow {.may_start = true}, 6, WriteSystemNow, ReadSystemNow);
	Message("now, player 2", SystemNow {.step = RunStep::Running, .run = 1, .title = title.id, .second = PlaceTwo::Free, .watch = true}, 6, WriteSystemNow, ReadSystemNow);
	Message("now, alone", SystemNow {.step = RunStep::Running, .run = 1, .title = title.id, .may_start = true, .alone = true}, 6, WriteSystemNow, ReadSystemNow);
	Message("start", StartAsk {.number = 3, .title = title.id, .on = PlayOn::InHeadset, .ends = 5}, 6, WriteStartAsk, ReadStartAsk);
	Message("close title", CloseAsk {.number = 4, .run = 5, .outside = true}, 6, WriteCloseAsk, ReadCloseAsk);
	RunReply reply {.number = 4, .what = RunAnswer::NoFiles};
	SetText(reply.text, "Its drive is not there");
	Message("answer", reply, 6, WriteRunReply, ReadRunReply);
	Message("art ask", ArtAsk {.number = 9, .title = title.id, .kind = ArtKind::Start, .size = ArtSize::Large, .jpeg = true}, 6, WriteArtAsk, ReadArtAsk);
	Message("art", ArtHead {.number = 9, .coding = ArtCoding::Png, .width = 1920, .height = 1080, .bytes = MOST_ART_BYTES, .stamp = 3}, 6, WriteArtHead, ReadArtHead);
	Message("art, none", ArtHead {.number = 9, .lack = ArtLack::ArtLater}, 6, WriteArtHead, ReadArtHead);

	// Pieces of a picture, and what cannot be one.
	std::array<uint8_t, MAX_CONTROL> buffer {};
	const auto                       read = [&](size_t size) { return std::span<const uint8_t>(buffer).first(size); };
	const std::vector<uint8_t>       bytes(ART_PIECE_BYTES, 0xa5);
	ArtPiece                         piece;
	const size_t                     size = WriteArtPiece({.number = 9, .offset = 4064, .bytes = bytes}, buffer);
	CHECK(size != 0 && size <= MAX_CONTROL && ReadArtPiece(read(size), piece) && piece.number == 9 && piece.offset == 4064 && std::ranges::equal(piece.bytes, bytes));
	for (size_t cut = 0; cut < size; cut += 7) {
		CHECK(!ReadArtPiece(read(cut), piece) && piece.bytes.empty());
	}
	CHECK(WriteArtPiece({.number = 9, .offset = MOST_ART_BYTES - 1, .bytes = bytes}, buffer) == 0 && WriteArtPiece({.number = 9, .offset = UINT32_MAX, .bytes = bytes}, buffer) == 0);
	CHECK(WriteArtPiece({.number = 9}, buffer) == 0 && WriteArtPiece({.bytes = bytes}, buffer) == 0);

	// An id is a name and nothing that a file system or a program could take for something else.
	for (const char* const good: {"A", "PART-1_a", "0123456789abcdefghijklmnopqrstuv"}) {
		CHECK(IsTitleId(IdOf(good)));
	}
	for (const std::string& bad: {std::string(), std::string("-A"), std::string("--help"), std::string("."), std::string(".."), std::string("a/b"), std::string("a\\b"), std::string("a b"), std::string("a;b"),
	                              std::string("a\nb"), std::string("$a"), std::string("\xc3\xa9"), std::string("a\0b", 3), std::string(33, 'a')}) {
		CHECK(!IsTitleId(IdOf(bad)));
		CHECK(WriteStartAsk({.number = 1, .title = IdOf(bad)}, buffer) == 0);
		// And over the network, where nobody has looked at it: it is not made right by leaving something out.
		const size_t all = WriteControl(ControlKind::Start, buffer, [&](ByteWriter& w) {
			EntryWriter<uint16_t> e(w);
			e.Add(1).U32(1);
			e.Add(2).Bytes({reinterpret_cast<const uint8_t*>(bad.data()), bad.size()});
			e.End();
		});
		StartAsk ask {.number = 5};
		CHECK(all != 0 && !ReadStartAsk(read(all), ask) && ask == StartAsk {});
	}

	// What a later build may say is taken for what is written at each.
	const auto with = [&](ControlKind kind, uint16_t id, uint8_t value, size_t written) { // its first byte
		ByteReader r(std::span<const uint8_t>(buffer).subspan(CONTROL_HEAD_BYTES, written - CONTROL_HEAD_BYTES));
		size_t     at = CONTROL_HEAD_BYTES;
		while (r.Left() != 0) {
			const uint16_t one = r.U16(), bytes_of = r.U16();
			r.Bytes(bytes_of);
			if (one == id) {
				buffer[at + 4] = value;
			}
			at += 4u + bytes_of;
		}
		ControlHead head;
		CHECK(ReadControlHead(buffer, head) && head.kind == static_cast<uint16_t>(kind));
		return read(written);
	};
	SystemNow seen;
	CHECK(ReadSystemNow(with(ControlKind::Now, 1, 77, WriteSystemNow(now, buffer)), seen) && seen.step == RunStep::Loading && seen.run == now.run);
	CHECK(ReadSystemNow(with(ControlKind::Now, 8, 77, WriteSystemNow(now, buffer)), seen) && seen.last->why == RunEnd::Unknown);
	TitleFacts facts;
	CHECK(ReadTitleFacts(with(ControlKind::Title, 6, 77, WriteTitleFacts(title, buffer)), facts) && facts.files == TitleFiles::Here);
	StartAsk start;
	CHECK(ReadStartAsk(with(ControlKind::Start, 3, 77, WriteStartAsk({.number = 1, .title = title.id, .on = PlayOn::OnScreen}, buffer)), start) && start.on == PlayOn::AsSet);
	RunReply answer;
	CHECK(ReadRunReply(with(ControlKind::Answer, 2, 77, WriteRunReply(reply, buffer)), answer) && answer.what == RunAnswer::Failed);
	CHECK(ReadRunReply(with(ControlKind::Answer, 2, 0, WriteRunReply(reply, buffer)), answer) && answer.what == RunAnswer::Failed);
	ArtHead head;
	CHECK(ReadArtHead(with(ControlKind::Art, 2, 77, WriteArtHead({.number = 9, .lack = ArtLack::ArtLater}, buffer)), head) && head.lack == ArtLack::NoArt);
	ArtAsk ask;
	CHECK(ReadArtAsk(with(ControlKind::ArtAsk, 3, 77, WriteArtAsk({.number = 9, .title = title.id}, buffer)), ask) && ask.kind == ArtKind {77});

	// What cannot be.
	const auto refused = [&](void (*spoil)(SystemNow&)) {
		SystemNow bad = now;
		spoil(bad);
		return WriteSystemNow(bad, buffer) == 0;
	};
	{ // Why not, in a word of a later build: as if it was not offered.
		SystemNow  back;
		const auto size = WriteSystemNow({.step = RunStep::Running, .run = 1, .title = title.id, .second = static_cast<PlaceTwo>(4)}, buffer);
		CHECK(size != 0 && ReadSystemNow(read(size), back) && back.second == PlaceTwo::NotOffered && back.run == 1);
		TitleNow   said;
		const auto other = WriteTitleNow({.second = static_cast<PlaceTwo>(4)}, buffer);
		CHECK(other != 0 && ReadTitleNow(read(other), said) && said.second == PlaceTwo::NotOffered);
	}
	CHECK(WriteSystemNow({.second = PlaceTwo::Free}, buffer) == 0 && WriteSystemNow({.watch = true}, buffer) == 0 && WriteSystemNow({.alone = true}, buffer) == 0);
	CHECK(refused([](SystemNow& n) { n.run = 0; }) && refused([](SystemNow& n) { n.title = {}; }) && refused([](SystemNow& n) { n.step = RunStep::Nothing; }) && refused([](SystemNow& n) { n.last->run = 0; }));
	CHECK(WriteSystemNow({.takes_app = true}, buffer) == 0 && WriteLibraryHead({.list = 1, .titles = MOST_TITLES + 1}, buffer) == 0 && WriteLibraryHead({}, buffer) == 0 && WriteEnter({}, buffer) == 0);
	CHECK(WriteArtHead({.number = 1, .coding = ArtCoding::Png, .width = 1, .height = 1, .bytes = MOST_ART_BYTES + 1, .stamp = 1}, buffer) == 0 &&
	      WriteArtHead({.number = 1, .coding = ArtCoding::Png, .width = MOST_ART_SIDE + 1, .height = 1, .bytes = 1, .stamp = 1}, buffer) == 0 &&
	      WriteArtHead({.number = 1, .lack = ArtLack::NoArt, .bytes = 1}, buffer) == 0);

	// Neither connection takes the other one's first message: so an older host says no to an Enter, and an app can tell.
	GreetingReader greeting;
	const size_t   enter = WriteEnter({.instance = {1}}, buffer);
	CHECK(!greeting.Read(read(enter)));
	GreetingWriter writer(buffer);
	writer.Number(Capability::Pads, 1);
	Enter        entered;
	const size_t greets = writer.Finish();
	CHECK(greets != 0 && !ReadEnter(read(greets), entered));
}

// Between the service and a title, on one machine.
void OnOneMachine() {
	std::printf("on one machine\n");
	Attach attach {.handed = 1, .title = IdOf("MADE00001"), .goes_on = true};
	SetText(attach.name, "Made-up");
	Message("attach", attach, 6, WriteAttach, ReadAttach);
	Message("attach, the system's screen", Attach {.handed = 1, .title = IdOf("SCREEN"), .yields = true}, 6, WriteAttach, ReadAttach);
	Message("welcome", Welcome {.run = 5}, 6, WriteWelcome, ReadWelcome);
	Message("welcome, with the door", Welcome {.run = 5, .door = true}, 6, WriteWelcome, ReadWelcome);
	Message("taken", Taken {.number = 7}, 6, WriteTaken, ReadTaken);
	Message("title now", TitleNow {.step = RunStep::Running, .takes_app = true, .headset = true, .app = true, .device = LocalKey {1, 2}, .second = PlaceTwo::InVr, .watch = true}, 6, WriteTitleNow, ReadTitleNow);
	Message("title now, least", TitleNow {}, 6, WriteTitleNow, ReadTitleNow);
	EndTitle end;
	SetText(end.who, "Sofa");
	Message("end title", end, 6, WriteEndTitle, ReadEndTitle);
	for (const LocalKind kind: {LocalKind::Drop, LocalKind::Left}) {
		Message(kind == LocalKind::Drop ? "drop" : "left", LocalDevice {.key = {9}}, 6, [&](const LocalDevice& d, std::span<uint8_t> out) { return WriteLocalDevice(kind, d, out); },
		        [&](std::span<const uint8_t> in, LocalDevice& d) { return ReadLocalDevice(in, kind, d); });
	}
	Ending ending {.why = RunEnd::Quit, .goes_on = true};
	SetText(ending.text, "Until later");
	Message("ending", ending, 6, WriteEnding, ReadEnding);
	Message("leaving", Leaving {.off = true}, 6, WriteLeaving, ReadLeaving);

	std::array<uint8_t, MAX_CONTROL> buffer {};
	LocalKind                        kind {};
	const auto                       read = [&](size_t size) { return std::span<const uint8_t>(buffer).first(size); };
	size_t                           size = WriteWelcome({.run = 1}, buffer);
	CHECK(ReadLocalKind(read(size), kind) && kind == LocalKind::Welcome && !ReadLocalKind(read(size - 1), kind) && kind == LocalKind {0});
	size = WriteEnter({.instance = {1}}, buffer);
	CHECK(!ReadLocalKind(read(size), kind)); // the network's
	CHECK(WriteAttach({.handed = 1, .title = IdOf("a/b")}, buffer) == 0 && WriteWelcome({}, buffer) == 0 && WriteTaken({}, buffer) == 0 && WriteTitleNow({.step = RunStep::Nothing}, buffer) == 0 &&
	      WriteLocalDevice(LocalKind::Drop, {}, buffer) == 0);
}

void ShortPresses() {
	PassThroughCipher        cipher;
	DatagramEnd              host(SESSION, Side::Host, cipher), app(SESSION, Side::App, cipher);
	Dice                     dice(4);
	PadInput                 input(2);
	std::array<uint8_t, 512> bytes {};
	Buffer                   buffer;
	Opened                   opened;
	const auto               arrives = [&](const PadState& pad, uint64_t now) {
		const size_t size = SendState(Channel::Input, PadKind(2), std::span<const uint8_t>(bytes).first(WritePadState(pad, bytes)), app, buffer);
		CHECK(host.Open(std::span<uint8_t>(buffer).first(size), opened));
		return input.Receive(now, opened);
	};
	for (int plugged_in = 0; plugged_in < 2; plugged_in++) { // the second time it is another pad with the same number
		PadState pad;
		uint32_t pressed = 0, seen = 0, touched = 0, touches = 0;
		CHECK(!arrives(pad, 0)); // it was not described yet
		input.Described();
		for (uint32_t i = 0; i < 20000; i++) {
			for (int change = 0; change < 2; change++) {
				if (dice.Happens(0.2)) {
					const bool down = !pad.IsHeld(PadButton::East);
					pressed += down ? 1 : 0;
					pad.Set(PadButton::East, down);
					pad.Set(PadButton::East, down); // said twice
					touched += down ? 1 : 0;
					pad.SetTouch(0, down, 1, 2);
				}
			}
			if (i == 19999 || (i > 50 && dice.Happens(0.05))) {
				CHECK(arrives(pad, i) && !input.Receive(i, opened));
				seen += input.Pressed(PadButton::East);
				touches += input.Touched(0);
			}
			if (i == 10000) {
				input.Described(); // something about it changed: the count goes on
			}
		}
		CHECK(pressed > 3000 && seen == pressed && touched == touches && input.State() == pad);
		input.Gone();
	}
}

// How far a pad has turned, by all states that came, whoever looks how seldom.
void TurnedByAll() {
	PassThroughCipher        cipher;
	DatagramEnd              host(SESSION, Side::Host, cipher), app(SESSION, Side::App, cipher);
	PadInput                 input(0);
	std::array<uint8_t, 512> bytes {};
	Buffer                   buffer;
	Opened                   opened;
	const auto               comes = [&](uint32_t at_us, float rate, bool lost = false) {
		PadState pad;
		pad.motion.emplace(PadState::Motion {.at_us = at_us, .gyro = {0, rate, -rate}, .acceleration = {0, 9.8f, 0}});
		const size_t size = SendState(Channel::Input, PadKind(0), std::span<const uint8_t>(bytes).first(WritePadState(pad, bytes)), app, buffer);
		CHECK(host.Open(std::span<uint8_t>(buffer).first(size), opened) && (lost || input.Receive(1, opened)));
	};
	const auto turned = [&](double is) { return std::abs(input.Turned()[1] - is) < 1e-6 && input.Turned()[2] == -input.Turned()[1] && input.Turned()[0] == 0; };
	input.Described();
	comes(0u - 4000u, 9); // the first: nothing is known of the time before it
	CHECK(turned(0));
	comes(0, 1);
	comes(8000, 3); // nobody has looked between the two: the newest alone would be 3 for all of the time
	CHECK(turned(0.004 + 0.024));
	comes(8000, 3); // the same again
	CHECK(turned(0.028) && !input.Receive(1, opened));
	comes(12000, 5, true);
	comes(16000, 2); // the one before it was lost: this one counts for both
	CHECK(turned(0.044));
	comes(2016000, 7); // the sensor was off
	CHECK(turned(0.044));
	input.Gone();
	input.Described();
	CHECK(turned(0));
}

// ---------------------------------------------------------------- what an outside look at the library found

// The caller reads the clock in one thread and calls from another: a time can be a little earlier than the last one.
void EarlierTimes() {
	PassThroughCipher        cipher;
	DatagramEnd              host(SESSION, Side::Host, cipher), app(SESSION, Side::App, cipher);
	Buffer                   buffer;
	Opened                   opened;
	std::span<const uint8_t> got;
	const std::array<uint8_t, 4> some {1};

	StateReceiver state(Channel::Input, 1);
	const size_t  size = SendState(Channel::Input, 1, some, app, buffer);
	CHECK(host.Open(std::span<uint8_t>(buffer).first(size), opened) && state.Receive(1000, opened, got) && state.Age(999) == 0 && state.Age(1001) == 1);

	SoundSender   sender;
	SoundReceiver receiver(5000);
	SoundPiece    piece;
	for (int i = 0; i < 5; i++) {
		const size_t one = sender.Send(some, host, buffer);
		if (i == 0 || i == 4) {
			CHECK(app.Open(std::span<uint8_t>(buffer).first(one), opened));
			receiver.Receive(1000, opened);
		}
	}
	CHECK(receiver.Take(1000, piece) && piece.number == 1 && !receiver.Take(1000, piece));
	CHECK(!receiver.Take(999, piece) && receiver.Counts().missing == 0 && receiver.Take(6000, piece) && piece.missing == 2); // it goes on waiting

	RateControl rate({});
	for (uint32_t i = 1; i <= 5; i++) {
		rate.Sent(i * 16667, i, 1220000, 0);
	}
	rate.Reported(5 * 16667 + 500, {.picture = 1, .whole = true, .pieces = 900, .here = 900, .arrived_us = 10800, .arrived_bytes = 1220000});
	rate.Sent(5 * 16667 + 499, 6, 1220000, 0);
	CHECK(rate.Bytes() == 1220000 && rate.Why() == RateControl::Reason::AsAsked && !rate.LeaveOut(0));
}

// What is asked for follows what is used, and when there is nothing left that is said, not died of.
void NoRoom() {
	const uint32_t bytes = 400000, facts = 5000;
	Buffer         buffer;
	const auto     through = [&](PictureSender& sender, PictureReceiver& receiver, Joined& j, uint32_t size, uint64_t now, uint32_t made) {
		if (sender.Begin(Pictures().Make(made, size, facts), now, {}) != Begun::Yes) {
			return false;
		}
		for (uint64_t t = now; t < now + 16667; t += 250) {
			while (const size_t n = sender.Next(t, j.host_end, buffer)) {
				Opened opened;
				CHECK(j.app_end.Open(std::span<uint8_t>(buffer).first(n), opened));
				receiver.Receive(t, opened);
			}
		}
		const auto* got = receiver.TakeWhole();
		return got != nullptr && Pictures().Same(*got, size, facts, made);
	};
	{ // The most that may ever be agreed costs nothing until it comes.
		Joined          j;
		PictureSender   sender({.most_packets = MAX_PACKETS});
		PictureReceiver receiver({.most_packets = MAX_PACKETS});
		const size_t    none = sender.MemoryBytes() + receiver.MemoryBytes();
		for (uint32_t i = 1; i <= 10; i++) {
			CHECK(through(sender, receiver, j, 1220000, i * 20000, i));
		}
		std::printf("  memory: %zu KB before the first picture; for 1.22 MB each: sender %.1f MB, receiver %.1f MB\n", none / 1024,
		            static_cast<double>(sender.MemoryBytes()) / 1e6, static_cast<double>(receiver.MemoryBytes()) / 1e6);
		CHECK(none < 8192 && sender.MemoryBytes() < 3000000 && receiver.MemoryBytes() < 3000000);
	}
	Joined          j;
	PictureSender   sender({});
	PictureReceiver receiver({});
	g_room = 100000;
	CHECK(!sender.Reserve(400, facts) && !receiver.Reserve(400, facts));
	CHECK(sender.Begin(Pictures().Make(1, bytes, facts), 0, {}) == Begun::NoRoom && sender.Number() == 0 && sender.Counts().no_room == 1);
	CHECK(sender.NextDue() == NEVER && sender.Next(0, j.host_end, buffer) == 0);
	g_room = INT64_MAX;
	CHECK(receiver.NextDue() == 0 && receiver.Next(2000000, j.app_end, buffer) != 0); // there is some again, and the host is told
	// The datagram that says so may be lost, and without pictures there are no other reports: it is said again.
	const uint64_t again = receiver.NextDue();
	const size_t   size  = receiver.Next(again, j.app_end, buffer);
	Opened         opened;
	Reports        reports;
	CHECK(again <= 2100000 && size != 0 && j.host_end.Open(std::span<uint8_t>(buffer).first(size), opened) && ReadReports(opened.body, reports) && reports.count == 0 &&
	      reports.room == receiver.RoomNow() && receiver.NextDue() > again);
	CHECK(through(sender, receiver, j, bytes, 2000000, 2));
	CHECK(through(sender, receiver, j, bytes, 2120000, 3));
	g_room = 0;
	CHECK(through(sender, receiver, j, bytes, 2140000, 4)); // what is there is enough for this size
	CHECK(sender.Begin(Pictures().Make(5, bytes * 2, facts), 2160000, {}) == Begun::NoRoom && sender.Counts().no_room == 2);
	CHECK(through(sender, receiver, j, bytes / 2, 2160000, 5)); // and a smaller one goes on
	// Only the app has none: the bigger picture is not taken, the next one that fits is. Its pieces ask once, not each of them.
	g_room = INT64_MAX;
	CHECK(sender.Begin(Pictures().Make(6, bytes * 2, facts), 2200000, {}) == Begun::Yes);
	g_room = 0;
	for (uint64_t t = 2200000; t < 2216667; t += 250) {
		while (const size_t n = sender.Next(t, j.host_end, buffer)) {
			Opened piece;
			CHECK(j.app_end.Open(std::span<uint8_t>(buffer).first(n), piece));
			receiver.Receive(t, piece);
		}
	}
	CHECK(receiver.TakeWhole() == nullptr && receiver.TakeAtDeadline(2216667, 2233334) == nullptr && receiver.Counts().no_room == 1);
	CHECK(through(sender, receiver, j, bytes, 2220000, 7));
	g_room = INT64_MAX;
	// One that waits stands in the memory that the bigger one needs: both are gone, and the count has no hole.
	CHECK(sender.Begin(Pictures().Make(8, bytes, facts), 2240000, {}) == Begun::Yes);
	CHECK(sender.Next(2240000, j.host_end, buffer) != 0 && sender.Begin(Pictures().Make(9, bytes, facts), 2240001, {}) == Begun::Yes);
	const uint32_t number = sender.Number();
	g_room                = 0;
	CHECK(sender.Begin(Pictures().Make(9, bytes * 4, facts), 2240002, {}) == Begun::NoRoom && sender.Number() == number - 1);
	g_room = INT64_MAX;
	CHECK(sender.Begin(Pictures().Make(9, bytes, facts), 2240003, {}) == Begun::Yes && sender.Number() == number);
}

// How long the host took to send a picture once is known from when its caller came, and from when he says that it had left.
void HowLongItTook() {
	const uint32_t planned = 16667 * 65 / 100;
	const auto     took    = [&](uint64_t pause_at, uint64_t pause_us, uint64_t left_at, uint64_t next_at) {
		Joined     j;
		Buffer     buffer;
		const auto one = Pictures().Make(1, 691200, 100), two = Pictures().Make(2, 691200, 100);
		CHECK(j.sender.Begin(one, 0, {}) == Begun::Yes);
		for (uint64_t t = 0; t < 40000; t += t == pause_at ? pause_us : 100) {
			if (next_at != 0 && t >= next_at) {
				CHECK(j.sender.Begin(two, t, {}) == Begun::Yes);
				break;
			}
			(void)j.FromHost(t);
			if (left_at != 0 && t == planned / 100 * 100 + 100) {
				j.sender.Left(left_at);
			}
		}
		Reports reports {.room = 2000, .count = 1};
		reports.list[0] = {.picture = 1, .whole = next_at == 0, .usable = true, .pieces = 600, .here = 600};
		const size_t size = j.app_end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Report), buffer, WriteReports(reports, DatagramEnd::BodyOf(buffer)));
		Opened        opened;
		PictureReport report;
		CHECK(j.host_end.Open(std::span<uint8_t>(buffer).first(size), opened));
		j.sender.Receive(41000, opened);
		CHECK(j.sender.TakeReport(report) && report.picture == 1);
		return report;
	};
	auto r = took(0, 100, 0, 0);
	CHECK(!r.cut && r.took_us > planned - 400 && r.took_us < planned + 400);
	r = took(5000, 9000, 0, 0); // he came 9 ms late, and made up for 2 of them at most
	CHECK(!r.cut && r.took_us > planned + 6000 && r.took_us < planned + 9500);
	r = took(0, 100, 19000, 0); // or came in time, and could not send for 8 ms
	CHECK(!r.cut && r.took_us == 19000);
	r = took(5000, 25000, 0, 30000); // so late that the next one took its place
	CHECK(r.cut && r.took_us < planned);
}

// However often a piece is asked for, it goes out 18 times. And what goes out at once is little enough for a small queue on the way.
void Groups() {
	Joined              j;
	Buffer              buffer;
	std::map<int, int>  times;
	const auto          picture = Pictures().Make(1, 1220000, 18000);
	CHECK(j.sender.Begin(picture, 0, {}) == Begun::Yes);
	size_t   most = 0;
	uint32_t wakes = 0;
	for (uint64_t t = 0; t < 60000; t += 10) {
		if (t > 13000) {
			Ask ask;
			ask.stamp_us      = 1;
			ask.picture       = 1;
			ask.count         = 1;
			ask.ranges[0]     = {500, 3};
			const size_t size = j.app_end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Ask), buffer, WriteAsk(ask, DatagramEnd::BodyOf(buffer)));
			Opened       opened;
			CHECK(j.host_end.Open(std::span<uint8_t>(buffer).first(size), opened));
			j.sender.Receive(t, opened);
		}
		size_t bytes = 0;
		for (const auto& d: j.FromHost(t)) {
			bytes += d.size;
			times[HeadOf(d).piece]++;
		}
		most = std::max(most, bytes);
		wakes += bytes != 0 && t < 13000 ? 1 : 0;
	}
	const auto oftenest = std::max_element(times.begin(), times.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
	std::printf("  a piece goes out %d times at most, %zu bytes at once at most, a thread wakes %u times for a picture\n", oftenest->second, most, wakes);
	CHECK(oftenest->second == 18 && most <= 12 * MAX_DATAGRAM && wakes <= 110);
}

// ---------------------------------------------------------------- whole runs

struct RunSettings {
	uint32_t        pictures      = 600;
	uint32_t        period_us     = 16667;
	uint32_t        coded_bytes   = 1220000;
	uint32_t        facts_bytes   = 18000;
	bool            control       = false; // RateControl decides the size, `coded_bytes` is the most
	uint32_t        first_percent = 0;     // 0: as the rate chooses
	uint32_t        told_us       = 0;     // the period that the library is told; 0: the real one
	uint32_t        shaky_us      = 0;     // each call's time is up to so much earlier than it is
	uint32_t        sleep_us      = 0;     // the sending thread wakes no more often than this; 0: whenever something is due
	uint32_t        late_us       = 0;     // and up to so much too late
	uint32_t        stalls        = 0;     // one time in so many that it was to wake, something else has its processor for up to stall_us; 0: never
	uint32_t        stall_us      = 0;
	uint32_t        refresh_us    = 0;     // the app asks for a picture this often only, from refresh_at on; 0: when one is whole, and at its deadline
	uint32_t        refresh_at    = 3137;
	double          app_ppm       = 0;     // so much faster is the app's clock
	int64_t         app_room      = INT64_MAX; // bytes that the app's end has for pictures
	int64_t         host_room     = INT64_MAX; // and the host's
	uint32_t        room_until    = UINT32_MAX; // from this picture on both have enough
	std::function<uint32_t(uint32_t picture)> late; // a picture begins so much later than evenly
	NetworkSettings down;
	NetworkSettings up;
	uint64_t        seed = 1;
	// Changes to the network at the start of each picture.
	std::function<void(uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& up)> weather;
};

struct Fate {
	uint64_t started = 0;
	uint64_t whole   = 0; // when it was handed out whole; 0: it was not
	uint64_t shown   = 0; // when it was handed out at all
	uint32_t missing = 0;
	uint32_t bytes   = 0;
	uint32_t way_us  = 0; // as the receiver reported it
	uint32_t percent = 0; // of its time over which it went out
};

struct Outcome {
	std::vector<Fate>     fates; // from picture 1 on, at [1]
	PictureSenderCounts   sender;
	PictureReceiverCounts receiver;
	uint64_t              overflowed = 0;
	uint32_t              least      = 0; // bytes that a picture had
	uint32_t              period     = 0;
	uint32_t              delay      = 0;
	uint32_t              left_out   = 0;
	uint32_t              refused    = 0; // pictures that the sender did not take
	uint64_t              wakes      = 0; // of the sending thread
	size_t                at_once    = 0; // bytes that it sent in one of them at most
	std::string           status;

	// The deadline of these runs: from then on the next picture's first piece can be there.
	[[nodiscard]] uint64_t Due(const Fate& f) const { return f.started + period + delay; }

	[[nodiscard]] double WholeShare(uint32_t from, uint32_t to, bool strict = false) const {
		uint32_t good = 0;
		for (uint32_t i = from; i <= to; i++) {
			good += fates[i].whole != 0 && fates[i].whole <= (strict ? fates[i].started + period : Due(fates[i])) ? 1 : 0;
		}
		return 100.0 * good / (to - from + 1);
	}
	[[nodiscard]] uint32_t Holed(uint32_t from, uint32_t to) const { return Count(from, to, [](const Fate& f) { return f.shown != 0 && f.whole == 0; }); }
	[[nodiscard]] uint32_t Never(uint32_t from, uint32_t to) const { return Count(from, to, [](const Fate& f) { return f.shown == 0; }); }
	// Of the pictures that became whole, in ms: the share that was not slower.
	[[nodiscard]] double Way(uint32_t from, uint32_t to, double share) const {
		std::vector<uint64_t> all;
		for (uint32_t i = from; i <= to; i++) {
			if (fates[i].whole != 0) {
				all.push_back(fates[i].whole - fates[i].started);
			}
		}
		if (all.empty()) {
			return 0;
		}
		std::sort(all.begin(), all.end());
		return static_cast<double>(all[static_cast<size_t>(share * static_cast<double>(all.size() - 1))]) / 1000;
	}
	// The longest time in which nothing new was shown, in ms.
	[[nodiscard]] double Gap(uint32_t from, uint32_t to) const {
		uint64_t longest = 0, last = fates[from].started;
		for (uint32_t i = from; i <= to; i++) {
			if (fates[i].shown != 0) {
				longest = std::max(longest, fates[i].shown - last);
				last    = fates[i].shown;
			}
		}
		return static_cast<double>(std::max(longest, fates[to].started - std::min(last, fates[to].started))) / 1000;
	}
	[[nodiscard]] double Megabytes(uint32_t from, uint32_t to) const {
		double sum = 0;
		for (uint32_t i = from; i <= to; i++) {
			sum += fates[i].bytes;
		}
		return sum / (to - from + 1) / 1e6;
	}
	[[nodiscard]] double Extra() const {
		return 100.0 * static_cast<double>(sender.second_bytes + sender.again_bytes) / static_cast<double>(sender.first_bytes);
	}

private:
	[[nodiscard]] uint32_t Count(uint32_t from, uint32_t to, bool (*what)(const Fate&)) const {
		uint32_t n = 0;
		for (uint32_t i = from; i <= to; i++) {
			n += what(fates[i]) ? 1 : 0;
		}
		return n;
	}
};

Outcome Run(const RunSettings& s) {
	PassThroughCipher cipher;
	DatagramEnd       host(SESSION, Side::Host, cipher), app(SESSION, Side::App, cipher);
	MadeUpNetwork     down(s.down, s.seed * 2 + 1), up(s.up, s.seed * 2 + 2);
	PictureSender     sender({});
	PictureReceiver   receiver({});
	RateSettings      rate_settings;
	rate_settings.most_bytes = s.coded_bytes;
	rate_settings.period_us  = s.told_us != 0 ? s.told_us : s.period_us;
	RateControl rate(rate_settings);

	// Each end asks for memory only between two of these.
	int64_t    app_room = s.app_room, host_room = s.host_room;
	const auto app_asks  = [&] { app_room = g_room.exchange(app_room); };
	const auto host_asks = [&] { host_room = g_room.exchange(host_room); };

	Outcome out;
	out.period = s.period_us;
	out.delay  = s.down.delay_us;
	out.least  = s.coded_bytes;
	out.fates.resize(s.pictures + 1);

	// The two clocks differ, and both wrap in the middle of the run.
	constexpr uint64_t BEGIN     = 1000000;
	const uint64_t     app_from   = (1ull << 32u) - BEGIN - 3000000;
	const uint64_t     host_clock = (1ull << 32u) - BEGIN - 5000000;
	const auto         app_clock  = [&](uint64_t now) { return app_from + now + static_cast<uint64_t>(static_cast<int64_t>(static_cast<double>(now) * s.app_ppm / 1e6)); };
	const auto         begins     = [&](uint32_t picture) { return BEGIN + static_cast<uint64_t>(picture - 1) * s.period_us + (s.late ? s.late(picture) : 0); };

	Dice       shaking(s.seed);
	const auto host_time = [&](uint64_t now) { return now + host_clock - shaking.Below(s.shaky_us + 1); };
	const auto app_time  = [&](uint64_t now) { return app_clock(now) - shaking.Below(s.shaky_us + 1); };

	Buffer     buffer;
	uint32_t   last_out = 0;
	bool       right    = true;

	std::vector<uint32_t> which(s.pictures + 1); // by the sender's number, which those left out do not have
	const auto take     = [&](const ReceivedPicture* got, uint64_t now) {
		if (got == nullptr) {
			return;
		}
		right      = right && got->number > last_out && got->number <= s.pictures;
		last_out   = got->number;
		const uint32_t made = which[std::min(got->number, s.pictures)];
		auto&          fate = out.fates[made];
		right      = right && Pictures().Same(*got, fate.bytes, s.facts_bytes, made);
		fate.shown   = now;
		fate.missing = got->missing;
		if (got->missing == 0) {
			fate.whole = now;
		}
	};

	uint32_t       begun    = 0;
	uint32_t       deadline = 1; // the next picture whose deadline comes
	uint64_t       awake    = 0; // the sending thread sleeps until then at least
	uint64_t       planned  = 1; // when it was to wake
	Dice           lateness(s.seed);
	uint64_t       stall_from = BEGIN; // the next time that something else has the processor
	uint64_t       refresh  = s.refresh_us != 0 ? BEGIN + s.refresh_at : NEVER;
	const uint64_t end_at   = BEGIN + (s.pictures + 6ull) * s.period_us;
	for (uint64_t now = BEGIN; now < end_at;) {
		if (begun < s.pictures && now >= begins(begun + 1)) {
			begun++;
			if (s.weather) {
				s.weather(begun, down, up);
			}
			if (begun == s.room_until) {
				app_room = host_room = INT64_MAX;
			}
			if (s.control) {
				rate.RoomIs(sender.RoomNow());
			}
			auto& fate   = out.fates[begun];
			fate.started = now;
			fate.bytes   = s.control ? rate.Bytes() : s.coded_bytes;
			out.least    = std::min(out.least, fate.bytes);
			if (s.control && rate.LeaveOut(host_time(now))) {
				out.left_out++;
			} else {
				Pace pace          = rate.NextPace();
				pace.first_percent = s.first_percent != 0 ? s.first_percent : pace.first_percent;
				host_asks();
				const auto result = sender.Begin(Pictures().Make(begun, fate.bytes, s.facts_bytes), host_time(now), pace);
				host_asks();
				fate.percent = pace.first_percent;
				if (result == Begun::Yes) {
					which[sender.Number()] = begun;
					rate.Sent(host_time(now), sender.Number(), fate.bytes, s.facts_bytes);
				} else {
					CHECK((result == Begun::NoRoom && s.host_room != INT64_MAX) || (result == Begun::AppNoRoom && s.app_room != INT64_MAX));
					out.refused++;
				}
			}
		}
		Buffer in_up;
		for (auto datagram = up.Arrive(now, in_up); !datagram.empty(); datagram = up.Arrive(now, in_up)) {
			Opened opened;
			if (host.Open(datagram, opened)) {
				sender.Receive(host_time(now), opened);
			}
		}
		for (PictureReport report; sender.TakeReport(report);) {
			rate.Reported(host_time(now), report);
			out.fates[which[report.picture]].way_us = report.on_way_us;
		}
		if (s.late_us != 0 && sender.NextDue() != planned) {
			planned = sender.NextDue();
			awake   = planned != NEVER ? std::max(now, planned > host_clock ? planned - host_clock : 0) + lateness.Below(s.late_us + 1) : awake;
		}
		if (s.stalls != 0 && now >= stall_from) {
			awake      = std::max(awake, now + lateness.Below(s.stall_us + 1));
			stall_from = awake + lateness.Below(s.stalls * 500);
		}
		if (now >= awake && sender.NextDue() <= now + host_clock) {
			size_t bytes = 0;
			while (const size_t size = sender.Next(host_time(now), host, buffer)) {
				down.Send(now, std::span<const uint8_t>(buffer).first(size));
				bytes += size;
			}
			out.at_once = std::max(out.at_once, bytes);
			awake   = now + s.sleep_us;
			planned = 1;
			out.wakes++;
		}
		Buffer in_down;
		for (auto datagram = down.Arrive(now, in_down); !datagram.empty(); datagram = down.Arrive(now, in_down)) {
			Opened opened;
			if (app.Open(datagram, opened)) {
				app_asks();
				receiver.Receive(app_time(now), opened);
				app_asks();
			}
		}
		const uint64_t due_at = BEGIN + static_cast<uint64_t>(deadline) * s.period_us + s.down.delay_us;
		if (now >= refresh) {
			refresh += s.refresh_us;
			take(receiver.TakeAtDeadline(app_time(now), app_clock(refresh)), now);
		} else if (s.refresh_us == 0) {
			take(receiver.TakeWhole(), now);
			if (deadline <= s.pictures && now >= due_at) {
				take(receiver.TakeAtDeadline(app_time(now), app_clock(now + s.period_us)), now);
				deadline++;
			}
		}
		app_asks();
		while (const size_t size = receiver.Next(app_time(now), app, buffer)) {
			up.Send(now, std::span<const uint8_t>(buffer).first(size));
		}
		app_asks();

		uint64_t next = std::min(down.NextAt(), up.NextAt());
		if (const uint64_t due = sender.NextDue(); due != NEVER) {
			next = std::min(next, std::max(due > host_clock ? due - host_clock : 0, awake));
		}
		if (const uint64_t due = receiver.NextDue(); due != NEVER) {
			next = std::min(next, due > app_clock(now) ? now + (due - app_clock(now)) : 0);
		}
		if (begun < s.pictures) {
			next = std::min(next, begins(begun + 1));
		}
		if (s.stalls != 0) {
			next = std::min(next, std::max(stall_from, now + 1));
		}
		if (s.refresh_us != 0) {
			next = std::min(next, refresh);
		} else if (deadline <= s.pictures) {
			next = std::min(next, BEGIN + static_cast<uint64_t>(deadline) * s.period_us + s.down.delay_us);
		}
		now = std::max(now + 1, std::min(next, end_at));
	}
	CHECK(right);
	out.sender     = sender.Counts();
	out.receiver   = receiver.Counts();
	out.overflowed = down.overflowed;
	std::array<char, 160> text {};
	rate.Describe(text);
	out.status = text.data();
	return out;
}

void Print(const char* name, const Outcome& o, uint32_t from, uint32_t to) {
	std::printf("  %-44s %5.3f MB | whole %6.2f %% (in one period %6.2f) holes %3u none %3u", name, o.Megabytes(from, to), o.WholeShare(from, to),
	            o.WholeShare(from, to, true), o.Holed(from, to), o.Never(from, to));
	std::printf(" | way %5.2f ms, 99 %% %5.2f, most %5.2f | whole run: extra %5.2f %%, overflowed %llu\n", o.Way(from, to, 0.5), o.Way(from, to, 0.99),
	            o.Way(from, to, 1), o.Extra(), static_cast<unsigned long long>(o.overflowed));
}

NetworkSettings Cable700() {
	NetworkSettings n;
	n.mbit = 700;
	return n;
}

// A goal that this library was built for, with what was reached. A missed one is said, not hidden; what must not get worse is
// checked beside it.
void Goal(const char* what, bool met) {
	std::printf("  GOAL %s: %s\n", met ? "met   " : "MISSED", what);
}

void GoalNoLoss() {
	RunSettings s;
	s.down           = Cable700();
	const auto fixed = Run(s);
	Print("no loss, 700 Mbit/s, size fixed", fixed, 1, 600);
	// Not possible with this size: its bytes alone take 13.9 ms at that rate, with facts and headers 15.1, and the way 1.5.
	Goal("1.22 MB at 700 Mbit/s: whole", fixed.WholeShare(1, 600) == 100);
	Goal("1.22 MB at 700 Mbit/s: under 14 ms", fixed.Way(1, 600, 1) < 14);
	s.control             = true;
	const auto controlled = Run(s);
	Print("no loss, 700 Mbit/s, size by the rate", controlled, 1, 600);
	Print("  from the fourth picture on", controlled, 4, 600);
	std::printf("  %s\n", controlled.status.c_str());
	Goal("size by the rate: whole and under 14 ms, from the fourth picture on", controlled.WholeShare(1, 600) == 100 && controlled.Way(4, 600, 1) < 14);
	s.down.mbit       = 1000;
	const auto faster = Run(s);
	Print("no loss, 1000 Mbit/s, size by the rate", faster, 1, 600);
	Goal("1.22 MB at 1000 Mbit/s: whole and under 14 ms", faster.WholeShare(1, 600) == 100 && faster.Way(1, 600, 1) < 14);
	CHECK(fixed.WholeShare(1, 600) == 100 && fixed.Way(1, 600, 1) < 17);
	CHECK(controlled.WholeShare(1, 600) == 100 && controlled.Way(4, 600, 1) < 14.2 && controlled.Megabytes(4, 600) > 0.95);
	CHECK(faster.WholeShare(1, 600) == 100 && faster.Way(1, 600, 1) < 14 && faster.Megabytes(1, 600) > 1.219);
	// What the app says about the time on the way is right, though the clocks have nothing to do with each other.
	for (uint32_t i = 10; i <= 590; i++) {
		const auto way = static_cast<int64_t>(controlled.fates[i].whole - controlled.fates[i].started);
		CHECK(std::abs(way - static_cast<int64_t>(controlled.fates[i].way_us)) < 200);
	}
}

void GoalLossInRuns() {
	constexpr uint32_t RUNS  = 20;
	double             whole = 0, extra = 0, least = 100, size = 0, strict = 0;
	for (uint32_t seed = 1; seed <= RUNS; seed++) {
		RunSettings s;
		s.down           = Cable700();
		s.down.lost_runs = 0.012;
		s.up.lost_single = 0.012;
		s.seed           = seed;
		if (seed == 1) {
			const auto fixed = Run(s);
			Print("1.2 % in runs of 30, size fixed", fixed, 1, 600);
			// First sendings, second ones and answers together are more than the network carries.
			Goal("1.22 MB at 700 Mbit/s, 1.2 % lost in runs: 99 % whole before the next is due", fixed.WholeShare(1, 600) >= 99);
		}
		s.control    = true;
		const auto o = Run(s);
		if (seed <= 3) {
			Print("1.2 % in runs of 30, size by the rate", o, 1, 600);
		}
		whole += o.WholeShare(1, 600) / RUNS;
		strict += o.WholeShare(1, 600, true) / RUNS;
		least = std::min(least, o.WholeShare(1, 600));
		extra += o.Extra() / RUNS;
		size += o.Megabytes(1, 600) / RUNS;
	}
	std::printf("  together, %u pictures of %.3f MB: %.2f %% whole before the next is due (worst run %.2f), %.2f %% within one period, %.2f %% extra\n",
	            RUNS * 600, size, whole, least, strict, extra);
	Goal("size by the rate, 1.2 % lost in runs: 99 % whole before the next is due", whole >= 99);
	Goal("size by the rate, 1.2 % lost in runs: under 15 % extra data", extra < 15);
	CHECK(whole >= 98.8 && extra < 14 && size > 0.72);
}

void GoalRateFalls() {
	RunSettings s;
	s.pictures = 1500;
	s.control  = true;
	s.down     = Cable700();
	s.weather  = [](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.mbit = picture > 300 && picture <= 420 ? 300 : 700; };
	const auto o = Run(s);
	Print("before", o, 61, 300);
	Print("300 Mbit/s, first 10 pictures", o, 301, 310);
	Print("300 Mbit/s, the rest of 2 s", o, 311, 420);
	Print("700 again", o, 421, 1500);
	const double before = o.Megabytes(200, 300);
	uint32_t     back   = 421;
	while (back < 1500 && o.fates[back].bytes < before * 1e6 * 0.95) {
		back++;
	}
	uint64_t gap = 0;
	for (uint64_t i = 301, last = o.fates[300].shown; i <= 420; i++) {
		if (o.fates[i].shown != 0) {
			gap  = std::max(gap, o.fates[i].shown - last);
			last = o.fates[i].shown;
		}
	}
	const double back_s = (back - 420) / 60.0;
	std::printf("  back at 95 %% of the size after %.1f s; longest time from one picture to the next %.1f ms\n", back_s, static_cast<double>(gap) / 1000);
	for (uint32_t i = 300; i <= 307; i++) {
		const auto& f = o.fates[i];
		std::printf("    picture %u: %.3f MB, %s after %.1f ms\n", i, f.bytes / 1e6, f.whole != 0 ? "whole" : f.shown != 0 ? "with holes" : "not shown",
		            f.shown != 0 ? static_cast<double>(f.shown - f.started) / 1000 : 0.0);
	}
	Goal("rate falls: pictures keep coming, smaller, no growing delay", gap < 60000 && o.Way(306, 420, 1) < 14.5 && o.WholeShare(306, 420) == 100);
	Goal("rate falls: back up within 10 s", back_s <= 10);
	CHECK(gap < 60000 && o.WholeShare(306, 420) == 100 && o.Way(306, 420, 1) < 14.5 && o.Megabytes(311, 420) > 0.33 && back_s <= 8);
}

void GoalDark() {
	RunSettings s;
	s.pictures = 900;
	s.control  = true;
	s.down     = Cable700();
	s.weather  = [](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& up) { down.dark = up.dark = picture > 300 && picture <= 318; };
	const auto o = Run(s);
	Print("after 300 ms in which everything was lost", o, 319, 900);
	uint32_t first = 319;
	while (first < 900 && o.fates[first].whole == 0) {
		first++;
	}
	uint32_t back = 319;
	while (back < 900 && o.fates[back].bytes < o.Megabytes(200, 300) * 1e6 * 0.95) {
		back++;
	}
	std::printf("  first whole picture: number %u after it, %.3f MB; back at 95 %% of the size after %.1f s\n", first - 318, o.fates[first].bytes / 1e6,
	            (back - 318) / 60.0);
	Goal("everything lost for 300 ms: goes on by itself", first <= 320 && o.WholeShare(320, 900) == 100);
	CHECK(first <= 320 && o.WholeShare(320, 900) == 100 && back < 318 + 8 * 60);
}

// Networks that carry everything, but not evenly: no reason to ask for what is on its way, nor to make the pictures smaller.
void Unrest() {
	RunSettings s;
	s.control   = true;
	s.down.mbit = 1000;
	const auto run = [&](const char* name, double least_whole = 99.8, double most_extra = 10) {
		const auto o = Run(s);
		Print(name, o, 1, s.pictures);
		CHECK(o.WholeShare(1, s.pictures) >= least_whole && o.least == s.coded_bytes && o.Extra() < most_extra);
	};
	for (const uint32_t clump: {1000u, 1800u, 3000u, 4000u}) {
		s.down.clump_us = clump;
		run(("handed over every " + std::to_string(clump) + " us").c_str());
	}
	s.down.clump_us = 0;
	for (const double ppm: {-1000.0, 300.0, 1000.0}) {
		s.app_ppm = ppm;
		run(("the app's clock runs off by " + std::to_string(static_cast<int>(ppm)) + " ppm").c_str());
	}
	s.app_ppm = 0;
	for (const uint32_t unrest: {1500u, 4000u}) {
		s.down.unrest_us = unrest;
		run(("up to " + std::to_string(unrest) + " us of unrest").c_str(), 99.5); // until it is known how long the pauses are
	}
	s.down.unrest_us = 0;
	s.weather        = [](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.delay_us = picture > 200 ? 2500 : 1500; };
	run("the way gets 1 ms longer");
	// And after a real shortage it comes back, also when the clocks drift apart.
	s.app_ppm  = 300;
	s.pictures = 1500;
	s.weather  = [](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.mbit = picture > 300 && picture <= 420 ? 300 : 1000; };
	const auto o = Run(s);
	Print("300 Mbit/s for 2 s, clock off by 300 ppm, after", o, 1300, 1500);
	CHECK(o.least < 500000 && o.Megabytes(1300, 1500) > 1.219);
}

// Titles do not draw evenly. That is no fault of the network, and no picture is lost by it.
void UnevenTitles() {
	RunSettings s;
	s.control   = true;
	const auto run = [&](const char* name, double least_bytes) {
		const auto o = Run(s);
		Print(name, o, 1, s.pictures);
		CHECK(o.Holed(1, s.pictures) == 0 && o.Never(1, s.pictures) == 0 && o.Megabytes(1, s.pictures) * 1e6 >= least_bytes);
	};
	s.late = [](uint32_t picture) { return picture % 2 == 0 ? 0u : 4667u; };
	run("12.0 and 21.3 ms by turns", 1219999);
	s.down.mbit = 700;
	for (const uint32_t late: {8000u, 12000u}) {
		s.late = [late](uint32_t picture) { return Dice(picture).Below(late); };
		run(("up to " + std::to_string(late) + " us late, 700 Mbit/s").c_str(), 980000);
	}
}

// An app that asks at each refresh of its own screen, which has nothing to do with the title's pictures.
void Refreshes() {
	RunSettings s;
	s.control          = true;
	s.down.mbit        = 1000;
	s.down.lost_single = 0.01;
	for (const uint32_t hz: {60u, 72u, 90u, 120u, 144u}) {
		s.refresh_us = 1000000 / hz;
		double   holes = 0, most = 0, size = 0, way = 0;
		uint32_t runs = 0, never = 0;
		for (s.refresh_at = 0; s.refresh_at < s.refresh_us; s.refresh_at += s.refresh_us / 6 + 1) {
			const auto   o     = Run(s);
			const double share = 100.0 * o.Holed(1, s.pictures) / s.pictures;
			holes += share;
			most = std::max(most, share);
			size += o.Megabytes(1, s.pictures);
			way += o.Way(1, s.pictures, 0.5);
			never += o.Never(1, s.pictures);
			runs++;
		}
		std::printf("  1 %% lost singly, %3u Hz, %u phases: %.2f %% shown with holes (worst %.2f), %u of %u not shown, %.3f MB, shown after %.1f ms\n", hz, runs,
		            holes / runs, most, never, runs * s.pictures, size / runs, way / runs);
		// At the title's own speed some phases leave no time to mend: there a picture is left out now and then.
		CHECK(most < 2 && size / runs > 1.2 && never <= runs * s.pictures / (hz == 60 ? 20 : 200));
	}
}

// Less than the least size needs: fewer pictures, each soon, instead of all of them late.
void TooSlow() {
	for (const uint32_t mbit: {45u, 30u, 20u}) {
		RunSettings s;
		s.control  = true;
		s.pictures = 1500;
		s.down     = Cable700();
		s.weather  = [mbit](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.mbit = picture > 300 && picture <= 900 ? mbit : 700; };
		const auto o = Run(s);
		Print((std::to_string(mbit) + " Mbit/s for 10 s, from 2 s on").c_str(), o, 421, 900);
		Print("  700 again, from 1 s on", o, 961, 1500);
		const double one = 85000 * 8.0 / mbit / 1000; // ms that one picture takes at this rate
		CHECK(o.left_out > 50 && o.Never(421, 900) < 330 && o.Way(421, 900, 0.99) < one + 28 && o.WholeShare(961, 1500) == 100);
	}
}

// A network that carries nearly as much as the least size needs: the queue that comes of it slowly does not stay. And a way that only
// becomes longer is no queue.
void FullQueue() {
	struct One {
		uint32_t hz;
		double   mbit;
	};
	for (const One one: {One {60, 50.2}, {72, 60.3}, {72, 61.2}, {90, 73.1}, {90, 75.4}, {90, 76.5}, {120, 87}, {120, 99}, {120, 108}}) {
		RunSettings s;
		s.control    = true;
		s.pictures   = one.hz * 20;
		s.period_us  = 1000000 / one.hz;
		s.down.mbit  = one.mbit;
		const auto     o    = Run(s);
		const uint32_t from = s.pictures / 2;
		const double   out  = 100.0 * o.Never(from, s.pictures) / (s.pictures - from + 1);
		std::printf("  %3u a second at %5.1f Mbit/s: shown after %.1f ms, 99 %% %.1f, %.1f %% not shown\n", one.hz, one.mbit, o.Way(from, s.pictures, 0.5),
		            o.Way(from, s.pictures, 0.99), out);
		CHECK(o.Way(from, s.pictures, 0.5) < 25 && o.Way(from, s.pictures, 0.99) < 40 && out < 22);
	}
	for (const uint32_t bytes: {60000u, 1220000u}) {
		RunSettings s;
		s.control     = true;
		s.pictures    = 1200;
		s.coded_bytes = bytes;
		s.down.mbit   = 1000;
		s.weather     = [](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& up) { down.settings.delay_us = up.settings.delay_us = picture > 300 ? 11500 : 1500; };
		const auto o  = Run(s);
		std::printf("  the way becomes 20 ms longer there and back, %u bytes: %u left out, %.3f MB at the end\n", bytes, o.left_out, o.Megabytes(1100, 1200));
		CHECK(o.left_out <= 4 && o.Megabytes(1100, 1200) * 1e6 > bytes * 0.99);
	}
}

// Less than the least size needs, for a minute: no queue stays, however many pictures come. Also when it is so from the start, and nobody ever saw
// how short the way is.
void SlowNetworks() {
	for (const bool from_start: {false, true}) {
		for (const uint32_t hz: {60u, 72u, 90u, 120u}) {
			std::printf("  %3u a second, slow %s, on the way in the last 30 s of 60:", hz, from_start ? "from the start" : "after 5 s");
			for (const uint32_t mbit: {12u, 16u, 20u, 24u, 30u, 34u, 40u}) {
				RunSettings s;
				s.control   = true;
				s.pictures  = hz * 60;
				s.period_us = 1000000 / hz;
				s.down.mbit = from_start ? mbit : 700;
				s.weather   = [=](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.mbit = from_start || picture > hz * 5 ? mbit : 700; };
				const auto   o     = Run(s);
				const double one   = 96000 * 8.0 / mbit / 1000; // ms that one takes, with its facts
				const double way   = o.Way(hz * 30, s.pictures, 0.5);
				const double shown = (hz * 30 - o.Never(hz * 30 + 1, s.pictures)) / 30.0;
				std::printf(" %u Mbit/s %.0f ms (%.0f a second)", mbit, way, shown);
				CHECK(way < one + 12 && o.Way(hz * 30, s.pictures, 0.99) < one * 1.5 + 20 && shown > 0.65 * std::min<double>(hz, 1000 / one));
			}
			std::printf("\n");
		}
	}
}

// The way is longer for some of each second, as Wi-Fi does it, and the network carries everything: so do the pictures.
void Spells() {
	for (const uint32_t hz: {60u, 90u, 120u}) {
		for (const uint32_t ms: {100u, 300u, 500u}) {
			std::printf("  %3u a second, the way longer for %u ms of each second:", hz, ms);
			for (const uint32_t longer: {9000u, 12000u, 25000u}) {
				RunSettings s;
				s.control        = true;
				s.pictures       = hz * 30;
				s.period_us      = 1000000 / hz;
				s.down.mbit      = 2000;
				s.down.longer_us = longer;
				s.down.longer_ms = ms;
				const auto o     = Run(s);
				std::printf(" %u ms: %.1f %% of the size, %u left out;", longer / 1000, o.Megabytes(1, s.pictures) / 1.22 * 100, o.left_out);
				CHECK(o.Megabytes(1, s.pictures) > 1.22 * 0.96 && o.least > 60000 && o.left_out <= 12);
			}
			std::printf("\n");
		}
	}
}

// The network gives almost nothing for half a second, on ways as they are between houses: afterwards the size comes back.
void Dips() {
	for (const uint32_t hz: {60u, 90u, 120u}) {
		std::printf("  %3u a second, once down to a tenth and less, MB before and 15 s after:", hz);
		for (const uint32_t way_us: {1500u, 8000u, 12000u}) {
			for (const double left: {0.05, 0.1}) {
				RunSettings s;
				s.control       = true;
				s.pictures      = hz * 25;
				s.period_us     = 1000000 / hz;
				s.down.mbit     = 1200;
				s.down.delay_us = s.up.delay_us = way_us;
				s.weather       = [=](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.mbit = picture > hz * 5 && picture <= hz * 11 / 2 ? 1200 * left : 1200; };
				const auto   o      = Run(s);
				const double before = o.Megabytes(hz * 4, hz * 5);
				const double after  = o.Megabytes(hz * 20, hz * 21);
				std::printf(" %.1f ms %.3f, %.3f;", way_us / 1000.0, before, after);
				CHECK(after > before * 0.7);
			}
		}
		std::printf("\n");
	}
}

// A sending thread that wakes late. What it has missed goes out little by little.
void LateCallers() {
	struct One {
		uint32_t hz, late_us;
		double   mbit;
		size_t   queue_bytes, most_at_once;
		uint32_t bytes      = 1220000;
		uint64_t overflowed = 0;
	};
	for (const One one: {One {60, 150, 2500, 1000000, 33000}, {120, 150, 2500, 1000000, 48000}, {60, 450, 2500, 1000000, 70000}, {120, 450, 2500, 1000000, 120000},
	                     {60, 150, 1000, 32000, 33000, 1220000, 100}, {60, 150, 2500, 32000, 33000}, {120, 100, 1000, 32000, 33000, 600000, 20}}) {
		RunSettings s;
		s.control          = true;
		s.pictures         = 900;
		s.period_us        = 1000000 / one.hz;
		s.late_us          = one.late_us;
		s.coded_bytes      = one.bytes;
		s.down.mbit        = one.mbit;
		s.down.queue_bytes = one.queue_bytes;
		const auto o       = Run(s);
		std::printf("  %3u a second, up to %u us late, %4.0f Mbit/s, queue %4zu KB: %zu bytes at once at most, %llu pieces overflowed, %.3f MB, whole %.2f %%, after %.1f ms\n",
		            one.hz, one.late_us, one.mbit, one.queue_bytes / 1000, o.at_once, static_cast<unsigned long long>(o.overflowed), o.Megabytes(1, 900),
		            o.WholeShare(1, 900), o.Way(1, 900, 0.5));
		CHECK(o.at_once <= one.most_at_once && o.overflowed <= one.overflowed && o.WholeShare(1, 900) > 99.8 && o.Megabytes(1, 900) * 1e6 > one.bytes * 0.999);
	}
}

// A title that takes all of the host's processors: the thread that sends often comes some ms late, and pictures come in clumps besides. What waited for this machine did not wait for the network,
// which has room for all of it here. A network that has none is still found out.
void BusyHost() {
	const auto clumps = [](uint32_t picture) { return picture % 2 == 0 ? 0u : 15600u; }; // two within 1 ms, and then none for 32
	for (const bool even: {true, false}) {
		for (const uint32_t stall_us: {4000u, 8000u, 14000u}) {
			for (const double mbit: {1000.0, 400.0}) {
				RunSettings s;
				s.control     = true;
				s.pictures    = 1800;
				s.coded_bytes = 691200;
				s.facts_bytes = 100;
				s.stalls      = 40;
				s.stall_us    = stall_us;
				s.down.mbit   = mbit;
				s.late        = even ? std::function<uint32_t(uint32_t)>() : clumps;
				const auto o  = Run(s);
				std::printf("  %s, late by up to %2u ms, %4.0f Mbit/s: %5.1f %% of the size, at the end %5.1f, %u left out; %s\n", even ? "even  " : "clumps", stall_us / 1000, mbit, o.Megabytes(1, 1800) / 0.6912 * 100,
				            o.Megabytes(1500, 1800) / 0.6912 * 100, o.left_out, o.status.c_str());
				if (mbit > 900) {
					CHECK(o.Megabytes(1, 1800) > 0.6912 * 0.99 && o.left_out == 0);
				} else {
					CHECK(o.Megabytes(1500, 1800) < 0.6912 * 0.85);
				}
			}
		}
	}
}

// Beside a title there may be little memory, and an app's device may have little. Pictures become so small that they fit, at once, and big again
// when there is more. Nothing freezes.
void SmallRooms() {
	const auto run = [](const char* whose, int64_t room, double lost, uint32_t refresh_us) {
		RunSettings s;
		s.control          = true;
		s.pictures         = 3000;
		s.down.mbit        = 1000;
		s.down.lost_single = s.up.lost_single = lost;
		s.refresh_us       = refresh_us;
		s.room_until       = 1200;
		const bool app     = whose[0] == 'a';
		(app ? s.app_room : s.host_room) = room;
		std::string status;
		const auto  o = Run(s);
		s.pictures    = 1100;
		status        = Run(s).status;
		std::printf("  the %-4s has %.1f MB, %.0f %% lost, %s: %u of 1100 not shown (%llu had no room), longest gap %.0f ms, %.3f MB; with more %.3f MB\n    %s\n", whose,
		            static_cast<double>(room) / 1e6, lost * 100, refresh_us != 0 ? "each refresh" : "at once", o.Never(1, 1100),
		            static_cast<unsigned long long>(o.receiver.no_room + o.sender.no_room), o.Gap(1, 1100), o.Megabytes(100, 1100), o.Megabytes(2900, 3000), status.c_str());
		CHECK(o.Gap(1, 1100) < 101 && o.receiver.no_room + o.sender.no_room <= 6 && o.Megabytes(2900, 3000) > 1.15);
		CHECK(o.Megabytes(100, 1100) * 1e6 > static_cast<double>(room) / 5 && status.find(app ? "the app has no memory" : "no memory for more here") != std::string::npos);
		CHECK(lost > 0 || o.Never(1, 1100) <= 6);
	};
	for (const int64_t room: {600000, 800000, 1300000, 2000000}) {
		run("app", room, 0, 0);
		run("app", room, 0.01, 0);
		run("app", room, 0, 11111);
	}
	for (const int64_t room: {600000, 1040000, 1200000, 1240000, 1300000, 1500000}) {
		run("host", room, 0, 0);
	}

	// A Reserve that fails keeps nothing, and what it says is right.
	PictureSender   sender({});
	PictureReceiver receiver({});
	const size_t    none[2] = {sender.MemoryBytes(), receiver.MemoryBytes()};
	const uint32_t  all     = receiver.RoomNow();
	g_room                  = 1500000;
	CHECK(!sender.Reserve(900, 18000) && !receiver.Reserve(900, 18000) && sender.MemoryBytes() == none[0] && receiver.MemoryBytes() == none[1] && g_room == 1500000);
	CHECK(receiver.RoomNow() > 400 && receiver.RoomNow() < 600);
	const uint32_t said = receiver.RoomNow();
	CHECK(receiver.Reserve(said / 2, 0) && receiver.RoomNow() == said && sender.RoomNow().of == PictureRoom::Of::Nobody);
	g_room = INT64_MAX;
	CHECK(receiver.Reserve(900, 18000) && receiver.RoomNow() == all);

	// The host does not begin a picture that the app has no room for, from the agreement on, and keeps to what the reports say.
	Joined        j;
	Buffer        buffer {};
	PictureSender agreed({.app_room = 100});
	CHECK(agreed.Begin(Pictures().Make(1, 200000, 0), 0, {}) == Begun::AppNoRoom && agreed.Number() == 0 && agreed.NextDue() == NEVER);
	const auto room = agreed.RoomNow();
	CHECK(room.of == PictureRoom::Of::App && agreed.Begin(Pictures().Make(1, room.bytes, 0), 0, {}) == Begun::Yes && room.bytes > 120000);
	Reports reports;
	Opened  opened;
	reports.stamp_us = 1;
	reports.room     = 50;
	const size_t size = j.app_end.Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Report), buffer, WriteReports(reports, DatagramEnd::BodyOf(buffer)));
	CHECK(j.host_end.Open(std::span<uint8_t>(buffer).first(size), opened));
	agreed.Receive(1, opened);
	CHECK(agreed.RoomNow().bytes < room.bytes / 2 + 2000 && agreed.RoomNow().bytes > room.bytes / 3);
}

// Two apps get the same datagrams. The thread of one takes them as they come, that of the other is away for half of the time, up to 9 ms at once. When its system says when each one came, both say the same
// of the network to the last number, whatever that is like. When it does not, the late one takes itself for the network.
void LateReceivers() {
	constexpr uint32_t PERIOD = 11111, PICTURES = 120;
	struct Kept {
		uint64_t             came;
		Header               header;
		std::vector<uint8_t> body;
	};
	struct Way {
		const char*     name;
		NetworkSettings down;
	};
	const auto say = [&](const Way& way, bool stamps) {
		Joined                                           j;
		PictureReceiver                                  late({});
		MadeUpNetwork                                    down(way.down, 5);
		Dice                                             dice(7);
		std::array<std::map<uint32_t, PictureReport>, 2> said;
		std::vector<Kept>                                waiting;
		Buffer                                           buffer;
		uint64_t                                         away_from = 0, away_to = 0;
		const auto                                       says = [&](size_t who, PictureReceiver& receiver, uint64_t now) {
			while (const size_t size = receiver.Next(now, j.app_end, buffer)) {
				Opened  opened;
				Reports reports;
				CHECK(j.host_end.Open(std::span<uint8_t>(buffer).first(size), opened));
				if (opened.header.kind == static_cast<uint8_t>(PictureKind::Report)) {
					CHECK(ReadReports(opened.body, reports));
					for (size_t i = 0; i < reports.count; i++) {
						said[who].emplace(reports.list[i].picture, reports.list[i]);
					}
				}
				if (who == 0) {
					j.sender.Receive(now, opened);
				}
			}
		};
		for (uint64_t now = 1; now < uint64_t {PERIOD} * PICTURES; now += 50) {
			if (now / PERIOD >= j.sender.Number()) {
				CHECK(Begins(j.sender, Pictures().Make(j.sender.Number() + 1, 250000, 5000), now, PERIOD));
			}
			while (const size_t size = j.sender.Next(now, j.host_end, buffer)) {
				down.Send(now, std::span<const uint8_t>(buffer).first(size));
			}
			for (uint64_t came = down.NextAt(); came <= now; came = down.NextAt()) {
				Opened opened;
				CHECK(j.app_end.Open(down.Arrive(now, buffer), opened));
				opened.came_us = came;
				j.receiver.Receive(now, opened);
				waiting.push_back({came, opened.header, {opened.body.begin(), opened.body.end()}});
			}
			says(0, j.receiver, now);
			if (now >= away_to) {
				away_from = now + 1000 + dice.Below(8000);
				away_to   = away_from + 1000 + dice.Below(8000);
			}
			if (now < away_from) {
				for (const auto& one: waiting) {
					late.Receive(now, {one.header, one.body, stamps ? one.came : 0});
				}
				waiting.clear();
				says(1, late, now);
			}
		}
		uint32_t both = 0, same = 0, waited = 0;
		for (const auto& [number, a]: said[0]) {
			const auto found = said[1].find(number);
			if (found == said[1].end()) { // the last ones
				continue;
			}
			const auto& b = found->second;
			both++;
			same += a.whole == b.whole && a.lost == b.lost && a.waited_us == b.waited_us && a.behind_us == b.behind_us && a.arrived_us == b.arrived_us && a.arrived_bytes == b.arrived_bytes && a.on_way_us == b.on_way_us ? 1 : 0;
			waited += b.waited_us > b.behind_us + 800 ? 1 : 0;
		}
		std::printf("  %-12s %s: %u of %u pictures the same, %u waited as the late one says\n", way.name, stamps ? "with times   " : "without times", same, both, waited);
		CHECK(both > PICTURES - 5 && (stamps ? same == both : same < both / 2));
	};
	for (const Way& way: {Way {"1000 Mbit/s", {.mbit = 1000, .unrest_us = 300}}, {"300 Mbit/s", {.mbit = 300, .unrest_us = 300}}, {"in clumps", {.mbit = 1000, .unrest_us = 300, .clump_us = 4000}}}) {
		say(way, true);
		say(way, false);
	}
}

// Whatever is due at the same moment, what goes out at once is little enough for a small queue on the way.
void AtOnce() {
	struct One {
		const char* name;
		uint32_t    hz;
		double      single, runs;
		uint32_t    most_wakes; // a second
	};
	for (const One one: {One {"60 a second", 60, 0, 0, 7000}, {"60 a second, 3 % in runs", 60, 0, 0.03, 8000}, {"60 a second, 10 % singly", 60, 0.1, 0, 13000},
	                     {"120 a second", 120, 0, 0, 14000}, {"120 a second, 1 % singly", 120, 0.01, 0, 16000}}) {
		RunSettings s;
		s.control          = true;
		s.period_us        = 1000000 / one.hz;
		s.down.mbit        = 2500;
		s.down.lost_single = s.up.lost_single = one.single;
		s.down.lost_runs   = one.runs;
		const auto   o     = Run(s);
		const double wakes = static_cast<double>(o.wakes) / (static_cast<double>(s.pictures) * s.period_us / 1e6);
		std::printf("  %-26s %.3f MB: %zu bytes at once at most, the sender wakes %.0f times a second\n", one.name, o.Megabytes(1, s.pictures), o.at_once, wakes);
		CHECK(o.at_once <= 16384 && wakes < one.most_wakes);
	}
}

// A title that is faster than it said, and networks that are always full: whatever happens, pictures are shown.
void Starving() {
	for (const uint32_t hz: {66u, 72u, 80u, 85u, 90u, 120u}) {
		RunSettings s;
		s.control    = true;
		s.pictures   = 1800;
		s.period_us  = 1000000 / hz;
		s.told_us    = 16667;
		s.down       = Cable700();
		const auto o = Run(s);
		Print(("told 60 a second, runs " + std::to_string(hz)).c_str(), o, 1, 1800);
		std::printf("    longest time without a new picture %.1f ms\n", o.Gap(1, 1800));
		CHECK(o.Never(1, 1800) <= 10 && o.Gap(1, 1800) < 40 && o.WholeShare(30, 1800) == 100);
	}
	{ // Too little even for every other picture of the least size.
		RunSettings s;
		s.control  = true;
		s.pictures = 900;
		s.down     = Cable700();
		s.weather  = [](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.mbit = picture > 300 ? 15 : 700; };
		const auto o = Run(s);
		std::printf("  15 Mbit/s: %u of 480 shown, longest time without a new picture %.0f ms\n", 480 - o.Never(421, 900), o.Gap(421, 900));
		CHECK(o.Gap(421, 900) < 150);
	}
	{ // Too little too, and a small queue, so that pieces are lost instead of late: a picture needs the time of several to be mended.
		RunSettings s;
		s.control          = true;
		s.pictures         = 1800;
		s.period_us        = 8333;
		s.coded_bytes      = 380000;
		s.down.mbit        = 92;
		s.down.queue_bytes = 22000;
		s.down.unrest_us   = 1900;
		s.down.lost_runs   = 0.009;
		s.down.delay_us = s.up.delay_us = 2400;
		s.weather          = [](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.mbit = picture > 300 ? 38 : 92; };
		const auto o       = Run(s);
		std::printf("  120 a second, 38 Mbit/s, small queue: %u of 1500 shown, longest time without a new picture %.0f ms\n", 1500 - o.Never(301, 1800), o.Gap(301, 1800));
		CHECK(o.Gap(301, 1800) < 250);
	}
	// A queue that all pieces wait in alike shows only in the round trip.
	for (const bool other_way: {false, true}) {
		RateControl    rate({});
		const uint32_t most  = rate.Bytes();
		double         queue = 0; // us
		uint64_t       now = 0, sum = 0;
		uint32_t       last_small = 0, number = 0;
		for (uint32_t i = 1; i <= 1200; i++) {
			queue               = i == 100 ? 11000 : queue; // from here on, by itself for ever: the network carries just what was asked
			const bool     out  = rate.LeaveOut(now += 16667);
			const uint32_t size = out ? 0 : rate.Bytes();
			sum += size;
			last_small = size < most ? i : last_small;
			queue      = other_way ? queue : std::max(0.0, queue - 16667.0 * (most - size) / most);
			if (out) {
				continue;
			}
			rate.Sent(now, ++number, size, 0);
			const auto us = static_cast<uint32_t>(queue);
			rate.Reported(now + 15000, {.picture = number, .whole = true, .usable = true, .pieces = 900, .here = 900, .waited_us = us, .behind_us = us, .arrived_us = 10833,
			                            .arrived_bytes = size, .trip_us = 3000 + us, .queue_us = us});
		}
		std::printf("  round trip 11 ms longer from picture 100 on, %s: %.0f ms left, last picture left out %u, %.1f %% of the bytes\n",
		            other_way ? "another way" : "a full queue", queue / 1000, last_small, 100.0 * static_cast<double>(sum) / (1200.0 * most));
		CHECK((other_way || queue < 8400) && last_small > 100 && last_small < 400 && sum > uint64_t {most} * 1200 / 100 * 95);
	}
}

// The clock as threads see it: up to 0.3 ms back and forth.
void ShakyClock() {
	RunSettings s;
	s.control        = true;
	s.down           = Cable700();
	s.down.lost_runs = 0.012;
	s.shaky_us       = 300;
	const auto o     = Run(s);
	Print("1.2 % in runs, each time up to 0.3 ms early", o, 1, 600);
	CHECK(o.WholeShare(1, 600) >= 98.5 && o.Megabytes(1, 600) > 0.7);
}

// The time that is left to mend follows what there is to mend.
void Shares() {
	const auto run = [](const char* name, const std::function<void(RunSettings&)>& set) {
		RunSettings s;
		s.control  = true;
		s.pictures = 1200;
		s.down     = Cable700();
		set(s);
		const auto o = Run(s);
		uint32_t   sum = 0;
		for (uint32_t i = 601; i <= 1200; i++) {
			sum += o.fates[i].percent;
		}
		const double share = sum / 600.0;
		std::printf("  %-40s over %.1f %% of the time, %.3f MB, whole %.2f %%\n", name, share, o.Megabytes(601, 1200), o.WholeShare(601, 1200));
		return std::array<double, 3> {share, o.Megabytes(601, 1200), o.WholeShare(601, 1200)};
	};
	const auto calm = run("nothing lost, 700 Mbit/s", [](RunSettings&) {});
	CHECK(calm[0] == 72 && calm[1] > 0.99 && calm[2] == 100);
	const auto enough = run("nothing lost, 1000 Mbit/s", [](RunSettings& s) { s.down.mbit = 1000; });
	CHECK(enough[0] == 65 && enough[1] > 1.219 && enough[2] == 100);
	const auto far = run("1.2 % in runs, 4 ms one way", [](RunSettings& s) {
		s.down.lost_runs = 0.012;
		s.down.delay_us = s.up.delay_us = 4000;
	});
	CHECK(far[0] < 57);
	double whole = 0, share = 0, size = 0;
	for (uint64_t seed = 1; seed <= 6; seed++) {
		const auto o = run("1 % singly, unrest, disorder, doubles", [seed](RunSettings& s) {
			s.down.lost_single = 0.01;
			s.down.unrest_us   = 400;
			s.down.disorder    = 0.02;
			s.down.disorder_us = 300;
			s.down.doubled     = 0.01;
			s.up               = s.down;
			s.up.mbit          = 0;
			s.seed             = seed;
		});
		share += o[0] / 6;
		size += o[1] / 6;
		whole += o[2] / 6;
	}
	std::printf("  together: over %.1f %%, %.3f MB, whole %.2f %%\n", share, size, whole);
	CHECK(whole > 98 && size > 0.77);
	// Where the network is the limit, a spell of losses now and then is enough; when they stop, the pictures get the time back.
	const auto spells = [](uint32_t until) {
		return [until](RunSettings& s) {
			s.weather = [until](uint32_t picture, MadeUpNetwork& down, MadeUpNetwork& /*up*/) { down.settings.lost_single = picture <= until && picture % 60 == 0 ? 0.05 : 0; };
		};
	};
	CHECK(run("5 % of a picture each second, 700 Mbit/s", spells(1200))[0] < 62);
	const auto again = run("the same until 6 s before", spells(240));
	CHECK(again[0] == 72 && again[2] == 100);
}

// A device on the way whose queue holds 14 datagrams.
void SmallQueue() {
	RunSettings s;
	s.control          = true;
	s.down.mbit        = 1000;
	s.down.queue_bytes = 20000;
	const auto o       = Run(s);
	Print("1000 Mbit/s with a queue of 20 KB", o, 1, 600);
	CHECK(o.overflowed == 0 && o.WholeShare(1, 600) == 100 && o.wakes < 600 * 110);
	std::printf("    the sender wakes %.0f times a second\n", static_cast<double>(o.wakes) / 10);
}

void OtherNetworks() {
	RunSettings s;
	const auto  run = [&](const char* name, double least_whole) {
		const auto o = Run(s);
		Print(name, o, 1, s.pictures);
		CHECK(o.WholeShare(1, s.pictures) >= least_whole);
	};
	s.control          = true;
	s.down             = Cable700();
	s.down.unrest_us   = 400;
	s.down.disorder    = 0.02;
	s.down.disorder_us = 300;
	s.down.doubled     = 0.01;
	s.up               = s.down;
	run("unrest, disorder, doubles", 99.5);
	s.down.lost_single = 0.01;
	s.up.lost_single   = 0.01;
	run("and 1 % lost singly", 97.5);
	s.down           = Cable700();
	s.up             = {};
	s.down.lost_runs = 0.03;
	s.up.lost_single = 0.03;
	run("3 % in runs of 30", 97);
	s.down.lost_runs = 0.012;
	s.up.lost_single = 0.012;
	s.sleep_us       = 1000;
	run("1.2 % in runs, the sender wakes each 1 ms", 96);
	s.sleep_us    = 100;
	s.coded_bytes = 126000;
	s.facts_bytes = 100;
	run("a small picture, 1.2 % in runs", 98);
	s.coded_bytes = 1220000;
	s.facts_bytes = 18000;
	s.period_us   = 8333;
	s.pictures    = 1200;
	run("120 a second, 1.2 % in runs", 90);
	s.down      = Cable700();
	s.down.mbit = 90;
	s.period_us = 16667;
	s.pictures  = 600;
	run("90 Mbit/s", 95);
}

} // namespace

int main(int argc, char** argv) {
	SomeOfThem some(argc, argv);
	const std::pair<const char*, void (*)()> tests[] = {
		{"datagrams", Datagrams},
		{"replays", Replays},
		{"sending", Sending},
		{"answering", Answering},
		{"waiting", Waiting},
		{"receiving", Receiving},
		{"other senders", OtherSenders},
		{"rates", Rates},
		{"sounds", Sounds},
		{"states", States},
		{"greetings", Greetings},
		{"rubbish", Rubbish},
		{"messages", Messages},
		{"figures", Figures},
		{"library", Libraries},
		{"on one machine", OnOneMachine},
		{"short presses", ShortPresses},
		{"turned by all", TurnedByAll},
		{"earlier times", EarlierTimes},
		{"no room", NoRoom},
		{"groups", Groups},
		{"goal no loss", GoalNoLoss},
		{"goal loss in runs", GoalLossInRuns},
		{"goal rate falls", GoalRateFalls},
		{"goal dark", GoalDark},
		{"unrest", Unrest},
		{"uneven titles", UnevenTitles},
		{"refreshes", Refreshes},
		{"too slow", TooSlow},
		{"full queue", FullQueue},
		{"slow networks", SlowNetworks},
		{"dips", Dips},
		{"spells", Spells},
		{"small rooms", SmallRooms},
		{"at once", AtOnce},
		{"late receivers", LateReceivers},
		{"late callers", LateCallers},
		{"busy host", BusyHost},
		{"how long it took", HowLongItTook},
		{"starving", Starving},
		{"shaky clock", ShakyClock},
		{"shares", Shares},
		{"small queue", SmallQueue},
		{"other networks", OtherNetworks},
	};
	for (const auto& [name, test]: tests) {
		if (some.Next(name)) {
			test();
		}
	}
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
