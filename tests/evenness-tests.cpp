// What counts as a stutter, and where it is said to come from: titles of made-up pace on made-up screens.
#include "session/evenness.h"

#include "pads-check.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

using namespace KytyLink;

namespace {

constexpr uint64_t SECOND  = 1000000;
constexpr uint64_t BEGIN   = 5000 * SECOND;
constexpr uint32_t WAY_US  = 9000;       // of a picture through the network
constexpr uint32_t DRAW_US = 700;
constexpr uint32_t APART   = 3000000000; // the host's clock is another, and its 32 bits run over in the middle of a test

struct Made {
	uint64_t sent      = 0; // our clock
	uint32_t way       = WAY_US;
	uint32_t in_app    = DRAW_US;
	bool     comes     = true;  // some of it
	bool     whole     = true;
	bool     unwatched = false; // before it the title could not be seen
};

std::vector<Made> Title(double rate, uint32_t count, uint64_t from = BEGIN) {
	std::vector<Made> all(count);
	for (uint32_t i = 0; i < count; i++) {
		all[i].sent = from + static_cast<uint64_t>(i * 1e6 / rate);
	}
	return all;
}

// A second title after the first.
void Then(std::vector<Made>& all, uint64_t pause_us, double rate, uint32_t count) {
	const auto more = Title(rate, count, all.back().sent + pause_us);
	all.insert(all.end(), more.begin(), more.end());
}

struct Told {
	std::vector<Evenness::Second> seconds;
	Evenness::Sum                 sum;
};

// Through the class as the app does it. `screen_hz` with `says`: a screen that takes the newest picture at each refresh, and a driver that says when it did.
Told Play(const std::vector<Made>& all, double screen_hz, bool says, bool covered = false) {
	struct Event {
		uint64_t at;
		uint32_t number;
		int      what; // 0 began, 1 whole, 2 shown, 3 seen
		uint64_t seen;
	};
	std::vector<Event>    events;
	std::vector<uint64_t> refresh(all.size());
	const double          every = 1e6 / screen_hz;
	uint64_t              last  = 0;
	for (size_t i = 0; i < all.size(); i++) {
		const auto& p      = all[i];
		const auto  number = static_cast<uint32_t>(i + 1);
		if (!p.comes) {
			continue;
		}
		const uint64_t whole = p.sent + p.way;
		events.push_back({p.sent + p.way / 4, number, 0, 0});
		if (p.whole) {
			events.push_back({whole, number, 1, 0});
			last = std::max(last, whole + p.in_app); // (one at a time)
			events.push_back({last, number, 2, 0});
			refresh[i] = static_cast<uint64_t>(static_cast<double>(last) / every) + 1;
		}
	}
	for (size_t i = 0; says && i < all.size(); i++) {
		size_t next = i + 1;
		while (next < all.size() && refresh[next] == 0) {
			next++;
		}
		if (refresh[i] != 0) {
			const bool     ever = !covered && (next >= all.size() || refresh[next] != refresh[i]);
			const uint64_t at   = static_cast<uint64_t>(static_cast<double>(refresh[i]) * every);
			events.push_back({at + 30000, static_cast<uint32_t>(i + 1), 3, ever ? at : 0});
		}
	}
	std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.at < b.at; });
	Told     told;
	Evenness evenness;
	evenness.Begin();
	evenness.Refreshes(static_cast<uint64_t>(every));
	uint64_t   look = BEGIN + SECOND;
	const auto take = [&](uint64_t now) {
		for (Evenness::Second second; evenness.TakeUneven(now, second);) {
			told.seconds.push_back(second);
		}
	};
	for (const auto& e: events) {
		for (; look <= e.at; look += SECOND) {
			take(look);
		}
		switch (e.what) {
			case 0: evenness.Began(e.number, static_cast<uint32_t>(all[e.number - 1].sent + APART), e.at); break;
			case 1: evenness.Whole(e.number, e.at); break;
			case 2:
				evenness.Watched(!all[e.number - 1].unwatched);
				evenness.Taken(e.number, e.at - 300);
				evenness.Shown(e.number, e.at);
				break;
			default: evenness.Seen(e.number, e.seen, e.seen != 0); break;
		}
	}
	evenness.End();
	take(look);
	told.sum = evenness.All();
	return told;
}

