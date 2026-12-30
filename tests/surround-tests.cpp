// Sound in more than two channels, the whole way: a title that gives a tone of its own for each loudspeaker, the session, a network, the app's store and SDL, whose driver writes what the sound
// card would get into a file. Nothing is heard.
#include "app/player/loudspeakers.h"
#include "app/player/player.h"
#include "session/appSession.h"
#include "session/hostSession.h"
#include "tests/relay.h"
#include "transport/sleeper.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace KytyLink;

namespace {

int g_failed = 0;

void Check(bool is, const char* what, int line) {
	if (!is) {
		std::printf("FAILED line %d: %s\n", line, what);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

constexpr double   PI     = 3.14159265358979;
constexpr uint64_t SECOND = 1000000;
constexpr double   LOUD   = 0.2;
// Front left, front right, centre, LFE, and the four behind them, or with 6 channels the two.
constexpr std::array<double, 8> TONES = {500, 700, 1100, 100, 1300, 1700, 1900, 2300};

template <typename Is>
bool Until(uint64_t most_us, Is is) {
	for (const uint64_t until = NowUs() + most_us; !is(); std::this_thread::sleep_for(std::chrono::milliseconds(2))) {
		if (NowUs() >= until) {
			return false;
		}
	}
	return true;
}

// What the test says the system has: outputs 1, 2, 3, ..., with so many loudspeakers each. All asked from the window's thread, which is the test's.
std::vector<int> g_loudspeakers {2};
size_t           g_which = 0;     // the usual one
int              g_new   = -1;    // one that is not among the others: it has just come
bool             g_windows = false; // an open output says what it has, and a closed one what it had: g_was
std::vector<int> g_was;
int              g_opened = 0;    // times
std::string      Name(size_t i) { return "Output " + std::to_string(i + 1); }
int              Closed(size_t i) { return g_windows ? g_was[i] : g_loudspeakers[i]; }
SoundOutput Usual(int opened_with) {
	g_opened += opened_with == 0 ? 1 : 0;
	return {Name(g_which), opened_with == 0 ? Closed(g_which) : g_windows ? g_loudspeakers[g_which] : opened_with};
}
std::vector<SoundOutput> Others() {
	std::vector<SoundOutput> others;
	for (size_t i = 0; i < g_loudspeakers.size(); i++) {
		if (i != g_which && static_cast<int>(i) != g_new) {
			others.push_back({Name(i), Closed(i)});
		}
	}
	return others;
}
void Has(std::vector<int> loudspeakers, bool windows = false) {
	g_was = g_loudspeakers = std::move(loudspeakers);
	g_which   = 0;
	g_new     = -1;
	g_windows = windows;
	g_opened  = 0;
}

const std::string& File() {
	static const std::string file = (std::filesystem::temp_directory_path() / ("kytylink-surround-" + std::to_string(NowUs()) + ".raw")).string();
	return file;
}

// A title that asks each time how many channels there are, or, as an emulator that knows nothing of this, does not.
class Title {
public:
	Title(HostSession& host, bool asks, int always = 0): m_host(host), m_asks(asks), m_always(always), m_thread([this] { Play(); }) {}
	~Title() {
		m_over = true;
		m_thread.join();
	}

private:
	void Play() {
		constexpr uint32_t   FRAMES = 1024; // the longest that is usual
		Sleeper              sleeper;
		std::vector<int16_t> block;
		uint64_t             n = 0;
		for (uint64_t at = NowUs(); !m_over; at += FRAMES * SECOND / 48000) {
			sleeper.Until(at);
			const uint8_t takes    = m_host.SoundChannels();
			const size_t  channels = m_always != 0 ? static_cast<size_t>(m_always) : m_asks && takes > 2 ? takes : 2;
			block.resize(FRAMES * channels);
			for (uint32_t i = 0; i < FRAMES; i++, n++) {
				for (size_t c = 0; c < channels; c++) {
					block[i * channels + c] = static_cast<int16_t>(std::lround(LOUD * 32767 * std::sin(2 * PI * TONES[c] * static_cast<double>(n) / 48000)));
				}
			}
			m_host.SendSound({reinterpret_cast<const uint8_t*>(block.data()), block.size() * 2}, static_cast<uint8_t>(channels));
		}
	}

	HostSession&      m_host;
	bool              m_asks;
	int               m_always;
	std::atomic<bool> m_over {false};
	std::thread       m_thread;
};

struct Rig {
	HostSession                  host;
	AppSession                   app {"Test"};
	std::unique_ptr<PlayerSound> sound = MakeSound({Usual, Others});
	SessionSecret                secret;
	PlayerCan                    can {.width = 640, .height = 360};
	bool                         says = true; // else an app that knows nothing of this

	explicit Rig(Relay* relay = nullptr) {
		std::array<uint8_t, KEY_BYTES> bytes {1, 2, 3};
		Error                          error;
		CHECK(secret.Set(bytes, error));
		HostSettings settings {.datagram_port = relay != nullptr ? relay->DatagramPort() : uint16_t {0}, .secret = secret};
		settings.doors[0] = relay != nullptr ? Relay::Host() : Address::Loopback(Family::V4, 0);
		CHECK(host.Begin(settings, {.width = 640, .height = 360}, error));
		if (relay != nullptr) {
			relay->Begin(host.Door(0));
		}
		m_to = relay != nullptr ? relay->Door() : host.Door(0);
	}
	void Connect() {
		Error error;
		CHECK(sound->Begin(app.Player(), error));
		Turn();
		app.Connect(m_to, secret, can);
		CHECK(While(5 * SECOND, [&] { return app.Status().link == LinkStep::Connected && host.Status().connection != 0; }));
	}
	// One turn of the window's loop.
	void Turn() {
		can.sound_channels = says ? sound->Speakers(NowUs()) : uint8_t {2};
		app.Wish(can);
	}
	template <typename Is>
	bool While(uint64_t most_us, Is is) {
		return Until(most_us, [&] {
			Turn();
			return is();
		});
	}
	void Play(uint64_t us) {
		(void)While(us, [] { return false; });
	}
	// What the sound card got in the last half second, before that which SDL has not written yet; it ends the sound.
	std::vector<float> Said(int channels) {
		const auto f = sound->Figures();
		CHECK(f.dry <= 1);
		sound->End();
		std::ifstream      in(File(), std::ios::binary);
		std::vector<char>  bytes((std::istreambuf_iterator<char>(in)), {});
		std::vector<float> all(bytes.size() / sizeof(float));
		std::memcpy(all.data(), bytes.data(), all.size() * sizeof(float));
		const size_t each = 24000 * static_cast<size_t>(channels);
		all.resize(all.size() / static_cast<size_t>(channels) * static_cast<size_t>(channels));
		return all.size() < each ? std::vector<float> {} : std::vector<float>(all.end() - static_cast<ptrdiff_t>(each), all.end());
	}

private:
	Address m_to;
};

// How loud a tone is in one channel, in the middle one of some short parts, in Hann's window: the driver that writes the file is no sound card and falls behind, so a part may have a cut in it. The
// store plays up to half a percent faster or slower, so of a high tone some is missed: hz 0 is all that there is, as if it was one tone.
double Loud(const std::vector<float>& said, int channels, int channel, double hz) {
	constexpr size_t    PART = 2400;
	const size_t        frames = said.size() / static_cast<size_t>(channels);
	std::vector<double> parts;
	for (size_t from = 0; from + PART <= frames; from += PART) {
		double s = 0, c = 0, all = 0;
		for (size_t i = 0; i < PART; i++) {
			const double one = static_cast<double>(said[(from + i) * static_cast<size_t>(channels) + static_cast<size_t>(channel)]);
			all += one * one;
			const double v = one * (1 - std::cos(2 * PI * static_cast<double>(i) / PART));
			s += v * std::sin(2 * PI * hz * static_cast<double>(i) / 48000);
			c += v * std::cos(2 * PI * hz * static_cast<double>(i) / 48000);
		}
		parts.push_back(hz == 0 ? std::sqrt(2 * all / PART) : 2 * std::sqrt(s * s + c * c) / PART);
	}
	if (parts.empty()) {
		return 0;
	}
	std::sort(parts.begin(), parts.end());
	return parts[parts.size() / 2];
}

// Each loudspeaker says its own tone as loud as the title did, and none of the others'.
bool EachItsOwn(const std::vector<float>& said, int channels, const char* what) {
	if (said.empty()) {
		std::printf("%s: nothing was said\n", what);
		return false;
	}
	double own = 1e9, others = 0;
	bool   is  = true;
	for (int c = 0; c < channels; c++) {
		own = std::min(own, Loud(said, channels, c, 0));
		for (size_t t = 0; t < TONES.size(); t++) {
			if (static_cast<int>(t) == c) {
				is = is && Loud(said, channels, c, TONES[t]) > LOUD * 0.7;
			} else {
				others = std::max(others, Loud(said, channels, c, TONES[t]));
			}
		}
	}
	std::printf("%s: each loudspeaker's own tone is at %.2f dB at least, any other at %.0f dB at most\n", what, 20 * std::log10(own / LOUD), 20 * std::log10(std::max(others, 1e-9) / LOUD));
	return is && own > LOUD * 0.95 && others < LOUD * 0.01;
}

void WholeWay() {
	for (const int channels: {8, 6, 2}) {
		Has({channels});
		Rig rig;
		rig.Connect();
		CHECK(rig.host.SoundChannels() == channels && rig.host.Status().app.sound_channels == channels);
		Title title(rig.host, true);
		rig.Play(2 * SECOND);
		const auto f = rig.sound->Figures();
		CHECK(f.channels == static_cast<uint32_t>(channels) && f.missing == 0);
		// 2.5 ms in each piece of two channels, and 0.83 ms with more.
		const uint64_t began = NowUs();
		rig.Play(SECOND);
		const double each_second = static_cast<double>(rig.sound->Figures().pieces - f.pieces) * 1e6 / static_cast<double>(NowUs() - began);
		std::printf("%d channels: %.0f pieces a second\n", channels, each_second);
		CHECK(std::abs(each_second / (channels == 2 ? 400 : 1200) - 1) < 0.1);
		CHECK(EachItsOwn(rig.Said(channels), channels, (std::to_string(channels) + " channels").c_str()));
	}
	// Four or five are no surround that anything is made for, and 7 has all that 5.1 has.
	CHECK(CheckedSoundChannels(4) == 2 && CheckedSoundChannels(5) == 2 && CheckedSoundChannels(7) == 6 && CheckedSoundChannels(12) == 8 && CheckedSoundChannels(0) == 2);
}

// 5.1 for an output with 7.1, and more than the app has said, which is not sent.
void OtherCounts() {
	Has({8});
	{
		Rig rig;
		rig.Connect();
		Title title(rig.host, true, 6);
		rig.Play(2 * SECOND);
		CHECK(rig.sound->Figures().channels == 6);
		auto said = rig.Said(8);
		CHECK(!said.empty());
		// The six are where SDL has them on 7.1, and the sides are silent.
		for (int c = 0; c < 8 && !said.empty(); c++) {
			for (size_t t = 0; t < 6; t++) {
				const double loud = Loud(said, 8, c, TONES[t]);
				CHECK(static_cast<int>(t) == c ? loud > LOUD * 0.7 : loud < LOUD * 0.01);
			}
		}
	}
	Has({6});
	Rig rig;
	rig.Connect();
	Title      title(rig.host, true, 8);
	const auto before = rig.sound->Figures().pieces;
	rig.Play(SECOND / 2);
	CHECK(rig.sound->Figures().pieces == before);
}

// What is believed when the system says different things of the same output.
void WhoIsRight() {
	Loudspeakers l;
	l.Open({"A", 2}, 2);
	CHECK(l.Now() == 2); // it may only say what it was opened with
	l.Closed({"A", 8});
	CHECK(l.Now() == 8);
	l.Open({"A", 2}, 8);
	CHECK(l.Now() == 2); // open, and not our number: that is so
	l.Open({"A", 2}, 2);
	l.Closed({"A", 8});
	CHECK(l.Now() == 2); // the old word again
	l.Closed({"A", 6});
	CHECK(l.Now() == 6); // a new one
	l.Closed({"B", 7});
	l.Only({{"B", 7}});
	CHECK(l.Now() == 6); // the one in use is not among the others
	l.Open({"B", 2}, 2);
	CHECK(l.Now() == 6);
	l.Only({});
	l.Open({"A", 2}, 2);
	CHECK(l.Now() == 2); // it had gone
}

// The output becomes another one while the title plays.
struct Playing {
	Rig                  rig;
	std::optional<Title> title;

	explicit Playing(bool asks = true) {
		rig.Connect();
		title.emplace(rig.host, asks);
	}
	bool Comes(int channels) {
		const uint64_t began = NowUs();
		const bool     is    = rig.While(3 * SECOND, [&] { return rig.host.SoundChannels() == channels && rig.sound->Figures().channels == static_cast<uint32_t>(channels); });
		std::printf("%d channels came %llu ms after the output had changed\n", channels, static_cast<unsigned long long>((NowUs() - began) / 1000));
		return is;
	}
	// The number stays, and the output is not opened again and again.
	bool Stays(int channels) {
		const int opened = g_opened;
		bool      is     = true;
		(void)rig.While(2 * SECOND, [&] {
			is = is && rig.host.SoundChannels() == channels && rig.sound->Figures().channels == static_cast<uint32_t>(channels);
			return !is;
		});
		return is && g_opened == opened;
	}
};
void OutputChanges() {
	{
		Has({8, 2, 6, 2});
		Playing p;
		CHECK(p.Comes(8));
		for (const size_t to: {1, 2, 0, 3, 0}) { // headphones are plugged in; other loudspeakers
			p.rig.Play(SECOND / 2);
			g_which = to;
			CHECK(p.Comes(g_loudspeakers[to]));
		}
		CHECK(p.Stays(8) && p.rig.app.Status().link == LinkStep::Connected && p.rig.host.Status().connection == 1 && p.rig.sound->Figures().missing == 0);
		CHECK(EachItsOwn(p.rig.Said(8), 8, "after five changes"));
	}
	{ // one comes and is in use at once: it is asked by closing it
		Has({8, 6});
		g_new = 1;
		Playing p;
		CHECK(p.Comes(8));
		g_which = 1;
		CHECK(p.Comes(6) && p.Stays(6));
	}
	for (const auto [before, after]: {std::pair {8, 2}, {2, 8}, {8, 6}}) { // Windows: its loudspeakers are set anew, and what it says while it is closed stays the old number
		Has({before}, true);
		Playing p;
		CHECK(p.Comes(before));
		p.rig.Play(SECOND / 2);
		g_loudspeakers = {after};
		CHECK(p.Comes(after) && p.Stays(after));
		g_loudspeakers = {before};
		CHECK(p.Comes(before) && p.Stays(before));
	}
}

// While a title comes in two channels the output is opened once, as in version 0.1, whatever becomes of it.
void StereoIsLeftAlone() {
	for (const bool windows: {false, true}) {
		Has({2, 8, 6}, windows);
		g_new = 2;
		Playing p(false);
		for (const size_t to: {1, 0, 2, 1}) {
			p.rig.Play(SECOND * 7 / 10);
			g_which = to;
		}
		g_loudspeakers = {2, 6, 6};
		p.rig.Play(SECOND * 7 / 10);
		CHECK(g_opened == 1 && p.rig.sound->Figures().channels == 2 && p.rig.sound->Figures().missing == 0);
		CHECK(EachItsOwn(p.rig.Said(2), 2, "a title in two channels, with other outputs"));
	}
}

void LostPieces() {
	Has({8});
	Error error;
	for (const uint32_t run: {1u, 4u}) {
		Relay relay;
		CHECK(relay.Listen(error));
		Rig rig(&relay);
		rig.Connect();
		Title title(rig.host, true);
		rig.Play(SECOND);
		relay.lose_run = run;
		relay.lose     = 20;
		rig.Play(3 * SECOND);
		const auto f = rig.sound->Figures();
		std::printf("2 %% of the datagrams are lost, %u in a row: %llu lost, %llu of %llu pieces missing\n", run, static_cast<unsigned long long>(relay.Lost()), static_cast<unsigned long long>(f.missing),
		            static_cast<unsigned long long>(f.pieces));
		CHECK(relay.Lost() > 20 && f.pieces > 4000 && f.missing * 50 < f.pieces && (run == 1 || f.missing != 0));
		relay.lose = 0;
		rig.Play(SECOND);
		CHECK(EachItsOwn(rig.Said(8), 8, "after the losses"));
	}
}

// One of the two says or gives nothing of this, as one of version 0.1 or an emulator that knows only two: stereo as ever.
void OlderEnds() {
	Has({8});
	{ // the app
		Rig rig;
		rig.says = false;
		rig.Connect();
		CHECK(rig.host.SoundChannels() == 2);
		Title title(rig.host, true);
		rig.Play(2 * SECOND);
		CHECK(rig.sound->Figures().channels == 2 && rig.sound->Figures().missing == 0);
		CHECK(EachItsOwn(rig.Said(2), 2, "an app that says nothing"));
	}
	{ // the host: the output is opened for two, so that the system does with them what it always did
		Rig rig;
		rig.Connect();
		Title title(rig.host, false);
		rig.Play(2 * SECOND);
		CHECK(rig.sound->Figures().channels == 2 && rig.sound->Figures().missing == 0);
		CHECK(EachItsOwn(rig.Said(2), 2, "a host that gives two"));
	}
	AppCan                                        can {.pieces = 1000, .pyrowave = true, .sdr = true, .sound = true}, back;
	std::array<uint8_t, MAX_CONTROL>              stereo, other;
	const size_t                                  size = WriteAppGreeting(can, stereo);
	GreetingReader                                r;
	CHECK(r.Read(std::span<const uint8_t>(stereo).first(size)) && !r.Has(Capability::SoundChannels)); // nothing is in it that was not there before
	CHECK(ReadAppGreeting(std::span<const uint8_t>(stereo).first(size), {}, back) && back.sound_channels == 2);
	can.sound_channels = 6;
	const size_t with = WriteAppGreeting(can, other);
	CHECK(r.Read(std::span<const uint8_t>(other).first(with)) && r.Number(Capability::SoundChannels, 0) == 6 && ReadAppGreeting(std::span<const uint8_t>(other).first(with), {}, back) && back == can);
}

} // namespace

int main(int, char**) {
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
	SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, File().c_str());
	SDL_SetLogPriorities(SDL_LOG_PRIORITY_INVALID);
	if (!SDL_Init(SDL_INIT_AUDIO)) {
		std::printf("FAILED SDL has no driver that writes sound into a file: %s\n", SDL_GetError());
		return 1;
	}
	WholeWay();
	OtherCounts();
	WhoIsRight();
	OutputChanges();
	StereoIsLeftAlone();
	LostPieces();
	OlderEnds();
	SDL_Quit();
	std::error_code ignored;
	std::filesystem::remove(File(), ignored);
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
