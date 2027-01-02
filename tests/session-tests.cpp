// Both ends of a connection against each other on this machine: directly, and through a network that is made bad (relay.h).
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for strcpy
#endif
#include "made-up-network.h"
#include "made-up-title.h"
#include "relay.h"
#include "some-of-them.h"
#include "session/appSession.h"
#include "session/fullColour.h"
#include "session/hostPictures.h"
#include "session/hostSession.h"
#include "session/hostSound.h"
#include "session/line.h"
#include "session/mediaEnd.h"
#include "session/networkSign.h"
#include "session/padPace.h"
#include "session/secretFile.h"
#include "transport/door.h"
#include "transport/sleeper.h"
#include "transport/tcpSocket.h"

#ifdef __linux__
#include <malloc.h>
#endif

#include <algorithm>
#include <cmath>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <functional>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

#ifdef __linux__
#include <netinet/in.h>
#include <netinet/ip.h>
#include <sched.h>
#include <sys/socket.h>
#endif

using namespace KytyLink;

namespace {

std::atomic<int> g_failed {0};

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		std::fflush(stdout);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

constexpr uint64_t SECOND = 1000000;
constexpr SoundFormat SOUND {.frames = 120};

void Pause(uint64_t us) {
	thread_local Sleeper sleeper; // the standard's sleeps up to 15 ms longer on Windows
	sleeper.Until(NowUs() + us);
}

// Until it is so, or for so long. False: it did not become so.
template <typename Is>
bool Until(uint64_t most_us, Is is) {
	for (const uint64_t until = NowUs() + most_us; !is();) {
		if (NowUs() >= until) {
			return false;
		}
		Pause(1000);
	}
	return true;
}

SessionSecret Secret(uint8_t which = 1) {
	std::array<uint8_t, KEY_BYTES> bytes;
	SessionSecret                  secret;
	Error                          error;
	bytes.fill(which);
	secret.Set(bytes, error);
	return secret;
}

HostSettings At(Family family, uint16_t datagram_port = 0) {
	HostSettings s {.datagram_port = datagram_port, .secret = Secret()};
	s.doors[family == Family::V4 ? 0 : 1] = Address::Loopback(family, 0);
	std::strcpy(s.name.data(), "Host");
	return s;
}

HostSettings Behind(const Relay& relay) { // that network between it and its app
	HostSettings s = At(Family::V4, relay.DatagramPort());
	s.doors[0]     = Relay::Host();
	return s;
}

HostOffer Offer(uint32_t width = 1280, uint32_t height = 720) {
	return {.width = width, .height = height, .sound = SOUND};
}

// The longest that a call has taken.
class Longest {
public:
	template <typename Call>
	auto operator()(Call call) {
		const uint64_t before = NowUs();
		auto           result = call();
		const uint64_t took   = NowUs() - before;
		for (uint64_t now = m_us; took > now && !m_us.compare_exchange_weak(now, took);) {
		}
		return result;
	}
	[[nodiscard]] uint64_t Us() const { return m_us; }

private:
	std::atomic<uint64_t> m_us {0};
};

// The emulator with a title: a thread that draws, one for the sound.
class Title {
public:
	std::atomic<uint32_t> begun {0};
	std::atomic<uint32_t> bytes {0}; // of the last one
	std::atomic<bool>     picture_wrong {false};
	std::atomic<uint32_t> rate; // pictures a second
	Longest               picture_calls, sound_calls;

	explicit Title(HostSession& host, uint32_t pictures = 60): rate(pictures), m_host(host) {
		m_draws = std::thread([this] { Draw(); });
		m_plays = std::thread([this] { Play(); });
	}
	~Title() {
		m_over = true;
		m_draws.join();
		m_plays.join();
	}

private:
	void Draw() {
		Sleeper        sleeper;
		MadeUpPictures pictures;
		for (uint64_t at = NowUs(); !m_over; at += 1000000 / rate) {
			const uint64_t now    = sleeper.Until(at);
			const auto     wanted = picture_calls([&] { return m_host.NextPicture(now); });
			if (wanted.connection == 0) {
				continue;
			}
			const auto coded = pictures.Next(wanted);
			const auto sent  = picture_calls([&] { return m_host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded); });
			if (sent == PictureSent::Yes) {
				begun++;
				bytes = static_cast<uint32_t>(coded.bytes.size());
			} else if (sent != PictureSent::Nobody) {
				picture_wrong = true;
			}
		}
	}
	// Blocks of 512 frames, as titles have them, each sample one more than the one before.
	void Play() {
		Sleeper                   sleeper;
		std::array<uint16_t, 1024> block;
		uint32_t                  sample = 0;
		for (uint64_t at = NowUs(); !m_over; at += 512 * SECOND / 48000) {
			sleeper.Until(at);
			for (size_t i = 0; i < 512; i++, sample++) {
				block[i * 2]     = static_cast<uint16_t>(sample);
				block[i * 2 + 1] = static_cast<uint16_t>(~sample);
			}
			sound_calls([&] {
				m_host.SendSound({reinterpret_cast<const uint8_t*>(block.data()), sizeof(block)});
				return 0;
			});
		}
	}

	HostSession&      m_host;
	std::atomic<bool> m_over {false};
	std::thread       m_draws, m_plays;
};

// The app's screen and sound: a thread that refreshes, one that plays.
class Watcher {
public:
	std::atomic<uint32_t> pictures {0}, whole {0}, wrong {0}, still_wrong {0};
	std::atomic<uint32_t> sounds {0}, sounds_missing {0}, sounds_wrong {0};
	std::atomic<uint32_t> width {0};
	Longest               calls;

	explicit Watcher(PlayerFeed& feed, uint32_t rate = 60): m_feed(feed), m_rate(rate) {
		m_draws = std::thread([this] { Draw(); });
		m_plays = std::thread([this] { Play(); });
	}
	~Watcher() {
		m_over = true;
		m_draws.join();
		m_plays.join();
	}
	// The menu as it is on the screen.
	[[nodiscard]] std::vector<uint8_t> Menu() {
		const std::lock_guard lock(m_mutex);
		return m_menu;
	}
	[[nodiscard]] bool WantsInput() const { return m_wants_input; }
	[[nodiscard]] OverlayArea Apart() {
		const std::lock_guard lock(m_mutex);
		return m_apart;
	}

private:
	void Draw() {
		Sleeper              sleeper;
		const PictureToShow* last = nullptr;
		std::vector<uint8_t> room;
		const uint64_t       period = SECOND / m_rate;
		for (uint64_t at = NowUs(); !m_over; at += period) {
			while (!m_over && NowUs() + 1000 < at) { // as one who shows a picture as soon as it is there
				m_feed.Wait(at);
			}
			const uint64_t now     = sleeper.Until(at);
			const auto*    picture = calls([&] { return m_feed.TakePicture(now, now + period); });
			if (picture != nullptr) {
				last = picture;
				pictures++;
				whole += picture->missing == 0 ? 1 : 0;
				wrong += picture->number <= m_number && m_number - picture->number < 1000000 && picture->facts.frame <= m_frame ? 1 : 0;
				wrong += MadeUpPictures::IsRight(picture->facts.frame, picture->packets) ? 0 : 1;
				wrong += picture->coarse == picture->packets.size() / MadeUpPictures::COARSE_PART ? 0 : 1; // also when some of them were cut on the way
				const auto gone = std::count_if(picture->packets.begin(), picture->packets.end(), [](const auto& p) { return p.empty(); });
				wrong += static_cast<uint32_t>(gone) == picture->missing ? 0 : 1;
				m_number = picture->number;
				m_frame  = picture->facts.frame;
				width    = picture->facts.flat_width;
				m_feed.Shown(picture->number, NowUs());
			} else if (last != nullptr) { // it stays, also when the connection ends
				still_wrong += MadeUpPictures::IsRight(last->facts.frame, last->packets) ? 0 : 1;
			}
			OverlayChange change;
			if (calls([&] { return m_feed.TakeOverlay(room, change); })) {
				if (room.size() < change.Bytes()) {
					room.resize(change.Bytes());
					if (!m_feed.TakeOverlay(room, change)) {
						continue;
					}
				}
				Paste(room, change);
			}
		}
	}
	void Paste(const std::vector<uint8_t>& room, const OverlayChange& c) {
		if (room.size() < c.Bytes()) { // it grew meanwhile
			return;
		}
		const std::lock_guard lock(m_mutex);
		const size_t          row = size_t {c.width} * 4;
		m_menu.resize(row * c.height);
		for (uint32_t y = 0; y < c.part_height; y++) {
			std::memcpy(m_menu.data() + row * (c.y + y) + size_t {c.x} * 4, room.data() + size_t {c.part_width} * 4 * y, size_t {c.part_width} * 4);
		}
		m_wants_input = c.wants_input;
		m_apart       = c.apart;
	}
	void Play() {
		std::optional<uint16_t> next;
		uint32_t                last = 0;
		while (!m_over) {
			SoundToPlay piece;
			while (m_feed.TakeSound(NowUs(), piece)) {
				if (piece.format != SOUND || piece.bytes.size() != size_t {SOUND.frames} * 4) {
					sounds_wrong++;
					continue;
				}
				std::array<uint16_t, SOUND.frames * 2> samples;
				std::memcpy(samples.data(), piece.bytes.data(), sizeof(samples));
				if (next && piece.number > last && samples[0] != static_cast<uint16_t>(*next + piece.missing * SOUND.frames)) {
					sounds_wrong++;
				}
				for (size_t i = 0; i < SOUND.frames; i++) {
					if (samples[i * 2] != static_cast<uint16_t>(samples[0] + i) || samples[i * 2 + 1] != static_cast<uint16_t>(~samples[i * 2])) {
						sounds_wrong++;
						break;
					}
				}
				next = static_cast<uint16_t>(samples[0] + SOUND.frames);
				last = piece.number; // another connection counts anew
				sounds++;
				sounds_missing += piece.missing;
			}
			Pause(2000);
		}
	}

	PlayerFeed&          m_feed;
	uint32_t             m_rate;
	uint32_t             m_number = 0;
	uint64_t             m_frame  = 0;
	std::atomic<bool>    m_over {false};
	std::atomic<bool>    m_wants_input {false};
	std::mutex           m_mutex;
	std::vector<uint8_t> m_menu;
	OverlayArea          m_apart;
	std::thread          m_draws, m_plays;
};

bool Connected(AppSession& app, uint64_t most_us = 5 * SECOND) {
	const bool is = Until(most_us, [&] { return app.Status().link == LinkStep::Connected; });
	if (!is) {
		const auto s = app.Status();
		std::printf("  not connected: link %d, problem %d, \"%s\"; %s\n", static_cast<int>(s.link), static_cast<int>(s.problem), s.note.data(), app.LastError().Text());
	}
	return is;
}

// ---- What the two agree on

void Settling() {
	const AppCan deck {.width = 1280, .height = 800, .pieces = 2000, .pyrowave = true, .sdr = true, .sound = true};
	Agreement    a;
	CHECK(Settle(Offer(3840, 2160), deck, 7, a) && a.session == 7 && a.width == 1280 && a.height == 720 && !a.eyes && a.colour == Colour::Sdr709);
	CHECK(a.picture_bytes == 1280 * 720 / 8 && a.picture_pieces == 2000 && a.rate == 60000 && a.sound == SOUND);
	CHECK(Settle(Offer(1280, 1024), deck, 7, a) && a.width == 1000 && a.height == 800);
	CHECK(Settle(Offer(640, 480), deck, 7, a) && a.width == 640 && a.height == 480); // never larger
	AppCan any = deck;
	any.width = any.height = 0;
	any.sound              = false;
	any.rate               = 30000;
	any.picture_bytes      = 50000;
	CHECK(Settle(Offer(3840, 2160), any, 7, a) && a.width == 3840 && a.height == 2160 && a.rate == 30000 && a.picture_bytes == 50000 && !a.sound);

	HostOffer vr = Offer();
	vr.eyes_width  = 4801;
	vr.eyes_height = 2040;
	vr.colour      = Colour::Hdr10;
	CHECK(Settle(vr, any, 7, a) && !a.eyes && a.width == 1280 && a.colour == Colour::Sdr709);
	any.two_eyes = any.hdr = true;
	CHECK(Settle(vr, any, 7, a) && a.eyes && a.width == 4800 && a.height == 2040 && a.colour == Colour::Hdr10);
	any.picture_bytes = 0;
	vr.eyes_width     = 4800;
	CHECK(Settle(vr, any, 7, a) && a.picture_bytes == 4800u * 2040 / 8 * 5 / 4); // HDR takes a quarter more; an app without it gets SDR, and as much as ever
	any.hdr = false;
	CHECK(Settle(vr, any, 7, a) && a.colour == Colour::Sdr709 && a.picture_bytes == 4800u * 2040 / 8);
	any.hdr            = true;
	vr.eyes_width      = 4801;
	// What the player lets the pictures take of the network: each one is smaller, and when it would be too small there are fewer.
	AppCan      little = any;
	const auto  under  = [&] { return uint64_t {a.picture_bytes} * a.rate / 1000 * 6 / 5 * 8 <= uint64_t {little.ceiling_kbit} * 1000; };
	little.rate         = 120000;
	little.ceiling_kbit = 50000;
	CHECK(Settle(Offer(1920, 1080), little, 7, a) && a.picture_bytes == 86805 && a.rate == 60000 && under());
	CHECK(Settle(Offer(3840, 2160), little, 7, a) && a.picture_bytes == 173610 && a.rate == 30000 && under());
	HostOffer quick = Offer(3840, 2160);
	quick.rate      = 120000;
	CHECK(Settle(quick, little, 7, a) && a.rate == 40000 && a.picture_bytes == 130206 && under());
	little.ceiling_kbit = 400000;
	CHECK(Settle(Offer(1920, 1080), little, 7, a) && a.picture_bytes == 1920 * 1080 / 8 && a.rate == 60000); // more than it needs
	little.ceiling_kbit = LEAST_CEILING;
	CHECK(Settle(quick, little, 7, a) && a.rate == 12000 && under()); // no fewer than that
	// It is one for a second: a title that makes fewer pictures than were agreed on has more for each, never more than without a ceiling. Colour and rate stay.
	{
		AppCan     headset = any;
		HostOffer  gives   = Offer(1920, 1080);
		HalfColour half    = HalfColour::No;
		gives.eyes_width = 4000;
		gives.eyes_height = 2040;
		gives.rate = headset.rate = 120000;
		headset.ceiling_kbit = 400000;
		const auto bytes = [&](uint32_t pace) {
			CHECK(Settle(gives, headset, 7, a, &half, pace) && a.rate == 120000);
			return a.picture_bytes;
		};
		CHECK(CeilingBytes(headset) == 41666666 && bytes(0) == 347222 && bytes(120000) == 347222 && bytes(110000) == 347222 && bytes(80000) == 520833 && bytes(130000) == 347222);
		CHECK(bytes(20000) == 4000 * 2040 / 8 && bytes(1) == 4000 * 2040 / 8);
		headset.picture_bytes = 400000; // what the app has room for
		CHECK(bytes(80000) == 400000);
		headset.picture_bytes = 0;
		headset.ceiling_kbit  = 0;
		CHECK(CeilingBytes(headset) == 0 && bytes(80000) == 4000 * 2040 / 8);
		// Full colour is not taken because the title is slow just now, and with it each picture has up to what that asks for.
		gives.eyes_width     = 0;
		gives.full_colour    = headset.full_colour = true;
		headset.pieces       = 5000;
		headset.ceiling_kbit = 300000;
		CHECK(bytes(60000) == 1920 * 1080 / 8 && half == HalfColour::Bitrate);
		headset.ceiling_kbit = 400000;
		CHECK(bytes(0) == 347222 && half == HalfColour::No && bytes(60000) == 1920 * 1080 / 8 * 3 / 2);
		// Fewer instead of worse ones: that goes by the agreed rate too.
		headset.full_colour  = false;
		headset.ceiling_kbit = 20000;
		CHECK(Settle(gives, headset, 7, a) && a.rate == 60000 && a.picture_bytes == 34722 && Settle(gives, headset, 7, a, nullptr, 60000) && a.rate == 60000 && a.picture_bytes == 34722);
		CHECK(Settle(gives, headset, 7, a, nullptr, 30000) && a.rate == 60000 && a.picture_bytes == 69444);
		// The pace to settle with stays while the title wavers, and is never quicker than that.
		uint32_t pace = 0, changed = 0;
		for (const uint32_t makes: {80000u, 82000u, 79000u, 78000u, 84000u, 90000u, 77000u}) {
			changed += NextPace(pace, makes) != std::exchange(pace, NextPace(pace, makes)) ? 1 : 0;
			CHECK(pace <= makes);
		}
		CHECK(changed == 1 && NextPace(pace, 119000) > 108000 && NextPace(pace, 40000) == 38000);
	}
	// Full colour takes that both have it, and half as many bytes again. Never for both eyes, and not for what PyroWave cannot count.
	{
		AppCan    wants = deck;
		HostOffer gives = Offer(1920, 1080);
		wants.width = wants.height = 0;
		wants.hdr = wants.two_eyes = true;
		HalfColour half = HalfColour::No;
		wants.pieces    = 5000;
		const auto codec = [&](bool app, bool host) {
			wants.full_colour = app;
			gives.full_colour = host;
			CHECK(Settle(gives, wants, 7, a, &half) && (half == HalfColour::No) == IsFullColour(a.codec));
			return a.codec;
		};
		CHECK(codec(false, false) == Codec::PyroWave1 && codec(true, false) == Codec::PyroWave1 && codec(false, true) == Codec::PyroWave1 && a.picture_bytes == 1920 * 1080 / 8);
		CHECK(codec(true, true) == Codec::PyroWave1Full && a.picture_bytes == 1920 * 1080 / 8 * 3 / 2 && a.width == 1920 && a.height == 1080);
		gives.colour = Colour::Hdr10;
		CHECK(codec(true, true) == Codec::PyroWave1Full && a.colour == Colour::Hdr10 && a.picture_bytes == 1920 * 1080 / 8 * 5 / 4 * 3 / 2);
		// Under a quarter more than 4:2:0 has, that looks better: the player's ceiling, the app's wish, or its room.
		gives.colour           = Colour::Sdr709;
		const uint32_t quarter = 1920 * 1080 / 8 * 5 / 4, enough = quarter * 60 / 125 * 6 / 5 + 1;
		wants.ceiling_kbit     = enough;
		CHECK(codec(true, true) == Codec::PyroWave1Full && a.picture_bytes >= quarter && a.picture_bytes < quarter + 50 && a.rate == 60000);
		wants.ceiling_kbit = enough - 5;
		CHECK(codec(true, true) == Codec::PyroWave1 && half == HalfColour::Bitrate && a.picture_bytes == 1920 * 1080 / 8);
		gives.rate = 30000; // fewer of them: it is enough again
		CHECK(codec(true, true) == Codec::PyroWave1Full && a.picture_bytes == 1920 * 1080 / 8 * 3 / 2);
		gives.rate         = 60000;
		wants.ceiling_kbit = 0;
		wants.picture_bytes = quarter - 1;
		CHECK(codec(true, true) == Codec::PyroWave1 && half == HalfColour::Bitrate);
		wants.picture_bytes = 0;
		wants.pieces        = 300;
		CHECK(codec(true, true) == Codec::PyroWave1 && half == HalfColour::Room);
		wants.pieces = 5000;
		CHECK(codec(false, true) == Codec::PyroWave1 && half == HalfColour::Wanted && codec(true, false) == Codec::PyroWave1 && half == HalfColour::Host);
		gives.eyes_width = gives.eyes_height = 2048;
		CHECK(codec(true, true) == Codec::PyroWave1 && a.eyes && half == HalfColour::Eyes);
		gives.eyes_width = 0;
		gives.width      = 8192;
		gives.height     = 2304;
		CHECK(codec(true, true) == Codec::PyroWave1Full);
		gives.height = 2306;
		CHECK(codec(true, true) == Codec::PyroWave1 && a.height == 2306 && half == HalfColour::Size);
	}
	AppCan headset     = any; // which wants a flat picture smaller than its eyes
	headset.width      = 1920;
	headset.height     = 1080;
	headset.eyes_width = 4000;
	CHECK(Settle(vr, headset, 7, a) && a.eyes && a.width == 1920); // half of it said is nothing said
	headset.eyes_height = 4000;
	CHECK(Settle(vr, headset, 7, a) && a.eyes && a.width == 4000 && a.height == 1698);
	vr.eyes_width = 0;
	CHECK(Settle(vr, headset, 7, a) && !a.eyes && a.width == 1280 && a.height == 720);
	vr.eyes_width = 4801;
	vr.width = vr.height = 0;
	any.two_eyes         = false;
	CHECK(!Settle(vr, any, 7, a)); // only eyes, and the app has one picture

	for (void (*spoil)(AppCan&): {+[](AppCan& c) { c.pyrowave = false; },
	                              +[](AppCan& c) { c.sdr = false; }, +[](AppCan& c) { c.pieces = 0; }, +[](AppCan& c) { c.width = 3; }}) {
		AppCan c = deck;
		spoil(c);
		CHECK(!Settle(Offer(), c, 7, a));
	}
	// Whatever comes, the result is one that can be written, within what both said.
	std::minstd_rand           random;
	std::array<uint8_t, 4096>  out;
	for (int i = 0; i < 20000; i++) {
		const auto some = [&]() -> uint32_t { return random() % 4 == 0 ? static_cast<uint32_t>(random()) * 2 : static_cast<uint32_t>(random() % 5000); };
		AppCan    c {.width = some(), .height = some(), .eyes_width = some(), .eyes_height = some(), .rate = some(), .pieces = some(), .picture_bytes = some(),
		              .pyrowave = true, .full_colour = random() % 2 == 0, .sdr = true, .two_eyes = random() % 2 == 0};
		HostOffer o {.width = some() % 17000, .height = some() % 17000,
		             .eyes_width = some() % 17000, .eyes_height = some() % 17000, .full_colour = random() % 2 == 0, .rate = some(), .picture_bytes = some()};
		if (Settle(o, c, 1, a)) {
			const bool     apart = a.eyes && c.eyes_width != 0 && c.eyes_height != 0;
			const uint32_t width = apart ? c.eyes_width : c.width, height = apart ? c.eyes_height : c.height;
			CHECK(WriteAgreement(a, out) != 0 && (width == 0 || a.width <= width) && (height == 0 || a.height <= height));
			CHECK(a.width <= (a.eyes ? o.eyes_width : o.width) && a.height <= (a.eyes ? o.eyes_height : o.height) && a.width % (a.eyes ? 4 : 2) == 0);
		}
	}

	constexpr HostPlayers ANY {.last = 2, .watch = true};
	// Nothing that comes is drawn or sent as it is.
	const auto greets = [&](uint32_t kbit, uint32_t nits, uint16_t tone) {
		AppCan c = deck, back;
		c.ceiling_kbit = kbit;
		c.look         = {nits, static_cast<ToneMapping>(tone)};
		CHECK(ReadAppGreeting(std::span(out).first(WriteAppGreeting(c, out)), ANY, back));
		return back;
	};
	CHECK(greets(100000, 143, 2).ceiling_kbit == 100000 && greets(1, 143, 2).look == (SdrLook {143, ToneMapping::Highlights}));
	CHECK(greets(1, 0, 0).ceiling_kbit == LEAST_CEILING && greets(UINT32_MAX, 0, 0).ceiling_kbit == MOST_CEILING);
	CHECK(greets(0, 0, 0).look == (SdrLook {100, ToneMapping::Natural}) && greets(0, UINT32_MAX, 65535).look == (SdrLook {300, ToneMapping::Natural}));
	const auto rates = [&](uint32_t rate) {
		AppCan c = deck, back;
		c.rate   = rate;
		CHECK(ReadAppGreeting(std::span(out).first(WriteAppGreeting(c, out)), ANY, back));
		return back.rate;
	};
	CHECK(rates(0) == 0 && rates(1) == 1000 && rates(59940) == 59940 && rates(280000) == 280000 && rates(UINT32_MAX) == 1000000);
	const auto lights = [&](ScreenLight light) {
		AppCan c = deck, back;
		c.light  = light;
		CHECK(ReadAppGreeting(std::span(out).first(WriteAppGreeting(c, out)), ANY, back));
		return back.light;
	};
	const ScreenLight right {.peak = 6500000, .frame = 3000000, .least = 50};
	CHECK(lights(right) == right && lights({1000000, 1000000, 10000}) && lights({100000000, 100000000, 0}));
	for (const ScreenLight wrong: {ScreenLight {}, {999999, 999999, 0}, {100000001, 5000000, 0}, {5000000, 5000001, 0}, {5000000, 999999, 0}, {5000000, 5000000, 10001}, {UINT32_MAX, UINT32_MAX, UINT32_MAX}}) {
		CHECK(!lights(wrong));
	}
	CHECK(LightOfNits(650, 300, 0.005f) == right && !LightOfNits(650, 700, 0) && !LightOfNits(NAN, 300, 0) && !LightOfNits(650, 300, NAN) && !LightOfNits(INFINITY, 300, 0) && !LightOfNits(650, 300, -1));
	// Full colour is one more number in the list of codecs: who does not know it still finds the one that was always there.
	const auto codecs = [&](bool full_colour) {
		AppCan c      = deck, back;
		c.full_colour = full_colour;
		const auto     message = std::span<const uint8_t>(out).first(WriteAppGreeting(c, out));
		GreetingReader r;
		CHECK(ReadAppGreeting(message, ANY, back) && back == c && r.Read(message));
		std::array<uint16_t, 16> list = {};
		const size_t             count = r.List(Capability::Codecs, list);
		return std::vector(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(count));
	};
	CHECK(codecs(false) == std::vector<uint16_t> {1} && codecs(true) == (std::vector<uint16_t> {2, 1}));
	// Which player: 1 is not said, as by an app that does not know the word, and what cannot be is 1. A host says the last one, or nothing.
	const auto player = [&](uint8_t number) {
		AppCan c = deck, back;
		c.player = number;
		GreetingReader r;
		const auto     message = std::span<const uint8_t>(out).first(WriteAppGreeting(c, out));
		CHECK(ReadAppGreeting(message, ANY, back) && r.Read(message) && r.Has(Capability::Player) == (number != 1));
		return back.player;
	};
	CHECK(player(1) == 1 && player(2) == 2 && player(0) == 0 && player(3) == 1);
	const auto fine = [&](bool is) { // and one that has nothing to say about it greets as before there was such an entry
		AppCan         c = deck, back;
		GreetingReader r;
		c.fine             = is;
		const auto message = std::span<const uint8_t>(out).first(WriteAppGreeting(c, out));
		CHECK(ReadAppGreeting(message, ANY, back) && r.Read(message) && r.Has(Capability::Fine) == is);
		return back.fine;
	};
	CHECK(fine(true) && !fine(false));
	{ // The same with the times at which pictures are due: an app that does not want them says, to the byte, what one of version 0.1 says.
		AppCan can {.width = 1280, .height = 800, .rate = 60000, .pieces = 2000, .picture_bytes = 100000, .pyrowave = true, .sdr = true, .sound = true, .pads = 16, .ceiling_kbit = 100000}, back;
		can.instance.fill(7);
		std::strcpy(can.name.data(), "App");
		const auto sum = [&](size_t size) { // FNV-1a
			uint64_t s = 0xcbf29ce484222325ull;
			for (const uint8_t byte: std::span(out).first(size)) {
				s = (s ^ byte) * 0x100000001b3ull;
			}
			return s;
		};
		GreetingReader r;
		size_t         size = WriteAppGreeting(can, out);
		CHECK(size == GREETING_BYTES && sum(size) == 0xc96ac29a204ed2a3 && ReadAppGreeting(std::span(out).first(size), ANY, back) && !back.due_times);
		can.due_times = true;
		size          = WriteAppGreeting(can, out);
		CHECK(size == GREETING_BYTES && ReadAppGreeting(std::span(out).first(size), ANY, back) && back == can && r.Read(std::span(out).first(size)) && r.Has(Capability::DueTimes) && !r.Has(Capability::Recentres));
	}
	const std::array<char, 64> host_name = {"TV"};
	for (const HostPlayers& players: {HostPlayers {}, HostPlayers {.last = 2}, HostPlayers {.last = 2, .watch = true}}) {
		CHECK(ReadHostPlayers(std::span(out).first(WriteHostGreeting(host_name, players, out))) == players);
	}
	{ // The TV and the room: only of a headset, and nothing that cannot be.
		const auto back_of = [&](AppCan c) {
			AppCan back;
			CHECK(ReadAppGreeting(std::span<const uint8_t>(out).first(WriteAppGreeting(c, out)), ANY, back));
			return back;
		};
		for (const bool head: {false, true}) {
			for (const TvShows tv: {TvShows::NotSaid, TvShows::OneEye, TvShows::BothEyes, TvShows::Black}) {
				const AppCan back = back_of({.head = head, .chooses_tv = true, .tv = tv, .room = {3000, 2500}});
				CHECK(back.chooses_tv == head && back.tv == (head ? tv : TvShows::NotSaid) && back.room == (head ? RoomSize {3000, 2500} : RoomSize {}));
			}
		}
		CHECK(back_of({.head = true, .chooses_tv = true, .tv = static_cast<TvShows>(4)}).tv == TvShows::NotSaid);
		CHECK(back_of({.head = true, .room = {3000, 0}}).room == RoomSize {} && back_of({.head = true, .room = {MOST_ROOM_MM + 1, 10}}).room == RoomSize {});
		CHECK((back_of({.head = true, .room = {1, MOST_ROOM_MM}}).room == RoomSize {1, MOST_ROOM_MM}));
	}
	// One that this host has not offered is 1: an app that says it all the same does not get what nobody here has thought of.
	{ // Which choice it is: an app that has made none says nothing of it, as one that does not know it.
		GreetingReader r;
		for (const uint32_t choice: {0u, 1u, UINT32_MAX}) {
			AppCan c, back;
			c.choice           = choice;
			const auto message = std::span<const uint8_t>(out).first(WriteAppGreeting(c, out));
			CHECK(ReadAppGreeting(message, ANY, back) && back.choice == choice && r.Read(message) && r.Has(Capability::Choice) == (choice != 0));
		}
	}
	const auto among = [&](const HostPlayers& players, uint8_t number) {
		AppCan c = deck, back;
		c.player = number;
		CHECK(ReadAppGreeting(std::span(out).first(WriteAppGreeting(c, out)), players, back));
		return back.player;
	};
	CHECK(among({}, 0) == 1 && among({}, 2) == 1 && among({}, 1) == 1 && among({.last = 2}, 0) == 1 && among({.last = 2}, 2) == 2 && among({.watch = true}, 0) == 0 && among({.watch = true}, 2) == 1);
	CHECK(ReadHostPlayers({}) == HostPlayers {} && HostPlayers {}.Has(1) && !HostPlayers {}.Has(0) && !HostPlayers {}.Has(2) && !HostPlayers {.last = 2}.Has(0));
	AppCan read, full = deck;
	std::strcpy(full.name.data(), "Deck");
	full.instance = NewInstance();
	full.hdr = full.head = full.eyes = full.two_eyes = full.full_colour = full.fine = full.due_times = full.recentres = full.apart = true;
	full.pads                                        = 16;
	full.player                                      = 2;
	full.ceiling_kbit                                = 200000;
	full.head                                        = true;
	full.chooses_tv                                  = true;
	full.tv                                          = TvShows::Black;
	full.room                                        = {2000, 1500};
	full.look                                        = {257, ToneMapping::Contrast};
	full.light                                       = right;
	full.rate                                        = 40000;
	full.eyes_width                                  = 7008;
	full.eyes_height                                 = 3504;
	size_t size                                      = WriteAppGreeting(full, out);
	CHECK(size != 0 && ReadAppGreeting(std::span(out).first(size), ANY, read) && read == full);
	CHECK(NewInstance() != NewInstance());
	for (int i = 0; i < 20000; i++) {
		auto spoilt = out;
		for (int k = 0; k < 3; k++) {
			spoilt[8 + random() % (size - 8)] = static_cast<uint8_t>(random());
		}
		if (ReadAppGreeting(std::span(spoilt).first(size), ANY, read)) {
			CHECK(read.pads <= MAX_PADS);
			Settle(Offer(), read, 1, a);
		}
	}

	uint16_t port = 0;
	size         = WriteWay(Address::Loopback(Family::V4, 1), 500, 9, out);
	CHECK(size != 0 && ReadWay(std::span(out).first(size), 9, port) && port == 500 && !ReadWay(std::span(out).first(size), 8, port));
	size = WriteWay(Address::Loopback(Family::V6, 1), 501, 9, out);
	CHECK(size != 0 && ReadWay(std::span(out).first(size), 9, port) && port == 501);
}