bool Near(uint32_t us, double ms, double off = 1) {
	return us >= (ms - off) * 1000 && us <= (ms + off) * 1000;
}

void Even() {
	for (const double rate: {30.0, 40.0, 60.0, 120.0}) {
		for (const double screen: {60.0, 120.0, 144.0, 165.0, 280.0}) {
			for (const bool says: {false, true}) {
				const auto t = Play(Title(rate, static_cast<uint32_t>(rate * 20)), screen, says);
				if (!t.seconds.empty() || t.sum.uneven != 0 || t.sum.seconds < 17 || t.sum.seconds > 20) {
					std::printf("%g on %g, %d: %u of %u\n", rate, screen, says, t.sum.uneven, t.sum.seconds);
					CHECK(false);
				}
				CHECK(t.sum.by_screen == says && t.sum.still == 0 && Near(t.sum.half_us, 1000.0 / std::min(rate, says ? screen : rate), says ? 1000 / screen : 1));
			}
		}
	}
	// 40 a second that were drawn for a screen of 60: one refresh and two in turn.
	auto all = Title(40, 800);
	for (size_t i = 1; i < all.size(); i += 2) {
		all[i].sent -= 8333;
	}
	CHECK(Play(all, 280, false).seconds.empty() && Play(all, 280, true).seconds.empty());
	// The network's and the system's usual unrest is none either.
	all           = Title(60, 1200);
	uint32_t dice = 1;
	for (auto& p: all) {
		dice  = dice * 1103515245 + 12345;
		p.way = WAY_US + (dice >> 16u) % 3000;
	}
	CHECK(Play(all, 144, false).seconds.empty() && Play(all, 280, true).seconds.empty());
}

// One picture is 25 ms late: at the host, on the way, in the app.
void Late() {
	for (const double rate: {30.0, 60.0}) {
		for (const bool says: {false, true}) {
			for (const auto where: {Evenness::Where::Host, Evenness::Where::Way, Evenness::Where::Here}) {
				auto        all = Title(rate, static_cast<uint32_t>(rate * 10));
				const auto  at  = static_cast<size_t>(rate * 5.5);
				auto&       p   = all[at];
				(where == Evenness::Where::Way ? p.way : p.in_app) += where == Evenness::Where::Host ? 0 : 25000;
				p.sent += where == Evenness::Where::Host ? 25000 : 0;
				const auto t = Play(all, 144, says);
				CHECK(t.seconds.size() == 1 && t.sum.uneven == 1 && t.sum.too_long == 1 && t.sum.by_where[static_cast<size_t>(where)] == 1);
				if (t.seconds.size() == 1) {
					const auto&  s   = t.seconds[0];
					const double gap = 1000 / rate + 25;
					CHECK(s.where == where && s.too_long == 1 && s.at_s == 5 && Near(s.pace_us, 1000 / rate, 1.7) && Near(s.shown_gap_us, gap, says ? 7 : 1));
					CHECK(Near(s.sent_gap_us, where == Evenness::Where::Host ? gap : 1000 / rate) && Near(s.came_gap_us, where == Evenness::Where::Here ? 1000 / rate : gap));
					CHECK(t.sum.worst[0].gap_us == s.shown_gap_us && t.sum.worst[0].at_s == 5 && t.sum.longest_us == s.shown_gap_us && t.sum.worst[1].gap_us == 0);
				}
			}
		}
	}
}

