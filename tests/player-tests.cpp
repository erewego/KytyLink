// The player without a graphics card: where a picture lies, what its pixels are made of, the sound's store, and SDL's drivers that show and play nothing.
#include "app/player/fit.h"
#include "app/player/hdrScreen.h"
#include "app/player/player.h"
#include "app/player/soundStore.h"
#include "transport/sleeper.h"

#include "made-up-parts.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <thread>
#include <vector>

using namespace KytyLink;

namespace {

int g_failed = 0;

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

void Fits() {
	CHECK(FitInto(1920, 1080, 1920, 1080) == (Placed {0, 0, 1920, 1080}));
	CHECK(FitInto(1280, 800, 1920, 1080) == (Placed {0, 40, 1280, 720}));
	CHECK(FitInto(3440, 1440, 1920, 1080) == (Placed {440, 0, 2560, 1440}));
	CHECK(FitInto(1366, 768, 1920, 1080) == (Placed {0, 0, 1365, 768}));
	CHECK(FitInto(0, 100, 16, 9).width == 0 && FitInto(100, 100, 0, 9).width == 0);
	CHECK(FitInto(1, 1000, 16384, 1).height == 1 && FitInto(1, 1, 16384, 9000) == (Placed {0, 0, 1, 1}));
	std::mt19937 random(1);
	for (int i = 0; i < 20000; i++) {
		const uint32_t w = random() % 8000 + 1;
		const uint32_t h = random() % 8000 + 1;
		const uint32_t a = random() % 16384 + 1;
		const uint32_t b = random() % 16384 + 1;
		const Placed   p = FitInto(w, h, a, b);
		const bool     whole = p.width == w || p.height == h;
		const double   off_w = std::fabs(static_cast<double>(p.height) * a / b - p.width) * b / a; // in rows, or in columns
		const double   off_h = std::fabs(static_cast<double>(p.width) * b / a - p.height) * a / b;
		if (!whole || p.x < 0 || p.y < 0 || p.x + p.width > w || p.y + p.height > h || (std::min(off_w, off_h) > 0.51 && p.width > 1 && p.height > 1)) {
			std::printf("FAILED %u %u, shape %u %u: %d %d %u %u\n", w, h, a, b, p.x, p.y, p.width, p.height);
			g_failed++;
			return;
		}
	}
}

struct Filter {
	uint32_t           taps;
	std::vector<float> data;

	explicit Filter(const Axis& axis): taps(FilterTaps(axis)), data(FilterRoom(axis, taps)) { MakeFilter(axis, taps, data); }
	// What pixel i makes of f, a function of the source's pixels.
	template <class F>
	[[nodiscard]] double Of(uint32_t i, uint32_t source, F f) const {
		const float* at  = &data[size_t {i} * (taps + 1)];
		double       sum = 0;
		for (uint32_t k = 0; k < taps; k++) {
			sum += static_cast<double>(at[k + 1]) * f(std::clamp(static_cast<int>(at[0]) + static_cast<int>(k), 0, static_cast<int>(source) - 1));
		}
		return sum;
	}
};

void Filters() {
	// Pixel for pixel.
	const Filter same({100, 100, {}});
	bool         right = same.taps == 4;
	for (uint32_t i = 0; i < 100; i++) {
		right = right && same.Of(i, 100, [](int k) { return static_cast<double>(k); }) == i;
	}
	CHECK(right);
	// A slope stays one, a flat field too, and one bright line has the same share wherever it lies.
	for (const uint32_t screen: {37u, 640u, 1280u, 1281u, 1919u, 2560u, 3840u}) {
		const uint32_t source = 1920;
		const Filter   f({screen, source, {}});
		double         worst = 0;
		double         flat  = 0;
		for (uint32_t i = 0; i < screen; i++) {
			const double at = (i + 0.5) * source / screen - 0.5;
			flat            = std::max(flat, std::fabs(f.Of(i, source, [](int) { return 1.0; }) - 1));
			if (at > f.taps && at + f.taps < source) {
				worst = std::max(worst, std::fabs(f.Of(i, source, [](int k) { return static_cast<double>(k); }) - at));
			}
		}
		CHECK(worst < (screen < 100 ? 0.5 : screen < source ? 0.05 : 0.001) && flat < 1e-5 && f.taps <= MOST_TAPS);
	}
	// Stripes of one pixel become an even grey: no pattern of their own.
	const Filter half({700, 1920, {}});
	double       least = 1;
	double       most  = 0;
	for (uint32_t i = 10; i < 690; i++) {
		const double grey = half.Of(i, 1920, [](int k) { return k % 2 == 0 ? 1.0 : 0.0; });
		least             = std::min(least, grey);
		most              = std::max(most, grey);
	}
	CHECK(least > 0.48 && most < 0.52);
	// By a table: even places give what no table gives. Whatever a table says, nothing breaks.
	std::vector<uint8_t> table;
	for (uint32_t i = 0; i < 500; i++) {
		const auto place = static_cast<uint16_t>((i + 0.5) / 500 * 65535);
		table.push_back(static_cast<uint8_t>(place));
		table.push_back(static_cast<uint8_t>(place >> 8u));
	}
	const Filter even({500, 700, table});
	bool         close = true;
	for (uint32_t i = 5; i < 495; i++) {
		close = close && std::fabs(even.Of(i, 700, [](int k) { return static_cast<double>(k); }) - ((i + 0.5) * 700 / 500 - 0.5)) < 0.05;
	}
	CHECK(close);
	std::mt19937 random(2);
	bool         sane = true;
	for (int round = 0; round < 200; round++) {
		table.resize((random() % 600 + 1) * 2);
		for (auto& byte: table) {
			byte = static_cast<uint8_t>(random());
		}
		const Axis   axis {static_cast<uint32_t>(random() % 900 + 1), static_cast<uint32_t>(random() % 5000 + 1), table};
		const Filter wild(axis);
		sane = sane && wild.taps >= 4 && wild.taps <= MOST_TAPS && std::all_of(wild.data.begin(), wild.data.end(), [](float x) { return std::isfinite(x) && std::fabs(x) < 1e6f; });
	}
	CHECK(sane);
}

// ---- Sound

constexpr double PI = 3.14159265358979;

struct Tone {
	double hz    = 440;
	double loud  = 0.5;
	double rate  = 48000;