void SecretFiles() {
	const auto    file = std::filesystem::temp_directory_path() / ("kytylink-secret-" + std::to_string(NowUs()));
	SessionSecret secret;
	Error         error;
	const auto    write = [&](const std::string& text) {
		std::ofstream(file, std::ios::binary) << text;
		std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
	};
	CHECK(!ReadSecretFile(file, secret, error) && error.Any() && !secret.Is());
	write(std::string(64, 'a') + "\n");
	CHECK(ReadSecretFile(file, secret, error) && secret.Is());
#ifndef _WIN32
	std::filesystem::permissions(file, std::filesystem::perms::others_read, std::filesystem::perm_options::add);
	CHECK(!ReadSecretFile(file, secret, error) && !secret.Is());
#endif
	for (const auto& text: {std::string(63, 'a'), std::string(63, 'a') + "x", std::string(64, '0'), std::string()}) {
		write(text);
		CHECK(!ReadSecretFile(file, secret, error) && !secret.Is());
	}
	std::filesystem::remove(file);
}

// ---- All that there is, over a network that is as it should be

void Pads(HostSession& host, AppSession& app) {
	PadsLink&      link = app.Pads();
	HostPad        pad;
	PadState       state;
	PadDescription about {.pad = 3, .maker = 0x54c, .product = 0xce6,
	                      .can = PAD_MOTORS | PAD_WAVEFORM | PAD_SPEAKER | PAD_MICROPHONE, .name = {"A pad"}, .way = PadWay::Direct};
	const uint32_t connection = link.Connection();
	CHECK(connection != 0 && !host.Pads().Look(NowUs(), 3, pad) && pad.plugged == 0);
	state.Set(PadButton::South, true); // before the host knows it
	state.Set(PadButton::South, false);
	link.State(3, state);
	link.Describe(about);
	link.State(3, state);
	CHECK(Until(SECOND, [&] { return host.Pads().Look(NowUs(), 3, pad) && PressesBetween({}, pad.state, PadButton::South) == 1; }));
	CHECK(pad.about == about && !pad.state.IsHeld(PadButton::South));
	const uint32_t plugged = pad.plugged, described = pad.described;

	// So long it takes until the host has a press.
	uint64_t most = 0, all = 0;
	for (int i = 0; i < 50; i++) {
		state.Set(PadButton::East, i % 2 == 0);
		const uint64_t before = NowUs();
		link.State(3, state);
		while (host.Pads().Look(NowUs(), 3, pad) && pad.state != state && NowUs() < before + SECOND) {
			std::this_thread::yield();
		}
		most = std::max(most, NowUs() - before);
		all += NowUs() - before;
		Pause(1000 + static_cast<uint64_t>(i) * 100);
	}
	std::printf("  a press is with the host after %.2f ms, %.2f at most\n", static_cast<double>(all) / 50000, static_cast<double>(most) / 1000);
	CHECK(most < SECOND && pad.plugged == plugged);

	// Something about it changes: it is the same pad.
	about.can |= PAD_HEADPHONES;
	link.Describe(about);
	CHECK(Until(SECOND, [&] { return host.Pads().Look(NowUs(), 3, pad) && pad.described != described; }) && pad.plugged == plugged && pad.about == about);

	PadEffects effects {.low_motor = 40000, .player_lights = uint8_t {4}}, got;
	CHECK(!link.TakeEffects(3, got));
	CHECK(host.Pads().SetEffects(NowUs(), 3, effects) && !host.Pads().SetEffects(NowUs(), 4, effects));
	CHECK(Until(SECOND, [&] { return link.TakeEffects(3, got); }) && got == effects);
	Pause(1500000); // longer than what the app waits for a word of the host
	CHECK(!link.TakeEffects(3, got));
	// A knock that is over before anybody looks is still told once.
	app.Strongest(3);
	CHECK(host.Pads().SetEffects(NowUs(), 3, {.high_motor = 65535, .haptics = {{{0.75f, 60}, {}}}}) && host.Pads().SetEffects(NowUs(), 3, effects));
	Pause(100000);
	const auto most_wanted = app.Strongest(3);
	const auto wanted      = app.Strongest(3);
	CHECK(most_wanted[0] == 0.75f && most_wanted[1] == 1 && wanted[0] > 0.6f && wanted[0] < 0.62f && wanted[1] == 0 && app.Strongest(4)[0] == 0);
	CHECK(host.Pads().SetEffects(NowUs(), 3, {}) && Until(SECOND, [&] { return link.TakeEffects(3, got); }) && got == PadEffects {});

	// Sound for the pad, and its microphone.
	std::vector<uint8_t> waveform(64, 5), speaker(512, 6), said(512, 7), room(MAX_PAD_SOUND_BYTES);
	uint32_t             waveforms = 0, speakers = 0, heard = 0;
	bool                 right = true;
	CHECK(!link.ListensTo(3));
	host.Pads().Listen(3, true);
	CHECK(Until(SECOND, [&] { return link.ListensTo(3); }));
	for (int i = 0; i < 400; i++) { // 1.6 ms or more each
		if (i < 300 && i % 3 == 0) {
			host.Pads().SendSound(NowUs(), 3, PadSound::Waveform, PAD_WAVEFORM_FORMAT, waveform);
			host.Pads().SendSound(NowUs(), 3, PadSound::Speaker, PAD_SPEAKER_FORMAT, speaker);
			link.Heard(3, PAD_MICROPHONE_FORMAT, said);
		}
		Pause(1600);
		PadSoundPiece piece;
		while (link.TakeSound(3, PadSound::Waveform, NowUs(), piece)) {
			waveforms++;
			right = right && std::equal(piece.bytes.begin(), piece.bytes.end(), waveform.begin(), waveform.end());
		}
		while (link.TakeSound(3, PadSound::Speaker, NowUs(), piece)) {
			speakers++;
			right = right && std::equal(piece.bytes.begin(), piece.bytes.end(), speaker.begin(), speaker.end());
		}
		while (host.Pads().TakeMicrophone(NowUs(), 3, piece, room)) {
			heard++;
			right = right && std::equal(piece.bytes.begin(), piece.bytes.end(), said.begin(), said.end());
		}
	}
	std::printf("  of 100 pieces each: waveform %u, speaker %u, microphone %u\n", waveforms, speakers, heard);
	CHECK(right && waveforms > 50 && speakers > 50 && heard > 50);
	host.Pads().Listen(3, false);
	CHECK(Until(SECOND, [&] { return !link.ListensTo(3); }));

	// Nobody holds a button of a pad whose app says nothing any more. (Here it is only late: the whole state comes ten times a second.)
	state.Set(PadButton::West, true);
	link.State(3, state);
	CHECK(Until(SECOND, [&] { return host.Pads().Look(NowUs(), 3, pad) && pad.state.IsHeld(PadButton::West); }));
	CHECK(host.Pads().Look(NowUs() + 2 * SECOND, 3, pad) && !pad.state.IsHeld(PadButton::West) && pad.state.presses == state.presses);
	Pause(1500000);
	CHECK(host.Pads().Look(NowUs(), 3, pad) && pad.state.IsHeld(PadButton::West));

	// Another one with the same number.
	host.Pads().SetEffects(NowUs(), 3, effects);
	CHECK(Until(SECOND, [&] { return link.TakeEffects(3, got); }));
	link.Gone(3);
	CHECK(Until(SECOND, [&] { return !host.Pads().Look(NowUs(), 3, pad); }));
	link.Describe({.pad = 3, .maker = 1});
	link.State(3, PadState {});
	CHECK(Until(SECOND, [&] { return host.Pads().Look(NowUs(), 3, pad); }) && pad.plugged != plugged && pad.about.maker == 1 && pad.state == PadState {});
	link.Gone(3); // and at once the next
	link.Describe({.pad = 3, .maker = 2});
	const uint32_t before = pad.plugged;
	CHECK(Until(SECOND, [&] { return host.Pads().Look(NowUs(), 3, pad) && pad.about.maker == 2; }) && pad.plugged != before);

	// Wrong numbers do nothing.
	PadSoundPiece piece;
	link.Describe({.pad = MAX_PADS});
	link.Gone(MAX_PADS);
	link.State(200, state);
	CHECK(!link.TakeEffects(200, got) && !link.TakeSound(200, PadSound::Waveform, NowUs(), piece) && !link.ListensTo(200) && !host.Pads().Look(NowUs(), 200, pad));

	HostHeadset headset;
	CHECK(!host.Pads().Look(NowUs(), headset) && headset.recentred == 0);
	app.Headset({.number = 5, .worn = true, .head = Pose {}});
	CHECK(Until(SECOND, [&] { return host.Pads().Look(NowUs(), headset); }) && headset.state.number == 5);
	CHECK( headset.state.worn && headset.state.head && headset.age_us < SECOND);
	app.Recentre();
	CHECK(Until(SECOND, [&] { return host.Pads().Look(NowUs(), headset) && headset.recentred == 1; }));
	CHECK(!app.TakeWantsRecentre());
	const bool can = host.Status().app.head; // (an app without a headset is not asked)
	CHECK(host.Status().app.recentres == can && host.Pads().Recentre() == can && Until(SECOND / 4, [&] { return app.TakeWantsRecentre(); }) == can && !app.TakeWantsRecentre());
	link.Gone(3);
}

void Menu(HostSession& host, AppSession& app, Watcher& watcher) {
	MadeUpMenu menu;
	const auto set = [&](const OverlayPicture& p) {
		OverlayTaken taken = OverlayTaken::Later;
		Until(SECOND, [&] { return (taken = host.SetOverlay(p)) != OverlayTaken::Later; });
		return taken;
	};
	const auto same = [&] { return watcher.Menu() == menu.Rgba(); };
	CHECK(set(menu.Bar(true)) == OverlayTaken::Whole);
	CHECK(set(menu.Whole(true)) == OverlayTaken::Yes && Until(SECOND, same) && watcher.WantsInput() && app.Status().wants_pads);
	for (int i = 0; i < 60; i++) {
		menu.Step();
		CHECK(set(menu.Bar(true)) == OverlayTaken::Yes);
		Pause(static_cast<uint64_t>(i) * 300);
	}
	CHECK(Until(SECOND, same));
	auto quiet       = menu.Bar(false);
	quiet.part_width = quiet.part_height = quiet.x = quiet.y = 0;
	CHECK(set(quiet) == OverlayTaken::Yes && Until(SECOND, [&] { return !app.Status().wants_pads && !watcher.WantsInput(); }) && same());
	// The performance figures in a place of their own: with a part of the picture, and alone, and then only where they hang is another.
	auto apart  = menu.Bar(false);
	apart.apart = {5, 200, 100, 70, OverlayAt::LeftHand};
	CHECK(set(apart) == OverlayTaken::Yes && Until(SECOND, [&] { return watcher.Apart() == apart.apart; }) && same());
	for (const OverlayArea& now: {OverlayArea {6, 200, 100, 70, OverlayAt::LeftHand}, OverlayArea {6, 200, 100, 70, OverlayAt::LeftHand, 180}, OverlayArea {6, 200, 100, 70, OverlayAt::RightSleeve}, OverlayArea {}}) {
		quiet.apart = now;
		CHECK(set(quiet) == OverlayTaken::Yes && Until(SECOND, [&] { return watcher.Apart() == now; }) && same());
	}
	for (const OverlayArea& out: {OverlayArea {400, 0, 81, 10}, OverlayArea {0, 200, 10, 71}, OverlayArea {0, 0, 10, 0}, OverlayArea {1, 0, 0, 0}}) {
		quiet.apart = out;
		CHECK(set(quiet) == OverlayTaken::Wrong);
	}
	auto wrong = menu.Whole(true);
	wrong.x    = 1;
	CHECK(set(wrong) == OverlayTaken::Wrong);
	wrong        = menu.Whole(true);
	wrong.stride = 4;
	CHECK(set(wrong) == OverlayTaken::Wrong);
	CHECK(set({}) == OverlayTaken::Yes && Until(SECOND, [&] { return watcher.Menu().empty(); }));
	CHECK(set(menu.Bar(true)) == OverlayTaken::Whole);
	// Two changes far apart, faster than they can be told.
	std::vector<uint8_t> big(size_t {1920} * 1080 * 4);
	std::minstd_rand     random;
	OverlayPicture       p {.rgba = big.data(), .stride = 1920 * 4, .width = 1920, .height = 1080, .part_width = 1920, .part_height = 1080};
	for (auto& b: big) {
		b = static_cast<uint8_t>(random()); // that nothing can be saved of
	}
	uint32_t later = 0;
	uint64_t most  = 0;
	for (int i = 0; i < 40; i++) {
		big[(static_cast<size_t>(i) * 1920 + 7) * 4] ^= 1;
		big[(static_cast<size_t>(1079 - i) * 1920 + 1900) * 4] ^= 1;
		const uint64_t before = NowUs();
		const auto     taken  = host.SetOverlay(p);
		most                  = std::max(most, NowUs() - before);
		later += taken == OverlayTaken::Later ? 1 : 0;
		CHECK(taken == OverlayTaken::Yes || taken == OverlayTaken::Later);
		Pause(5000);
	}
	CHECK(later != 0); // else the call has waited
	CHECK(set(p) == OverlayTaken::Yes);
	for (uint32_t i = 0; i < 40; i++) { // while that is on its way: all that changed until the next one is one change
		for (const uint32_t y: {100 + i, 1000 - i}) {
			auto one        = p;
			one.x           = y;
			one.y           = y;
			one.part_width  = 3;
			one.part_height = 1;
			big[(size_t {y} * 1920 + y + 1) * 4] ^= 0xff;
			CHECK(set(one) == OverlayTaken::Yes);
		}
	}
	CHECK(Until(20 * SECOND, [&] { return watcher.Menu() == big; }));
	std::printf("  a menu of 1920x1080 of noise 40 times: %u times the last one was still being coded; the longest call %.1f ms\n", later,
	            static_cast<double>(most) / 1000);
	CHECK(set({}) == OverlayTaken::Yes && Until(SECOND, [&] { return watcher.Menu().empty(); }));
}

void Everything(Family family) {
	std::printf("everything, %s\n", family == Family::V4 ? "IPv4" : "IPv6");
	HostSession host;
	AppSession  app("App");
	Error       error;
	CHECK(host.Begin(At(family), Offer(), error));
	if (error.Any()) {
		std::printf("  %s\n", error.Text());
		return;
	}
	Title   title(host);
	Watcher watcher(app.Player());
	CHECK(host.SetOverlay({}) == OverlayTaken::Nobody && host.NextPicture(NowUs()).connection == 0);
	CHECK(app.Status().link == LinkStep::None && app.Pads().Connection() == 0);
	app.HasHeadset(true);
	app.Connect(host.Door(family == Family::V4 ? 0 : 1), Secret(), {.width = 1000, .height = 1000});
	CHECK(app.Status().link == LinkStep::Connecting && Connected(app));
	CHECK(Until(3 * SECOND, [&] { return watcher.whole > 30; }));
	Pause(2 * SECOND);
	const auto s = app.Status();
	const auto h = host.Status();
	std::printf("  %u pictures begun, %u shown, %u of them whole; %u pieces of sound, %u missing\n", title.begun.load(),
	            watcher.pictures.load(), watcher.whole.load(), watcher.sounds.load(), watcher.sounds_missing.load());
	std::printf("  app: %u pictures/s, %u ms, %u Mbit/s, lost %u in 1000. Host: %u pictures/s, %u kbit/s, trip %u us, %s\n",
	            s.figures.frames_per_second, s.figures.delay_ms, s.figures.mbit_per_second, s.figures.lost_per_mille, h.pictures, h.kbit, h.trip_us, h.rate.data());
	CHECK(watcher.wrong == 0 && watcher.sounds_wrong == 0 && watcher.width == 1000 && watcher.sounds > 500 && !title.picture_wrong);
	CHECK(s.connection == app.Pads().Connection() && s.problem == Problem::None && s.picture && !s.wants_pads && s.agreed == h.agreed);
	CHECK(s.agreed.width == 1000 && s.agreed.height == 562 && s.figures.asked == (PictureSize {1000, 1000}) && s.figures.shown == (PictureSize {1000, 562}));
	CHECK(s.figures.frames_per_second > 20 && s.figures.delay_ms > 1 && s.figures.delay_ms < 100 && s.figures.mbit_per_second > 0);
	CHECK(std::strcmp(h.app.name.data(), "App") == 0 && h.app.head && h.app.eyes && h.connection == 1);

	Pads(host, app);
	Menu(host, app, watcher);

	// The title changes its size.
	host.Offer(Offer(640, 480));
	CHECK(Until(SECOND, [&] { return app.Status().agreed.width == 640; }) && Until(SECOND, [&] { return watcher.width == 640; }));
	CHECK(Until(SECOND, [&] { return host.Status().agreed == app.Status().agreed; }));

	// It ends, and says why.
	host.Pads().SetEffects(NowUs(), 0, {});
	host.End(Closing(CloseReason::TitleEnded, "Out of memory"));
	CHECK(Until(SECOND, [&] { return app.Status().link == LinkStep::None; }));
	CHECK(app.Status().problem == Problem::Ended && std::strcmp(app.Status().note.data(), "Out of memory") == 0 && app.Pads().Connection() == 0);
	CHECK(watcher.wrong == 0 && watcher.still_wrong == 0 && watcher.sounds_wrong == 0);
	std::printf("  longest calls: pictures %.2f ms, sound %.2f, app's %.2f\n", static_cast<double>(title.picture_calls.Us()) / 1000,
	            static_cast<double>(title.sound_calls.Us()) / 1000, static_cast<double>(watcher.calls.Us()) / 1000);
}

// The emulator hears of what is new, and finds it there when it looks at once.
void News() {
	struct Emulator {
		HostSession           host;
		std::atomic<uint32_t> came {0}, went {0}, inputs {0}, pads {0}, heads {0};

		static void Told(void* self, HostNews what) {
			auto& e = *static_cast<Emulator*>(self);
			if (what == HostNews::App) {
				(e.host.Status().connection != 0 ? e.came : e.went)++;
				return;
			}
			HostPad     pad;
			HostHeadset headset;
			e.inputs++;
			e.pads += e.host.Pads().Look(NowUs(), 2, pad) ? 1 : 0;
			e.heads += e.host.Pads().Look(NowUs(), headset) ? 1 : 0;
		}
	} emulator;
	AppSession   app("App");
	Error        error;
	HostSettings settings = At(Family::V4);
	settings.tell         = Emulator::Told;
	settings.tell_context = &emulator;
	CHECK(emulator.host.Begin(settings, Offer(), error));
	Pause(SECOND / 5);
	CHECK(emulator.came == 0 && emulator.went == 0 && emulator.inputs == 0);
	app.HasHeadset(false);
	app.Connect(emulator.host.Door(0), Secret(), {});
	CHECK(Connected(app) && Until(SECOND, [&] { return emulator.came == 1; }) && emulator.went == 0 && !emulator.host.Status().device);
	app.Pads().Describe({.pad = 2, .maker = 1});
	app.Pads().State(2, PadState {});
	CHECK(Until(SECOND, [&] { return emulator.pads != 0; }) && emulator.heads == 0);
	app.Headset({.number = 1, .worn = true, .head = Pose {}});
	CHECK(Until(SECOND, [&] { return emulator.heads != 0; }));
	app.Disconnect();
	CHECK(Until(SECOND, [&] { return emulator.went == 1; }) && emulator.came == 1);
	const uint32_t inputs = emulator.inputs;
	Pause(SECOND / 5);
	CHECK(emulator.inputs == inputs && emulator.went == 1);
	// The headset is gone. The next connection says so, and the one from before has said what it has.
	CHECK(!app.Status().headset);
	app.Connect(emulator.host.Door(0), Secret(), {});
	CHECK(Connected(app) && app.Status().headset && Until(SECOND, [&] { return emulator.went == 1 && emulator.came == 2; }) && emulator.host.Status().app.head);
	app.HasNoHeadset();
	Pause(SECOND / 5);
	CHECK(app.Status().headset && emulator.host.Status().app.head);
	app.Disconnect();
	CHECK(Until(SECOND, [&] { return emulator.went == 2; }));
	app.Connect(emulator.host.Door(0), Secret(), {});
	CHECK(Connected(app) && !app.Status().headset && Until(SECOND, [&] { return emulator.came == 3; }) && !emulator.host.Status().app.head);
	app.Disconnect();
	CHECK(Until(SECOND, [&] { return emulator.went == 3; }));
}

// ---- A bad network

struct Rig { // host, relay, app
	HostSession host;
	Relay       relay;
	AppSession  app {"App"};

	explicit Rig(const HostOffer& offer = Offer()) {
		Error error;
		CHECK(relay.Listen(error) && host.Begin(Behind(relay), offer, error));
		if (error.Any()) {
			std::printf("  %s\n", error.Text());
		}
		relay.Begin(host.Door(0));
	}
	void Connect() { app.Connect(relay.Door(), Secret(), {}); }
};