// One is not there: the title did not draw it, the network lost it whole or a piece of it.
void Missing() {
	for (const bool says: {false, true}) {
		auto all = Title(60, 600);
		all.erase(all.begin() + 330);
		auto t = Play(all, 60, says);
		CHECK(t.seconds.size() == 1 && t.seconds[0].where == Evenness::Where::Host && t.seconds[0].lost == 0 && Near(t.seconds[0].shown_gap_us, 33.3));
		all            = Title(60, 600);
		all[330].comes = false;
		t              = Play(all, 60, says);
		CHECK(t.seconds.size() == 1 && t.seconds[0].where == Evenness::Where::Way && t.seconds[0].lost == 1 && Near(t.seconds[0].shown_gap_us, 33.3));
		all            = Title(60, 600);
		all[330].whole = false;
		t              = Play(all, 60, says);
		CHECK(t.seconds.size() == 1 && t.seconds[0].where == Evenness::Where::Way && t.seconds[0].lost == 1 && t.seconds[0].came == 59);
	}
	// One is waited for, and shown with holes after all.
	Evenness         evenness;
	Evenness::Second second;
	for (uint32_t i = 1; i <= 600; i++) {
		const uint64_t at = BEGIN + i * 16667;
		evenness.Began(i, static_cast<uint32_t>(at), at);
		i != 330 ? evenness.Whole(i, at) : void();
		evenness.Shown(i, at + (i == 330 ? 15000 : 500));
	}
	CHECK(evenness.TakeUneven(BEGIN + 20 * SECOND, second) && second.where == Evenness::Where::Way && second.lost == 1);
	// Just before the end.
	auto all = Title(60, 600);
	all[590].in_app += 25000;
	CHECK(Play(all, 144, false).seconds.size() == 1);
	// Two in one refresh: the first is never seen, and the picture before it stays.
	all = Title(60, 600);
	all[330].in_app += 16000;
	const auto t = Play(all, 60, true);
	CHECK(t.seconds.size() == 1 && t.seconds[0].where == Evenness::Where::Here && t.seconds[0].replaced == 1 && t.seconds[0].shown == 59);
}

void OtherPace() {
	for (const bool says: {false, true}) {
		for (const auto& [before, after]: {std::pair {60.0, 30.0}, {30.0, 60.0}, {120.0, 40.0}}) {
			auto all = Title(before, static_cast<uint32_t>(before * 5.4));
			Then(all, static_cast<uint64_t>(1e6 / after), after, static_cast<uint32_t>(after * 5));
			const auto t = Play(all, 120, says);
			CHECK(t.seconds.empty() && t.sum.seconds >= 8);
		}
	}
}

void StandStill() {
	for (const bool says: {false, true}) {
		auto all = Title(60, 300);
		Then(all, 7 * SECOND, 60, 300);
		auto t = Play(all, 60, says);
		CHECK(t.seconds.empty() && t.sum.still == 1 && t.sum.longest_us < 20000);
		// A title that loads shows a few pictures now and then.
		all = Title(60, 300);
		for (const uint32_t pause: {700, 300, 900, 250, 400, 1100, 350, 280, 600, 450, 300, 800}) {
			Then(all, pause * 1000, 60, 1);
		}
		Then(all, 600000, 60, 300);
		t = Play(all, 60, says);
		CHECK(t.seconds.empty() && t.sum.still != 0 && t.sum.longest_us < 20000);
	}
	// Nothing comes for three seconds although the host sends, or the app hangs: that is no stand-still.
	for (const bool way: {true, false}) {
		auto all = Title(60, 900);
		for (size_t i = 300; i < 480; i++) {
			(way ? all[i].way : all[i].in_app) += static_cast<uint32_t>(all[480].sent - all[i].sent);
		}
		const auto t = Play(all, 60, false);
		CHECK(t.sum.still == 0 && t.sum.uneven == 1 && t.sum.longest_us > 2900000 && t.sum.by_where[static_cast<size_t>(way ? Evenness::Where::Way : Evenness::Where::Here)] == 1);
	}
}