	[[nodiscard]] int16_t At(uint64_t n) const { return static_cast<int16_t>(std::lround(loud * 32767 * std::sin(2 * PI * hz * static_cast<double>(n) / rate))); }
	std::vector<uint8_t>  Piece(uint64_t from, uint32_t frames) const {
		std::vector<uint8_t> bytes;
		for (uint32_t i = 0; i < frames; i++) {
			const auto v = static_cast<uint16_t>(At(from + i));
			for (int channel = 0; channel < 2; channel++) {
				bytes.push_back(static_cast<uint8_t>(v));
				bytes.push_back(static_cast<uint8_t>(v >> 8u));
			}
		}
		return bytes;
	}
	// A click is a bend that no such tone has. The largest one, in shares of the tone's own.
	[[nodiscard]] double Bend(const std::vector<float>& said, size_t from = 0) const {
		const double own   = loud * std::pow(2 * PI * hz / rate, 2) + 2.0 / 32768; // (and what the steps of 16 bits add)
		double       worst = 0;
		for (size_t i = from + 1; i + 1 < said.size() / 2; i++) {
			worst = std::max(worst, std::fabs(static_cast<double>(said[(i + 1) * 2]) - 2.0 * said[i * 2] + said[(i - 1) * 2]) / own);
		}
		return worst;
	}
};

struct SoundRun {
	double   clock_ppm  = 0; // the host's clock against the sound card's
	double   jitter_ms  = 0;
	double   lost       = 0; // share of the pieces
	uint32_t hold_every = 0; // ms, 0: never. Nothing comes for hold_ms, and then all of it at once
	double   hold_ms    = 0;
	double   seconds    = 60;
	uint32_t frames     = 174;
	uint32_t wants      = 480;
};

struct SoundResult {
	std::vector<float> said;
	double             least = 1e9; // ms waiting, after the first 5 s
	double             most  = 0;
	uint32_t           dry   = 0;
	uint32_t           cut   = 0;
	uint64_t           missing = 0;
};

SoundResult Play(const Tone& tone, const SoundRun& run) {
	SoundStore         store;
	SoundResult        result;
	std::mt19937       random(3);
	const SoundFormat  format {.rate = static_cast<uint32_t>(tone.rate), .frames = static_cast<uint16_t>(run.frames)};
	const double       piece_ms = run.frames / tone.rate * 1000 * (1 - run.clock_ppm / 1e6);
	uint64_t           number   = 0;
	uint32_t           missing  = 0;
	double             last_at  = 0;
	std::vector<float> some(size_t {run.wants} * 2);
	const auto         due = [&] { // when piece `number` is here; they keep their order
		double at = static_cast<double>(number) * piece_ms + static_cast<double>(random() % 1000) / 1000 * run.jitter_ms;
		if (run.hold_every != 0) {
			const double in = std::fmod(at, run.hold_every);
			at += in < run.hold_ms ? run.hold_ms - in : 0;
		}
		return last_at = std::max(at, last_at);
	};
	double next = due();
	for (double now = 0; now < run.seconds * 1000; now += run.wants / tone.rate * 1000) {
		for (; next <= now; number++, next = due()) {
			if (static_cast<double>(random() % 100000) / 100000 < run.lost) {
				missing++;
				continue;
			}
			store.Put(format, missing, tone.Piece(number * run.frames, run.frames));
			missing = 0;
		}
		store.Take(some);
		result.said.insert(result.said.end(), some.begin(), some.end());
		if (now > 5000) {
			result.least = std::min(result.least, static_cast<double>(store.WaitingMs()));
			result.most  = std::max(result.most, static_cast<double>(store.WaitingMs()));
		}
	}
	result.dry     = store.Dry();
	result.cut     = store.Cut();
	result.missing = store.Missing();
	return result;
}

void SoundFollows() {
	const Tone tone;
	for (const double ppm: {0.0, 100.0, -100.0, 700.0, -700.0}) {
		const auto r = Play(tone, {.clock_ppm = ppm, .jitter_ms = 5, .seconds = 180});
		CHECK(r.dry == 0 && r.cut == 0 && r.least > 28 && r.most < 52);
		CHECK(tone.Bend(r.said) < 1.1);
		std::printf("clock %+5.0f ppm, 5 ms uneven, 3 minutes: %.0f to %.0f ms waiting, largest bend %.3f of the tone's own\n", ppm, r.least, r.most, tone.Bend(r.said));
	}
	for (const uint32_t rate: {32000u, 44100u, 96000u, 192000u}) {
		const Tone at {.rate = static_cast<double>(rate)};
		const auto r = Play(at, {.clock_ppm = 100, .jitter_ms = 3, .seconds = 20, .wants = rate / 100});
		CHECK(r.dry == 0 && r.cut == 0 && at.Bend(r.said) < 1.2);
	}
}

// How much of what is said is not the tone: after the best sine of its own frequency is taken away, in short parts because the speed moves a little.
double Rest(const Tone& tone, const std::vector<float>& said, size_t from) {
	double     rest  = 0;
	double     all   = 0;
	const auto count = size_t {2048};
	for (size_t part = from; part + count < said.size() / 2; part += count) {
		double     power = 0;
		const auto with  = [&](double shift) {
			const double w  = 2 * PI * tone.hz * (1 + shift) / tone.rate;
			double       ss = 0;
			double       cc = 0;
			double       sc = 0;
			double       sy = 0;
			double       cy = 0;
			double       yy = 0;
			for (size_t i = 0; i < count; i++) {
				const double s = std::sin(w * static_cast<double>(i));
				const double c = std::cos(w * static_cast<double>(i));
				const double y = said[(part + i) * 2];
				ss += s * s, cc += c * c, sc += s * c, sy += s * y, cy += c * y, yy += y * y;
			}
			const double det = ss * cc - sc * sc;
			const double a   = (sy * cc - cy * sc) / det;
			const double b   = (cy * ss - sy * sc) / det;
			power            = yy;
			return yy - a * sy - b * cy;
		};
		double at    = 0;
		double least = 1e9;
		for (double step = 1e-3; step > 1e-8; step /= 4) { // nearer and nearer
			const double middle = at;
			for (int k = -6; k <= 6; k++) {
				if (const double rest_now = with(middle + k * step); rest_now < least) {
					least = rest_now;
					at    = middle + k * step;
				}
			}
		}
		rest += std::max(least, 0.0);
		all += power;
	}
	return 10 * std::log10(rest / all);
}

void SoundIsClean() {
	for (const double hz: {440.0, 5000.0, 15000.0}) {
		const Tone   tone {.hz = hz};
		const auto   r  = Play(tone, {.clock_ppm = 300, .seconds = 12});
		const double db = Rest(tone, r.said, 48000 * 8);
		std::printf("%5.0f Hz, clock 300 ppm off: what is not the tone is %.0f dB below it\n", hz, -db);
		CHECK(db < -60);
	}
}

constexpr double STEP = 40; // a tone that turns round is below 35, one that jumps is at some hundred

void SoundWithoutClicks() {
	const Tone tone;
	auto       r = Play(tone, {.clock_ppm = 50, .jitter_ms = 3, .lost = 0.02, .seconds = 60});
	std::printf("2 %% of the pieces never come: %llu missing, largest bend %.2f\n", static_cast<unsigned long long>(r.missing), tone.Bend(r.said));
	CHECK(r.missing > 200 && r.dry == 0 && tone.Bend(r.said) < STEP);
	r = Play(tone, {.hold_every = 3000, .hold_ms = 120, .seconds = 30});
	std::printf("120 ms without anything, every 3 s: dry %u times, cut %u times, %.0f ms waiting at most, largest bend %.2f\n", r.dry, r.cut, r.most, tone.Bend(r.said));
	CHECK(r.dry >= 9 && r.dry <= 11 && tone.Bend(r.said) < STEP);
	CHECK(r.most < SoundStore::TARGET_MS + SoundStore::TOO_LONG_MS + 100);
	r = Play(tone, {.hold_every = 2000, .hold_ms = 30, .seconds = 30});
	CHECK(r.dry == 0 && tone.Bend(r.said) < STEP);

	// Off and on, the end, another rate, and what cannot be played.
	SoundStore         store;
	std::vector<float> said;
	std::vector<float> some(256);
	const auto         run = [&](const Tone& t, uint32_t pieces, uint64_t from) {
		for (uint32_t i = 0; i < pieces; i++) {
			store.Put({.rate = static_cast<uint32_t>(t.rate), .frames = 128}, 0, t.Piece(from + i * 128, 128));
			store.Take(some);
			said.insert(said.end(), some.begin(), some.end());
		}
	};
	run(tone, 100, 0);
	store.Silent(true);
	run(tone, 100, 12800);
	CHECK(std::all_of(some.begin(), some.end(), [](float x) { return x == 0.0f; }));
	store.Silent(false);
	run(tone, 100, 25600);
	CHECK(std::any_of(some.begin(), some.end(), [](float x) { return x > 0.3f; }));
	for (int i = 0; i < 40; i++) {
		store.Take(some);
		said.insert(said.end(), some.begin(), some.end());
	}
	CHECK(store.Dry() == 1 && some[0] == 0.0f && some[255] == 0.0f && tone.Bend(said) < STEP);
	said.clear();
	run(tone, 60, 0);
	const Tone other {.rate = 44100};
	run(other, 60, 0);
	CHECK(store.Rate() == 44100 && tone.Bend(said) < STEP);
	const std::vector<uint8_t> piece(64, 1);
	CHECK(!store.Put({.rate = 100}, 0, piece) && !store.Put({.rate = 999999}, 0, piece) && !store.Put({.channels = 0}, 0, piece) &&
	      !store.Put({.coding = static_cast<SoundCoding>(7)}, 0, piece) && !store.Put({}, 0, {}));
	CHECK(store.Put({.channels = 1}, UINT32_MAX, piece) && store.Put({.channels = 8}, 0, piece));
	for (int i = 0; i < 5000; i++) { // nobody takes anything
		store.Put({.frames = 174}, 1, tone.Piece(0, 174));
	}
	store.Take(some);
	CHECK(std::all_of(some.begin(), some.end(), [](float x) { return std::isfinite(x) && std::fabs(x) <= 1.0f; }) && store.WaitingMs() < 800);
}

// Several channels, each with a tone of its own; some of it never comes, and in between it is stereo.
void SoundInSeveral() {
	constexpr std::array<double, 8> HZ = {440, 550, 660, 110, 770, 880, 990, 1100};
	std::array<std::vector<float>, 8> said;
	SoundStore                        store;
	std::vector<float>                some;
	uint64_t                          at = 0;
	const auto                        run = [&](uint32_t channels, uint32_t frames, double seconds, uint32_t lose) {
		uint32_t missing = 0;
		for (uint32_t n = 0; n * frames < seconds * 48000; n++, at += frames) {
			if (lose != 0 && n % lose == lose - 1) {
				missing++;
			} else {
				std::vector<uint8_t> piece;
				for (uint32_t i = 0; i < frames; i++) {
					for (uint32_t c = 0; c < channels; c++) {
						const auto v = static_cast<uint16_t>(Tone {.hz = HZ[c]}.At(at + i));
						piece.push_back(static_cast<uint8_t>(v));
						piece.push_back(static_cast<uint8_t>(v >> 8u));
					}
				}
				CHECK(store.Put({.channels = static_cast<uint8_t>(channels), .frames = static_cast<uint16_t>(frames)}, missing, piece) && store.Channels() == channels);
				missing = 0;
			}
			some.assign(size_t {frames} * channels, 9.0f);
			store.Take(some);
			for (uint32_t i = 0; i < frames; i++) {
				for (uint32_t c = 0; c < 8; c++) {
					for (int side = 0; side < 2; side++) { // (Bend looks at every second one)
						said[c].push_back(c < channels ? some[size_t {i} * channels + c] : 0.0f);
					}
				}
			}
		}
	};
	const auto bends = [&](size_t channels) {
		double worst = 0;
		for (size_t c = 0; c < channels; c++) {
			worst = std::max(worst, Tone {.hz = HZ[c]}.Bend(said[c]) * HZ[c] / 440); // (STEP is for 440 Hz. In shares of its own, a tone that turns round bends the less the higher it is)
		}
		return worst;
	};
	run(8, 40, 3, 0);
	for (size_t c = 0; c < 8; c++) { // each where it belongs: nothing but its own tone is in it
		CHECK(Rest(Tone {.hz = HZ[c]}, said[c], 24000) < -60);
	}
	run(8, 40, 3, 50);
	CHECK(store.Missing() == 71 && store.Dry() == 0 && bends(8) < STEP); // (the last of the 72 is not known yet)
	std::printf("8 channels, 2 %% missing: largest bend %.2f\n", bends(8));
	run(2, 120, 1, 0);
	run(6, 40, 1, 0);
	run(8, 40, 1, 0);
	run(2, 120, 1, 0);
	std::printf("then 2, 6, 8, 2: largest bend in front %.2f\n", bends(2)); // (the others stop where they are: there is no place for them any more)
	CHECK(bends(2) < STEP && store.Dry() == 0 && store.Cut() == 0);
	// No later than two: with the same steps of the network and the sound card, the first two channels are to the bit what they are alone.
	SoundStore           two, eight;
	std::vector<float>   of_two, of_eight;
	std::vector<uint8_t> pieces[2];
	for (uint32_t n = 0; n < 6000; n++) { // 5 s
		for (int k = 0; k < 2; k++) {
			pieces[k].clear();
			for (uint32_t i = 0; i < 40 * (k == 0 ? 2u : 8u); i++) {
				const uint32_t channel = i % (k == 0 ? 2 : 8);
				const auto     v       = static_cast<uint16_t>(Tone {.hz = HZ[channel]}.At(uint64_t {n} * 40 + i / (k == 0 ? 2 : 8)));
				pieces[k].push_back(static_cast<uint8_t>(v));
				pieces[k].push_back(static_cast<uint8_t>(v >> 8u));
			}
		}
		CHECK(two.Put({.channels = 2, .frames = 40}, n % 50 == 49, pieces[0]) && eight.Put({.channels = 8, .frames = 40}, n % 50 == 49, pieces[1]));
		if (n % 26 == 25) { // the card takes what has come, in larger steps
			of_two.assign(size_t {1024} * 2, 0);
			of_eight.assign(size_t {1024} * 8, 0);
			two.Take(of_two);
			eight.Take(of_eight);
			bool same = two.WaitingMs() == eight.WaitingMs();
			for (size_t i = 0; i < 1024; i++) {
				same = same && of_two[i * 2] == of_eight[i * 8] && of_two[i * 2 + 1] == of_eight[i * 8 + 1];
			}
			CHECK(same);
		}
	}
	CHECK(!store.Put({.rate = 96000, .channels = 8}, 0, std::vector<uint8_t>(640)) && store.Put({.rate = 48000, .channels = 5}, 0, std::vector<uint8_t>(640)) && store.Channels() == 2);
}

// The real way through SDL, with its driver that plays nothing at the right pace.
void SoundThroughSdl() {
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
	if (!SDL_Init(SDL_INIT_AUDIO)) {
		std::printf("FAILED SDL has no dummy driver for sound: %s\n", SDL_GetError());
		g_failed++;
		return;
	}
	MadeUpFeed feed;
	const auto sound = MakeSound();
	Error      error;
	CHECK(sound->Begin(feed, error));
	const Tone     tone;
	const uint64_t began = NowUs();
	uint64_t       sent  = 0;
	while (NowUs() - began < 3000000) {
		for (; sent * 174 * 1000000 / 48000 < NowUs() - began; sent++) {
			feed.Put(MadeUpPiece {.format = {.frames = 174}, .bytes = tone.Piece(sent * 174, 174), .missing = 0});
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	const auto f = sound->Figures();
	std::printf("through SDL for 3 s: %u Hz, %llu pieces, %.0f ms waiting, dry %u times, cut %u times\n", f.rate, static_cast<unsigned long long>(f.pieces),
	            static_cast<double>(f.waiting_ms), f.dry, f.cut);
	CHECK(f.rate == 48000 && f.pieces > 780 && f.dry <= 1 && f.waiting_ms > 20 && f.waiting_ms < 120);
	// Put away: the device is given back, and nobody takes what comes. Then it goes on.
	const auto taken = [&] { return sound->Figures().pieces; };
	CHECK(sound->Rest(true) && sound->Rest(true));
	const auto resting = taken();
	feed.Put(MadeUpPiece {.format = {.frames = 174}, .bytes = tone.Piece(0, 174), .missing = 0});
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(taken() == resting);
	CHECK(sound->Rest(false) && sound->Rest(false));
	for (int i = 0; i < 200 && taken() == resting; i++) {
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	CHECK(taken() > resting);
	sound->Silent(true);
	sound->End();
	CHECK(sound->Rest(true) && sound->Rest(false)); // there is nothing to be given back
	CHECK(sound->Begin(feed, error)); // again
	sound->End();
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
	CHECK(!sound->Begin(feed, error) && error.Any()); // nobody asked SDL for sound
}

void Keys() {
	SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
	if (!SDL_Init(SDL_INIT_VIDEO)) {
		std::printf("FAILED SDL has no dummy driver for windows: %s\n", SDL_GetError());
		g_failed++;
		return;
	}
	SDL_Window*    window = SDL_CreateWindow("test", 320, 200, SDL_WINDOW_HIDDEN);
	FullscreenKeys keys;
	const auto     full = [&] {
		SDL_SyncWindow(window);
		return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
	};
	SDL_Event key {};
	key.type    = SDL_EVENT_KEY_DOWN;
	key.key.key = SDLK_F11;
	CHECK(keys.Take(key, window) && full());
	key.key.repeat = true;
	CHECK(keys.Take(key, window) && full());
	key.key.repeat = false;
	key.key.key    = SDLK_RETURN;
	CHECK(!keys.Take(key, window));
	key.key.mod = SDL_KMOD_LALT;
	CHECK(keys.Take(key, window) && !full());
	const auto button = [&](Uint32 type, SDL_GamepadButton which, SDL_JoystickID pad) {
		SDL_Event e {};
		e.type           = type;
		e.gbutton.button = static_cast<Uint8>(which);
		e.gbutton.which  = pad;
		return keys.Take(e, window);
	};
	CHECK(!button(SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_GAMEPAD_BUTTON_LEFT_STICK, 5) && !full());
	CHECK(!button(SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_GAMEPAD_BUTTON_BACK, 5) && !button(SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_GAMEPAD_BUTTON_LEFT_STICK, 6) && !full());
	CHECK(button(SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_GAMEPAD_BUTTON_LEFT_STICK, 5) && full());
	CHECK(!button(SDL_EVENT_GAMEPAD_BUTTON_UP, SDL_GAMEPAD_BUTTON_BACK, 5) && !button(SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_GAMEPAD_BUTTON_LEFT_STICK, 5) && full());
	SDL_DestroyWindow(window);
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

} // namespace

// What a screen is told of an HDR title.
void Metadata() {
	const auto m = HdrScreen::Metadata(*LightOfNits(1500, 800, 0.01f));
	CHECK(m.sType == VK_STRUCTURE_TYPE_HDR_METADATA_EXT && m.maxLuminance == 1500 && m.minLuminance == 0.01f && m.maxContentLightLevel == 1500 && m.maxFrameAverageLightLevel == 800);
	CHECK(m.displayPrimaryRed.x == 0.708f && m.displayPrimaryRed.y == 0.292f && m.displayPrimaryGreen.x == 0.170f && m.displayPrimaryGreen.y == 0.797f && m.displayPrimaryBlue.x == 0.131f &&
	      m.displayPrimaryBlue.y == 0.046f && m.whitePoint.x == 0.3127f && m.whitePoint.y == 0.3290f);
}

int main(int, char**) {
	Fits();
	Filters();
	SoundFollows();
	SoundIsClean();
	SoundWithoutClicks();
	SoundInSeveral();
	SoundThroughSdl();
	Keys();
	Metadata();
	SDL_Quit();
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