// Another program's app has the number that the network found free, at the address where every app is that says none. A host there cannot open it: the app is told, and does not try again, because it is
// the host that was told to take this one and no other (HostSettings::datagram_port; without that the system chooses one that is free). At an address of its own the host has it all the same.
void PortTaken() {
	Relay       relay;
	HostSession host;
	UdpSocket   other;
	UdpSettings taken;
	Error       error;
	CHECK(relay.Listen(error));
	taken.local = Address::Loopback(Family::V4, relay.DatagramPort());
	if (!other.Open(taken, error)) { // then another program has it already, which is as good
		std::printf("  %s\n", error.Text());
		error = {};
	}
	CHECK(host.Begin(At(Family::V4, relay.DatagramPort()), Offer(), error));
	{
		AppSession app("App");
		app.Connect(host.Door(0), Secret(), {});
		CHECK(Until(2 * SECOND, [&] { return app.Status().problem != Problem::None; }) && app.Status().problem == Problem::NotStarted && std::strcmp(app.Status().note.data(), "No port") == 0);
	}
	host.End();
	CHECK(host.Begin(Behind(relay), Offer(), error));
	relay.Begin(host.Door(0));
	AppSession app("App");
	app.Connect(relay.Door(), Secret(), {});
	CHECK(Connected(app) && Until(SECOND, [&] { return host.Status().connection != 0; }));
}

void Losses() {
	struct How {
		const char* what;
		uint32_t    lose, run, delay_us, uneven_us, least_whole; // of 100 shown. How many are depends on where in a refresh the pictures begin
	};
	for (const How& how: {How {"1 % lost, 2 ms each way", 10, 1, 2000, 0, 75},
	                      How {"2 % lost in runs of 12, 1 ms each way and up to 1 ms uneven", 20, 12, 1000, 1000, 75},
	                      How {"10 % lost", 100, 1, 1000, 0, 0}}) {
		Rig rig;
		rig.relay.lose      = how.lose;
		rig.relay.lose_run  = how.run;
		rig.relay.delay_us  = how.delay_us;
		rig.relay.uneven_us = how.uneven_us;
		std::optional<Title> title(std::in_place, rig.host);
		Watcher watcher(rig.app.Player());
		rig.Connect();
		CHECK(Connected(rig.app));
		// Presses, some of them short, while all else is going on.
		PadsLink& link = rig.app.Pads();
		PadState  state, before;
		HostPad   pad;
		uint32_t  pressed = 0;
		link.Describe({.pad = 0});
		for (int i = 0; i < 400; i++) {
			state.Set(PadButton::South, i % 2 == 0);
			link.State(0, state);
			Pause(i % 7 == 0 ? 30000 : 5000);
			if (rig.host.Pads().Look(NowUs(), 0, pad)) {
				pressed += PressesBetween(before, pad.state, PadButton::South);
				before = pad.state;
			}
		}
		Pause(300000);
		if (rig.host.Pads().Look(NowUs(), 0, pad)) {
			pressed += PressesBetween(before, pad.state, PadButton::South);
		}
		const auto s = rig.app.Status();
		std::printf("%s: %u begun, %u shown, %u whole; sound %u, missing %u; presses %u of 200; %u Mbit/s, %u of 1000 lost, quality %d; relay lost %llu of %llu\n",
		            how.what, title->begun.load(), watcher.pictures.load(), watcher.whole.load(), watcher.sounds.load(), watcher.sounds_missing.load(), pressed,
		            s.figures.mbit_per_second, s.figures.lost_per_mille, static_cast<int>(s.figures.quality), static_cast<unsigned long long>(rig.relay.Lost()),
		            static_cast<unsigned long long>(rig.relay.Lost() + rig.relay.Passed()));
		CHECK(pressed == 200 && pad.state == state);
		CHECK(watcher.wrong == 0 && watcher.sounds_wrong == 0 && watcher.pictures > 60 && watcher.whole * 100 >= watcher.pictures * how.least_whole);
		CHECK(rig.relay.Lost() != 0 && watcher.sounds_missing * 20 < watcher.sounds && s.link == LinkStep::Connected);
		// Every picture was shown or has a reason why not. (The app is told of the last ones a second later, and what came before the first one that it showed does not count.)
		const uint32_t begun = title->begun;
		title.reset();
		Pause(2200000);
		const auto h = rig.host.Status();
		std::printf("  not shown: %llu left out, %llu lost, %llu late, %llu spare, %llu crowded\n", static_cast<unsigned long long>(h.in_all.left_out), static_cast<unsigned long long>(h.in_all.lost),
		            static_cast<unsigned long long>(h.in_all.late), static_cast<unsigned long long>(h.in_all.spare), static_cast<unsigned long long>(h.in_all.crowded));
		const uint64_t accounted = watcher.pictures + h.in_all.left_out + h.in_all.lost + h.in_all.late + h.in_all.spare + h.in_all.crowded;
		CHECK(h.app_says && accounted <= begun + 1 && accounted + 4 >= begun);
	}
}

// A network that carries less than the title asks for loses next to nothing, because the host makes the pictures smaller and fewer. The app has to know it all the same.
void SlowNetwork() {
	Rig rig(Offer(1920, 1080));
	rig.relay.delay_us = 1000;
	std::optional<Title> title(std::in_place, rig.host);
	Watcher              watcher(rig.app.Player());
	const auto           quality = [&] { return rig.app.Status().figures.quality; };
	rig.Connect();
	CHECK(Connected(rig.app));
	Pause(2500000);
	CHECK(quality() == Quality::Good);
	// Less than was asked for, and not to be seen: that is no weak network.
	rig.relay.mbit = 110;
	Pause(3 * SECOND);
	uint32_t least = 100, seen = 0;
	for (int i = 0; i < 20; i++) {
		Pause(SECOND / 5);
		seen += quality() == Quality::Good ? 0 : 1;
		least = std::min(least, rig.host.Status().quality);
	}
	std::printf("110 Mbit/s for 1920x1080: %u %% of the bytes, weak %u times of 20\n", least, seen);
	CHECK(least < 90 && seen == 0);
	rig.relay.mbit = 30;
	Pause(3 * SECOND);
	uint32_t              weak = 0, second = 0;
	NetworkSign           sign;
	std::array<char, 380> why = {};
	for (int i = 0; i < 20; i++) {
		Pause(SECOND / 5);
		const auto now = rig.app.Status().figures;
		weak += now.quality == Quality::Weak ? 1 : 0;
		if (now.second != std::exchange(second, now.second)) {
			sign.Second(NowUs(), now.weakness);
			(void)sign.Say(why);
		}
	}
	std::printf("%s\n", why.data());
	CHECK(sign.Is() && std::strstr(why.data(), "coarse, with ") != nullptr);
	const auto h = rig.host.Status();
	const auto f = rig.app.Status().figures;
	std::printf("30 Mbit/s for 1920x1080: %u sent, %u left out, %u %% of the bytes; at the app %u shown, %u of 1000 lost, weak %u times of 20\n", h.pictures, h.left_out, h.quality, f.frames_per_second,
	            f.lost_per_mille, weak);
	CHECK(weak == 20 && h.left_out > 3 && h.quality < 50);
	// While the title stands still nobody can say how it is.
	title.reset();
	Pause(3500000);
	CHECK(quality() == Quality::Good);
	// The least that the player allows is as good as it gets: no fault of the network's, once the pictures have what it leaves them.
	rig.relay.mbit = 0;
	rig.app.Wish({.ceiling_kbit = 50000});
	title.emplace(rig.host);
	CHECK(Until(10 * SECOND, [&] { return rig.host.Status().quality >= 95; }));
	Pause(3 * SECOND);
	CHECK(quality() == Quality::Good && rig.host.Status().kbit < 60000 && rig.app.Status().figures.frames_per_second > 15);
}

// The app's end of the pictures by itself, with clocks that are made up: what it says of pictures that came, were lost, or came when there was no time for them.
class Seen {
public:
	static constexpr uint64_t REFRESH = 16667;
	Feed     feed;
	uint64_t ahead; // the host's clock

	explicit Seen(uint64_t host_ahead = 777000000000, uint64_t refresh = REFRESH): ahead(host_ahead) {
		CHECK(feed.Prepare(100) != 0);
		feed.Begin({.session = 1, .width = 640, .height = 360, .picture_bytes = 20000, .picture_pieces = 100}, false, false);
		feed.ClocksAre(-static_cast<int64_t>(ahead));
		feed.Refreshes(refresh);
		(void)feed.TakeFigures(1000);
	}
	// One that the host began then, and what of it comes now, all by our clock.
	void Comes(uint32_t number, uint64_t began_us, uint64_t now_us, uint16_t missing = 0, uint64_t headset_state = 0, uint16_t packets = 2) {
		std::array<uint8_t, MAX_BODY> body;
		std::array<uint8_t, 1024>     facts;
		PictureFacts                  f {.frame = number, .coded_width = 640, .coded_height = 384, .flat_width = 640, .flat_height = 360, .code_us = 2000};
		if (headset_state != 0) {
			f.flat_width = f.flat_height = 0;
			f.eye_width                  = 320;
			f.eye_height                 = 360;
			f.headset_state              = headset_state;
		}
		const auto size = static_cast<uint32_t>(WritePictureFacts(f, {}, facts));
		for (uint16_t piece = 0; piece <= packets - missing; piece++) { // the facts and the packets, one of them coarse
			const auto   began = static_cast<uint32_t>(began_us + ahead);
			const size_t head  = WritePieceHead({.picture = number, .piece = piece, .packets = packets, .coarse = 1, .sent_so_far = static_cast<uint16_t>(piece + 1), .facts_bytes = size,
			                                     .started_us = began, .sent_us = began}, body);
			const size_t data  = piece == 0 ? size : 500;
			std::copy_n(facts.begin(), data, body.begin() + static_cast<ptrdiff_t>(head));
			feed.Receive(now_us, {.header = {.session = 1, .channel = Channel::Picture, .kind = static_cast<uint8_t>(PictureKind::First), .sequence = ++m_sequence},
			                      .body   = std::span<const uint8_t>(body).first(head + data)});
		}
	}
	// A refresh: the picture that was shown, 0: no new one.
	uint32_t Refresh(uint64_t now_us) {
		const auto* p = feed.TakePicture(now_us, now_us + REFRESH);
		if (p != nullptr) {
			feed.Shown(p->number, now_us + 1000);
		}
		return p != nullptr ? p->number : 0;
	}
	AppFigures Says(uint64_t now_us) { return feed.TakeFigures(now_us).says; }

private:
	uint64_t m_sequence = 0;
};

void NotShown() {
	constexpr uint64_t R = Seen::REFRESH;
	for (const uint64_t ahead: {uint64_t {0}, uint64_t {777000000000}, uint64_t {0xffffffff - 1200000}}) { // the last one's lowest 32 bits begin anew after a second
		Seen     s(ahead);
		uint64_t t = SECOND;
		for (uint32_t i = 1; i <= 60; i++, t += R) { // begun 12 ms before the refresh, whole 4 ms before it, shown 1 ms after it
			s.Comes(i, t - 12000, t - 4000);
			CHECK(s.Refresh(t) == i);
		}
		auto f = s.Says(t);
		CHECK(f.shown == 60 && f.damaged == 0 && f.lost == 0 && f.late == 0 && f.spare == 0 && f.display == (Times {5000, 5000}) && f.total == (Times {15000, 15000}));
		CHECK(f.longest_gap_us == R && !f.headset && f.sound_gaps == 0 && f.period_us > 1900000 && f.period_us < 2100000);
		// The host's clock is set to another time, and we hear of it.
		s.ahead += 3600 * SECOND;
		s.feed.ClocksAre(-static_cast<int64_t>(s.ahead));
		s.Comes(61, t - 12000, t - 4000);
		CHECK(s.Refresh(t) == 61);
		CHECK(s.Says(t + R).total == (Times {15000, 15000}));
	}
	{ // One of which too little comes, one of which nothing comes, and one that comes whole at last but behind its successor.
		Seen     s;
		uint64_t t = SECOND;
		for (uint32_t i = 1; i <= 30; i++, t += R) {
			if (i == 10 || i == 20) {
				i == 10 ? s.Comes(i, t - 12000, t - 4000, 1) : void();
				continue;
			}
			s.Comes(i, t - 12000, t - 4000);
			CHECK(s.Refresh(t) == i);
		}
		const auto f = s.Says(t);
		CHECK(f.shown == 28 && f.lost == 2 && f.late == 0 && f.spare == 0 && f.longest_gap_us == 2 * R);
	}
	{ // One that misses its refresh and is replaced: that is seen, also when the empty refresh is the one after it.
		Seen     s;
		uint64_t t = SECOND;
		for (uint32_t i = 1; i <= 40; i++, t += R) {
			if (i == 10) {
				CHECK(s.Refresh(t) == 0);
				s.Comes(10, t - 12000, t + 1000);
				continue;
			}
			if (i == 21) { // it was already there for the one before
				CHECK(s.Refresh(t) == 0);
				continue;
			}
			s.Comes(i, t - 12000, t - 4000);
			if (i == 20) {
				s.Comes(21, t - 11000, t - 3000);
			}
			CHECK(s.Refresh(t) == (i == 20 ? 21 : i));
		}
		const auto f = s.Says(t);
		CHECK(f.shown == 38 && f.lost == 0 && f.late == 2 && f.spare == 0 && f.longest_gap_us == 2 * R);
	}
	for (const uint64_t refresh: {R, uint64_t {0}}) { // A title twice as fast as the screen: nothing is wrong, unless nobody says how fast the screen is.
		Seen     s(777000000000, refresh);
		uint64_t t = SECOND;
		for (uint32_t i = 1; i <= 120; i += 2, t += R) {
			s.Comes(i, t - 14000, t - 10000);
			s.Comes(i + 1, t - 8000, t - 2000);
			CHECK(s.Refresh(t) == i + 1);
		}
		const auto f = s.Says(t);
		CHECK(f.shown == 60 && f.lost == 0 && f.late + f.spare + (refresh != 0 ? 1 : 0) == 59 && (refresh != 0 ? f.late : f.spare) == 0); // (of the last one it is not known yet)
	}
	{ // A little faster than the screen, as 60 is than 59.94: now and then there is one too many.
		Seen     s;
		uint32_t next = 1, shown = 0;
		uint64_t t = SECOND;
		for (int i = 0; i < 3000; i++, t += R) {
			for (; SECOND + uint64_t {next} * (R - 17) <= t - 3000; next++) {
				s.Comes(next, t - 12000, t - 3000);
			}
			shown += s.Refresh(t) != 0 ? 1 : 0;
		}
		const auto f = s.Says(t);
		CHECK(f.shown == shown && f.late == 0 && f.lost == 0 && f.spare >= 2 && f.spare <= 4);
	}
	{ // The title is not to be seen for a while, because the window is hidden or the headset lies on the table. Then it stands still.
		Seen     s;
		uint64_t t = SECOND;
		uint32_t i = 1;
		for (; i <= 300; i++, t += R) {
			s.Comes(i, t - 12000, t - 4000);
			if (i <= 60 || i > 240) {
				CHECK(s.Refresh(t) == i);
			}
		}
		auto f = s.Says(t);
		CHECK(f.shown == 120 && f.lost == 0 && f.late == 0 && f.spare == 0 && f.longest_gap_us == R);
		for (int k = 0; k < 40; k++, t += R) {
			CHECK(s.Refresh(t) == 0);
		}
		f = s.Says(t);
		CHECK(f.shown == 0 && f.longest_gap_us > 39 * R && f.longest_gap_us < 42 * R && !f.display && !f.total);
		s.feed.End();
		CHECK(s.Refresh(t) == 0);
	}
	{ // With holes: the host is told of all, and the sign counts those that can be seen, where more than one piece in twenty is missing.
		Seen     s;
		uint64_t t = SECOND;
		for (uint32_t i = 1; i <= 60; i++, t += R) {
			s.Comes(i, t - 12000, t - 4000, i % 6 == 0 ? 1 : i % 10 == 1 ? 4 : i % 10 == 3 ? 5 : 0, 0, 80);
			CHECK(s.Refresh(t) == i);
		}
		const auto f = s.feed.TakeFigures(t);
		CHECK(f.says.shown == 60 && f.says.damaged == 22 && f.holes == 6);
	}
	{ // In a headset that shows two pictures for each of the title's.
		Seen     s;
		uint64_t t = SECOND, state = 0;
		for (uint32_t i = 1; i <= 30; i++) {
			for (int half = 0; half < 2; half++, t += R / 2) {
				s.feed.HeadsetAsked(++state, true, t - 5000);
				if (half == 0) {
					s.Comes(i, t - 12000, t - 4000, 0, state > 4 ? state - 4 : 0);
				}
				(void)s.Refresh(t);
			}
		}
		const auto f = s.Says(t);
		CHECK(f.shown == 30 && f.headset && f.headset->frames == 60 && f.headset->pose && f.headset->pose->middle_us > 2 * R + 5000 && f.headset->pose->middle_us < 2 * R + 7000);
		s.feed.HeadsetAsked(++state, false, t);
		CHECK(!s.Says(t + 1).headset);
	}
}

// What the feed notes of that for the report (evenness-tests.cpp has the sums): one that is lost, a while in which the title cannot be seen, and the end.
void HowEven() {
	constexpr uint64_t     R = Seen::REFRESH;
	Seen                   s;
	uint64_t               t = SECOND;
	std::vector<Evenness::Second> uneven;
	const auto             look = [&](bool over) {
		for (Evenness::Second one; s.feed.TakeUneven(t, over, one);) {
			uneven.push_back(one);
		}
	};
	for (uint32_t i = 1; i <= 600; i++, t += R) {
		if (i != 200) {
			s.Comes(i, t - 12000, t - 4000);
		}
		const bool seen = i <= 300 || i > 400;
		s.feed.Watched(seen);
		if (seen) {
			CHECK(s.Refresh(t) == (i == 200 ? 0 : i));
		}
		look(false);
	}
	CHECK(uneven.size() == 1 && uneven[0].where == Evenness::Where::Way && uneven[0].lost == 1 && uneven[0].shown_gap_us == 2 * R && uneven[0].handed_us == 5000);
	CHECK(s.feed.AllEvenness().seconds < 9);
	s.feed.End();
	look(true);
	const auto all = s.feed.AllEvenness();
	CHECK(uneven.size() == 1 && all.uneven == 1 && all.seconds >= 7 && all.seconds <= 9 && all.longest_us == 2 * R && all.still == 0 && !all.by_screen);
	CHECK(s.feed.Prepare(100) != 0);
	s.feed.Begin({.session = 2, .width = 640, .height = 360, .picture_bytes = 20000, .picture_pieces = 100}, false, false);
	CHECK(s.feed.AllEvenness().seconds == 0);
}

// PadPace, by a clock that is made up: what goes at once, what waits, and that no turning is lost by it.
void PadsKeepPace() {
	PadPace  pace;
	PadState state;
	uint64_t now = SECOND;
	CHECK(!pace.Waits() && pace.Takes(now, state)); // the first one
	(void)pace.Next(true);
	CHECK(!pace.Waits() && !pace.Takes(now, state) && !pace.Waits() && pace.AgainUs(now) == Repeats::FIRST_US);
	const auto at_once = [&](auto change) {
		change();
		const bool is   = pace.Takes(++now, state);
		const bool sent = is && pace.Next(true) == state && !pace.Waits();
		return sent;
	};
	const auto waits = [&](auto change) {
		change();
		const bool is = !pace.Takes(++now, state) && pace.Waits();
		return is && pace.Next(false) == state && !pace.Waits();
	};
	for (const bool down: {true, false}) {
		CHECK(at_once([&] { state.Set(PadButton::South, down); }) && at_once([&] { state.SetTouch(1, down, 5, 5); }));
		CHECK(at_once([&] { state.triggers[1] = down ? 2000 : 0; }) && at_once([&] { state.grips[0] = down ? 32767 : 100; }) && at_once([&] { state.second_stages[0] = down ? 32767 : 100; }));
		if (down) {
			CHECK(waits([&] { state.triggers[1] = 30000; }) && waits([&] { state.SetTouch(1, true, 9, 9); }) && waits([&] { state.sticks[2] = 77; }) && waits([&] { state.felt[0] = PART_A; }));
		}
	}
	CHECK(at_once([&] { state.Set(PadButton::South, true); state.Set(PadButton::South, false); })); // both within one look
	for (int i = 0; i < 20; i++) { // it trembles where it begins to count
		CHECK(i == 0 ? at_once([&] { state.triggers[0] = 1030; }) : waits([&] { state.triggers[0] = i % 2 != 0 ? 1000 : 1030; }));
	}
	CHECK(waits([&] { state.battery = PadState::Battery {.percent = 50}; }));
	// What waits goes with what goes at once.
	state.sticks[0] = 500;
	CHECK(!pace.Takes(++now, state) && pace.Waits() && at_once([&] { state.Set(PadButton::East, true); }) && !pace.Waits());
	// Nothing is said again while something newer is on its way: a stick that moves each 11 ms, and then rests.
	for (int i = 0; i < 9; i++) {
		now += 11111;
		CHECK(waits([&] { state.sticks[0]++; }) && (i < 2 || (pace.AgainUs(now) > 11112 && pace.AgainUs(now) < 20000)));
	}
	CHECK(at_once([&] { now += 100000; state.Set(PadButton::East, false); }) && pace.AgainUs(now) == Repeats::FIRST_US);

	// Whoever adds up what arrives, each for the time since the one before it, has the angle that the sensor's own samples make. The last of what waited alone would be off by far.
	for (const uint32_t apart: {1000u, 4000u, 5000u, 10000u}) {
		PadPace               p;
		PadState              s;
		std::mt19937          random(7);
		std::array<double, 3> turned = {}, arrived = {}, newest = {};
		uint32_t              at = 0u - 300000u, before = 0; // the sensor's clock wraps around meanwhile
		uint64_t              clock = SECOND, due = 0;
		uint32_t              sent = 0, seconds = 2;
		const auto            goes = [&](bool once) {
			const PadState out = p.Next(once);
			const double   us  = static_cast<int32_t>(out.motion->at_us - before);
			CHECK(sent == 0 || us >= 0);
			for (size_t i = 0; sent != 0 && i < 3; i++) {
				arrived[i] += static_cast<double>(out.motion->gyro[i]) * us / 1e6;
				newest[i] += static_cast<double>(s.motion->gyro[i]) * us / 1e6;
			}
			before = out.motion->at_us;
			sent++;
		};
		for (uint32_t t = 0; t < seconds * SECOND; t += apart) {
			const uint32_t step = apart + (t == 0 ? 0 : random() % 200);
			const double   w    = static_cast<double>(t) / 1e6;
			at += step;
			clock += step;
			s.motion.emplace(PadState::Motion {.at_us = at, .gyro = {static_cast<float>(5 * std::sin(w * 700)), static_cast<float>(2 + 3 * std::sin(w * 500)), static_cast<float>(random() % 100) / 50}, .acceleration = {0, 9.8f, 0}});
			for (size_t i = 0; t != 0 && i < 3; i++) {
				turned[i] += static_cast<double>(s.motion->gyro[i]) * step / 1e6;
			}
			if (random() % 40 == 0) {
				s.Set(PadButton::West, !s.IsHeld(PadButton::West));
			}
			if (p.Takes(clock, s)) {
				goes(true);
			} else if (clock >= due && p.Waits()) {
				goes(false);
				due = clock + PadPace::EVERY_US;
			}
		}
		if (p.Waits()) {
			goes(false);
		}
		// It rests now: the last thing that the sensor said is with the host, also when what went out before it was a mean, and nothing goes out after that.
		const PadState last = p.Waits() ? p.Next(false) : p.Next(true);
		CHECK(last.motion->gyro == s.motion->gyro && last.motion->acceleration == s.motion->acceleration && !p.Waits());
		std::printf("  a sample each %u us: %u states in %u s; turned %.4f %.4f %.4f, arrived %.4f %.4f %.4f; by the newest alone %.4f %.4f %.4f\n", apart, sent, seconds, turned[0], turned[1], turned[2], arrived[0],
		            arrived[1], arrived[2], newest[0], newest[1], newest[2]);
		for (size_t i = 0; i < 3; i++) {
			CHECK(std::abs(turned[i] - arrived[i]) < 0.0005);
		}
		CHECK(sent <= seconds * 125 + seconds * SECOND / apart / 40 * 2 + 2);
	}
	// A sensor that was off, or a clock that was set: nothing is made up for the time between.
	MeanTurning t;
	t.Takes({.at_us = 100, .gyro = {1, 0, 0}});
	t.Next();
	t.Takes({.at_us = 100 + 2 * MeanTurning::BREAK_US, .gyro = {3, 0, 0}});
	CHECK(t.Any() && t.Mean()[0] == 3);
	t.Takes({.at_us = 50, .gyro = {5, 0, 0}});
	t.Takes({.at_us = 1050, .gyro = {7, 0, 0}});
	CHECK(t.Mean()[0] == 7);
}