// Whoever has the app's pages open, or something in front of the window, misses nothing.
void NotWatched() {
	auto all = Title(60, 900);
	for (size_t i = 300; i < 480; i++) {
		all[i].whole = false;
	}
	all[480].unwatched = true;
	auto t             = Play(all, 60, false);
	CHECK(t.seconds.empty() && t.sum.longest_us < 20000);
	// (a driver may also tell it only of some of them)
	Evenness evenness;
	for (uint32_t i = 1; i <= 600; i++) {
		const uint64_t at = BEGIN + i * 16667;
		evenness.Began(i, static_cast<uint32_t>(at), at);
		evenness.Whole(i, at);
		evenness.Shown(i, at + 500);
		i % 7 < 3 ? void() : evenness.Seen(i, 0, false);
	}
	evenness.End();
	Evenness::Second second;
	CHECK(!evenness.TakeUneven(0, second) && evenness.All().longest_us < 20000);
	t = Play(Title(60, 900), 60, true, true);
	CHECK(t.seconds.empty() && t.sum.seconds == 0 && t.sum.gaps == 0);
}

void Lines() {
	std::array<char, 380>  text;
	constexpr uint32_t     MOST = UINT32_MAX;
	const Evenness::Second most {MOST, 240, 240, 240, 240, 240, MOST, MOST, MOST, MOST, MOST, MOST, Evenness::Where::Host};
	Evenness::Say(most, text);
	CHECK(std::strlen(text.data()) < text.size() - 1);
	Evenness::Sum sum {1000000, 1000000, {1000000, 1000000, 1000000}, MOST, MOST, 100000, 9999999, 9999999, 9999999, 9999999, false, {}};
	sum.worst.fill({1000000, 9999999});
	Evenness::Say(sum, text);
	CHECK(std::strlen(text.data()) < text.size() - 1);
	Evenness::Say(Evenness().All(), text);

	auto all = Title(60, 900);
	all[333].in_app += 25000;
	const auto t = Play(all, 144, true);
	CHECK(t.seconds.size() == 1);
	Evenness::Say(t.seconds.at(0), text);
	std::printf("%s\n", text.data());
	Evenness::Say(t.sum, text);
	std::printf("%s\n", text.data());

	// Ten hours, each second of them uneven.
	FewLines few;
	uint32_t lines = 0, left_out = 0;
	for (uint64_t s = 0; s < 36000; s++) {
		lines += few.May(BEGIN + s * SECOND, 30000 + static_cast<uint32_t>(s)) ? 1 : 0;
		if (s % 60 == 59) {
			const auto more = few.TakeLeftOut();
			CHECK(more.gap_us == 30000 + s);
			left_out += more.lines;
		}
		CHECK(s != 59 || lines == FewLines::IN_A_MINUTE);
	}
	CHECK(lines == FewLines::IN_ALL && lines + left_out == 36000 && few.TakeLeftOut().lines == 0);
}

// What it costs, for whoever reads the output; a time is no check on a machine that does other things as well.
void Cost() {
	Evenness evenness;
	evenness.Begin();
	uint64_t   noted = 0, judged = 0;
	uint32_t   number = 0;
	const auto clock  = [] { return std::chrono::steady_clock::now(); };
	const auto ns     = [](auto from, auto to) { return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(to - from).count()); };
	for (uint64_t s = 0; s < 200; s++) {
		const auto a = clock();
		for (uint32_t i = 0; i < 120; i++) {
			const uint64_t at = BEGIN + s * SECOND + i * 8333;
			evenness.Began(++number, static_cast<uint32_t>(at), at);
			evenness.Whole(number, at + 5000);
			evenness.Taken(number, at + 5100);
			evenness.Shown(number, at + 5500);
			evenness.Seen(number, at + 9000, true);
		}
		const auto       b = clock();
		Evenness::Second second;
		CHECK(!evenness.TakeUneven(BEGIN + (s + 1) * SECOND, second));
		judged += ns(b, clock());
		noted += ns(a, b);
	}
	std::printf("a picture: %.3f us, and once a second %.1f us; %zu bytes\n", static_cast<double>(noted) / 24000 / 1000, static_cast<double>(judged) / 200 / 1000, sizeof(Evenness));
}

} // namespace

int main() {
	NoErrorWindows();
	Even();
	Late();
	Missing();
	OtherPace();
	StandStill();
	NotWatched();
	Lines();
	Cost();
	return Result();
}
