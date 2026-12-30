// Pictures that wait for their time: made-up titles over made-up networks, through the same Feed as in the app, in a time that is made up as well. How many come to the screen at their time, and
// what that costs, before and after.
#include "session/feed.h"
#include "session/pacer.h"
#include "transport/sleeper.h"

#include "made-up-network.h"
#include "pads-check.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace KytyLink;

namespace {

constexpr uint64_t SECOND = 1000000;
constexpr uint64_t BEGIN  = 4290 * SECOND; // (the lowest 32 bits of this clock run over 5 s later: in every case)
constexpr uint64_t STEP   = 100; // how finely the time goes on

// ---- A title and its way here

struct Title {
	double   rate      = 60;    // pictures a second, as they are due
	bool     generated = false; // every other one is made between two: that one is ready in time, and the title's own come later than that
	uint32_t late_from = 2000;  // by so much
	uint32_t late_to   = 12000;
	double   screen    = 0; // the host's own screen takes one only at its refreshes; 0: whenever it comes
	bool     says      = true;  // when they are due
	uint32_t count     = 2400;
};

// The network, and beside what MadeUpNetwork does: some pictures are held up for longer on their way than others.
struct Way {
	NetworkSettings network  = {.delay_us = 1000, .unrest_us = 300};
	uint32_t        stray_us = 0; // each by up to so much
	double          single   = 0; // and this share by 4 to 12 ms
};

struct Screen {
	double hz    = 280;
	bool   waits = false; // it refreshes by itself, and shows the newest; else when a picture comes, but no sooner than that after the last one
};

struct Picture {
	uint64_t due   = 0; // our clock
	uint64_t ready = 0;
	uint64_t whole = 0;
	uint64_t shown = 0; // handed to the screen
	uint64_t seen  = 0; // and it began with it; 0: never
};

struct Played {
	double   in_time = 0; // %: no more than 2 ms from the usual distance to the due time, or half a refresh and 0.5 ms where the screen waits
	double   half_ms = 0; // from due to seen: in the middle
	double   most_ms = 0; // and for all but one of 20
	double   mean_ms = 0;
	double   never   = 0; // %
	uint32_t shown   = 0;
	std::vector<Picture> all;
	PacedSum             sum;
};

double Within(std::vector<double> v, double share) {
	std::sort(v.begin(), v.end());
	return v.empty() ? 0 : v[std::min(v.size() - 1, static_cast<size_t>(static_cast<double>(v.size()) * share))];
}

std::vector<Picture> Made(const Title& title, uint64_t seed) {
	std::vector<Picture> all(title.count);
	Dice                 dice(seed);
	for (uint32_t i = 0; i < title.count; i++) {
		double at = static_cast<double>(BEGIN) + i * 1e6 / title.rate;
		if (title.screen != 0) {
			at = std::ceil(at * title.screen / 1e6) * 1e6 / title.screen;
		}
		all[i].due       = static_cast<uint64_t>(at);
		const bool made  = title.generated && i % 2 == 1;
		all[i].ready     = all[i].due + 2000 + dice.Below(400) + (title.generated && !made ? title.late_from + dice.Below(title.late_to - title.late_from + 1) : 0);
	}
	return all;
}

// Sends them as PictureSender does, each over 65 % of a picture's time and one behind the other, and shows them as the window does.
Played Play(const Title& title, const Way& way, const Screen& screen, Pacing pacing, uint64_t seed = 1, uint64_t ahead = 777 * SECOND) {
	constexpr uint32_t PACKETS = 40;
	constexpr uint32_t DRAW_US = 700; // from taking it until it is with the screen
	auto               feed    = std::make_unique<Feed>();
	Played             result;
	auto&              all     = result.all;
	const double       refresh = 1e6 / screen.hz;
	const auto         spread  = static_cast<uint64_t>(650000 / title.rate);
	MadeUpNetwork      network(way.network, seed);
	Dice               dice(seed + 1000);
	all                        = Made(title, seed);
	CHECK(feed->Prepare(100) == 100);
	feed->Begin({.session = 1, .width = 640, .height = 360, .picture_bytes = 60000, .picture_pieces = 100}, false, false);
	feed->ClocksAre(-static_cast<int64_t>(ahead), 1000);
	feed->Refreshes(static_cast<uint64_t>(refresh));
	feed->Paces(pacing);

	struct Head {
		uint32_t number;
		uint32_t piece;
		uint64_t began;
	};
	uint32_t                          sends = 0, piece = 0, sequence = 0;
	uint64_t                          began = 0, next_send = 0, busy = 0, last_seen = 0;
	std::array<uint8_t, MAX_DATAGRAM> into  = {}, datagram = {};
	std::array<uint8_t, MAX_BODY>     body  = {};
	std::array<uint8_t, 1024>         facts = {};
	const uint32_t                    end   = title.count;
	uint32_t                          last  = 0; // on the screen
	for (uint64_t now = BEGIN; now < all.back().ready + SECOND / 5; now += STEP) {
		while (sends < end && now >= std::max(all[sends].ready, next_send)) { // the pieces that are due
			if (piece == 0) {
				began                     = now;
				network.settings.delay_us = way.network.delay_us + dice.Below(way.stray_us + 1) + (dice.Happens(way.single) ? 4000 + dice.Below(8001) : 0);
			}
			const Head head {sends + 1, piece, began};
			std::memcpy(datagram.data(), &head, sizeof(head));
			network.Send(now, std::span(datagram).first(1200));
			next_send = began + spread * ++piece / (PACKETS + 1);
			if (piece > PACKETS) {
				piece = 0;
				sends++;
			}
		}
		for (auto got = network.Arrive(now, into); !got.empty(); got = network.Arrive(now, into)) {
			Head head {};
			std::memcpy(&head, got.data(), sizeof(head));
			auto&        p = all[head.number - 1];
			PictureFacts f {.frame = head.number, .coded_width = 640, .coded_height = 384, .flat_width = 640, .flat_height = 360, .code_us = 2000};
			if (title.says) {
				f.due_us = static_cast<uint32_t>(p.due + ahead);
			}
			const auto   size    = static_cast<uint32_t>(WritePictureFacts(f, {}, facts));
			const auto   started = static_cast<uint32_t>(head.began + ahead);
			const size_t at      = WritePieceHead({.picture = head.number, .piece = static_cast<uint16_t>(head.piece), .packets = PACKETS, .coarse = 1, .sent_so_far = static_cast<uint16_t>(head.piece + 1), .facts_bytes = size,
			                                       .started_us = started, .sent_us = started}, body);
			const size_t data    = head.piece == 0 ? size : 1000;
			std::copy_n(facts.begin(), head.piece == 0 ? data : 0, body.begin() + static_cast<ptrdiff_t>(at));
			feed->Receive(now, {.header = {.session = 1, .channel = Channel::Picture, .kind = static_cast<uint8_t>(PictureKind::First), .sequence = ++sequence}, .body = std::span<const uint8_t>(body).first(at + data)});
			p.whole = head.piece == PACKETS ? now : p.whole; // (order is kept and nothing is lost)
		}
		if (now < busy) {
			continue;
		}
		if (const auto* const picture = feed->TakePicture(now, now + static_cast<uint64_t>(refresh)); picture != nullptr) {
			auto& p = all[picture->number - 1];
			p.shown = now + DRAW_US;
			feed->Shown(picture->number, p.shown);
			result.shown++;
			if (screen.waits) {
				p.seen = static_cast<uint64_t>(std::ceil(static_cast<double>(p.shown) / refresh) * refresh);
				if (last != 0 && all[last - 1].seen == p.seen) {
					all[last - 1].seen = 0;
				}
			} else {
				p.seen = std::max(p.shown, last_seen + static_cast<uint64_t>(refresh));
			}
			last      = picture->number;
			last_seen = p.seen;
			busy      = p.shown;
		}
	}
	std::vector<double> after;
	for (size_t i = 60; i < all.size(); i++) { // (from when it knows the title)
		if (all[i].seen != 0) {
			after.push_back(static_cast<double>(all[i].seen) - static_cast<double>(all[i].due));
		}
	}
	const double middle = Within(after, 0.5);
	const double tight  = screen.waits ? refresh / 2 + 500 : 2000;
	const auto   pictures = static_cast<double>(all.size() - 60);
	result.in_time      = 100.0 * static_cast<double>(std::ranges::count_if(after, [&](double x) { return std::abs(x - middle) <= tight; })) / pictures;
	result.half_ms      = middle / 1000;
	result.most_ms      = Within(after, 0.95) / 1000;
	result.mean_ms      = std::accumulate(after.begin(), after.end(), 0.0) / static_cast<double>(std::max<size_t>(after.size(), 1)) / 1000;
	result.never        = 100 - 100.0 * static_cast<double>(after.size()) / pictures;
	result.sum          = feed->TakePaced();
	return result;
}

struct Three {
	Played off, automatic, even;
};

Three Compared(const char* name, const Title& title, const Way& way, const Screen& screen) {
	Three three {Play(title, way, screen, Pacing::Off), Play(title, way, screen, Pacing::Automatic), Play(title, way, screen, Pacing::Even)};
	std::printf("%-44s", name);
	for (const Played* r: {&three.off, &three.automatic, &three.even}) {
		std::printf(" | %5.1f %% %5.1f (%4.1f) / %4.1f ms %4.1f %%", r->in_time, r->half_ms, r->mean_ms, r->most_ms, r->never);
	}
	std::printf("\n");
	return three;
}

const Way             EVEN_NET {};
const Way             JITTER {.stray_us = 2000, .single = 0.12};                                                // Wi-Fi in a house
const Way             BURSTS {.network = {.delay_us = 1500, .unrest_us = 500, .clump_us = 5000}};                 // a radio that hands over what it has every so often
const Way             PAUSES {.network = {.delay_us = 1500, .unrest_us = 500, .longer_us = 12000, .longer_ms = 60}}; // and one that is away for a while each second
constexpr Screen      ANY {.hz = 280};
constexpr Screen      AT_120 {.hz = 119.88, .waits = true};
constexpr Screen      AT_60 {.hz = 59.94, .waits = true};

void Networks() {
	std::printf("%-44s | as they come                          | Automatic                             | Even\n%-44s | at their time, delay 50 %% (mean) / 95 %%, never shown\n", "", "");
	const Title own {}, made {.generated = true}, slow {.rate = 30}, quick {.rate = 120, .generated = true, .late_from = 1000, .late_to = 4000};
	{ // Where all is even nothing may become worse, and none may wait that has no reason to.
		const auto t = Compared("60, even network, any refresh", own, EVEN_NET, ANY);
		CHECK(t.automatic.in_time >= t.off.in_time - 0.1 && t.automatic.half_ms <= t.off.half_ms + 0.2 && t.automatic.most_ms <= t.off.most_ms + 0.2 && t.automatic.never == 0 && t.off.in_time > 99);
		CHECK(t.even.mean_ms <= t.off.mean_ms + 0.05 && t.even.never == 0); // none waits
	}
	{ // Generated pictures: the title's own come later than those.
		const auto t = Compared("30 made 60, even network, any refresh", made, EVEN_NET, ANY);
		CHECK(t.automatic.in_time >= t.off.in_time && t.even.in_time > t.off.in_time + 25 && t.automatic.half_ms <= t.off.half_ms + 0.5 && t.even.half_ms <= t.off.half_ms + 6 && t.even.never < 1);
		CHECK(t.even.most_ms <= t.off.most_ms + 1.5); // the late ones wait for nothing
	}
	{
		const auto t = Compared("30 made 60, even network, 120 Hz", made, EVEN_NET, AT_120);
		CHECK(t.automatic.in_time >= t.off.in_time - 1 && t.even.in_time > t.off.in_time + 10 && t.automatic.never <= t.off.never + 1);
	}
	{ // As many refreshes as pictures: there Even is not to be had, and Automatic must not cost any.
		const auto t = Compared("30 made 60, even network, 60 Hz", made, EVEN_NET, AT_60);
		CHECK(t.automatic.never <= t.off.never + 1 && t.even.never == t.automatic.never && t.even.in_time == t.automatic.in_time);
	}
	{
		const auto t = Compared("60 made 120, even network, any refresh", quick, EVEN_NET, ANY);
		CHECK(t.automatic.in_time >= t.off.in_time - 1 && t.automatic.half_ms <= t.off.half_ms + 0.5 && t.even.in_time >= t.off.in_time - 1 && t.even.never < 1);
	}
	for (const auto& [name, way]: {std::pair {"60, jitter, any refresh", JITTER}, std::pair {"60, bursts, any refresh", BURSTS}, std::pair {"60, pauses, any refresh", PAUSES}}) {
		const auto t = Compared(name, own, way, ANY);
		CHECK(t.automatic.in_time >= t.off.in_time - 1 && t.automatic.half_ms <= t.off.half_ms + 0.5 && t.automatic.never <= t.off.never + 0.5);
		CHECK(t.even.in_time >= t.off.in_time - 1 && t.even.never <= t.off.never + 1);
	}
	{
		const auto t = Compared("60, jitter, 120 Hz", own, JITTER, AT_120);
		CHECK(t.automatic.in_time >= t.off.in_time - 1 && t.even.in_time >= t.off.in_time - 1 && t.even.never <= t.off.never + 1);
	}
	{
		const auto t = Compared("60, jitter, 60 Hz", own, JITTER, AT_60);
		CHECK(t.automatic.never <= t.off.never + 1);
	}
	{
		const auto t = Compared("30, bursts, 60 Hz", slow, BURSTS, AT_60);
		CHECK(t.automatic.in_time >= t.off.in_time - 1 && t.automatic.never <= t.off.never + 0.5 && t.even.never <= t.off.never + 0.5);
	}
}

bool Same(const Played& a, const Played& b) {
	return a.shown == b.shown && std::ranges::equal(a.all, b.all, [](const Picture& one, const Picture& other) { return one.shown == other.shown && one.seen == other.seen; });
}

// A host of version 0.1 says no times, and with Off nobody asks for them: then every picture goes out at the same moment as ever.
void WithoutTimes() { // (an app that nobody has set asks for Even)
	Title title {.generated = true, .says = false};
	const auto before = Play(title, JITTER, ANY, Pacing::Off);
	for (const Pacing pacing: {Pacing::Automatic, Pacing::Even, Pacing::Compare}) {
		const auto r = Play(title, JITTER, ANY, pacing);
		CHECK(Same(r, before) && !r.sum.Any());
	}
	title.says = true;
	CHECK(Same(Play(title, JITTER, ANY, Pacing::Off), before));
	// At once also means: not a step of this time later than it was whole.
	CHECK(std::ranges::all_of(before.all, [](const Picture& p) { return p.shown == 0 || p.shown <= p.whole + 700 + 700 + STEP; }));
}

// Only the difference of the clocks' lowest 32 bits is known.
void Clocks() {
	const Title title {.generated = true, .count = 600};
	const auto  as_ever = Play(title, EVEN_NET, ANY, Pacing::Even);
	for (const uint64_t ahead: {uint64_t {0}, uint64_t {0xffffffff} - BEGIN % 0x100000000u - 3 * SECOND, uint64_t {0x80000000} - BEGIN % 0x80000000u - 3 * SECOND}) { // the last two run over in the middle
		CHECK(Same(Play(title, EVEN_NET, ANY, Pacing::Even, 1, ahead), as_ever));
	}
}

// Feeds the class alone: each picture's lateness, in microseconds. How long each then waits.
std::vector<uint64_t> Waits(Pacer& pacer, const std::vector<uint32_t>& late, uint32_t pace, Pacing pacing, uint32_t& number, uint64_t& due) {
	std::vector<uint64_t> waits;
	for (const uint32_t us: late) {
		due += pace;
		pacer.Began(++number, static_cast<uint32_t>(due));
		waits.push_back(pacer.Whole(static_cast<uint32_t>(due), due + us, pacing) - (due + us));
	}
	return waits;
}

void Alone() {
	uint32_t   number = 0;
	uint64_t   due    = BEGIN;
	const auto zero   = [](const std::vector<uint64_t>& v) { return std::ranges::all_of(v, [](uint64_t us) { return us == 0; }); };
	const auto turns  = [](size_t count, uint32_t one, uint32_t other) {
		std::vector<uint32_t> v(count);
		for (size_t i = 0; i < count; i++) {
			v[i] = i % 2 == 0 ? one : other;
		}
		return v;
	};
	{ // None waits before enough of them are known; then the early ones do, until the moment of the late ones, and those never.
		Pacer pacer;
		CHECK(pacer.PaceUs() == 0 && pacer.EvenFits(16667));
		CHECK(zero(Waits(pacer, turns(Pacer::LEAST, 5000, 11000), 16667, Pacing::Even, number, due)));
		const auto waits = Waits(pacer, turns(100, 5000, 11000), 16667, Pacing::Even, number, due);
		bool       right = true;
		for (size_t i = 4; i < waits.size(); i++) {
			right = right && waits[i] == (i % 2 == 0 ? 6000 : 0);
		}
		CHECK(right && pacer.PaceUs() == 16667);
		// One that is very late is shown at once, and moves nothing for the others.
		CHECK(Waits(pacer, {5000, 200000, 5000, 11000, 5000}, 16667, Pacing::Even, number, due) == (std::vector<uint64_t> {6000, 0, 6000, 0, 6000}));
		// The clock over there is set to another time, or this machine slept: as at the beginning.
		due += 3600 * SECOND;
		CHECK(zero(Waits(pacer, turns(Pacer::LEAST, 100000000, 100006000), 16667, Pacing::Even, number, due)));
		CHECK(Waits(pacer, {100000000}, 16667, Pacing::Even, number, due)[0] == 6000);
	}
	{ // Never longer than half of the title's pace, and never more than 12 ms.
		for (const auto& [pace, most]: {std::pair {8000u, uint64_t {4000}}, std::pair {16000u, uint64_t {8000}}, std::pair {40000u, Pacer::MOST_US}}) {
			Pacer      pacer;
			const auto waits = Waits(pacer, turns(200, 1000, 60000), pace, Pacing::Even, number, due);
			CHECK(*std::ranges::max_element(waits) == most);
			number = 0;
		}
	}
	{ // The way gets longer, as when the title changes: after as many pictures as count that is the usual, and meanwhile none waits longer than before.
		Pacer pacer;
		Waits(pacer, turns(300, 5000, 11000), 16667, Pacing::Automatic, number, due);
		CHECK(zero(Waits(pacer, std::vector<uint32_t>(Pacer::ROOM, 30000), 16667, Pacing::Even, number, due)));
		CHECK(zero(Waits(pacer, std::vector<uint32_t>(100, 30000), 16667, Pacing::Even, number, due)));
		// Shorter again: it came evenly until now, so the first ones do not wait. Then they do, until nearly all that count came the shorter way.
		const auto waits = Waits(pacer, std::vector<uint32_t>(Pacer::ROOM * 2, 20000), 16667, Pacing::Even, number, due);
		CHECK(waits[0] == 0 && *std::ranges::max_element(waits) == 8333 && waits[Pacer::ROOM] == 0 && waits.back() == 0);
	}
	{ // Where nearly all come at their time by themselves none waits, with Even as little as with Automatic. In between it stays as it was.
		const auto one_in = [](size_t of, size_t count) {
			std::vector<uint32_t> v(count, 5000);
			for (size_t i = 0; i < count; i += of) {
				v[i] = 11000;
			}
			return v;
		};
		for (const Pacing pacing: {Pacing::Automatic, Pacing::Even}) {
			Pacer pacer;
			number = 0;
			CHECK(zero(Waits(pacer, one_in(10, 400), 16667, pacing, number, due)));
			CHECK(zero(Waits(pacer, one_in(4, 400), 16667, pacing, number, due)));
		}
		Pacer pacer;
		number = 0;
		Waits(pacer, one_in(4, 400), 16667, Pacing::Even, number, due);
		CHECK(Waits(pacer, one_in(4, 4), 16667, Pacing::Even, number, due) == (std::vector<uint64_t> {0, 6000, 6000, 6000}));
		Waits(pacer, one_in(10, 400), 16667, Pacing::Even, number, due);
		CHECK(zero(Waits(pacer, one_in(4, 400), 16667, Pacing::Even, number, due)));
		Waits(pacer, turns(200, 5000, 11000), 16667, Pacing::Even, number, due);
		CHECK(Waits(pacer, {5000, 11000}, 16667, Pacing::Even, number, due) == (std::vector<uint64_t> {6000, 0}));
	}
	{ // Another pace: the mean follows, one that is missing counts for two, and a title that stands still has none.
		Pacer pacer;
		number = 0;
		Waits(pacer, std::vector<uint32_t>(200, 5000), 16667, Pacing::Automatic, number, due);
		Waits(pacer, std::vector<uint32_t>(Pacer::ROOM, 5000), 33333, Pacing::Automatic, number, due);
		CHECK(pacer.PaceUs() == 33333);
		number++;
		due += 33333;
		Waits(pacer, {5000}, 33333, Pacing::Automatic, number, due);
		CHECK(pacer.PaceUs() == 33333);
		due += 5 * SECOND;
		Waits(pacer, {5000}, 33333, Pacing::Automatic, number, due);
		CHECK(pacer.PaceUs() == 33333);
		// Refreshes for each picture: at 60 Hz there are two, at 40 not enough, and what is between two limits stays as it was.
		CHECK(pacer.EvenFits(16667) && pacer.EvenFits(23800) && !pacer.EvenFits(25000) && !pacer.EvenFits(23800) && pacer.EvenFits(16667) && pacer.EvenFits(0));
	}
	{ // As a caller has it who took none for a while: numbers may be left out, and a picture may come twice.
		Pacer pacer;
		for (uint32_t i = 0; i < 1000; i++) {
			pacer.Began(i / 3 * 5, i * 1000);
			(void)pacer.Whole(i * 77777, i, i % 2 == 0 ? Pacing::Even : Pacing::Automatic);
		}
	}
}

// Of the pictures that wait one may be replaced: then there is a picture all the same at the moment for which that one waited, and never none for long.
void NoneForLong() {
	const Title title {.rate = 90, .generated = true, .late_from = 5000, .late_to = 11000};
	const Way             wild {.network = {.delay_us = 500, .unrest_us = 12000, .longer_us = 20000, .longer_ms = 200, .clump_us = 4000}};
	for (const Pacing pacing: {Pacing::Automatic, Pacing::Even}) {
		for (uint64_t seed = 1; seed <= 5; seed++) {
			const auto off = Play(title, wild, ANY, Pacing::Off, seed);
			const auto r   = Play(title, wild, ANY, pacing, seed);
			uint64_t   gap[2] = {};
			int        k      = 0;
			for (const auto* one: {&off, &r}) {
				uint64_t last = 0;
				for (const auto& p: one->all) {
					if (p.shown != 0) {
						gap[k] = std::max(gap[k], last != 0 ? p.shown - last : 0);
						last   = p.shown;
					}
				}
				k++;
			}
			CHECK(r.shown * 100 >= off.shown * (pacing == Pacing::Even ? 95 : 99) && gap[1] <= gap[0]); // (of two that come together the first one may be waiting still)
			CHECK(std::ranges::all_of(r.all, [](const Picture& p) { return p.shown <= p.whole || p.whole == 0 || p.shown <= p.whole + 1000000 / 90 / 2 + 2 * 700 + 3 * STEP; })); // (one with holes goes out before it is whole, as ever)
		}
	}
}

// Ten seconds each way, so that one session has both, and the lines of the report.
void BothInTurn() {
	const Title           title {.generated = true, .count = 3600};
	const auto            r = Play(title, EVEN_NET, ANY, Pacing::Compare);
	std::array<char, 300> text, waited, came_so;
	const auto            with = r.sum.AsShown(true), without = r.sum.AsShown(false);
	r.sum.Say(text);
	CHECK(r.sum.Say(true, waited) && r.sum.Say(false, came_so));
	std::printf("%s\n%s\n%s\n", text.data(), waited.data(), came_so.data());
	CHECK(with.pictures > 1500 && without.pictures > 1500 && with.pictures + without.pictures == r.shown);
	CHECK(std::strstr(text.data(), "due times: 3600 of 3600 pictures had one; ") == text.data() && std::strstr(waited.data(), "with waiting: ") == waited.data() && std::strstr(came_so.data(), "without waiting: ") == came_so.data());
	CHECK(std::strlen(waited.data()) < 280 && std::strlen(came_so.data()) < 280);
	// What it says of those that did not wait is what they had: 0.7 ms after they came.
	const auto came = r.sum.AsWhole(false);
	CHECK(without.half_us >= came.half_us + 500 && without.half_us <= came.half_us + 1250);
	// Without waiting it is the same number, however it is asked for; and a short text is cut, not overrun.
	const auto off = Play(title, EVEN_NET, ANY, Pacing::Automatic);
	CHECK(off.sum.AsShown(false).pictures == 0 && off.sum.AsShown(true).pictures == off.shown);
	std::array<char, 40> little;
	little.fill('x');
	r.sum.Say(std::span(little).first(39));
	CHECK(little[39] == 'x' && std::strlen(little.data()) == 38);
	PacedSum().Say(text);
	CHECK(!PacedSum().Any() && !PacedSum().Say(true, text) && std::strcmp(text.data(), "due times: 0 of 0 pictures had one; 0 waited, 0.0 ms on average") == 0);
}

// What the player's row shows: what runs, and whether Even is to be had at all.
void WhatRuns() {
	const auto runs = [](double rate, double hz, uint32_t says, Pacing pacing) { // (`says`: one picture in so many says when it is due; 0: none does)
		Feed          feed;
		CHECK(feed.Prepare(100) == 100);
		feed.Begin({.session = 1, .width = 640, .height = 360, .picture_bytes = 20000, .picture_pieces = 100}, false, false);
		feed.Paces(pacing);
		CHECK(feed.TakeFigures(BEGIN).says_due && feed.TakeFigures(BEGIN).even);
		feed.Refreshes(static_cast<uint64_t>(1e6 / hz));
		std::array<uint8_t, MAX_BODY> body  = {};
		std::array<uint8_t, 1024>     facts = {};
		uint32_t                      sequence = 0;
		for (uint32_t i = 1; i <= 200; i++) {
			const auto   at = BEGIN + static_cast<uint64_t>(i * 1e6 / rate);
			PictureFacts f {.frame = i, .coded_width = 640, .coded_height = 384, .flat_width = 640, .flat_height = 360, .code_us = 2000};
			f.due_us = says != 0 && i % says == 0 ? std::optional(static_cast<uint32_t>(at)) : std::nullopt;
			const auto size = static_cast<uint32_t>(WritePictureFacts(f, {}, facts));
			for (uint16_t piece = 0; piece <= 2; piece++) {
				const size_t head = WritePieceHead({.picture = i, .piece = piece, .packets = 2, .coarse = 1, .sent_so_far = static_cast<uint16_t>(piece + 1), .facts_bytes = size, .started_us = static_cast<uint32_t>(at), .sent_us = static_cast<uint32_t>(at)}, body);
				const size_t data = piece == 0 ? size : 500;
				std::copy_n(facts.begin(), piece == 0 ? data : 0, body.begin() + static_cast<ptrdiff_t>(head));
				feed.Receive(at + 5000, {.header = {.session = 1, .channel = Channel::Picture, .kind = static_cast<uint8_t>(PictureKind::First), .sequence = ++sequence}, .body = std::span<const uint8_t>(body).first(head + data)});
			}
			for (const uint64_t later: {5000, 7000}) {
				if (const auto* p = feed.TakePicture(at + later, at + later + 1000); p != nullptr) {
					feed.Shown(p->number, at + later);
				}
			}
		}
		return feed.TakeFigures(BEGIN + 5 * SECOND);
	};
	for (const Pacing p: {Pacing::Off, Pacing::Automatic, Pacing::Even}) {
		CHECK(runs(60, 120, 1, p).even && !runs(60, 60, 1, p).even && runs(30, 60, 1, p).even && runs(60, 120, 0, p).even);
		CHECK(runs(60, 120, 1, p).says_due && runs(60, 120, 50, p).says_due && !runs(60, 120, 0, p).says_due);
	}
}

// A picture that waits, and the next one is whole before its moment: then that one is there at this moment, though by itself it would have waited longer.
void Replaced() {
	constexpr uint32_t COUNT = 100, EVERY = 16667, SOON = 2000, LATE = 10000;
	Feed               feed;
	CHECK(feed.Prepare(100) == 100);
	feed.Begin({.session = 1, .width = 640, .height = 360, .picture_bytes = 20000, .picture_pieces = 100}, false, false);
	feed.Refreshes(4000);
	feed.Paces(Pacing::Even);
	std::array<uint8_t, MAX_BODY> body     = {};
	std::array<uint8_t, 1024>     facts    = {};
	uint32_t                      sequence = 0;
	const auto                    comes    = [&](uint32_t number, uint64_t due, uint64_t at) {
		PictureFacts f {.frame = number, .coded_width = 640, .coded_height = 384, .flat_width = 640, .flat_height = 360, .code_us = 2000};
		f.due_us        = static_cast<uint32_t>(due);
		const auto size = static_cast<uint32_t>(WritePictureFacts(f, {}, facts));
		for (uint16_t piece = 0; piece <= 2; piece++) {
			const size_t head = WritePieceHead({.picture = number, .piece = piece, .packets = 2, .coarse = 1, .sent_so_far = static_cast<uint16_t>(piece + 1), .facts_bytes = size, .started_us = static_cast<uint32_t>(at), .sent_us = static_cast<uint32_t>(at)}, body);
			const size_t data = piece == 0 ? size : 500;
			std::copy_n(facts.begin(), piece == 0 ? data : 0, body.begin() + static_cast<ptrdiff_t>(head));
			feed.Receive(at, {.header = {.session = 1, .channel = Channel::Picture, .kind = static_cast<uint8_t>(PictureKind::First), .sequence = ++sequence}, .body = std::span<const uint8_t>(body).first(head + data)});
		}
	};
	const auto shown = [&](uint64_t from, uint64_t to) -> std::pair<uint32_t, uint64_t> { // the first one there, and when
		for (uint64_t now = from; now < to; now += 100) {
			if (const auto* p = feed.TakePicture(now, now + 1000); p != nullptr) {
				feed.Shown(p->number, now);
				return {p->number, now};
			}
		}
		return {0, 0};
	};
	for (uint32_t i = 1; i <= COUNT; i++) {
		const uint64_t due = BEGIN + uint64_t {i} * EVERY, at = due + (i % 2 == 0 ? SOON : LATE);
		comes(i, due, at);
		CHECK(shown(at, due + EVERY).first == i);
	}
	const uint64_t due = BEGIN + uint64_t {COUNT + 1} * EVERY;
	comes(COUNT + 1, due, due + SOON);
	CHECK(shown(due + SOON, due + 5000).first == 0 && feed.Holds());
	comes(COUNT + 2, due + EVERY, due + 5000);
	const auto [number, at] = shown(due + 5000, due + 2 * EVERY);
	CHECK(number == COUNT + 2 && at >= due + LATE - 500 && at <= due + LATE + 500);
}

// By the real clock and with two threads: Wait comes back when a picture's time has come, neither when it was whole nor when somebody else has something.
void ByTheClock() {
	constexpr uint32_t COUNT = 90, EVERY = 16667, SOON = 2000, LATE = 10000;
	Feed               feed;
	CHECK(feed.Prepare(100) == 100);
	feed.Begin({.session = 1, .width = 640, .height = 360, .picture_bytes = 20000, .picture_pieces = 100}, false, false);
	feed.Refreshes(4000);
	feed.Paces(Pacing::Even);
	const uint64_t                             begin = NowUs() + 20000;
	std::array<std::atomic<uint64_t>, COUNT + 1> whole {};
	std::thread network([&] { // each second one is whole 8 ms sooner after its due time than the others
		Sleeper                       sleeper;
		std::array<uint8_t, MAX_BODY> body  = {};
		std::array<uint8_t, 1024>     facts = {};
		for (uint32_t i = 1; i <= COUNT; i++) {
			const uint64_t at  = begin + uint64_t {i} * EVERY;
			const uint64_t now = sleeper.Until(at);
			PictureFacts   f {.frame = i, .coded_width = 640, .coded_height = 384, .flat_width = 640, .flat_height = 360, .code_us = 2000};
			f.due_us         = static_cast<uint32_t>(at - (i % 2 == 0 ? SOON : LATE));
			const auto size  = static_cast<uint32_t>(WritePictureFacts(f, {}, facts));
			whole[i]         = now;
			for (uint16_t piece = 0; piece <= 2; piece++) {
				const size_t head = WritePieceHead({.picture = i, .piece = piece, .packets = 2, .coarse = 1, .sent_so_far = static_cast<uint16_t>(piece + 1), .facts_bytes = size, .started_us = static_cast<uint32_t>(at), .sent_us = static_cast<uint32_t>(at)}, body);
				const size_t data = piece == 0 ? size : 500;
				std::copy_n(facts.begin(), piece == 0 ? data : 0, body.begin() + static_cast<ptrdiff_t>(head));
				feed.Receive(now, {.header = {.session = 1, .channel = Channel::Picture, .kind = static_cast<uint8_t>(PictureKind::First), .sequence = i * 3 + piece}, .body = std::span<const uint8_t>(body).first(head + data)});
			}
			feed.Tell();
		}
	});
	uint32_t waited = 0, at_once = 0, wakes = 0, held = 0;
	for (uint32_t last = 0; last < COUNT && NowUs() < begin + 3 * SECOND; wakes++) {
		feed.Wait(NowUs() + 100000);
		const uint64_t now     = NowUs();
		const auto*    picture = feed.TakePicture(now, now + 4000);
		if (picture == nullptr) {
			held += feed.Holds() ? 1 : 0;
			continue;
		}
		last             = picture->number;
		const auto after = static_cast<int64_t>(now - whole[last]);
		if (last > 20) {
			CHECK(last % 2 != 0 || now >= begin + uint64_t {last} * EVERY - SOON + LATE); // never sooner
			waited += last % 2 == 0 && after < LATE - SOON + 3000 ? 1 : 0;
			at_once += last % 2 != 0 && after < 3000 ? 1 : 0;
		}
	}
	network.join();
	std::printf("by the clock: of 35 that wait %u came at their time, of 35 others %u at once; %u wakes, %u of them for one that was whole and had to wait\n", waited, at_once, wakes, held);
	CHECK(waited >= 28 && at_once >= 28); // (on a machine that is busy a thread may get its processor late)
	CHECK(wakes < 4 * COUNT);
}

} // namespace

int main() {
	NoErrorWindows();
	Replaced();
	ByTheClock();
	Alone();
	WhatRuns();
	WithoutTimes();
	Clocks();
	NoneForLong();
	BothInTurn();
	Networks();
	return Result();
}