// What an app sends to its host in a second while pictures come, for whoever plays with this or that, and what of it arrives: the turning, the last value, a press without waiting.
void WhatGoesUp(bool headset) {
	struct How {
		const char* what;
		uint32_t    apart_us; // the sensor's samples, or a headset's refreshes
		bool        headset;
		uint32_t    pictures;
		uint32_t    lose; // of 1000
		uint32_t    most; // states a second
		uint8_t     pads = 1; // that do the same
	};
	for (const How& how: {How {"a pad with motion, 250 samples a second", 4000, false, 60, 0, 145}, How {"one with 1000", 1000, false, 60, 0, 145}, How {"two pads with 250 each, and 3 % lost", 4000, false, 60, 30, 290, 2},
	                      How {"a headset's controllers, 90 Hz", 11111, true, 90, 0, 110}}) {
		if (how.headset != headset) {
			continue;
		}
		constexpr uint32_t SECONDS = 2;
		HostOffer          offer = Offer();
		offer.rate               = how.pictures * 1000;
		Rig                rig(offer);
		rig.relay.lose = how.lose;
		if (how.headset) {
			rig.app.HasHeadset(false);
		}
		std::optional<Title> title(std::in_place, rig.host, how.pictures);
		Watcher              watcher(rig.app.Player(), how.pictures);
		rig.app.Connect(rig.relay.Door(), Secret(), {.rate = how.pictures * 1000});
		CHECK(Connected(rig.app));
		PadsLink& link = rig.app.Pads();
		for (uint8_t i = 0; i < how.pads; i++) {
			link.Describe({.pad = i, .can = PAD_GYRO});
		}
		// What a host makes of the newest state alone, though it looks often: when two come at once, or the machine lets it wait, it takes the newer one's rate for the time of both.
		std::atomic<bool>     over {false};
		std::atomic<uint32_t> held {0};
		double                newest = 0;
		HostPad               pad;
		std::thread           looks([&] {
			std::optional<uint32_t> before;
			while (!over) {
				if (HostPad now; rig.host.Pads().Look(NowUs(), 0, now)) {
					if (const auto& m = now.state.motion; m && m->at_us != before) {
						newest += before ? static_cast<double>(m->gyro[1]) * (m->at_us - *before) / 1e6 : 0;
						before = m->at_us;
					}
					held = now.state.held;
				}
				Pause(200);
			}
			rig.host.Pads().Look(NowUs(), 0, pad);
		});
		PadState state;
		state.motion.emplace();
		link.State(0, state);
		CHECK(Until(SECOND, [&] { return rig.host.Pads().Look(NowUs(), 0, pad) && pad.state.motion; }));
		Pause(300000); // (what is sent at the beginning)
		(void)rig.relay.TakeFromApp();
		Sleeper        sleeper;
		const uint64_t began  = NowUs();
		double         turned = 0;
		uint64_t       waited = 0, number = 0;
		uint32_t       presses = 0;
		for (uint64_t at = began, i = 1; at < began + SECONDS * SECOND; i++) {
			at += how.apart_us;
			sleeper.Until(at);
			if (how.headset) {
				rig.app.Headset({.number = ++number, .worn = true, .head = Pose {}});
				state.sticks[0] = static_cast<int16_t>(i);
			} else {
				state.motion->at_us += how.apart_us;
				state.motion->gyro[1] = static_cast<float>(2 + 3 * std::sin(static_cast<double>(i) * how.apart_us / 1500));
				turned += static_cast<double>(state.motion->gyro[1]) * how.apart_us / 1e6;
			}
			const bool press = i * how.apart_us % 250000 < how.apart_us;
			if (press) {
				state.Set(PadButton::South, !state.IsHeld(PadButton::South));
			}
			const uint64_t before = NowUs();
			for (uint8_t i = 0; i < how.pads; i++) {
				link.State(i, state);
			}
			if (press && !how.headset) {
				presses++;
				while (held != state.held && NowUs() < before + SECOND / 10) {
					std::this_thread::yield();
				}
				waited += NowUs() - before;
			}
		}
		const auto     sent = rig.relay.TakeFromApp();
		const auto     took = static_cast<double>(NowUs() - began) / 1e6;
		Pause(200000);
		over = true;
		looks.join();
		const double arrived = pad.turned[1]; // by all of them
		uint32_t   all = 0;
		const auto of  = [&](Channel channel, int kind) {
			uint32_t n = 0;
			for (const auto& [what, count]: sent) {
				n += what.first == channel && (kind < 0 || what.second == kind) ? count : 0;
			}
			return n / took;
		};
		for (const auto& [what, count]: sent) {
			all += count;
		}
		const double states = of(Channel::Input, -1) - of(Channel::Input, HEADSET_KIND);
		std::printf("  %s: %.0f datagrams a second up: %.0f states of pads, %.0f of the headset, %.0f reports of pictures, %.0f questions, %.0f for the size; turned %.3f, arrived %.3f, by the newest ones alone %.3f; a press is there after %.2f ms\n",
		            how.what, all / took, states, of(Channel::Input, HEADSET_KIND), of(Channel::Picture, static_cast<int>(PictureKind::Report)), of(Channel::Picture, static_cast<int>(PictureKind::Ask)),
		            of(Channel::Control, -1), turned, arrived, newest, presses != 0 ? static_cast<double>(waited) / presses / 1000 : 0.0);
		CHECK(states <= how.most && of(Channel::Picture, static_cast<int>(PictureKind::Report)) <= how.pictures * 1.1);
		CHECK(pad.state.held == state.held && pad.state.sticks == state.sticks && pad.state.motion && pad.state.motion->gyro == state.motion->gyro);
		CHECK(how.lose != 0 || std::abs(turned - arrived) < 0.0005);
		if (!how.headset) { // (the app counts whole seconds, and other ones)
			const auto says = rig.app.TakeSent();
			CHECK(says.seconds >= SECONDS && says.most >= says.all / says.seconds && says.most < all / took * 1.3 && says.all / says.seconds > all / took / 2 && rig.app.TakeSent().seconds == 0);
		}
	}
}

#ifdef __linux__
// How many of this program's sockets for datagrams have a mark for the network, by what the system says of each.
uint32_t MarkedSockets() {
	uint32_t n = 0;
	for (int fd = 0; fd < 1024; fd++) {
		int       type = 0, mark = 0;
		socklen_t size = sizeof(type);
		if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &size) == 0 && type == SOCK_DGRAM) {
			size = sizeof(mark);
			n += getsockopt(fd, IPPROTO_IP, IP_TOS, &mark, &size) == 0 && mark == 0x88 ? 1 : 0;
		}
	}
	return n;
}

// Marked as moving pictures is only what somebody wanted marked, each end for itself.
void Marks() {
	for (const uint32_t which: {0u, 1u, 2u, 3u}) {
		HostSession  host;
		AppSession   app("App");
		Error        error;
		HostSettings settings = At(Family::V4, 0);
		settings.marked       = (which & 2u) != 0;
		app.MarksVideo((which & 1u) != 0);
		CHECK(host.Begin(settings, Offer(), error));
		app.Connect(host.Door(0), Secret(), {});
		CHECK(Connected(app) && MarkedSockets() == (which & 1u) + (which >> 1u));
		AppSession::Sent sent;
		CHECK(Until(5 * SECOND, [&] { return (sent = app.TakeSent()).seconds != 0; }) && sent.marked == ((which & 1u) != 0));
	}
}
#endif

// All of it over a network that takes its time: the host has each figure within two seconds, they are about what was arranged, and they are gone with the app.
void ToldTheHost() {
	Rig rig;
	rig.relay.delay_us = 3000;
	std::optional<Title> title(std::in_place, rig.host);
	Watcher              watcher(rig.app.Player());
	const auto           nothing = [&]() -> bool {
		const auto s = rig.host.Status();
		return s.connection == 0 && !s.app_says && !s.input && !s.encode && !s.network && s.quality == 0 && s.in_all.left_out + s.in_all.lost + s.in_all.late + s.in_all.spare + s.in_all.crowded == 0;
	};
	CHECK(nothing());
	rig.Connect();
	CHECK(Connected(rig.app));
	// A title that reads its pad sixty times a second, and a player who presses and rests.
	std::atomic<bool> over {false}, presses {true};
	std::thread       reads([&] {
		Sleeper sleeper;
		HostPad pad;
		for (uint64_t at = NowUs(); !over; at += 16667) {
			sleeper.Until(at);
			if (rig.host.Pads().Look(NowUs(), 0, pad)) {
				rig.host.Pads().WasRead(NowUs(), 0, pad.heard_us);
			}
		}
	});
	std::thread player([&] {
		PadState state;
		state.motion.emplace();
		rig.app.Pads().Describe({.pad = 0});
		for (int i = 0; !over; i++) {
			if (presses) {
				state.Set(PadButton::South, i % 2 == 0);
			}
			state.motion->at_us++; // it is never quite still in the hand
			rig.app.Pads().State(0, state);
			Pause(7000);
		}
	});
	CHECK(Until(3 * SECOND, [&] {
		const auto now = rig.host.Status();
		return now.app_says && now.app_says->shown > 50 && now.input && now.encode && now.network && now.app_says->total && now.app_says->display;
	}));
	const auto s = rig.host.Status();
	if (s.app_says && s.input && s.encode && s.network && s.app_says->display && s.app_says->total) {
		const auto& a   = *s.app_says;
		const auto  sum = static_cast<int64_t>(s.encode->middle_us) + s.network->middle_us + a.display->middle_us;
		std::printf("  input %u us (%u at worst); encode %u + network %u (%u) + display %u (%u) = %lld, total %u (%u); quality %u %%, %u shown, longest gap %u\n", s.input->middle_us,
		            s.input->worst_us, s.encode->middle_us, s.network->middle_us, s.network->worst_us, a.display->middle_us, a.display->worst_us, static_cast<long long>(sum),
		            a.total->middle_us, a.total->worst_us, s.quality, a.shown, a.longest_gap_us);
		CHECK(s.input->middle_us > 3000 && s.input->middle_us < 40000 && s.input->worst_us >= s.input->middle_us);
		CHECK(s.encode->middle_us == 1000 && s.network->middle_us > 3000 && s.network->middle_us < 40000 && s.quality >= 95 && s.quality <= 100);
		CHECK(std::abs(sum - static_cast<int64_t>(a.total->middle_us)) < 5000);
	}
	// Nothing is pressed any more: the last figure stays a while, and does not stay for ever. How the pad moves in the hand is no press.
	presses = false;
	Pause(3 * SECOND);
	CHECK(rig.host.Status().input.has_value());
	CHECK(Until(5 * SECOND, [&] { return !rig.host.Status().input; }) && rig.host.Status().app_says);
	// The title goes on twice as fast as was agreed on: what is left out then is no fault, and the same picture asked for again and again counts once.
	title.reset();
	title.emplace(rig.host, 120);
	CHECK(Until(4 * SECOND, [&] { const auto h = rig.host.Status(); return h.spare > 40 && h.left_out == 0; }));
	title.reset();
	Pause(1200000);
	const uint64_t before = rig.host.Status().in_all.spare;
	while (rig.host.NextPicture(NowUs()).connection != 0) {
	}
	for (int i = 0; i < 100; i++) {
		(void)rig.host.NextPicture(NowUs(), true);
	}
	Pause(1200000);
	CHECK(rig.host.Status().in_all.spare <= before + 1);
	over = true;
	reads.join();
	player.join();
	rig.app.Disconnect();
	CHECK(Until(SECOND, nothing));
}

// A title's frames do not come evenly when an emulator draws them ahead: two at once and then none for a while are as many as were agreed, and twice as many are not.
void DrawnAhead() {
	Rig rig;
	rig.Connect();
	CHECK(Connected(rig.app) && Until(SECOND, [&] { return rig.host.Status().connection != 0; }));
	const auto wanted = [&](uint64_t at_us) { return rig.host.NextPicture(at_us).connection != 0 ? 1 : 0; };
	uint64_t   at     = NowUs() + SECOND;
	int        count  = 0;
	for (int i = 0; i < 60; i++, at += 33334) {
		count += wanted(at) + wanted(at + 3000);
	}
	CHECK(count == 120);
	at += SECOND;
	count = 0;
	for (int i = 0; i < 240; i++, at += 8333) {
		count += wanted(at);
	}
	CHECK(count >= 119 && count <= 122);
}

// A picture that a title's graphics card has finished late, and those behind it one directly after the other: what is handed over then is more than goes out in its time, whatever the network does.
struct HandedOver {
	uint64_t ask_us = 0; // asked for when its commands are written,
	uint64_t at_us  = 0; // and handed over when it is coded
};

// Pictures at this pace, each up to `uneven_us` early or late, and in each second so many for which the card takes `gap_us` from the one before.
std::vector<HandedOver> Uneven(uint32_t seconds, uint32_t pace_us, uint32_t uneven_us, uint32_t gap_us, std::span<const uint32_t> gaps) {
	constexpr uint64_t      AHEAD_US = 20000, CODING_US = 2400;
	std::vector<HandedOver> all;
	std::minstd_rand        random; // the same each time
	uint64_t                last = 0;
	uint32_t                had = 0, second = UINT32_MAX;
	for (uint64_t at = AHEAD_US + pace_us; at < seconds * SECOND; at += pace_us) {
		had                  = std::exchange(second, static_cast<uint32_t>(at / SECOND)) != at / SECOND ? 0 : had;
		const uint32_t here  = gaps[second % gaps.size()];
		uint64_t       ready = at + random() % (2 * uneven_us) - uneven_us;
		if (had < here && at % SECOND >= (2 * had + 1) * SECOND / (2 * here)) {
			had++;
			ready = last + gap_us;
		}
		last = std::max(ready, last + CODING_US);
		all.push_back({at - AHEAD_US, last});
	}
	return all;
}

void HandOver(HostSession& host, std::span<const HandedOver> all) {
	Sleeper                    sleeper;
	MadeUpPictures             pictures;
	std::vector<PictureWanted> wanted(all.size());
	const uint64_t             from = NowUs();
	for (size_t asked = 0, handed = 0; handed < all.size();) {
		if (asked < all.size() && all[asked].ask_us <= all[handed].at_us) {
			wanted[asked] = host.NextPicture(sleeper.Until(from + all[asked].ask_us));
			asked++;
			continue;
		}
		if (const auto& w = wanted[handed]; w.connection != 0) {
			const auto coded = pictures.Next(w);
			sleeper.Until(from + all[handed].at_us);
			CHECK(host.SendPicture(NowUs(), w, pictures.facts, {}, coded) == PictureSent::Yes);
		}
		handed++;
	}
}

// Such a title on a network that has room for all of it and loses nothing: that is no weak network. Frame generation that doubles 28 frames a second did it, on a busy card.
void UnevenTitle() {
	constexpr uint32_t GAPS[] = {5, 3, 3, 4, 3};
	Rig                rig; // (how large the pictures are plays no part in it, and large ones are too much for a machine that runs other tests as well)
	rig.relay.mbit = 1000;
	Watcher watcher(rig.app.Player(), 120);
	rig.Connect();
	CHECK(Connected(rig.app));
	std::atomic<bool> over {false};
	std::thread       title([&] {
		HandOver(rig.host, Uneven(14, 17850, 1900, 45500, GAPS));
		over = true;
	});
	uint32_t    second = 0, weak = 0;
	bool        shown = false;
	NetworkSign sign;
	HostStatus  h;
	while (!over) {
		Pause(5000);
		if (const auto f = rig.app.Status().figures; f.second != second) {
			second = f.second;
			h      = rig.host.Status();
			weak += f.quality != Quality::Good ? 1 : 0;
			sign.Second(NowUs(), f.weakness);
			shown = shown || sign.Is();
		}
	}
	title.join();
	std::printf("a title with gaps, 1 Gbit/s: %llu crowded, %llu left out, weak in %u of %u s, %s, the relay lost %llu\n", static_cast<unsigned long long>(h.in_all.crowded),
	            static_cast<unsigned long long>(h.in_all.left_out), weak, second, h.rate.data(), static_cast<unsigned long long>(rig.relay.Lost()));
	CHECK(second > 10 && weak <= 1 && !shown && h.in_all.crowded > 15 && h.in_all.left_out <= 2); // (a machine that is busy may bring a bad second)
}

// The ceiling by the clock, which is made up: how large each picture may be when the title is slower than agreed, uneven, or suddenly quick again, and what comes together in a second.
void UnderTheCeiling() {
	MediaEnd           media; // without a network
	constexpr uint64_t A_SECOND = 41666666;                 // 400 Mbit/s
	constexpr uint64_t MOST     = A_SECOND + A_SECOND / 120; // and what is kept for a title that hands over two at once
	const auto         agreed   = [](uint32_t pace) {
		return Agreement {.session = 1, .width = 4000, .height = 2040, .rate = 120000, .picture_bytes = static_cast<uint32_t>(std::min<uint64_t>(A_SECOND * 1000 / pace, 1020000)), .picture_pieces = 4000};
	};
	struct Sent {
		uint64_t at;
		uint32_t bytes;
	};
	std::vector<Sent> all;
	uint64_t          now  = SECOND;
	const auto        most = [&] { // in any second
		uint64_t sum = 0, largest = 0;
		for (size_t first = 0, i = 0; i < all.size(); i++) {
			for (sum += all[i].bytes; all[first].at + SECOND <= all[i].at; first++) {
				sum -= all[first].bytes;
			}
			largest = std::max(largest, sum);
		}
		return largest;
	};
	const auto run = [&](HostPictures& p, std::initializer_list<uint32_t> apart_us, uint32_t count) {
		uint64_t bytes = 0;
		for (uint32_t i = 0; i < count; i++) {
			now += apart_us.begin()[i % apart_us.size()];
			const auto wanted = p.Next(now, false);
			CHECK(wanted.connection == 1);
			all.push_back({now, wanted.bytes});
			bytes += wanted.bytes;
		}
		return static_cast<uint32_t>(bytes / count);
	};
	HostPictures p;
	p.Begin(1, media, agreed(120000), A_SECOND, {});
	CHECK(run(p, {8333}, 240) > 347000 && most() <= MOST);
	CHECK(run(p, {12500}, 80) == 347222); // nobody has said another size yet
	p.Change(agreed(76000), A_SECOND);
	CHECK(run(p, {12500}, 160) > 515000 && run(p, {8333, 16667}, 160) > 515000 && most() <= MOST);
	// Twice as quick at once: the second picture has no more than what its time gives, and no picture is missing.
	const size_t slow = all.size();
	run(p, {8333}, 120);
	CHECK(all[slow + 1].bytes < 380000 && all.back().bytes > 347000 && all.back().bytes < 348000);
	CHECK(most() <= A_SECOND * 1017 / 1000); // (the picture in which that second begins had its bytes from before it)
	const auto f = p.TakeFigures();
	CHECK(f.quality == 100 && f.left_out == 0 && f.spare == 0); // that is not the network's fault
	// The same without a word of it, and after a pause. Once more, from the slowest pace on.
	p.Change(agreed(28000), A_SECOND);
	CHECK(run(p, {33333}, 60) > 1000000);
	now += 3 * SECOND;
	run(p, {8333}, 240);
	std::printf("400 Mbit/s are 41.7 MB of coded pictures a second: %.1f at most, in the second in which 30 pictures a second became 120\n", static_cast<double>(most()) / 1e6);
	CHECK(most() <= A_SECOND * 1035 / 1000);
	// Two at once each time, as from an emulator that is ahead.
	p.Change(agreed(120000), A_SECOND);
	run(p, {8333}, 10);
	CHECK(run(p, {1000, 15666}, 100) > 340000 && all.back().bytes > 325000 && (all.end() - 2)->bytes > 325000);
	p.Change(agreed(120000), 0); // none any more
	CHECK(run(p, {8333, 100}, 2) == 347222);
	// A low one, and a title that has loaded with 20 a second for a while: also the least size of a picture is under what it leaves each of 120.
	constexpr uint64_t LOW = 5208333; // 50 Mbit/s
	HostPictures       low;
	low.Begin(1, media, {.session = 1, .width = 1920, .height = 1080, .rate = 120000, .picture_bytes = 259200, .picture_pieces = 4000}, LOW, {});
	run(low, {50000}, 40);
	now += 3 * SECOND;
	all.clear();
	run(low, {8333}, 240);
	std::printf("50 Mbit/s are 5.2 MB: %.1f at most, in the second in which 20 pictures a second became 120\n", static_cast<double>(most()) / 1e6);
	CHECK(most() <= LOW + 259200 + LOW / 120); // and what was kept for a title that hands over two at once
}

// Who is to blame for a picture that was not sent, by a clock that is made up.
void WhoseFault() {
	MediaEnd                  media; // without a network
	MadeUpPictures            made;
	const Agreement           agreed {.session = 1, .width = 1280, .height = 720, .picture_bytes = 100000, .picture_pieces = 200};
	std::array<uint8_t, 1500> body;
	const auto                begin = [&](HostPictures& p) { p.Begin(1, media, agreed, 0, {}); };
	const auto                send  = [&](HostPictures& p, uint64_t at_us, uint32_t bytes = 0) {
		auto wanted = p.Next(at_us, false);
		CHECK(wanted.connection == 1);
		wanted.bytes     = bytes != 0 ? bytes : wanted.bytes;
		const auto coded = made.Next(wanted);
		return p.Send(at_us, wanted, made.facts, {}, coded);
	};
	const auto figures = [](HostPictures& p) {
		const auto f = p.TakeFigures();
		return std::array {f.begun, f.left_out, f.crowded, f.ForTheApp(Codec::PyroWave1).left_out};
	};
	constexpr uint64_t T = SECOND;
	{ // Three within 9 ms: the second one waits for the first, and the third takes its place.
		HostPictures p;
		begin(p);
		CHECK(send(p, T) == PictureSent::Yes && send(p, T + 2400) == PictureSent::Yes && send(p, T + 9000) == PictureSent::Yes);
		CHECK((figures(p) == std::array {2u, 0u, 1u, 0u}));
	}
	{ // Nothing of the last three could be shown, and a picture gets the time of two: now it is the network.
		HostPictures p;
		begin(p);
		for (const uint64_t at: {0, 100000, 200000}) {
			CHECK(send(p, T + at) == PictureSent::Yes);
		}
		Reports reports {.room = 200, .count = 1};
		reports.list[0]   = {.picture = 3, .pieces = 100, .here = 1, .lost = 99};
		const size_t size = WriteReports(reports, body);
		CHECK(size != 0);
		p.Receive(T + 230000, {.header = {.session = 1, .channel = Channel::Picture, .kind = static_cast<uint8_t>(PictureKind::Report), .sequence = 1}, .body = std::span<const uint8_t>(body).first(size)});
		(void)p.TakeFigures();
		CHECK(send(p, T + 300000) == PictureSent::Yes && send(p, T + 301000) == PictureSent::Yes && send(p, T + 309000) == PictureSent::Yes);
		CHECK((figures(p) == std::array {2u, 1u, 0u, 1u}));
	}
	{ // Nothing is heard of them for a while. A wish that leaves size and ceiling as they are, as another brightness does, takes nothing from what is known of the network.
		HostPictures p;
		begin(p);
		for (uint64_t at = 0; at < 200000; at += 16667) {
			(void)send(p, T + at);
		}
		CHECK(p.TakeFigures().why == RateControl::Reason::Silence);
		p.Change(agreed, 0);
		CHECK(p.TakeFigures().why == RateControl::Reason::Silence);
		p.Change(agreed, 4000000);
		CHECK(p.TakeFigures().why != RateControl::Reason::Silence);
	}
	{ // One that there is no room for: not sent, and not the network's.
		HostPictures p;
		begin(p);
		CHECK(send(p, T) == PictureSent::Yes && send(p, T + 100000, 400000) == PictureSent::NoRoom);
		CHECK((figures(p) == std::array {1u, 1u, 0u, 0u}));
	}
}

// The title goes from SDR to HDR and back, and the app's window from one screen to another: the same connection all the time, and no picture is refused that was
// on its way meanwhile.
void Colours() {
	HostOffer offer = Offer();
	Rig       rig(offer);
	rig.app.Connect(rig.relay.Door(), Secret(), {.hdr = true});
	CHECK(Connected(rig.app) && Until(SECOND, [&] { return rig.host.Status().connection != 0; }));
	const uint32_t connection = rig.host.Status().connection;
	MadeUpPictures pictures;
	PictureWanted  before; // an answer from before the last change, as a coder still has it in its hands
	const auto     agreed = [&](Colour colour) { return Until(2 * SECOND, [&] { return rig.host.Status().agreed.colour == colour && rig.app.Status().agreed.colour == colour; }); };
	const auto     comes  = [&](Colour colour, const PictureWanted* by = nullptr) { // the next one that is sent, whole and in this colour
		const uint64_t until = NowUs() + 2 * SECOND;
		while (NowUs() < until) {
			auto wanted = rig.host.NextPicture(NowUs());
			if (wanted.connection != 0) {
				wanted                = by != nullptr ? *by : wanted;
				const auto coded      = pictures.Next(wanted);
				pictures.facts.colour = wanted.colour;
				if (rig.host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded) != PictureSent::Yes) {
					return false; // the app has left
				}
				before = wanted;
			}
			Pause(8000);
			if (const auto* p = rig.app.Player().TakePicture(NowUs(), NowUs()); p != nullptr && p->missing == 0 && p->facts.colour == colour) {
				return MadeUpPictures::IsRight(p->facts.frame, p->packets);
			}
		}
		return false;
	};
	CHECK(agreed(Colour::Sdr709) && comes(Colour::Sdr709));
	const uint32_t bytes = rig.app.Status().agreed.picture_bytes;
	offer.colour         = Colour::Hdr10;
	rig.host.Offer(offer);
	CHECK(agreed(Colour::Hdr10) && comes(Colour::Hdr10));
	CHECK(rig.app.Status().agreed.picture_bytes == bytes + bytes / 4);
	const auto hdr = before;
	rig.app.Wish({.hdr = false}); // to a screen without it
	CHECK(agreed(Colour::Sdr709) && !rig.host.Status().app.hdr);
	CHECK(comes(Colour::Hdr10, &hdr) && comes(Colour::Sdr709)); // the last one in the former colour is taken, too
	rig.app.Wish({.hdr = true});
	CHECK(agreed(Colour::Hdr10) && comes(Colour::Hdr10));
	offer.colour = Colour::Sdr709;
	rig.host.Offer(offer);
	CHECK(agreed(Colour::Sdr709) && comes(Colour::Sdr709));
	CHECK(rig.host.Status().connection == connection && rig.app.Status().link == LinkStep::Connected);

	// An app that comes without it, and finds it later.
	offer.colour = Colour::Hdr10;
	rig.host.Offer(offer);
	rig.app.Connect(rig.relay.Door(), Secret(), {});
	CHECK(Until(5 * SECOND, [&] { return rig.host.Status().connection > connection; }) && Connected(rig.app));
	CHECK(agreed(Colour::Sdr709) && comes(Colour::Sdr709));
	const uint32_t second = rig.host.Status().connection;
	rig.app.Wish({.hdr = true});
	CHECK(agreed(Colour::Hdr10) && comes(Colour::Hdr10) && comes(Colour::Hdr10) && rig.host.Status().connection == second);
	// And one that never said it: a host that sends it all the same is broken.
	rig.app.Connect(rig.relay.Door(), Secret(), {});
	CHECK(Until(5 * SECOND, [&] { return rig.host.Status().connection > connection + 1; }) && Connected(rig.app) && comes(Colour::Sdr709));
	auto wrong   = before;
	wrong.colour = Colour::Hdr10;
	CHECK(!comes(Colour::Hdr10, &wrong));
}

// The player wants colour at every pixel, and then not any more; the host cannot make it for a while. One connection, and what is on its way in the former kind is taken.
void InFullColour() {
	HostOffer offer   = Offer(1280, 720);
	offer.full_colour = true;
	Rig rig(offer);
	rig.app.Connect(rig.relay.Door(), Secret(), {});
	CHECK(Connected(rig.app) && Until(SECOND, [&] { return rig.host.Status().connection != 0; }));
	const uint32_t connection = rig.host.Status().connection;
	MadeUpPictures pictures;
	PictureWanted  before;
	const auto     agreed = [&](Codec codec) { // (the title goes on meanwhile: by its pictures it is found out whether the network carries it)
		uint64_t at = NowUs();
		return Until(6 * SECOND, [&] {
			if (NowUs() >= at) {
				at += SECOND / 60;
				if (const auto wanted = rig.host.NextPicture(NowUs()); wanted.connection != 0) {
					const auto coded = pictures.Next(wanted);
					rig.host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded);
				}
				(void)rig.app.Player().TakePicture(NowUs(), NowUs());
			}
			return rig.host.Status().agreed.codec == codec && rig.app.Status().agreed.codec == codec;
		});
	};
	const auto     comes  = [&](Codec codec, const PictureWanted* by = nullptr) {
		const uint64_t until = NowUs() + 2 * SECOND;
		while (NowUs() < until) {
			auto wanted = rig.host.NextPicture(NowUs());
			if (wanted.connection != 0) {
				wanted           = by != nullptr ? *by : wanted;
				const auto coded = pictures.Next(wanted);
				if (rig.host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded) != PictureSent::Yes) {
					return false;
				}
				before = wanted;
			}
			Pause(8000);
			if (const auto* p = rig.app.Player().TakePicture(NowUs(), NowUs()); p != nullptr && p->missing == 0 && p->facts.codec == codec) {
				return MadeUpPictures::IsRight(p->facts.frame, p->packets);
			}
		}
		return false;
	};
	constexpr auto HALF = Codec::PyroWave1, FULL = Codec::PyroWave1Full;
	CHECK(agreed(HALF) && comes(HALF) && !rig.host.Status().app.full_colour);
	const uint32_t bytes = rig.app.Status().agreed.picture_bytes;
	rig.app.Wish({.full_colour = true});
	CHECK(agreed(FULL) && comes(FULL) && rig.host.Status().app.full_colour && rig.host.Status().half_colour == HalfColour::No && rig.app.Status().agreed.picture_bytes == bytes + bytes / 2);
	const auto full = before;
	offer.full_colour = false; // no memory for it there
	rig.host.Offer(offer);
	CHECK(agreed(HALF) && comes(FULL, &full) && comes(HALF) && rig.host.Status().app.full_colour && rig.host.Status().half_colour == HalfColour::Host);
	offer.full_colour = true;
	offer.colour      = Colour::Hdr10;
	rig.host.Offer(offer);
	rig.app.Wish({.hdr = true, .full_colour = true});
	CHECK(agreed(FULL) && comes(FULL) && Until(SECOND, [&] { return rig.app.Status().agreed.colour == Colour::Hdr10; }) && comes(FULL));
	rig.app.Wish({});
	CHECK(agreed(HALF) && comes(HALF) && rig.host.Status().connection == connection && rig.app.Status().link == LinkStep::Connected);

	// From the first greeting on; and then an app that never said it, to which nobody may send it.
	rig.app.Connect(rig.relay.Door(), Secret(), {.full_colour = true});
	CHECK(Until(5 * SECOND, [&] { return rig.host.Status().connection > connection; }) && Connected(rig.app) && agreed(FULL) && comes(FULL));
	rig.app.Connect(rig.relay.Door(), Secret(), {});
	CHECK(Until(5 * SECOND, [&] { return rig.host.Status().connection > connection + 1; }) && Connected(rig.app) && comes(HALF));
	auto wrong  = before;
	wrong.codec = FULL;
	CHECK(!comes(FULL, &wrong));
}

// What the app is told of a slow network: with as many bytes the same, whichever colour they are for.
void ToldOfTheNetwork() {
	HostPictures::Figures f;
	f.begun    = 57;
	f.left_out = 3;
	f.why      = RateControl::Reason::Queue;
	f.quality  = 47; // of 1.5 bits a pixel
	CHECK(f.ForTheApp(Codec::PyroWave1Full) == (NetworkFigures {.share = 70, .pictures = 57, .left_out = 3}));
	f.quality = 70; // of 1
	CHECK(f.ForTheApp(Codec::PyroWave1) == (NetworkFigures {.share = 70, .pictures = 57, .left_out = 3}));
	CHECK(f.ForTheApp(Codec::PyroWave1Full).share == 100);
	f.why = RateControl::Reason::AppRoom;
	CHECK(f.ForTheApp(Codec::PyroWave1) == (NetworkFigures {.share = 100, .pictures = 57, .left_out = 0}));
}

// When full colour is tried, runs and rests, by seconds that are made up.
void WhenFullColour() {
	using Sec = KytyLink::FullColour::Second;
	constexpr Sec fine {.pictures = 60, .tried = 60, .waited = 3}, slow {.pictures = 60, .tried = 60, .waited = 58}, still {};
	constexpr Sec busy {.pictures = 60, .tried = 50, .waited = 12}, unclear {.pictures = 60, .tried = 60, .waited = 40}; // threads that come late
	constexpr Sec low {.pictures = 60, .share = 70, .tried = 58, .waited = 58}, out {.pictures = 50, .left_out = 10, .tried = 40, .waited = 39};
	constexpr Sec dip {.pictures = 60, .share = 60, .tried = 55, .waited = 8}; // the way back up from a hiccup
	constexpr Sec memory {.pictures = 60, .share = 100}, sluggish {.pictures = 12, .tried = 12};
	KytyLink::FullColour c;
	uint64_t             now = 1000000;
	const auto           look = [&](const Sec& s, int times = 1) {
		for (int i = 0; i < times; i++) {
			c.Look(now += SECOND, s);
		}
		return c.May();
	};
	// So long until it is tried again, in seconds.
	const auto rests = [&] {
		int seconds = 0;
		for (; !c.Tries() && seconds < 2000; seconds++) {
			look(fine);
		}
		return seconds;
	};
	const auto begin = [&](uint64_t kbit = 200000) {
		c.Begin();
		c.Asks(kbit);
		CHECK(!c.May() && c.Tries() && !c.TooSlow());
	};
	begin();
	CHECK(!look(still, 100) && c.Tries()); // while it loads nobody knows
	CHECK(look(fine) && !c.Tries() && look(fine, 100)); // the first second that says something
	CHECK(look(low, 3) && look(fine) && look(low, 3) && look(dip, 100)); // it was slow, and is not any more
	CHECK(look(still, 50) && look(memory, 50) && look(sluggish, 50));
	CHECK(look(low, 2) && look(still, 20) && look(low, 2) && !look(low) && c.TooSlow()); // five in a row, with a pause of the title's in between
	begin();
	CHECK(look(fine) && look(low, 3) && look(dip) && look(low) && !look(low)); // one that is only better sets nothing back
	begin(); // at once, when the player has set it anew
	CHECK(look(sluggish)); // a title that is slow by itself is as good as any
	begin();
	CHECK(look(busy) && !c.TooSlow()); // and so is a machine that is busy
	begin();
	CHECK(!look(unclear, 100) && c.Tries() && !c.TooSlow() && look(fine)); // or very busy: it is tried for as long as nothing is clear
	begin();
	CHECK(look(fine) && look(out, 4) && !look(out)); // left out is as bad as made small

	// Too slow from the start: it is never shown, and the tries become rare.
	begin();
	CHECK(!look(slow, 3) && c.Tries() && !look(slow) && !c.Tries() && c.TooSlow());
	for (const int pause: {60, 120, 240, 480, 600, 600}) {
		CHECK(rests() == pause && c.TooSlow() && !look(slow, 4));
	}
	CHECK(rests() == 600 && look(fine) && c.TooSlow() && look(fine, 5) && !c.TooSlow()); // it became quicker
	CHECK(!look(low, 5) && rests() == 600); // not to and fro
	CHECK(look(fine, 700) && !look(low, 5) && rests() == 60); // but long ago does not count
	begin();
	CHECK(!look(low, 2) && !c.TooSlow() && !look(low) && c.TooSlow() && !look(out, 100) && c.Tries()); // 4:2:0 itself is too much. As soon as it is not any more, it is tried
	CHECK(look(fine));
	begin();
	CHECK(!look(slow, 3) && look(fine)); // a start that is uneven

	// Another size.
	begin(900000);
	CHECK(!look(slow, 4));
	c.Asks(800000);
	CHECK(!c.Tries());
	c.Asks(400000);
	CHECK(c.Tries() && look(fine));
	c.Asks(200000);
	c.Asks(420000);
	CHECK(c.May());
	c.Asks(900000);
	CHECK(!c.May() && c.Tries());
}

// The same by seconds that a host has written down, on a machine that was busy with other tests. Of a title in clumps, but for one.
void WhenFullColourAsItWas() {
	struct Line {
		uint32_t pictures, left_out, share, tried, waited;
	};
	KytyLink::FullColour c;
	uint64_t             now = 1000000;
	const auto           look = [&](const Line& l) { c.Look(now += SECOND, {.pictures = l.pictures, .left_out = l.left_out, .share = l.share, .tried = l.tried, .waited = l.waited}); };
	const auto           runs = [&] {
		c.Begin();
		look({60, 0, 100, 60, 0});
		CHECK(c.May());
	};
	// How many of them it takes until full colour is given up; 0: it stays.
	const auto given_up = [&](std::span<const Line> lines) {
		runs();
		for (size_t i = 0; i < lines.size(); i++) {
			look(lines[i]);
			if (!c.May()) {
				return i + 1;
			}
		}
		return size_t {0};
	};

	// The network has become too slow and stays so. There was always a second in which not nearly all waited, and for that it took 8, 7, 7 and 8 s.
	constexpr Line to_200[] = {{50, 0, 46, 49, 32}, {48, 0, 58, 49, 49}, {50, 0, 56, 48, 46}, {48, 0, 50, 49, 43}, {48, 0, 55, 49, 49}, {50, 0, 55, 48, 48}, {48, 0, 55, 50, 50}, {49, 0, 55, 48, 48}};
	constexpr Line again[]  = {{50, 0, 53, 46, 34}, {48, 0, 59, 50, 50}, {49, 0, 47, 48, 40}, {49, 0, 52, 49, 48}, {48, 0, 52, 49, 49}, {50, 0, 52, 48, 48}, {48, 0, 52, 50, 50}};
	constexpr Line third[]  = {{50, 0, 55, 44, 32}, {48, 0, 58, 50, 50}, {49, 0, 47, 48, 34}, {49, 0, 54, 49, 47}, {48, 0, 54, 49, 49}, {50, 0, 54, 48, 48}, {48, 0, 54, 50, 50}};
	constexpr Line to_230[] = {{50, 0, 59, 46, 36}, {48, 0, 67, 50, 50}, {49, 0, 65, 48, 46}, {49, 0, 56, 49, 41}, {48, 0, 61, 49, 49}, {50, 0, 61, 48, 48}, {48, 0, 61, 50, 50}, {48, 0, 61, 48, 48}};
	for (const std::span<const Line> drop: {std::span<const Line>(to_200), std::span<const Line>(again), std::span<const Line>(third), std::span<const Line>(to_230)}) {
		CHECK(given_up(drop) == 5 && c.TooSlow());
	}

	// It is slow for 2 and 3 s and as quick as before after that: 200 Mbit/s, and 60.
	constexpr Line two_seconds[]   = {{48, 0, 76, 17, 8}, {50, 0, 67, 48, 42}, {48, 0, 69, 50, 30}, {48, 0, 71, 48, 0}, {50, 0, 74, 49, 0}, {48, 0, 78, 49, 0}};
	constexpr Line three_seconds[] = {{50, 0, 77, 16, 8}, {48, 0, 67, 49, 43}, {48, 0, 69, 49, 49}, {50, 0, 70, 49, 30}, {48, 0, 72, 49, 0}, {50, 0, 74, 48, 0}, {48, 0, 79, 50, 0}};
	constexpr Line to_60[]         = {{50, 5, 33, 51, 39}, {59, 2, 16, 57, 57}, {59, 0, 16, 60, 60}, {59, 0, 17, 60, 13}, {56, 0, 30, 56, 0},  {48, 0, 44, 48, 0},
	                                  {50, 0, 54, 48, 0},  {48, 0, 64, 50, 0},  {48, 0, 74, 48, 1},  {50, 0, 84, 24, 1},  {48, 0, 94, 0, 0},   {49, 0, 100, 0, 0}};
	for (const std::span<const Line> dip: {std::span<const Line>(two_seconds), std::span<const Line>(three_seconds), std::span<const Line>(to_60)}) {
		CHECK(given_up(dip) == 0 && !c.TooSlow());
	}
}

// The same through a network. 1920x1080 needs some 190 Mbit/s while a picture goes out, and in full colour 290.
void ColourOnASlowNetwork() {
	HostOffer offer   = Offer(1920, 1080);
	offer.full_colour = true;
	Rig rig(offer);
	rig.relay.mbit = 230;
	Title      title(rig.host);
	Watcher    watcher(rig.app.Player());
	uint32_t   full = 0, weak = 0;
	const auto runs = [&](uint64_t us, const std::function<bool()>& until) { // and counts looks ten times a second
		full = weak = 0;
		for (const uint64_t end = NowUs() + us; NowUs() < end;) {
			if (until()) {
				return true;
			}
			full += IsFullColour(rig.app.Status().agreed.codec) ? 1 : 0;
			weak += rig.app.Status().figures.quality == Quality::Weak ? 1 : 0;
			Pause(SECOND / 10);
		}
		return false;
	};
	const auto half = [&](HalfColour why) { return rig.host.Status().half_colour == why && IsFullColour(rig.app.Status().agreed.codec) == (why == HalfColour::No); };
	rig.app.Connect(rig.relay.Door(), Secret(), {.full_colour = true});
	CHECK(Connected(rig.app));
	runs(9 * SECOND, [] { return false; });
	const auto h = rig.host.Status();
	std::printf("230 Mbit/s for 1920x1080: full colour seen %u times of 90, weak %u; %u %% of the bytes, %u left out, %s\n", full, weak, h.quality, h.left_out, h.rate.data());
	CHECK(full == 0 && weak == 0 && half(HalfColour::Network) && h.quality >= 95);
	rig.relay.mbit = 0; // quicker, and the player sets it anew
	rig.app.Wish({});
	CHECK(runs(SECOND, [&] { return half(HalfColour::Wanted); }));
	rig.app.Wish({.full_colour = true});
	const uint64_t from = NowUs();
	CHECK(runs(5 * SECOND, [&] { return half(HalfColour::No); }));
	std::printf("  full colour after %.1f s\n", static_cast<double>(NowUs() - from) / 1e6);
	CHECK(!runs(8 * SECOND, [&] { return !half(HalfColour::No); }) && weak == 0);
	rig.relay.mbit = 60; // a hiccup, from which the rate control needs some seconds to be back
	Pause(SECOND / 3);
	rig.relay.mbit = 0;
	CHECK(!runs(8 * SECOND, [&] { return !half(HalfColour::No); }));
	rig.relay.mbit = 210; // slower while it runs, but quick enough for 4:2:0
	const uint64_t slower = NowUs();
	CHECK(runs(12 * SECOND, [&] { return half(HalfColour::Network); }));
	std::printf("  210 Mbit/s: 4:2:0 after %.1f s, weak %u times\n", static_cast<double>(NowUs() - slower) / 1e6, weak);
	CHECK(weak <= 10);
	CHECK(!runs(5 * SECOND, [&] { return !half(HalfColour::Network); }));
	std::printf("  after that weak %u times of 50\n", weak);
	CHECK(weak <= 10);
	// The ceiling is known at once, and one that is high enough is tried at once.
	rig.relay.mbit = 0;
	rig.app.Wish({.full_colour = true, .ceiling_kbit = 100000});
	CHECK(runs(SECOND, [&] { return half(HalfColour::Bitrate); }));
	rig.app.Wish({.full_colour = true, .ceiling_kbit = 400000});
	const uint64_t higher = NowUs();
	CHECK(runs(15 * SECOND, [&] { return half(HalfColour::No); })); // (as soon as 4:2:0 has all of its bytes again: after a limit that was found the way up is slow)
	std::printf("  a higher ceiling: full colour after %.1f s\n", static_cast<double>(NowUs() - higher) / 1e6);
	CHECK(watcher.wrong == 0 && rig.host.Status().connection == 1);
}

// What FullColour was told each second, for a test that fails only now and then: by its end nobody can say any more what the seconds were like.
class ColourSeconds {
public:
	const HostStatus& Note(HostStatus h) {
		const std::array<uint32_t, 6> now {h.pictures, h.left_out, h.quality, h.tried.pictures, h.tried.waited, h.kbit};
		if (m_all.empty() || m_all.back().figures != now || m_all.back().colour != h.half_colour) {
			m_all.push_back({NowUs(), now, h.half_colour});
		}
		m_last = h;
		return m_last;
	}
	void Print(uint64_t from) const {
		for (const auto& s: m_all) {
			std::printf("  %5.1f s: %2u pictures, %2u left out, %3u %% of the bytes, %2u of %2u waited, %3u Mbit/s; %s\n", (static_cast<double>(s.at) - static_cast<double>(from)) / 1e6, s.figures[0], s.figures[1],
			            s.figures[2], s.figures[4], s.figures[3], s.figures[5] / 1000, s.colour == HalfColour::No ? "full colour" : s.colour == HalfColour::Network ? "4:2:0, the network" : "4:2:0");
		}
	}

private:
	struct One {
		uint64_t                at = 0;
		std::array<uint32_t, 6> figures;
		HalfColour              colour;
	};
	std::vector<One> m_all;
	HostStatus       m_last;
};

// Frame generation on a busy card hands over two or three pictures within 3 ms and then none for 40, 61 a second in all: that is the title, and full colour stays on a network that has room for it.
// For a second it does not when the title's rate is said to be 72: that is more than what was tried.
void ColourInClumps() {
	const int  before = g_failed;
	ColourSeconds seconds;
	HostOffer offer   = Offer(1920, 1080);
	offer.full_colour = true;
	Rig rig(offer);
	rig.relay.mbit = 1000;
	Watcher watcher(rig.app.Player(), 120);
	rig.app.Connect(rig.relay.Door(), Secret(), {.rate = 120000, .full_colour = true});
	CHECK(Connected(rig.app));
	std::vector<HandedOver> clumps;
	std::minstd_rand        random;
	for (uint64_t at = 41000; at < 80 * SECOND; at += 41000) {
		clumps.push_back({at - 20000, at});
		clumps.push_back({at - 20000, at + 900});
		if (clumps.size() % 5 == 2) {
			clumps.push_back({at - 18000, at + 1900 + random() % 1500});
		}
	}
	std::atomic<bool> over {false};
	std::thread       title([&] {
		HandOver(rig.host, clumps);
		over = true;
	});
	const uint64_t from   = NowUs();
	CHECK(Until(6 * SECOND, [&] { return seconds.Note(rig.host.Status()).half_colour == HalfColour::No; }));
	uint32_t   half = 0, least = 100, given_up = 0, blamed = 0;
	HalfColour was  = HalfColour::No;
	for (int i = 0; NowUs() < from + 60 * SECOND; i++) {
		if (i == 100) {
			offer.rate = 72000;
			rig.host.Offer(offer);
		}
		Pause(SECOND / 10);
		const auto h = seconds.Note(rig.host.Status());
		half += h.half_colour != HalfColour::No ? 1 : 0;
		if (h.half_colour == HalfColour::Network && was != HalfColour::Network) {
			(was == HalfColour::No ? given_up : blamed)++;
		}
		was   = h.half_colour;
		least = h.quality != 0 ? std::min(least, h.quality) : least;
	}
	const auto crowded = rig.host.Status().in_all.crowded;
	CHECK(Until(8 * SECOND, [&] { return seconds.Note(rig.host.Status()).half_colour == HalfColour::No; }));
	rig.relay.mbit = 200; // now it is the network
	const uint64_t slower = NowUs();
	CHECK(Until(12 * SECOND, [&] { return seconds.Note(rig.host.Status()).half_colour == HalfColour::Network; }));
	std::printf("clumps for a minute: not in full colour %u times of 600, %u %% of the bytes in the worst second, %llu crowded; at 200 Mbit/s 4:2:0 after %.1f s; the network's own thread up to %.1f ms late; called too slow while it tried again: %u times\n", half, least,
	            static_cast<unsigned long long>(crowded), static_cast<double>(NowUs() - slower) / 1e6, static_cast<double>(rig.relay.LateUs()) / 1000, blamed);
	// While it runs it is never given up here. On a busy machine a try takes some seconds, and may still blame the network: that is open, so it is counted and shown, and is no failure.
	CHECK(given_up == 0 && half <= 100 && crowded > 200);
	title.join();
	CHECK(over && !IsFullColour(rig.app.Status().agreed.codec) && watcher.wrong == 0);
	if (g_failed != before || blamed != 0) {
		seconds.Print(slower);
	}
}

// The processors on which this program may run: in a container that can be fewer than the machine has, and any of them. None: that is not known here.
std::vector<int> Processors() {
	std::vector<int> all;
#ifdef __linux__
	cpu_set_t set;
	for (int i = 0; sched_getaffinity(0, sizeof(set), &set) == 0 && i < CPU_SETSIZE; i++) {
		if (CPU_ISSET(i, &set)) {
			all.push_back(i);
		}
	}
#endif
	return all;
}

// From here on, this thread and those that it begins run on these only.
bool OnlyOn([[maybe_unused]] std::span<const int> processors) {
#ifdef __linux__
	cpu_set_t set;
	CPU_ZERO(&set);
	for (const int i: processors) {
		CPU_SET(i, &set);
	}
	return sched_setaffinity(0, sizeof(set), &set) == 0;
#else
	return false;
#endif
}

// A container may have a limit for all of its processors together ("docker --cpus 2"). Whoever is busy in there then takes the time of all the others, on whichever processor they are.
bool HasLimit() {
#ifdef __linux__
	std::string most;
	std::ifstream("/sys/fs/cgroup/cpu.max") >> most; // (what is not there is no limit)
	return !most.empty() && most != "max";
#else
	return false;
#endif
}

// A host that has four times as much to do as it can, as with a title that takes all of the machine; the app is on another one, here on two processors of its own. Late threads are no slow network.
void ColourOnABusyMachine() {
	HostOffer offer   = Offer(2560, 1440);
	offer.full_colour = true;
	const auto all   = Processors();
	const auto hosts = std::span(all).first(all.size() - std::min<size_t>(all.size(), 2));
	if (all.size() < 4 || HasLimit() || !OnlyOn(hosts)) {
		std::printf("the two cannot be kept apart here: not tested\n");
		return;
	}
	std::atomic<bool>        over {false};
	std::vector<std::thread> busy;
	for (size_t i = 0; i < hosts.size() * 4; i++) {
		busy.emplace_back([&] {
			while (!over) {
			}
		});
	}
	{
		HostSession host;
		Error       error;
		CHECK(host.Begin(At(Family::V4), offer, error));
		Title title(host);
		CHECK(OnlyOn(std::span(all).last(2)));
		AppSession app("App");
		Watcher    watcher(app.Player());
		app.Connect(host.Door(0), Secret(), {.full_colour = true});
		CHECK(Connected(app));
		const uint64_t from = NowUs();
		CHECK(Until(10 * SECOND, [&] { return host.Status().half_colour == HalfColour::No; }));
		const double after = static_cast<double>(NowUs() - from) / 1e6;
		uint32_t     least = 100;
		bool         stays = true;
		for (int i = 0; i < 100; i++) {
			Pause(SECOND / 10);
			const auto h = host.Status();
			least        = std::min(least, h.quality);
			stays        = stays && h.half_colour == HalfColour::No;
		}
		std::printf("%zu threads keep the host's %zu processors busy: full colour after %.1f s, %u %% of the bytes in the worst second\n", busy.size(), hosts.size(), after, least);
		CHECK(stays && least >= 85);
		// The player turns it off and on: each time it comes back at once, and is not kept from it by what was found before.
		for (int i = 0; i < 3; i++) {
			app.Wish({});
			CHECK(Until(2 * SECOND, [&] { return host.Status().half_colour == HalfColour::Wanted; }));
			app.Wish({.full_colour = true});
			CHECK(Until(8 * SECOND, [&] { return host.Status().half_colour == HalfColour::No; }));
		}
	}
	over = true;
	for (auto& one: busy) {
		one.join();
	}
	CHECK(OnlyOn(all));
}

// What the player sets while the title runs: the same connection, and the next picture has it.
void Wishes() {
	HostOffer offer = Offer(1920, 1080);
	offer.title_hdr = true;
	Rig           rig(offer);
	const SdrLook look {120, ToneMapping::Highlights};
	rig.app.Connect(rig.relay.Door(), Secret(), {.look = look});
	CHECK(Connected(rig.app) && Until(SECOND, [&] { return rig.host.Status().connection != 0; }));
	const uint32_t connection = rig.host.Status().connection;
	const auto     next       = [&] { // what the emulator is asked for
		PictureWanted wanted;
		CHECK(Until(SECOND, [&] { return (wanted = rig.host.NextPicture(NowUs())).connection != 0; }));
		return wanted;
	};
	CHECK(next().look == look && rig.host.Status().app.look == look && rig.app.Status().agreed.title_hdr == true && rig.app.Status().agreed.colour == Colour::Sdr709);
	const SdrLook other {260, ToneMapping::Contrast};
	rig.app.Wish({.look = other});
	CHECK(Until(SECOND, [&] { return next().look == other; }) && rig.host.Status().app.look == other);
	CHECK(next().bytes == 1920 * 1080 / 8);
	rig.app.Wish({.ceiling_kbit = 50000, .look = other});
	CHECK(Until(SECOND, [&] { return next().bytes == 86805; }) && rig.app.Status().agreed.picture_bytes == 86805);
	offer.title_hdr = false;
	rig.host.Offer(offer);
	CHECK(Until(SECOND, [&] { return rig.app.Status().agreed.title_hdr == false; }));
	// How bright the app's screen goes, with HDR alone; and what the title was told.
	const auto light = LightOfNits(1015, 460, 0.0005f), another = LightOfNits(400, 400, 0.05f);
	CHECK(!rig.host.Status().app.light && !rig.app.Status().agreed.title_light);
	rig.app.Wish({.hdr = true, .ceiling_kbit = 50000, .look = other, .light = light});
	CHECK(Until(SECOND, [&] { return rig.host.Status().app.light == light; }) && rig.host.Status().app.hdr);
	rig.app.Wish({.hdr = true, .ceiling_kbit = 50000, .look = other, .light = another});
	CHECK(Until(SECOND, [&] { return rig.host.Status().app.light == another; }));
	offer.title_light = another;
	rig.host.Offer(offer);
	CHECK(Until(SECOND, [&] { return rig.app.Status().agreed.title_light == another; }));
	rig.app.Wish({.ceiling_kbit = 50000, .look = other, .light = another});
	CHECK(Until(SECOND, [&] { return !rig.host.Status().app.hdr; }) && !rig.host.Status().app.light);
	// All that is sent for the pictures stays under it, with heads and seals and what goes out twice.
	{
		Title   title(rig.host);
		Watcher watcher(rig.app.Player());
		uint32_t most = 0;
		Pause(SECOND * 3 / 2);
		for (int i = 0; i < 20; i++) {
			most = std::max(most, rig.host.Status().kbit);
			Pause(SECOND / 10);
		}
		std::printf("a ceiling of 50 Mbit/s: %.1f at most\n", most / 1000.0);
		CHECK(most > 40000 && most <= 50000 && watcher.pictures > 150);
		// A title that makes half as many has twice as much for each, in the same second's worth. Then it is quick again at once.
		title.rate = 30;
		CHECK(Until(3 * SECOND, [&] { return rig.app.Status().agreed.picture_bytes > 86805 * 2; }) && rig.app.Status().agreed.rate == 60000);
		Pause(SECOND * 3 / 2);
		CHECK(title.bytes > 86805 * 19 / 10 && rig.host.Status().quality >= 95 && rig.host.Status().kbit > 40000 && rig.host.Status().kbit <= 50000);
		const uint64_t crowded = rig.host.Status().in_all.crowded;
		title.rate             = 60;
		most                   = 0;
		for (int i = 0; i < 30; i++) {
			most = std::max(most, rig.host.Status().kbit);
			CHECK(rig.app.Status().figures.quality == Quality::Good);
			Pause(SECOND / 10);
		}
		std::printf("and when 30 pictures a second became 60: %.1f at most\n", most / 1000.0);
		CHECK(rig.host.Status().in_all.crowded <= crowded + 5); // none of them holds up the next ones
		CHECK(most <= 50000 && title.bytes < 86805 * 21 / 20 && rig.app.Status().agreed.picture_bytes == 86805);
		rig.app.Wish({.look = other}); // none again
		CHECK(Until(3 * SECOND, [&] { return rig.host.Status().kbit > 100000; }));
	}
	CHECK(rig.host.Status().connection == connection && rig.app.Status().link == LinkStep::Connected);
}

// Which player the one at the app wants to be.
void WhichPlayer() {
	struct Emulator {
		HostSession           host;
		Relay                 relay;
		std::atomic<uint32_t> told {0};
	} emulator;
	Error error;
	CHECK(emulator.relay.Listen(error));
	HostSettings settings = Behind(emulator.relay);
	settings.players      = {.last = 2, .watch = true};
	settings.tell         = [](void* self, HostNews what) { static_cast<Emulator*>(self)->told += what == HostNews::App ? 1 : 0; };
	settings.tell_context = &emulator;
	CHECK(emulator.host.Begin(settings, Offer(), error));
	emulator.relay.Begin(emulator.host.Door(0));
	const auto is = [&](uint8_t player) { return Until(SECOND, [&] { return emulator.host.Status().connection != 0 && emulator.host.Status().app.player == player; }); };
	AppSession app("App");
	app.Connect(emulator.relay.Door(), Secret(), {.player = 2});
	CHECK(Connected(app) && is(2));
	// Chosen anew while it is seen: the same connection, and the emulator hears of it once.
	const uint32_t before = emulator.told;
	app.Wish({});
	CHECK(is(1) && Until(SECOND, [&] { return emulator.told == before + 1; }) && emulator.host.Status().connection == 1);
	app.Wish({.player = 2});
	CHECK(is(2));
	// Or none: he only watches.
	app.Wish({.player = 0});
	CHECK(is(0));
	emulator.relay.Vanish();
	CHECK(Until(10 * SECOND, [&] { return emulator.host.Status().connection == 2; }) && is(0) && Connected(app, 10 * SECOND));
	app.Wish({.player = 2});
	CHECK(is(2));
	// It comes back by itself as what it was.
	emulator.relay.Vanish();
	CHECK(Until(10 * SECOND, [&] { return emulator.host.Status().connection == 3; }) && is(2) && Connected(app, 10 * SECOND));
	app.Disconnect();
	CHECK(Until(3 * SECOND, [&] { return emulator.host.Status().connection == 0; }) && emulator.host.Status().app.player == 1);

	// The same one chosen again is a new choice, and the emulator hears of it. Said again without one it is none.
	app.Connect(emulator.relay.Door(), Secret(), {.player = 0, .choice = 1});
	CHECK(Connected(app) && is(0) && emulator.host.Status().app.choice == 1);
	const uint32_t chosen = emulator.told;
	app.Wish({.player = 0, .choice = 2});
	CHECK(Until(SECOND, [&] { return emulator.told == chosen + 1; }) && is(0) && emulator.host.Status().app.choice == 2);

	// Which player the app has become, the emulator says: at first nobody knows.
	CHECK(!app.Status().player);
	for (const uint8_t player: {uint8_t {0}, uint8_t {2}, uint8_t {1}, uint8_t {0}, uint8_t {2}}) {
		emulator.host.AppIs(player);
		CHECK(Until(SECOND, [&] { return app.Status().player == player; }));
	}
	// It stays while a lost connection is looked for. The next one is told anew, also when it is the same as before.
	const uint32_t seen = emulator.host.Status().connection;
	emulator.relay.Vanish();
	CHECK(Until(5 * SECOND, [&] {
		CHECK(app.Status().player == uint8_t {2});
		return app.Status().link == LinkStep::Connecting;
	}));
	CHECK(Connected(app, 10 * SECOND) && app.Status().player == uint8_t {2});
	CHECK(Until(SECOND, [&] { return emulator.host.Status().connection > seen; })); // (the app knows of it before the host does, and what the host is told until then is of the one before)
	emulator.host.AppIs(0);
	CHECK(Until(SECOND, [&] { return app.Status().player == uint8_t {0}; }));
	app.Disconnect();
	CHECK(Until(3 * SECOND, [&] { return emulator.host.Status().connection == 0; }) && !app.Status().player);
	// What was said of one app is not said to the next.
	emulator.host.AppIs(2);
	app.Connect(emulator.relay.Door(), Secret(), {});
	CHECK(Connected(app) && is(1));
	Pause(200000);
	CHECK(!app.Status().player);
	app.Disconnect();

	// An older host gives the places by itself: nobody is sent there as player 2 who would be another one, or none. As player 1 all is as before.
	Rig rig;
	rig.app.Connect(rig.relay.Door(), Secret(), {.player = 2});
	CHECK(Until(5 * SECOND, [&] { return rig.app.Status().problem == Problem::NotStarted; }) && std::strcmp(rig.app.Status().note.data(), "No player 2") == 0 && rig.host.Status().connection == 0);
	rig.app.Connect(rig.relay.Door(), Secret(), {.player = 0});
	CHECK(Until(5 * SECOND, [&] { return std::strcmp(rig.app.Status().note.data(), "No watching") == 0; }) && rig.app.Status().problem == Problem::NotStarted && rig.host.Status().connection == 0);
	rig.Connect();
	CHECK(Connected(rig.app));
	rig.app.Wish({.player = 2});
	CHECK(Until(5 * SECOND, [&] { return std::strcmp(rig.app.Status().note.data(), "No player 2") == 0; }) && Until(3 * SECOND, [&] { return rig.host.Status().connection == 0; }));
	{ // One that knows player 2 and no watching would take 0 for "Play".
		HostSession between;
		HostSettings two = At(Family::V4);
		two.players      = {.last = 2};
		CHECK(between.Begin(two, Offer(), error));
		AppSession looks("App");
		looks.Connect(between.Door(0), Secret(), {.player = 0});
		CHECK(Until(5 * SECOND, [&] { return std::strcmp(looks.Status().note.data(), "No watching") == 0; }) && between.Status().connection == 0);
		// Nor later, while it is connected: it ends with the same words, and the host has not heard of it.
		looks.Connect(between.Door(0), Secret(), {.player = 2});
		CHECK(Connected(looks) && Until(SECOND, [&] { return between.Status().app.player == 2; }));
		looks.Wish({.player = 0});
		CHECK(Until(5 * SECOND, [&] {
			CHECK(between.Status().connection == 0 || between.Status().app.player == 2);
			return std::strcmp(looks.Status().note.data(), "No watching") == 0;
		}) && looks.Status().problem == Problem::NotStarted && Until(3 * SECOND, [&] { return between.Status().connection == 0; }));
	}
}

// A menu of the app's own system lies over the title: the emulator hears of it, but only from an app that is a player, and only as long as that one is there.
void WhatLiesOverIt() {
	struct Emulator {
		HostSession           host;
		Relay                 relay;
		std::atomic<uint32_t> changes {0};
	} emulator;
	auto& host  = emulator.host;
	auto& relay = emulator.relay;
	Error error;
	CHECK(relay.Listen(error));
	HostSettings settings = Behind(relay);
	settings.players      = {.last = 2, .watch = true};
	settings.tell         = [](void* self, HostNews what) { static_cast<Emulator*>(self)->changes += what == HostNews::Covered ? 1 : 0; };
	settings.tell_context = &emulator;
	CHECK(host.Begin(settings, Offer(), error));
	relay.Begin(host.Door(0));
	const auto covered = [&](bool is) { return Until(SECOND, [&] { return host.Status().covered == is; }); };
	const auto stays   = [&](bool is) { // a while
		return !Until(SECOND / 5, [&] { return host.Status().covered != is; });
	};
	const auto here = [&](AppSession& app, uint32_t after) { return Connected(app, 10 * SECOND) && Until(SECOND, [&] { return host.Status().connection > after; }); };

	// It opens and closes. Said again without a change it is no news.
	AppSession app("App");
	app.Connect(relay.Door(), Secret(), {});
	CHECK(here(app, 0) && stays(false) && emulator.changes == 0);
	app.Covered(true);
	CHECK(covered(true) && Until(SECOND, [&] { return emulator.changes == 1; }));
	app.Covered(true);
	CHECK(stays(true) && emulator.changes == 1);
	app.Covered(false);
	CHECK(covered(false) && Until(SECOND, [&] { return emulator.changes == 2; }) && stays(false));

	// The app is lost while it is open: nothing lies there any more. When it comes back it says so anew.
	app.Covered(true);
	CHECK(covered(true));
	uint32_t seen = host.Status().connection;
	relay.Vanish();
	CHECK(Until(10 * SECOND, [&] {
		const auto now = host.Status();
		CHECK(!now.covered || now.connection != 0);
		return now.connection != seen;
	}));
	CHECK(here(app, seen) && covered(true));
	// And the same when it leaves; the next app has none.
	app.Disconnect();
	CHECK(Until(3 * SECOND, [&] { return host.Status().connection == 0; }) && !host.Status().covered);
	{
		AppSession next("Next");
		seen = emulator.changes;
		next.Connect(relay.Door(), Secret(), {});
		CHECK(here(next, 0) && stays(false) && emulator.changes == seen);
		next.Disconnect();
		CHECK(Until(3 * SECOND, [&] { return host.Status().connection == 0; }));
	}

	// One that only watches never says it. As player 2 it counts like player 1, and no longer when it is none any more, whether its own player has chosen that or the emulator has made it so.
	app.Connect(relay.Door(), Secret(), {.player = 0});
	CHECK(here(app, 0) && stays(false));
	app.Wish({.player = 2});
	CHECK(covered(true));
	app.Wish({.player = 0});
	CHECK(covered(false) && stays(false));
	app.Wish({.player = 1});
	CHECK(covered(true));
	for (const uint8_t player: {uint8_t {0}, uint8_t {2}, uint8_t {0}, uint8_t {1}}) {
		host.AppIs(player);
		CHECK(covered(player != 0) && stays(player != 0));
	}
	app.Disconnect();
	CHECK(Until(3 * SECOND, [&] { return host.Status().connection == 0; }));

	// Nor does the host believe one that watches, whatever it says. What nobody knows is skipped by its size, as a host without this message does with it.
	for (const uint8_t player: {uint8_t {0}, uint8_t {1}}) {
		Line           line;
		TcpSocket      connection;
		const AppCan   can {.instance = {uint8_t {7}, player}, .rate = 60000, .pieces = 4096, .pyrowave = true, .sdr = true, .player = player};
		const uint64_t until = NowUs() + 5 * SECOND;
		const auto     say = [&](auto write) {
			std::array<uint8_t, MAX_CONTROL> out;
			return line.Say(std::span<const uint8_t>(out).first(write(std::span<uint8_t>(out))));
		};
		CHECK(connection.Connect(host.Door(0), until, error) && line.Begin(std::move(connection), Secret(), until, error));
		line.Begin();
		CHECK(say([&](std::span<uint8_t> out) { return WriteAppGreeting(can, out); }));
		uint16_t port = 0;
		CHECK(Until(2 * SECOND, [&] {
			std::span<const uint8_t> message;
			Agreement                agreed;
			if (line.Hear(NowUs() + 1000, message) == Line::Got::Message && ReadAgreement(message, agreed)) {
				CHECK(say([&](std::span<uint8_t> out) { return WriteWay(host.Door(0), 9, agreed.session, out); }));
				port = 9;
			}
			return port != 0 && host.Status().connection != 0;
		}));
		CHECK(say([](std::span<uint8_t> out) { return WriteControl(ControlKind {47}, out, [](ByteWriter& w) { w.U32(1); }); }));
		CHECK(say([](std::span<uint8_t> out) { return WriteCovered(true, out); }));
		CHECK(player == 0 ? stays(false) : covered(true));
		CHECK(host.Status().connection != 0);
		line.Finish({.reason = CloseReason::Left});
		CHECK(Until(3 * SECOND, [&] { return host.Status().connection == 0; }) && !host.Status().covered);
	}

	// The app keeps it to itself while it is no player: what comes at a host that is nothing but its line.
	const auto       secret  = Secret();
	const uint64_t   until   = NowUs() + 10 * SECOND;
	const auto       players = HostPlayers {.last = 2, .watch = true};
	Door             door;
	FirstMessages    answered;
	Line             line;
	MediaEnd         media;
	Address          from;
	AppCan           can;
	std::vector<bool> heard;
	const auto say = [&](auto write) {
		std::array<uint8_t, MAX_CONTROL> out;
		return line.Say(std::span<const uint8_t>(out).first(write(std::span<uint8_t>(out))));
	};
	const auto hears = [&](const std::vector<bool>& what, uint64_t most) { // nothing else, and nothing after it
		return Until(most, [&] {
			std::span<const uint8_t> message;
			if (bool is = false; line.Hear(NowUs() + 1000, message) == Line::Got::Message && ReadCovered(message, is)) {
				heard.push_back(is);
			}
			return !what.empty() && heard == what;
		}) || heard == what;
	};
	CHECK(door.Open(Address::Loopback(Family::V4, 0), {.secret = &secret}, answered, error) && media.Open(Address::Loopback(Family::V4, 0), 0, error));
	AppSession watcher("App");
	watcher.Covered(true);
	watcher.Connect(door.Local(), secret, {.player = 0});
	CHECK(door.Next(until, line.Way(), from, error) == Door::Got::App);
	line.Begin();
	const uint32_t session = line.TakeKeys().Session();
	CHECK(Until(3 * SECOND, [&] {
		std::span<const uint8_t> message;
		return line.Hear(NowUs() + 1000, message) == Line::Got::Message && ReadAppGreeting(message, players, can);
	}) && can.player == 0);
	Agreement agreed;
	CHECK(Settle(Offer(), can, session, agreed));
	CHECK(say([&](std::span<uint8_t> out) { return WriteHostGreeting(std::string_view("Host"), players, out); }) && say([&](std::span<uint8_t> out) { return WriteAgreement(agreed, out); }) &&
	      say([&](std::span<uint8_t> out) { return WriteWay(door.Local(), media.Port(), session, out); }));
	CHECK(Connected(watcher) && hears({}, SECOND / 2));
	CHECK(say([](std::span<uint8_t> out) { return WritePlace(2, out); }) && hears({true}, SECOND)); // a controller there has joined
	CHECK(say([](std::span<uint8_t> out) { return WritePlace(0, out); }) && hears({true, false}, SECOND) && !hears({true, false, true}, SECOND / 5));
}

// The frame rate that the player sets: the emulator is told, and the pictures follow, in the same connection.
void FrameRates() {
	HostOffer offer = Offer();
	offer.rate      = 120000;
	HostSession           host;
	AppSession            app("App");
	std::atomic<uint32_t> told {0};
	HostSettings          settings = At(Family::V4);
	Error                 error;
	settings.tell         = [](void* count, HostNews what) { *static_cast<std::atomic<uint32_t>*>(count) += what == HostNews::App ? 1 : 0; };
	settings.tell_context = &told;
	CHECK(host.Begin(settings, offer, error) && host.Status().app.rate == 0); // nobody is there
	app.Connect(host.Door(0), Secret(), {.rate = 144000});
	CHECK(Connected(app) && Until(SECOND, [&] { return host.Status().connection != 0; }));
	CHECK(host.Status().app.rate == 144000 && host.Status().agreed.rate == 120000);
	const uint32_t connection = host.Status().connection;
	{
		Title   title(host, 120);
		Watcher watcher(app.Player(), 120);
		CHECK(Until(3 * SECOND, [&] { return watcher.pictures > 20; }));
		for (const uint32_t rate: {40000u, 90000u, 30000u, 59940u, 280000u}) {
			const uint32_t before = told;
			const uint64_t begin  = NowUs();
			app.Wish({.rate = rate});
			CHECK(Until(SECOND, [&] { return told != before && host.Status().app.rate == rate && app.Status().agreed.rate == std::min(rate, offer.rate); }));
			const uint64_t took = NowUs() - begin;
			Pause(200000);
			const uint32_t begun = title.begun, shown = watcher.pictures;
			const uint64_t from  = NowUs();
			Pause(2 * SECOND);
			const double seconds = static_cast<double>(NowUs() - from) / 1e6, wanted = std::min(rate, offer.rate) / 1000.0;
			const double sent = (title.begun - begun) / seconds, seen = (watcher.pictures - shown) / seconds;
			std::printf("  %.2f wanted: said after %.1f ms, %.1f sent a second, %.1f shown\n", rate / 1000.0, static_cast<double>(took) / 1000, sent, seen);
			CHECK(sent < wanted * 1.05 && sent > wanted * 0.9 && seen > wanted * 0.8);
			CHECK(told == before + 1);
		}
	}
	// The title goes at what is wanted, as when the emulator keeps it to that: what the app wants stays the same, whatever is agreed.
	app.Wish({.rate = 90000});
	CHECK(Until(SECOND, [&] { return host.Status().app.rate == 90000; }));
	offer.rate = 30000;
	host.Offer(offer);
	CHECK(Until(SECOND, [&] { return app.Status().agreed.rate == 30000; }) && host.Status().app.rate == 90000);
	CHECK(host.Status().connection == connection && app.Status().link == LinkStep::Connected);
	app.Disconnect();
	CHECK(Until(3 * SECOND, [&] { return host.Status().connection == 0; }) && host.Status().app.rate == 0);

	// An app that says no rate, at first or in a later greeting.
	for (const uint32_t rate: {0u, 40000u}) {
		offer.rate = 120000;
		host.Offer(offer);
		TcpSocket                        way;
		Line                             line;
		std::array<uint8_t, MAX_CONTROL> out;
		std::span<const uint8_t>         message;
		Agreement                        agreed;
		uint16_t                         port = 0;
		AppCan                           can {.rate = rate, .pieces = 2000, .pyrowave = true, .sdr = true};
		CHECK(Until(3 * SECOND, [&] { return way.Connect(host.Door(0), NowUs() + SECOND, error); }) && line.Begin(std::move(way), Secret(), NowUs() + SECOND, error));
		CHECK(line.Say(std::span<const uint8_t>(out).first(WriteAppGreeting(can, out))));
		CHECK(Until(2 * SECOND, [&] {
			if (line.Hear(NowUs() + 1000, message) != Line::Got::Message) {
				return false;
			}
			if (Agreement one; ReadAgreement(message, one)) {
				agreed = one;
			}
			return ReadWay(message, agreed.session, port);
		}));
		CHECK(agreed.rate == (rate != 0 ? rate : 60000));
		CHECK(line.Say(std::span<const uint8_t>(out).first(WriteWay(Address::Loopback(Family::V4, 0), 9, agreed.session, out))));
		CHECK(Until(SECOND, [&] { return host.Status().connection != 0; }) && host.Status().app.rate == rate);
		can.rate         = 0;
		can.ceiling_kbit = 50000;
		CHECK(line.Say(std::span<const uint8_t>(out).first(WriteAppGreeting(can, out))));
		CHECK(Until(SECOND, [&] { return host.Status().app.ceiling_kbit == 50000; }) && host.Status().app.rate == rate);
		line.Finish(Closing(CloseReason::Left));
		CHECK(Until(3 * SECOND, [&] { return host.Status().connection == 0; }));
	}
}

// More than 8 bits a colour: only an app that has said that it can hears of them, and it may say so later.
void FineColours() {
	HostOffer offer   = Offer();
	offer.eyes_width  = 1600;
	offer.eyes_height = 800;
	Rig rig(offer);
	rig.app.Connect(rig.relay.Door(), Secret(), {.two_eyes = true});
	CHECK(Connected(rig.app) && Until(SECOND, [&] { return rig.host.Status().connection != 0; }));
	MadeUpPictures pictures;
	const auto     came = [&](bool fine) { // so many bits has the next picture there, which the host has made with 10
		uint32_t   bits = 0;
		const bool is   = Until(5 * SECOND, [&] {
            const auto wanted = rig.host.NextPicture(NowUs());
            if (wanted.connection != 0) {
                const auto coded    = pictures.Next(wanted);
                pictures.facts.bits = 10;
                CHECK(rig.host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded) == PictureSent::Yes);
            }
            const auto* p = rig.app.Player().TakePicture(NowUs(), NowUs());
            bits          = p != nullptr ? p->facts.bits : bits;
            return bits != 0 && wanted.connection != 0 && wanted.fine == fine && (bits == 10) == fine;
        });
		CHECK(is && rig.host.Status().app.fine == fine);
		return bits;
	};
	const uint32_t connection = rig.host.Status().connection;
	CHECK(came(false) == USUAL_BITS);
	rig.app.Wish({.two_eyes = true, .fine = true});
	CHECK(came(true) == 10);
	rig.app.Wish({.two_eyes = true});
	CHECK(came(false) == USUAL_BITS && rig.host.Status().connection == connection);
}

// What the TV shows is the host's setting, and both can change it. The room is told as it is. An app without a headset has neither.
void TvAndRoom() {
	struct Emulator { // as one that keeps the setting
		HostSession          host;
		std::mutex           mutex;
		TvShows              tv     = TvShows::OneEye;
		uint32_t             chosen = 0;
		bool                 takes  = true;
		void Is(TvShows shows) {
			const std::lock_guard lock(mutex);
			tv = shows;
			host.TvIs(shows);
		}
		TvShows Now() {
			const std::lock_guard lock(mutex);
			return tv;
		}
	};
	for (const bool headset: {false, true}) {
		Relay        relay;
		Emulator     emulator;
		AppSession   app {"App"};
		Error        error;
		auto&        host     = emulator.host;
		HostSettings settings = Behind(relay);
		settings.tell_context = &emulator;
		settings.tell         = [](void* context, HostNews what) {
            auto& e = *static_cast<Emulator*>(context);
            if (const auto wish = what == HostNews::App ? e.host.TakeTvWish() : std::nullopt) {
                const std::lock_guard lock(e.mutex);
                e.chosen++;
                e.tv = e.takes ? *wish : e.tv;
                e.host.TvIs(e.tv);
            }
		};
		CHECK(relay.Listen(error) && host.Begin(settings, Offer(), error));
		relay.Begin(host.Door(0));
		if (headset) {
			app.HasHeadset(false);
		}
		const auto there = [&](TvShows tv) { return Until(SECOND, [&] { return app.Status().tv == tv; }); };
		const auto room  = [&](RoomSize is) { return Until(SECOND, [&] { return host.Status().app.room == (headset ? is : RoomSize {}); }); };
		const auto come  = [&] { return Connected(app) && Until(SECOND, [&] { return host.Status().connection != 0; }); };
		app.Connect(relay.Door(), Secret(), {.tv = TvShows::Black, .room = {3000, 2500}}); // (what it knew of another host is no choice)
		CHECK(come() && room({3000, 2500}));
		const uint32_t connection = host.Status().connection;
		Pause(50000);
		CHECK(app.Status().tv == TvShows::NotSaid && emulator.chosen == 0);
		emulator.Is(TvShows::OneEye);
		if (!headset) {
			app.Wish({.tv = TvShows::Black, .room = {1000, 1000}});
			Pause(200000);
			CHECK(app.Status().tv == TvShows::NotSaid && emulator.chosen == 0 && room({}));
			continue;
		}
		CHECK(there(TvShows::OneEye));
		app.Wish({.tv = TvShows::Black, .room = {3000, 2500}}); // the player at the app
		CHECK(Until(SECOND, [&] { return emulator.Now() == TvShows::Black; }) && emulator.chosen == 1);
		emulator.Is(TvShows::BothEyes); // somebody at the host
		CHECK(there(TvShows::BothEyes));
		app.Wish({.room = {2000, 1500}}); // another room: no choice
		CHECK(room({2000, 1500}) && emulator.Now() == TvShows::BothEyes && emulator.chosen == 1);
		app.Wish({.tv = TvShows::Black, .room = {2000, 1500}}); // the same as before, and a choice again. Another wish before it is told does not take it away
		app.Wish({.room = {2000, 1501}});
		CHECK(Until(SECOND, [&] { return emulator.Now() == TvShows::Black; }) && emulator.chosen == 2 && there(TvShows::Black) && room({2000, 1501}));
		emulator.Is(TvShows::OneEye);
		CHECK(there(TvShows::OneEye));
		// Each choice has an answer, also when it is what was told last: the app may show something else by then.
		const uint32_t told = app.Status().tv_said;
		app.Wish({.tv = TvShows::OneEye, .room = {2000, 1501}});
		CHECK(Until(SECOND, [&] { return app.Status().tv_said == told + 1; }) && emulator.chosen == 3 && app.Status().tv == TvShows::OneEye);
		// Both at the same moment, again and again: in the end both have the same, and then nothing more is said.
		for (int i = 0; i < 40; i++) {
			app.Wish({.tv = i % 2 == 0 ? TvShows::Black : TvShows::BothEyes, .room = {2000, 1501}});
			Pause(static_cast<uint64_t>(i) * 53 % 1700);
			emulator.Is(i % 3 == 0 ? TvShows::OneEye : TvShows::Black);
			Pause(static_cast<uint64_t>(i) * 31 % 2300);
		}
		Pause(200000);
		const uint32_t rests = app.Status().tv_said;
		CHECK(app.Status().tv == emulator.Now());
		app.Wish({.room = {2000, 1502}});
		CHECK(room({2000, 1502}) && app.Status().tv == emulator.Now() && app.Status().tv_said == rests);
		emulator.Is(TvShows::OneEye);
		CHECK(there(TvShows::OneEye));
		{
			const std::lock_guard lock(emulator.mutex);
			emulator.takes  = false;
			emulator.chosen = 0;
		}
		const uint32_t before = app.Status().tv_said;
		app.Wish({.tv = TvShows::BothEyes}); // the room is not known any more, and the host keeps what it has
		CHECK(room({}) && Until(SECOND, [&] { return emulator.chosen == 1 && app.Status().tv_said == before + 1; }) && there(TvShows::OneEye) && emulator.Now() == TvShows::OneEye && host.Status().connection == connection);
		app.Disconnect();
		CHECK(app.Status().tv == TvShows::NotSaid && Until(SECOND, [&] { return host.Status().connection == 0; }));
		// It comes again with what it knew: no choice either.
		emulator.takes = true;
		app.Connect(relay.Door(), Secret(), {.tv = TvShows::Black});
		CHECK(come());
		emulator.Is(TvShows::OneEye);
		CHECK(there(TvShows::OneEye) && emulator.chosen == 1);
	}
}

// When a picture is due goes to an app that has said that it can use it, and to no other: not to one of version 0.1. What the title does not know is not said.
void DueTimes() {
	Rig rig(Offer());
	rig.app.Connect(rig.relay.Door(), Secret(), {});
	CHECK(Connected(rig.app) && Until(SECOND, [&] { return rig.host.Status().connection != 0; }));
	MadeUpPictures pictures;
	const auto     came = [&](bool wants, std::optional<uint32_t> due) { // the next picture there, made once the host knows of the wish, is as it has to be
		uint64_t from = 0;
		return Until(5 * SECOND, [&] {
			const auto wanted = rig.host.NextPicture(NowUs());
			if (wanted.connection != 0 && wanted.due_times == wants) {
				const auto coded      = pictures.Next(wanted);
				pictures.facts.due_us = due;
				from                  = from == 0 ? pictures.facts.frame : from;
				CHECK(rig.host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded) == PictureSent::Yes);
			}
			const auto* p = rig.app.Player().TakePicture(NowUs(), NowUs());
			if (p == nullptr || from == 0 || p->facts.frame < from) {
				return false;
			}
			CHECK(p->facts.due_us == (wants ? due : std::nullopt));
			return true;
		});
	};
	const uint32_t connection = rig.host.Status().connection;
	CHECK(came(false, 12345) && !rig.host.Status().app.due_times);
	rig.app.Wish({.due_times = true});
	CHECK(came(true, 12345) && rig.host.Status().app.due_times && came(true, std::nullopt) && came(true, 0));
	rig.app.Wish({});
	CHECK(came(false, 12345) && rig.host.Status().connection == connection);
}

// Both eyes with the tables that spread them out, and a way that is narrower than a home network's.
void Eyes() {
	HostOffer offer    = Offer();
	offer.eyes_width   = 1600;
	offer.eyes_height  = 800;
	PlayerCan can {.two_eyes = true};
	for (const size_t narrow: {MAX_DATAGRAM, size_t {1300}}) {
		Rig rig(offer);
		rig.relay.narrow = narrow;
		rig.app.Connect(rig.relay.Door(), Secret(), can);
		CHECK(Connected(rig.app) && rig.app.Status().agreed.eyes && rig.app.Status().agreed.width == 1600);
		MadeUpPictures        pictures;
		std::vector<uint16_t> tables((1000 + 900) * 2);
		uint32_t              sent = 0, came = 0, holes = 0, most_packet = 0;
		bool                  right = true;
		for (size_t i = 0; i < tables.size(); i++) {
			tables[i] = static_cast<uint16_t>(i * 17);
		}
		for (int i = 0; i < 120; i++) {
			const auto wanted = rig.host.NextPicture(NowUs());
			if (wanted.connection != 0) {
				const bool with_tables = i % 2 == 0;
				const auto coded       = pictures.Next(wanted);
				if (with_tables) {
					pictures.facts.columns = 1000;
					pictures.facts.rows    = 900;
				}
				const auto with        = std::span<const uint16_t>(tables).first(with_tables ? tables.size() : 0);
				const auto how         = rig.host.SendPicture(NowUs(), wanted, pictures.facts, with, coded);
				sent += how == PictureSent::Yes ? 1 : 0;
				right       = right && how == PictureSent::Yes;
				most_packet = std::max(most_packet, wanted.most_packet);
				auto broken = pictures.facts;
				broken.rows++;
				right = right && rig.host.SendPicture(NowUs(), wanted, broken, {}, coded) == PictureSent::Wrong;
			}
			Pause(16667);
			if (const auto* p = rig.app.Player().TakePicture(NowUs(), NowUs()); p != nullptr) {
				came++;
				holes += p->missing != 0 ? 1 : 0;
				right = right && MadeUpPictures::IsRight(p->facts.frame, p->packets) && p->facts.eye_width == 800 && p->tables.size() == p->facts.Tables() * 2;
				for (size_t k = 0; k < p->facts.Tables(); k++) {
					right = right && TablePlace(p->tables, k) == tables[k];
				}
			}
		}
		std::printf("two eyes, datagrams of %zu: %u sent, %u came, %u with holes, packets of %u at most\n", narrow, sent, came, holes, most_packet);
		CHECK(right);
		CHECK(came > sent * 8 / 10 && sent > 50 && holes < 5 && most_packet <= narrow - 60 && most_packet > narrow - 80);
	}
}

// An app that has room for few packets only, and a title that would like to send more.
void LittleRoom() {
	HostOffer offer     = Offer();
	offer.picture_bytes = 400000;
	Rig            rig(offer);
	MadeUpPictures pictures;
	Watcher        watcher(rig.app.Player());
	size_t         most = 0;
	uint32_t       sent = 0, too_large = 0;
	rig.app.Connect(rig.relay.Door(), Secret(), {.most_packets = 100});
	CHECK(Connected(rig.app) && rig.app.Status().agreed.picture_pieces == 100);
	for (int i = 0; i < 120; i++) {
		if (const auto wanted = rig.host.NextPicture(NowUs()); wanted.connection != 0) {
			auto coded = pictures.Next(wanted);
			std::vector<PacketPlace> halves; // from the middle on the coder fills them half as well
			for (const auto& p: coded.packets) {
				halves.push_back({p.offset, (p.size + 1) / 2});
				if (p.size > 1) {
					halves.push_back({p.offset + (p.size + 1) / 2, p.size / 2});
				}
			}
			if (i > 60) {
				coded.packets = halves;
			}
			const auto how = rig.host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded);
			CHECK(how == PictureSent::Yes || how == PictureSent::NoRoom);
			sent += how == PictureSent::Yes ? 1 : 0;
			too_large += how == PictureSent::NoRoom ? 1 : 0;
			most = std::max(most, how == PictureSent::Yes ? coded.packets.size() : 0);
		}
		Pause(16667);
	}
	std::printf("room for 100 packets: %u pictures sent, %zu packets at most, %u were too large, %u came\n", sent, most, too_large, watcher.pictures.load());
	CHECK(sent > 100 && most <= 100 && most > 70 && too_large < 10 && watcher.pictures * 10 > sent * 8);
}

// ---- Ends that vanish

void Vanishing() {
	Rig        rig;
	Title      title(rig.host);
	Watcher    watcher(rig.app.Player());
	MadeUpMenu menu;
	rig.Connect();
	CHECK(Connected(rig.app));
	auto&          link  = rig.app.Pads();
	const uint32_t first = link.Connection();
	PadEffects     effects;
	HostPad        pad;
	link.Describe({.pad = 1, .maker = 9, .can = PAD_MICROPHONE});
	CHECK(Until(SECOND, [&] { return rig.host.Pads().Look(NowUs(), 1, pad); }));
	CHECK(rig.host.Pads().SetEffects(NowUs(), 1, {.low_motor = 9}) && Until(SECOND, [&] { return link.TakeEffects(1, effects); }));
	CHECK(rig.host.SetOverlay(menu.Whole(true)) == OverlayTaken::Yes && Until(SECOND, [&] { return !watcher.Menu().empty(); }));
	Pause(500000);

	// A short gap ends nothing.
	rig.relay.cut = true;
	Pause(1500000);
	rig.relay.cut = false;
	Pause(SECOND);
	CHECK(rig.app.Status().link == LinkStep::Connected && link.Connection() == first && rig.host.Status().connection == 1);

	// The network is gone for good, but a new connection works: the app comes back by itself, maybe before the host has noticed.
	const uint32_t shown = watcher.pictures;
	rig.relay.Vanish();
	CHECK(Until(10 * SECOND, [&] { return rig.app.Status().link == LinkStep::Connecting; }));
	CHECK(rig.app.Status().problem == Problem::None && rig.app.Status().picture && link.Connection() == 0);
	CHECK(Until(SECOND, [&] { return link.TakeEffects(1, effects); }) && effects == PadEffects {} && !link.TakeEffects(1, effects));
	CHECK(Until(SECOND, [&] { return watcher.Menu().empty(); }));
	CHECK(Connected(rig.app, 10 * SECOND) && link.Connection() != first && link.Connection() != 0);
	CHECK(Until(3 * SECOND, [&] { return watcher.pictures > shown + 30; }));
	CHECK(rig.host.Status().connection == 2 && rig.host.Status().sent_away == 0 && !rig.host.Pads().Look(NowUs(), 1, pad)); // the pads are described again
	link.Describe({.pad = 1, .maker = 10, .can = PAD_MICROPHONE});
	link.State(1, {.held = 1});
	CHECK(Until(SECOND, [&] { return rig.host.Pads().Look(NowUs(), 1, pad) && pad.state.held == 1; }) && pad.about.maker == 10 && !link.TakeEffects(1, effects));
	const std::vector<uint8_t> said(512, 3);
	std::vector<uint8_t>       room(MAX_PAD_SOUND_BYTES);
	PadSoundPiece              piece;
	rig.host.Pads().Listen(1, true);
	CHECK(Until(SECOND, [&] {
		link.Heard(1, PAD_MICROPHONE_FORMAT, said);
		return rig.host.Pads().TakeMicrophone(NowUs(), 1, piece, room);
	}));
	OverlayTaken taken = OverlayTaken::Later;
	CHECK(Until(SECOND, [&] { return (taken = rig.host.SetOverlay(menu.Bar(true))) != OverlayTaken::Later; }) && taken == OverlayTaken::Whole);

	// The player is quicker than both: the host still believes in the old connection, and does not say that somebody else is there.
	rig.relay.Vanish();
	rig.Connect();
	const uint64_t again = NowUs();
	CHECK(Until(3 * SECOND, [&] { return rig.app.Status().link == LinkStep::Connected; }));
	std::printf("back after %.2f s\n", static_cast<double>(NowUs() - again) / 1e6);
	CHECK(rig.host.Status().sent_away == 0 && Until(SECOND, [&] { return rig.host.Status().connection == 3; }));
	CHECK(Until(SECOND, [&] { return (taken = rig.host.SetOverlay(menu.Whole(true))) == OverlayTaken::Yes; }));

	// The host's program is killed while the menu is large and all calls go on, and later there is one again.
	std::vector<uint8_t> noise(size_t {1920} * 1080 * 4);
	std::minstd_rand     random;
	for (auto& b: noise) {
		b = static_cast<uint8_t>(random());
	}
	rig.host.SetOverlay({.rgba = noise.data(), .stride = 1920 * 4, .width = 1920, .height = 1080, .part_width = 1920, .part_height = 1080});
	rig.relay.cut = true;
	Longest        calls;
	uint64_t       freed = 0;
	const uint64_t cut   = NowUs();
	while (NowUs() < cut + 6 * SECOND) {
		calls([&] { return rig.host.SetOverlay({.rgba = noise.data(), .stride = 1920 * 4, .width = 1920, .height = 1080, .part_width = 1920, .part_height = 1}); });
		calls([&] { return rig.host.Pads().SetEffects(NowUs(), 1, {}); });
		calls([&] { return rig.host.Status().connection; });
		calls([&] { return link.Connection(); });
		freed = freed == 0 && rig.host.Status().connection == 0 ? NowUs() - cut : freed;
		Pause(1000);
	}
	std::printf("vanished: the host noticed after %.1f s; longest calls meanwhile: pictures %.2f ms, sound %.2f, others %.2f, app's %.2f\n",
	            static_cast<double>(freed) / 1e6, static_cast<double>(title.picture_calls.Us()) / 1000, static_cast<double>(title.sound_calls.Us()) / 1000,
	            static_cast<double>(calls.Us()) / 1000, static_cast<double>(watcher.calls.Us()) / 1000);
	CHECK(freed > 3 * SECOND && freed < 6 * SECOND && rig.app.Status().link == LinkStep::Connecting);
	CHECK(rig.host.Status().last == Close {}); // it was lost, and the host says nothing else
	const uint32_t before = watcher.pictures;
	rig.relay.cut         = false;
	CHECK(Connected(rig.app, 5 * SECOND) && Until(3 * SECOND, [&] { return watcher.pictures > before + 30; }));
	CHECK(watcher.wrong == 0);
	CHECK(watcher.still_wrong == 0);
	CHECK(watcher.sounds_wrong == 0);

	// The player leaves: the host hears it at once, and the last picture is still there.
	const uint64_t left = NowUs();
	rig.app.Disconnect();
	CHECK(NowUs() < left + 50000 && rig.app.Status().link == LinkStep::None && rig.app.Status().problem == Problem::None);
	CHECK(Until(SECOND, [&] { return rig.host.Status().connection == 0; }) && rig.host.Status().last.reason == CloseReason::Left);
	Pause(200000);
	CHECK(watcher.still_wrong == 0);
}

// It takes more than half a minute, so it runs beside the others.
void LostForGood() {
	Rig rig;
	rig.Connect();
	CHECK(Connected(rig.app));
	Pause(200000);
	rig.relay.cut         = true;
	const uint64_t before = NowUs();
	CHECK(Until(60 * SECOND, [&] { return rig.app.Status().link == LinkStep::None; }));
	std::printf("lost for good: given up after %.1f s\n", static_cast<double>(NowUs() - before) / 1e6);
	CHECK(rig.app.Status().problem == Problem::Lost && NowUs() > before + 30 * SECOND && NowUs() < before + 42 * SECOND && rig.app.LastError().Any());
}

void Firewall() {
	Rig rig;
	rig.relay.no_datagrams = true;
	rig.Connect();
	CHECK(Connected(rig.app));
	CHECK(Until(10 * SECOND, [&] { return rig.app.Status().link == LinkStep::None; }));
	CHECK(rig.app.Status().problem == Problem::NotStarted && std::strcmp(rig.app.Status().note.data(), "Firewall?") == 0 && !rig.app.Status().picture);
	CHECK(Until(SECOND, [&] { return rig.host.Status().connection == 0; }));
}

// ---- Who is let in

void Doors() {
	HostSession host;
	Error       error;
	AppSession  app("One"), second("Two");
	CHECK(!host.Begin({.secret = Secret()}, Offer(), error) && error.Any()); // no door
	HostSettings open = At(Family::V4);
	open.secret       = {};
	CHECK(!host.Begin(open, Offer(), error) && host.Door(0) == Address {}); // no secret, no host
	HostSettings both = At(Family::V4);
	both.doors[1]     = Address::Loopback(Family::V6, 0);
	CHECK(host.Begin(both, Offer(), error) && host.Door(0).port != 0 && host.Door(1).port != 0);
	HostSession  other;
	HostSettings taken = At(Family::V4);
	taken.doors[0]     = host.Door(0);
	CHECK(!other.Begin(taken, Offer(), error) && error.Any());

	app.Connect(host.Door(0), SessionSecret {}, {});
	CHECK(Until(SECOND, [&] { return app.Status().link == LinkStep::None; }) && app.Status().problem == Problem::OtherKey);
	app.Connect(host.Door(0), Secret(2), {});
	CHECK(Until(3 * SECOND, [&] { return app.Status().link == LinkStep::None; }) && app.Status().problem == Problem::OtherKey && app.LastError().Any());
	CHECK(Until(SECOND, [&] { return host.Status().refused == 2; }) && host.Status().connection == 0);

	app.Connect(host.Door(0), Secret(), {});
	CHECK(Connected(app));
	Title   title(host);
	Watcher watcher(app.Player());
	second.Connect(host.Door(1), Secret(), {});
	CHECK(Until(3 * SECOND, [&] { return second.Status().link == LinkStep::None; }));
	CHECK(second.Status().problem == Problem::Busy && host.Status().sent_away == 1);

	// Those who knock with rubbish, or say nothing, at the port for datagrams too.
	std::minstd_rand       random;
	std::vector<TcpSocket> silent(3);
	for (auto& s: silent) {
		CHECK(s.Connect(host.Door(0), NowUs() + SECOND, error));
	}
	for (int i = 0; i < 20; i++) {
		TcpSocket                rubbish;
		std::array<uint8_t, 300> bytes;
		std::generate(bytes.begin(), bytes.end(), [&] { return static_cast<uint8_t>(random()); });
		if (rubbish.Connect(host.Door(0), NowUs() + SECOND, error)) {
			Error ignored;
			rubbish.Send(std::span(bytes).first(1 + random() % bytes.size()), NowUs() + SECOND, ignored);
		}
	}
	CHECK(Until(3 * SECOND, [&] { return host.Status().refused == 2 + 20 + 3; })); // nobody was waited for without end
	silent.clear();
	CHECK(Until(3 * SECOND, [&] { return watcher.pictures > 100; }) && app.Status().link == LinkStep::Connected && watcher.wrong == 0);

	// The first one leaves, and the second one gets in, by the other door.
	app.Disconnect();
	CHECK(Until(SECOND, [&] { return host.Status().connection == 0; }));
	second.Connect(host.Door(1), Secret(), {});
	CHECK(Connected(second) && Until(SECOND, [&] { return host.Status().connection != 0; }));
	host.SendAway(Closing(CloseReason::Other, "Someone else wants it"));
	CHECK(Until(SECOND, [&] { return second.Status().link == LinkStep::None; }) && second.Status().problem == Problem::Ended);
	CHECK(std::strcmp(second.Status().note.data(), "Someone else wants it") == 0 && Until(SECOND, [&] { return host.Status().connection == 0; }));
	app.Connect(host.Door(0), Secret(), {});
	CHECK(Connected(app));

	// One that has nothing to show for it.
	host.End();
	CHECK(Until(SECOND, [&] { return app.Status().problem == Problem::Ended; }));
	CHECK(host.Begin(At(Family::V4), HostOffer {.width = 0}, error));
	app.Connect(host.Door(0), Secret(), {});
	CHECK(Until(3 * SECOND, [&] { return app.Status().problem == Problem::NotStarted; }) && app.Status().note[0] != '\0');
	CHECK(host.Status().refused == 0); // those of the time before are not counted again
}

// What an app is told when it does not get past the door: only who refuses it has another secret.
void AtTheDoor() {
	Error     error;
	TcpSocket door; // of a made-up host
	CHECK(door.Listen(Address::Loopback(Family::V4, 0), error));
	enum class Does : uint8_t { CutsAtOnce, CutsAfterTheFirstMessage, Refuses };
	std::atomic<Does> does {Does::CutsAtOnce};
	std::atomic<bool> over {false};
	std::atomic<int>  came {0};
	std::thread       thread([&] {
		while (!over) {
			TcpSocket               caller;
			Address                 from;
			Error                   ignored;
			std::array<uint8_t, 99> asked;
			if (!door.Accept(NowUs() + 20000, caller, from, ignored)) {
				continue;
			}
			came++;
			if (does != Does::CutsAtOnce) {
				caller.Receive(asked, NowUs() + SECOND, ignored);
			}
			does == Does::Refuses ? caller.Close() : caller.Cut();
		}
	});
	AppSession app("App");
	for (const auto how: {Does::CutsAtOnce, Does::CutsAfterTheFirstMessage}) {
		does                = how;
		came                = 0;
		const uint64_t from = NowUs();
		app.Connect(door.Local(), Secret(), {});
		CHECK(Until(10 * SECOND, [&] { return app.Status().link == LinkStep::None; }) && app.Status().problem == Problem::Busy);
		CHECK(NowUs() > from + 3 * SECOND && came > 3 && app.LastError().Any()); // it goes on trying meanwhile
	}
	does = Does::Refuses;
	app.Connect(door.Local(), Secret(), {});
	CHECK(Until(3 * SECOND, [&] { return app.Status().link == LinkStep::None; }) && app.Status().problem == Problem::OtherKey);
	over = true;
	thread.join();
}

void Finding() {
	// Nobody is there; then a host begins while the app is looking.
	Error     error;
	TcpSocket free_port;
	CHECK(free_port.Listen(Address::Loopback(Family::V4, 0), error));
	const Address at = free_port.Local();
	free_port.Close();
	AppSession     app("App");
	const uint64_t before = NowUs();
	app.Connect(at, Secret(), {});
	CHECK(Until(10 * SECOND, [&] { return app.Status().link == LinkStep::None; }) && app.Status().problem == Problem::NotFound);
	CHECK(NowUs() > before + 3 * SECOND && NowUs() < before + 8 * SECOND);
	app.Connect(at, Secret(), {});
	Pause(SECOND);
	HostSession  host;
	HostSettings settings = At(Family::V4);
	settings.doors[0]     = at;
	CHECK(host.Begin(settings, Offer(), error) && Connected(app));

	// A device that wakes up, whose network comes later than it: a host that it was connected to is looked for longer.
	host.End();
	app.Connect(at, Secret(), {}, true);
	Pause(6 * SECOND);
	CHECK(app.Status().link == LinkStep::Connecting && app.Status().problem == Problem::None);
	CHECK(host.Begin(settings, Offer(), error) && Connected(app));

	// It changes its mind, and nobody waits for that.
	TcpSocket deaf; // takes connections and says nothing
	CHECK(deaf.Listen(Address::Loopback(Family::V4, 0), error));
	uint64_t most = 0;
	for (int i = 0; i < 10; i++) {
		const uint64_t start = NowUs();
		app.Connect(i % 2 == 0 ? deaf.Local() : at, Secret(), {});
		app.Disconnect();
		app.Connect(i % 2 == 0 ? deaf.Local() : at, Secret(), {});
		most = std::max(most, NowUs() - start);
		CHECK(app.Status().link == LinkStep::Connecting);
		Pause(static_cast<uint64_t>(i) * 20000);
	}
	CHECK(Connected(app) && most < 100000);
	app.Connect(deaf.Local(), Secret(), {});
	Pause(100000);
	const uint64_t start = NowUs();
	{
		AppSession gone("Gone");
		gone.Connect(deaf.Local(), Secret(), {});
		Pause(50000);
	}
	std::printf("the end of an app that is just looking: %.2f s\n", static_cast<double>(NowUs() - start) / 1e6);
	CHECK(NowUs() < start + 4 * SECOND);
}

// ---- More sound at once than goes out in a moment

// What found no room is told to the app as missing: each piece that comes has the number of its place in the title's sound.
void TooMuchSound() {
	constexpr uint32_t AT_ONCE = 200; // MediaEnd has room for 128
	const auto         secret  = Secret();
	Door               door;
	FirstMessages      answered;
	Line               host_line, app_line;
	Error              error, app_error;
	Address            from;
	TcpSocket          connection;
	const uint64_t     until = NowUs() + 5 * SECOND;
	CHECK(door.Open(Address::Loopback(Family::V4, 0), {.secret = &secret}, answered, error) && connection.Connect(door.Local(), until, error));
	std::thread beside([&] { CHECK(app_line.Begin(std::move(connection), secret, until, app_error)); });
	CHECK(door.Next(until, host_line.Way(), from, error) == Door::Got::App);
	beside.join();
	host_line.Begin();
	std::array<uint8_t, MAX_CONTROL> out;
	std::span<const uint8_t>         message;
	SessionKeys                      host_keys = host_line.TakeKeys();
	CHECK(host_line.Say(std::span<const uint8_t>(out).first(WriteRecentre(out))) && app_line.Hear(until, message) == Line::Got::Message);

	const auto host = std::make_unique<MediaEnd>(), app = std::make_unique<MediaEnd>();
	const auto here = Address::Loopback(Family::V4, 0);
	CHECK(host->Open(here, 0, error) && app->Open(here, 0, error));
	CHECK(host->Begin(std::move(host_keys), Address::Loopback(Family::V4, app->Port()), error) &&
	      app->Begin(app_line.TakeKeys(), Address::Loopback(Family::V4, host->Port()), error));
	HostSound                                        sound;
	std::vector<std::array<uint16_t, SOUND.frames * 2>> pieces(AT_ONCE + 1);
	for (size_t i = 0; i < pieces.size(); i++) {
		pieces[i].fill(static_cast<uint16_t>(i + 1));
	}
	const auto send = [&](size_t first, size_t count) {
		sound.Send({reinterpret_cast<const uint8_t*>(pieces[first].data()), count * sizeof(pieces[0])});
		host->Flush(NowUs());
	};
	sound.Begin(*host, SOUND);
	send(0, AT_ONCE);
	Sleeper       sleeper;
	SoundReceiver receiver(1000);
	uint32_t      came = 0, last = 0, told = 0;
	bool          right = true;
	const auto    hear  = [&] {
		app->Wait(sleeper, NowUs() + 1000);
		app->Receive(NowUs(), [&](const Opened& opened) { receiver.Receive(NowUs(), opened); });
		for (SoundPiece piece; receiver.Take(NowUs(), piece); came++) {
			uint16_t is = 0;
			std::memcpy(&is, piece.bytes.data(), sizeof(is));
			right = right && is == piece.number;
			last  = piece.number;
			told += piece.missing;
		}
		return last;
	};
	CHECK(Until(SECOND, [&] { return hear() != 0; }));
	send(AT_ONCE, 1);
	CHECK(Until(SECOND, [&] { return hear() == AT_ONCE + 1; }) && right && came + told == AT_ONCE + 1 && told >= AT_ONCE - 128 - 1);
	sound.End();
}

// ---- Full colour under a ceiling, by a clock that is made up

// The pictures of one connection from the title to the screen, and back what the app says of them, with a network that is made up. It is settled as HostSession does it. Nothing here waits and no other thread
// runs, so it is the same on every machine: how late a thread comes is what the test says.
class ByTheClock {
public:
	struct Late { // the thread for the datagrams has no processor
		uint32_t every_us = 0; // half to one and a half times that lies between two; 0: it is never late
		uint32_t for_us   = 0;
	};
	Late          host, app;
	MadeUpNetwork down, up;
	size_t        app_holds = 4u << 20u; // so many bytes may wait for the app's thread; what comes then is lost
	uint32_t      dropped   = 0;
	bool          app_told  = true; // its system says when a datagram came, and that some were lost for that

	uint32_t                pictures = 0, in_full = 0, shown = 0, whole = 0; // since Forget
	HostPictures::Figures   figures; // of the last second
	std::vector<HalfColour> seconds; // of each since Forget
	uint32_t                crowded = 0, left_out = 0; // since Forget, HostPictures::Figures'
	uint64_t                bytes   = 0;               // of the pictures

	// As the package for a Steam Frame starts: Bitrate is 400 Mbit/s, and full colour is on.
	ByTheClock(uint32_t rate, double mbit, uint32_t ceiling_kbit = 400000)
	    : down({.mbit = mbit, .delay_us = 1500, .unrest_us = 300}, 1), up({.delay_us = 1500, .unrest_us = 300}, 2),
	      m_can({.rate = rate * 1000, .pieces = 2048, .pyrowave = true, .full_colour = true, .sdr = true, .ceiling_kbit = ceiling_kbit}), m_offer(Offer(1920, 1080)), m_receiver({}) {
		m_offer.full_colour = true;
		m_offer.rate        = rate * 1000;
		const auto    secret = Secret();
		Door          door;
		FirstMessages answered;
		Line          host_line, app_line;
		Error         error, app_error;
		Address       from;
		TcpSocket     connection;
		const uint64_t until = NowUs() + 5 * SECOND;
		const auto     here  = Address::Loopback(Family::V4, 0);
		CHECK(door.Open(here, {.secret = &secret}, answered, error) && connection.Connect(door.Local(), until, error));
		std::thread beside([&] { CHECK(app_line.Begin(std::move(connection), secret, until, app_error)); });
		CHECK(door.Next(until, host_line.Way(), from, error) == Door::Got::App);
		beside.join();
		host_line.Begin();
		std::array<uint8_t, MAX_CONTROL> out;
		std::span<const uint8_t>         message;
		SessionKeys                      keys = host_line.TakeKeys();
		CHECK(host_line.Say(std::span<const uint8_t>(out).first(WriteRecentre(out))) && app_line.Hear(until, message) == Line::Got::Message);
		m_app_way.emplace(app_line.TakeKeys());
		CHECK(m_out.Open({.local = here}, error) && m_media->Open(here, 0, error) && m_media->Begin(std::move(keys), m_out.Local(), error));
		m_colour.Begin();
		CHECK(SettleNow(m_agreed));
		m_pictures->Begin(1, *m_media, m_agreed, CeilingBytes(m_can), {});
		TryFullColour();
	}

	void Run(uint64_t us) {
		for (const uint64_t end = m_now + us; m_now < end;) {
			if (m_now >= m_title_at) {
				Title();
			}
			if (m_now >= std::max(m_host_awake, std::min({m_host_due, up.NextAt(), m_look_at}))) {
				Host();
			}
			if (m_now >= m_refresh_at) {
				m_refresh_at += 1000000000 / m_can.rate;
				if (const auto* picture = m_receiver.TakeAtDeadline(m_now, m_refresh_at); picture != nullptr) {
					shown++;
					whole += picture->missing == 0 ? 1 : 0;
				}
			}
			if (m_now >= std::max(m_app_awake, std::min(m_receiver.NextDue(), down.NextAt()))) {
				App();
			}
			const uint64_t host_at = std::max(m_host_awake, std::min({m_host_due, up.NextAt(), m_look_at}));
			const uint64_t app_at  = std::max(m_app_awake, std::min(m_receiver.NextDue(), down.NextAt()));
			m_now                  = std::max(m_now + 1, std::min({m_title_at, m_refresh_at, host_at, app_at, end}));
		}
	}
	// By the real clock and a real socket: how long ago a datagram came that a MediaEnd receives 20 ms after it was sent. 0: that is not known.
	uint64_t Waited() {
		const Address to = [&] {
			Address a = Address::Loopback(Family::V4, 0);
			a.port    = m_media->Port();
			return a;
		}();
		Sleeper  sleeper;
		uint64_t waited = 0;
		for (int round = 0; round < 5 && waited == 0; round++) { // the first has no times
			Error error;
			m_batch.Clear();
			m_batch.Add(m_app_way->End().Seal(Channel::Picture, static_cast<uint8_t>(PictureKind::Report), m_batch.Next(), 1));
			CHECK(m_out.SendTo(&to, m_batch, error) == 1);
			const uint64_t now = sleeper.Until(NowUs() + 20000);
			CHECK(m_media->Receive(now, [&](const Opened& opened) { waited = opened.came_us != 0 ? now - opened.came_us : 0; }));
		}
		return waited;
	}
	void Forget() {
		pictures = in_full = shown = whole = crowded = left_out = 0;
		bytes                              = 0;
		seconds.clear();
	}
	// Both eyes of a VR title, for a headset.
	void BothEyes() {
		m_offer.eyes_width  = 4000;
		m_offer.eyes_height = 2040;
		m_can.two_eyes      = true;
		SettleAnew();
	}
	// The title makes so many a second from now on, and nobody says so.
	void Makes(uint32_t rate) {
		m_title_from = m_title_at;
		m_made       = 0;
		m_makes      = rate;
	}
	[[nodiscard]] HalfColour Half() const { return m_half; }
	[[nodiscard]] uint32_t   Seconds(HalfColour half) const { return static_cast<uint32_t>(std::count(seconds.begin(), seconds.end(), half)); }

private:
	static constexpr uint64_t GATHERS_US = 200; // AppSession's thread takes what comes in so long at once

	// These are HostSession::Inside's.
	bool SettleNow(Agreement& agreed) {
		HalfColour half = HalfColour::No;
		auto       now  = m_offer;
		if (!Settle(now, m_can, m_app_way->Session(), agreed, &half)) {
			return false;
		}
		m_may_be_full = IsFullColour(agreed.codec);
		if (m_may_be_full) {
			m_colour.Asks(uint64_t {agreed.picture_bytes} * agreed.rate / 125000);
			if (!m_colour.May()) {
				half            = m_colour.TooSlow() ? HalfColour::Network : HalfColour::Trying;
				now.full_colour = false;
			}
		}
		Settle(now, m_can, m_app_way->Session(), agreed, nullptr, m_pace);
		m_half = half;
		return true;
	}
	void SettleAnew() {
		Agreement next;
		CHECK(SettleNow(next));
		if (next != m_agreed) {
			m_agreed = next;
			m_pictures->Change(m_agreed, CeilingBytes(m_can));
		}
		TryFullColour();
	}
	void TryFullColour() { m_pictures->TryFullColour(m_may_be_full && !m_colour.Rests()); }
	void Look() {
		const auto f    = m_pictures->TakeFigures();
		const bool ran  = m_colour.May();
		const bool slow = m_colour.TooSlow();
		m_colour.Look(m_now, {.pictures = f.begun, .left_out = f.NetworkLeftOut(), .share = f.NetworksShare(), .tried = f.tried.pictures, .waited = f.tried.waited});
		TryFullColour();
		const uint32_t pace = f.begun + f.left_out != 0 ? NextPace(m_pace, (f.begun + f.left_out + f.crowded) * 1000) : m_pace;
		if (m_colour.May() != ran || m_colour.TooSlow() != slow || std::exchange(m_pace, pace) != pace) {
			m_pace = pace;
			SettleAnew();
		}
		figures = f;
		crowded += f.crowded;
		left_out += f.left_out;
		seconds.push_back(m_half);
	}

	void Title() {
		m_title_at        = m_title_from + ++m_made * 1000000000 / (m_makes != 0 ? m_makes * 1000 : m_offer.rate);
		const auto wanted = m_pictures->Next(m_now, false);
		if (wanted.connection == 0) {
			return;
		}
		const auto coded = m_made_up.Next(wanted);
		if (m_pictures->Send(m_now, wanted, m_made_up.facts, {}, coded) == PictureSent::Yes) {
			pictures++;
			bytes += wanted.bytes;
			in_full += IsFullColour(wanted.codec) ? 1 : 0;
		}
	}

	// When it is late for the first time the thread has just woken, the next time it has what is due in its hands, and so on by turns.
	void Host() {
		if (m_held) {
			m_held = false;
			Leaves();
			m_pictures->Left(m_now);
		} else {
			const bool late = IsLate(host, m_host_late_at, m_host_awake);
			m_late_there    = late ? !m_late_there : m_late_there;
			if (late && m_late_there) {
				return;
			}
			std::array<uint8_t, MAX_DATAGRAM> room;
			for (auto datagram = up.Arrive(m_now, room); !datagram.empty(); datagram = up.Arrive(m_now, room)) {
				Opened opened;
				if (m_media->Way().Open(datagram, opened) && opened.header.channel == Channel::Picture) {
					m_pictures->Receive(m_now, opened);
				}
			}
			m_held = late;
			while (m_pictures->Fill(m_now, *m_media) && !m_held) {
				Leaves();
			}
			if (m_held) {
				return;
			}
			Leaves();
		}
		if (m_now >= m_look_at) {
			m_look_at += SECOND;
			Look();
		}
		m_host_due = m_pictures->NextDue(m_now);
	}
	// What the thread has in its hands goes to the network that is made up. Until there it takes the system's own way to a socket here; its end is known by a datagram that none of ours is as short as.
	void Leaves() {
		m_media->Flush(m_now);
		CHECK(m_media->Put([](std::span<uint8_t> room) {
			room[0] = 0;
			return size_t {1};
		}));
		m_media->Flush(m_now);
		Error error;
		for (const uint64_t until = NowUs() + 2 * SECOND; NowUs() < until; std::this_thread::yield()) {
			m_out.Receive(m_batch, error);
			for (size_t i = 0; i < m_batch.Count(); i++) {
				if (m_batch[i].size() == 1) {
					return;
				}
				down.Send(m_now, m_batch[i]);
			}
		}
		CHECK(!"the system's own way is open");
	}

	void App() {
		if (IsLate(app, m_app_late_at, m_app_awake)) {
			return;
		}
		m_app_awake = m_now + GATHERS_US;
		std::array<uint8_t, MAX_DATAGRAM> room;
		size_t                            waited = 0; // it left nothing there the last time
		if (m_told != dropped) { // the system says so with the first one that it had room for again
			m_told = dropped;
			m_arrivals.RanOver(m_now);
		}
		for (uint64_t came = down.NextAt(); came <= m_now; came = down.NextAt()) {
			Opened     opened;
			const auto datagram = down.Arrive(m_now, room);
			waited += datagram.size();
			if (waited > app_holds) {
				dropped++;
				continue;
			}
			if (m_app_way->End().Open(datagram, opened) && opened.header.channel == Channel::Picture) {
				opened.came_us = app_told ? m_arrivals.Of(m_now, came) : 0;
				m_receiver.Receive(m_now, opened);
			}
		}
		while (const size_t size = m_receiver.Next(m_now, m_app_way->End(), room)) {
			up.Send(m_now, std::span<const uint8_t>(room).first(size));
		}
	}

	bool IsLate(const Late& late, uint64_t& at, uint64_t& awake) {
		if (late.every_us == 0 || m_now < at) {
			return false;
		}
		awake = m_now + late.for_us / 2 + m_dice.Below(late.for_us + 1);
		at    = awake + late.every_us / 2 + m_dice.Below(late.every_us + 1);
		return true;
	}

	static constexpr uint64_t BEGIN = 10 * SECOND;

	AppCan                        m_can;
	HostOffer                     m_offer;
	Agreement                     m_agreed;
	KytyLink::FullColour          m_colour;
	HalfColour                    m_half        = HalfColour::Trying;
	bool                          m_may_be_full = false;
	uint32_t                      m_pace        = 0;
	std::unique_ptr<MediaEnd>     m_media       = std::make_unique<MediaEnd>();
	std::unique_ptr<HostPictures> m_pictures    = std::make_unique<HostPictures>();
	MadeUpPictures                m_made_up;
	UdpSocket                     m_out;
	DatagramBatch                 m_batch;
	std::optional<DatagramWay>    m_app_way;
	PictureReceiver               m_receiver;
	Arrivals                      m_arrivals; // MediaEnd's
	uint32_t                      m_told = 0;
	Dice                          m_dice {3};

	uint64_t m_now          = BEGIN;
	uint64_t m_made         = 0;
	uint64_t m_title_at     = BEGIN;
	uint64_t m_title_from   = BEGIN;
	uint32_t m_makes        = 0; // Makes; 0: as was agreed on
	uint64_t m_refresh_at   = BEGIN + 3137;
	uint64_t m_look_at      = BEGIN + SECOND;
	uint64_t m_host_due     = BEGIN;
	uint64_t m_host_awake   = 0; // not before then
	uint64_t m_host_late_at = 0;
	uint64_t m_app_awake    = 0;
	uint64_t m_app_late_at  = 0;
	bool     m_late_there   = false;
	bool     m_held         = false;
};

// A thread that comes late, at the host or in the headset, must not cost full colour: that would be gone for a minute. A network that is slow has to.
void FullColourUnderTheCeiling(uint32_t rate) {
	const auto name = [&](const char* what) { return std::to_string(rate) + " a second, " + what; };
	const auto say  = [&](const char* what, const ByTheClock& b) {
		std::printf("  %-38s %u of %u pictures in full colour, %u whole; %s\n", name(what).c_str(), b.in_full, b.pictures, b.whole, b.figures.rate.data());
	};
	const auto stays = [&](const char* what, ByTheClock& b, uint64_t us) {
		b.Forget();
		b.Run(us);
		say(what, b);
		CHECK(b.pictures > us / SECOND * rate * 9 / 10 && b.in_full == b.pictures);
	};
	{
		ByTheClock b(rate, 900);
		b.host = {16000, 8000}; // a third of the time, from the first picture on
		b.Run(2 * SECOND + 1);
		CHECK(b.Half() == HalfColour::No && b.in_full + rate * 11 / 10 >= b.pictures); // it is tried for a second
		stays("host late 8 ms of 24", b, 4 * SECOND);
		b.host = {600000, 150000};
		stays("host late 150 ms of 750", b, 8 * SECOND);
		b.host = {};
		b.app  = {50000, 10000};
		stays("headset late 10 ms of 60", b, 4 * SECOND);
		b.app = {400000, 100000};
		stays("headset late 100 ms of 500", b, 8 * SECOND);
		b.app = {};
		stays("nobody late", b, 2 * SECOND);
		CHECK(b.whole + 1 >= b.pictures);
		b.host               = {50000, 5000}; // and the network is really slow now
		b.down.settings.mbit = 300;
		b.Forget();
		b.Run(8 * SECOND);
		say("300 Mbit/s", b);
		CHECK(b.Half() == HalfColour::Network && b.Seconds(HalfColour::No) <= 6);
	}
	ByTheClock b(rate, 300); // from the start: it is not shown for a moment
	b.host = {50000, 5000};
	b.Run(5 * SECOND);
	say("300 Mbit/s from the start", b);
	CHECK(b.Half() == HalfColour::Network && b.in_full == 0);
}

// How the pictures go out when a ceiling gives those of a slow title more bytes: slowly enough for a network that carries the ceiling and not much more, and none waits behind the last large one
// when the title is quick again from one picture to the next. 400 Mbit/s, both eyes, 120 a second agreed on.
void SlowAndQuickAgain() {
	ByTheClock b(120, 900);
	b.BothEyes();
	b.Run(2 * SECOND + 1);
	for (const uint32_t slow: {30u, 40u, 60u}) {
		b.Makes(slow);
		b.Run(3 * SECOND);
		b.Forget();
		b.Run(2 * SECOND);
		const auto large = static_cast<uint32_t>(b.bytes / b.pictures);
		CHECK(b.pictures == slow * 2 && large > std::min(41666666 / slow / 100 * 97, 1000000u) && b.crowded + b.left_out == 0);
		b.Makes(120);
		b.Forget();
		b.Run(2 * SECOND);
		std::printf("  %u a second with %u KB each, then 120 with %llu KB: %u of 240 sent, %u crowded, %u left out\n", slow, large / 1000, static_cast<unsigned long long>(b.bytes / b.pictures / 1000), b.pictures, b.crowded, b.left_out);
		CHECK(b.pictures == 240 && b.crowded + b.left_out == 0 && b.whole + 1 >= b.shown);
	}
	// A network that carries 650 Mbit/s: a picture of 1 MB in the 5 ms in which one of 120 goes out would wait in it.
	ByTheClock narrow(120, 650);
	narrow.BothEyes();
	narrow.Makes(30);
	narrow.Run(4 * SECOND + 1);
	narrow.Forget();
	narrow.Run(4 * SECOND);
	std::printf("  30 a second over 650 Mbit/s: %llu KB each, %s\n", static_cast<unsigned long long>(narrow.bytes / narrow.pictures / 1000), narrow.figures.rate.data());
	CHECK(narrow.bytes / narrow.pictures > 1000000 && narrow.left_out == 0);
}

// The headset's own thread is late for half of the time, or for more. That is not the network's fault, and full colour stays, as long as its system says when each datagram came. The other way round: a network that
// is slow, or gives what it has in clumps, is found as soon as without that, and when the thread is late as well.
void LateHeadset(uint32_t rate) {
	constexpr ByTheClock::Late HALF {6000, 6000}; // 3 to 9 ms of 6 to 18
	const auto run = [&](const char* what, ByTheClock& b, uint32_t seconds) {
		b.Run(seconds * SECOND + 1);
		std::printf("  %u a second, %-46s %3u of %3u pictures in full colour, %3u shown, %3u whole, %u thrown away; %s\n", rate, what, b.in_full, b.pictures, b.shown, b.whole, b.dropped, b.figures.rate.data());
	};
	{
		ByTheClock b(rate, 900);
		b.app = HALF;
		run("late half of the time:", b, 4);
		CHECK(b.Half() == HalfColour::No && b.in_full + rate * 11 / 10 >= b.pictures && b.figures.NetworksShare() == 100); // it is tried for a second
	}
	{
		ByTheClock b(rate, 900); // as with every app until now
		b.app      = HALF;
		b.app_told = false;
		run("and its system does not say when they came:", b, 3);
		CHECK(b.figures.NetworksShare() < 80 && (rate != 90 || b.in_full == 0));
	}
}
void WhenItCame() {
	ByTheClock     b(90, 900);
	const uint64_t waited = b.Waited();
	std::printf("  received 20 ms after it was sent: it had waited for %.1f ms\n", static_cast<double>(waited) / 1000);
#ifdef __linux__
	CHECK(waited >= 15000 && waited < 1000000);
#else
	CHECK(waited == 0);
#endif
}
void LateHeadsetAndNetwork(uint32_t rate, double mbit, uint32_t clump_us) {
	for (const bool late: {false, true}) {
		ByTheClock b(rate, mbit);
		b.down.settings.clump_us = clump_us;
		b.app                    = late ? ByTheClock::Late {6000, 6000} : ByTheClock::Late {};
		b.Run(5 * SECOND + 1);
		const auto found = std::find(b.seconds.begin(), b.seconds.end(), HalfColour::Network) - b.seconds.begin() + 1;
		std::printf("  %u a second, %3.0f Mbit/s, clumps of %u us, the headset %s: found after %d s, %u in full colour, %u of %u whole; %s\n", rate, mbit, clump_us, late ? "late" : "not late", static_cast<int>(found), b.in_full,
		            b.whole, b.pictures, b.figures.rate.data());
		CHECK(found <= 4 && b.in_full == 0);
	}
}
// Full colour runs in a headset that is late, and then the network becomes slow. (Without the times that the system says it was not found within 8 s.)
void LateHeadsetAndNetworkSlows() {
	ByTheClock b(120, 900);
	b.app = {6000, 6000};
	b.Run(2 * SECOND + 1);
	CHECK(b.Half() == HalfColour::No);
	b.down.settings.mbit = 300;
	uint32_t seconds     = 0;
	for (; seconds < 8 && b.Half() != HalfColour::Network; seconds++) {
		b.Run(SECOND);
	}
	std::printf("  120 a second, 300 Mbit/s from now on, the headset late: found after %u s; %s\n", seconds, b.figures.rate.data());
	CHECK(seconds <= 5); // 4 with one that is not late
}
// The system keeps only so much for a thread that is late, on many machines 200 KB. What it throws away is lost, and smaller pictures lose less: there it stays as it was.
void LateHeadsetWithLittleRoom() {
	uint32_t whole[2], dropped[2];
	for (const bool told: {false, true}) {
		ByTheClock b(90, 900);
		b.app       = {6000, 6000};
		b.app_holds = 268000;
		b.app_told  = told;
		b.Run(5 * SECOND + 1);
		std::printf("  %s: %u of %u whole, %u thrown away; %s\n", told ? "told when they came" : "not told", b.whole, b.pictures, b.dropped, b.figures.rate.data());
		whole[told]   = b.whole;
		dropped[told] = b.dropped;
	}
	CHECK(whole[1] * 100 >= whole[0] * 97 && dropped[1] < 1000 && dropped[1] != 0);
}

// ---- Often

size_t InUse() {
#if defined(__linux__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) && !defined(KYTYLINK_NO_MALLINFO)
	const auto m = mallinfo2();
	return m.uordblks + m.hblkhd;
#else
	return 0;
#endif
}

void Often() {
	HostSession host;
	Error       error;
	CHECK(host.Begin(At(Family::V4), Offer(), error));
	AppSession app("App");
	Title      title(host);
	MadeUpMenu menu;
	size_t     first = 0, last = 0;
	for (int i = 0; i < 50; i++) {
		app.Connect(host.Door(0), Secret(), {});
		CHECK(Connected(app));
		app.Pads().Describe({.pad = static_cast<uint8_t>(i % MAX_PADS)});
		app.Pads().State(static_cast<uint8_t>(i % MAX_PADS), {});
		host.SetOverlay(menu.Whole(true));
		CHECK(Until(3 * SECOND, [&] { return app.Player().TakePicture(NowUs(), NowUs()) != nullptr; })); // so the host knows of it too
		if (i % 3 == 0) {
			host.SendAway(Closing(CloseReason::Other, "Again"));
			CHECK(Until(SECOND, [&] { return app.Status().link == LinkStep::None; }));
		}
		app.Disconnect();
		CHECK(Until(SECOND, [&] { return host.Status().connection == 0; }));
		Pause(20000);
		last  = InUse();
		first = i == 4 ? last : first;
	}
	std::printf("50 connections: memory in use after the 5th %zu KB, after the last %zu KB\n", first / 1024, last / 1024);
	CHECK(last <= first + 512 * 1024);
}

// The emulator's threads and the app's, all at once, while connections come and go.
void AllAtOnce() {
	HostSession host;
	Error       error;
	CHECK(host.Begin(At(Family::V4), Offer(320, 200), error));
	AppSession               app("App");
	Title                    title(host, 120);
	Watcher                  watcher(app.Player(), 120);
	std::atomic<bool>        over {false};
	std::vector<std::thread> threads;
	threads.emplace_back([&] {
		MadeUpMenu menu;
		for (uint32_t i = 0; !over; i++) {
			menu.Step();
			if (host.SetOverlay(menu.Bar(i % 2 == 0)) == OverlayTaken::Whole) {
				host.SetOverlay(menu.Whole(true));
			}
			if (i % 50 == 49) {
				host.SetOverlay({});
			}
			CHECK(host.Status().refused == 0);
			Pause(1500);
		}
	});
	threads.emplace_back([&] {
		std::vector<uint8_t> waveform(64, 5), room(MAX_PAD_SOUND_BYTES);
		PadSoundPiece        piece;
		HostPad              pad;
		HostHeadset          headset;
		for (uint32_t i = 0; !over; i++) {
			for (uint8_t n = 0; n < 4; n++) {
				host.Pads().Look(NowUs(), n, pad);
				host.Pads().SetEffects(NowUs(), n, {.low_motor = static_cast<uint16_t>(i)});
				host.Pads().SendSound(NowUs(), n, PadSound::Waveform, PAD_WAVEFORM_FORMAT, waveform);
				host.Pads().Listen(n, i % 100 < 50);
				host.Pads().TakeMicrophone(NowUs(), n, piece, room);
			}
			host.Pads().Look(NowUs(), headset);
			host.Offer(Offer(320 + i / 100 % 2 * 64, 200));
			Pause(1000);
		}
	});
	threads.emplace_back([&] { // the pads' thread
		auto&                link = app.Pads();
		uint32_t             connection = 0;
		PadState             state;
		PadEffects           effects;
		PadSoundPiece        piece;
		std::vector<uint8_t> said(512, 1);
		for (uint32_t i = 0; !over; i++) {
			for (uint8_t n = 0; n < 4; n++) {
				if (connection != link.Connection() || i % 500 == n) {
					link.Gone(n);
					link.Describe({.pad = n, .can = PAD_WAVEFORM | PAD_MICROPHONE});
				}
				state.Set(PadButton::South, i % 2 == 0);
				link.State(n, state);
				link.TakeEffects(n, effects);
				link.TakeSound(n, PadSound::Waveform, NowUs(), piece);
				if (link.ListensTo(n)) {
					link.Heard(n, PAD_MICROPHONE_FORMAT, said);
				}
			}
			connection = link.Connection();
			app.Headset({.number = i + 1});
			Pause(1000);
		}
	});
	for (int i = 0; i < 12; i++) {
		app.Connect(host.Door(0), Secret(), {});
		CHECK(Connected(app));
		Pause(100000 + static_cast<uint64_t>(i) * 30000);
		if (i % 2 == 0) {
			app.Disconnect();
		} else {
			host.SendAway({});
		}
	}
	over = true;
	for (auto& t: threads) {
		t.join();
	}
	std::printf("12 connections with all threads at once: %u pictures, wrong %u, held and wrong %u, sounds wrong %u, wrong at the host %d\n", watcher.pictures.load(),
	            watcher.wrong.load(), watcher.still_wrong.load(), watcher.sounds_wrong.load(), title.picture_wrong ? 1 : 0);
	CHECK(watcher.wrong == 0 && watcher.still_wrong == 0 && watcher.sounds_wrong == 0 && watcher.pictures > 50 && !title.picture_wrong);
}

} // namespace

int main(int argc, char** argv) {
	SomeOfThem  some(argc, argv);
	std::thread beside;
	const auto  run = [&](const char* name, auto test, bool by_itself = false) {
		if (some.Next(name, by_itself)) {
			const uint64_t before = NowUs();
			test();
			std::printf("%s: %.1f s\n", name, static_cast<double>(NowUs() - before) / 1e6);
			std::fflush(stdout);
		}
	};
	run("settling", Settling);
	run("what is not shown", NotShown);
	run("how even", HowEven);
	run("told the host", ToldTheHost);
	run("pads keep pace", PadsKeepPace);
	run("what goes up", [] { WhatGoesUp(false); });
	run("what goes up, headset", [] { WhatGoesUp(true); });
#ifdef __linux__
	run("marks", Marks);
#endif
	run("secret", SecretFiles);
	run("often", Often); // first, while nothing else takes memory
	if (some.Next("lost")) {
		beside = std::thread(LostForGood);
	}
	run("v4", [] { Everything(Family::V4); });
	run("v6", [] { Everything(Family::V6); });
	run("news", News);
	run("port taken", PortTaken);
	run("losses", Losses);
	run("slow network", SlowNetwork);
	run("drawn ahead", DrawnAhead);
	run("uneven title", UnevenTitle);
	run("under the ceiling", UnderTheCeiling);
	run("whose fault", WhoseFault);
	run("colours", Colours);
	run("full colour", InFullColour);
	run("told of the network", ToldOfTheNetwork);
	run("when full colour", WhenFullColour);
	run("when full colour, as it was", WhenFullColourAsItWas);
	run("colour on a slow network", ColourOnASlowNetwork, true); // a network that is just enough: whatever else the machine does looks like less of it
	run("colour on a busy machine", ColourOnABusyMachine);
	run("colour in clumps", ColourInClumps);
	run("full colour under the ceiling, 90", [] { FullColourUnderTheCeiling(90); });
	run("full colour under the ceiling, 120", [] { FullColourUnderTheCeiling(120); });
	run("slow and quick again", SlowAndQuickAgain);
	run("when it came", WhenItCame);
	run("late headset, 90", [] { LateHeadset(90); });
	run("late headset, 120", [] { LateHeadset(120); });
	run("late headset, slow network", [] { LateHeadsetAndNetwork(90, 300, 0); });
	run("late headset, network slows", LateHeadsetAndNetworkSlows);
	run("late headset, clumps", [] { LateHeadsetAndNetwork(120, 900, 8000); });
	run("late headset, little room", LateHeadsetWithLittleRoom);
	run("wishes", Wishes);
	run("which player", WhichPlayer);
	run("what lies over it", WhatLiesOverIt);
	run("frame rate", FrameRates);
	run("eyes", Eyes);
	run("fine-colours", FineColours);
	run("due-times", DueTimes);
	run("tv-and-room", TvAndRoom);
	run("room", LittleRoom);
	run("vanishing", Vanishing);
	run("firewall", Firewall);
	run("doors", Doors);
	run("at the door", AtTheDoor);
	run("finding", Finding);
	run("all", AllAtOnce);
	run("too much sound", TooMuchSound);
	if (beside.joinable()) {
		beside.join();
	}
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed.load());
	return g_failed == 0 ? 0 : 1;
}
