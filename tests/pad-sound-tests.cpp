// What pads play and hear, over a made-up network: what is heard of it, how late, and what is left out.
#include "protocol/bestWay.h"
#include "protocol/padSound.h"
#include "protocol/sound.h"
#include "protocol/waveformFilter.h"

#include "made-up-network.h"
#include "pass-through-cipher.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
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

using Buffer = std::array<uint8_t, MAX_DATAGRAM>;

constexpr uint32_t SESSION = 0x12345678;

PadDescription Pad(uint8_t pad, uint32_t can) {
	return {.pad = pad, .maker = 0x054c, .product = 0x0ce6, .can = can};
}

size_t BytesOf(const SoundFormat& f) {
	return size_t {f.frames} * f.channels * 2;
}

// A piece that can be made again from its number, never silent.
std::vector<uint8_t> Made(uint32_t stream, uint32_t n, size_t size) {
	std::vector<uint8_t> piece(size);
	Dice                 dice(uint64_t {stream} << 32u | n);
	for (auto& b: piece) {
		b = static_cast<uint8_t>(1 + dice.Below(255));
	}
	std::memcpy(piece.data(), &n, sizeof(n));
	return piece;
}

struct Stream {
	PadSound      what;
	uint8_t       pad;
	SoundFormat   format;
	PadSoundWaits waits;
};

// The connection's own pings, twice a second and their answers, as Heartbeat makes them. They go over the same network; one that is lost comes
// again after a while, as TCP does it. `way` is to the app.
class Pings {
public:
	explicit Pings(uint64_t seed): m_dice(seed) {}

	// True: one was answered.
	template <typename AppClock>
	bool Run(uint64_t now, uint64_t way_us, uint64_t back_us, uint32_t unrest_us, double lost, AppClock app_clock) {
		if (now >= m_next) {
			m_next               = now + 500000;
			const auto again     = [&] { return m_dice.Happens(lost) ? 220000u : 0u; };
			const uint64_t there = now + back_us + m_dice.Below(unrest_us + 1) + again();
			m_way.push_back({now, there, there + way_us + m_dice.Below(unrest_us + 1) + again()});
		}
		if (m_way.empty() || m_way.front().here > now) {
			return false;
		}
		const auto one = m_way.front();
		m_way.erase(m_way.begin());
		m_best.Note(app_clock(one.here), app_clock(one.asked), one.there);
		return true;
	}
	[[nodiscard]] int64_t Best() const { return m_best.Trip().value_or(0); }

private:
	struct OnWay {
		uint64_t asked, there, here;
	};
	Dice               m_dice;
	uint64_t           m_next = 0;
	std::vector<OnWay> m_way;
	BestWay            m_best;
};

struct Settings {
	NetworkSettings     network = {};
	std::vector<Stream> streams = {};
	uint32_t            block      = 256;  // the title's, in frames of 48000 a second: it hands over all pieces of one at once
	double              slower     = 1;    // than its samples say
	uint32_t            uneven_us  = 0;    // so much later than its time, at most
	uint32_t            seconds    = 60;
	double              app_ppm    = 0;
	uint64_t            app_ahead  = 987654321;
	uint32_t            ask_us     = 1000; // how often the app asks
	bool                device     = false; // it asks as a pad does that plays evenly: once for each piece, `ask_us` after the first
	uint32_t            pause_ms   = 0;    // after 5 s the title stands still for so long, and then hands over all at once
	std::function<void(uint64_t, MadeUpNetwork&)> weather = {};
	std::function<uint32_t(uint64_t)>             back    = {}; // how long the way from the app takes, 1.5 ms if not said
};

struct Heard {
	uint64_t              sent = 0, datagrams = 0, bytes = 0;
	std::vector<uint32_t> late_us; // from when the title handed it over to when the app has it to play
	uint64_t              missing = 0, mended = 0, too_late = 0, wrong = 0;
	uint64_t              longest_gap = 0; // in time, between two that were handed out
	uint64_t              holes = 0, slow = 0;
	std::vector<uint32_t> worst; // of `late_us`, for each second in which the title handed it over

	[[nodiscard]] double   LeftOut() const { return 100.0 * static_cast<double>(sent - late_us.size()) / static_cast<double>(std::max<uint64_t>(sent, 1)); }
	[[nodiscard]] uint32_t Percent(double p) const { return late_us.empty() ? 0 : late_us[static_cast<size_t>(p / 100 * static_cast<double>(late_us.size() - 1))]; }
};

Heard Run(const Settings& s, uint64_t seed = 5) {
	struct End {
		Stream           stream;
		PadSoundSender   sender;
		PadMicrophone    microphone;
		PadSoundReceiver receiver;
		uint32_t         made = 0, last = 0;
		uint64_t         last_at = 0;
		std::vector<uint64_t> given = {};

		size_t Send(uint64_t now, std::span<const uint8_t> piece, std::span<uint8_t> datagram) {
			if (stream.what != PadSound::Microphone) {
				return sender.Send(now, stream.format, piece, datagram);
			}
			microphone.Asked(now, {stream.pad, true});
			return microphone.Send(now, stream.format, piece, datagram);
		}
	};
	PassThroughCipher                 cipher;
	DatagramEnd                       host(SESSION, Side::Host, cipher), app(SESSION, Side::App, cipher);
	MadeUpNetwork                     network(s.network, seed);
	Dice                              dice(seed + 1);
	Pings                             pings(seed + 2);
	std::vector<std::unique_ptr<End>> ends;
	for (const auto& stream: s.streams) {
		ends.push_back(std::make_unique<End>(End {stream, PadSoundSender(stream.what, stream.pad, host), PadMicrophone(stream.pad, host),
		                                         PadSoundReceiver(stream.what, stream.pad, stream.waits)}));
		ends.back()->sender.Described(Pad(stream.pad, PAD_WAVEFORM | PAD_SPEAKER));
		ends.back()->microphone.Described(Pad(stream.pad, PAD_MICROPHONE));
	}
	Heard          heard;
	heard.worst.resize(s.seconds);
	Buffer         buffer {};
	Opened         opened;
	const uint64_t end      = s.seconds * uint64_t {1000000};
	const double   block_us = s.block / 0.048 * s.slower;
	const double   each_us  = s.streams[0].format.frames * 1e6 / s.streams[0].format.rate;
	uint64_t       block_at = 1000, block = 0, ask_at = s.device ? 10000 + s.ask_us : 0, asked = 0;
	for (uint64_t now = 0; now < end + 200000; now += 100) {
		const auto clock     = [&](uint64_t t) { return s.app_ahead + static_cast<uint64_t>(static_cast<double>(t) * (1 + s.app_ppm / 1e6)); };
		const auto app_clock = clock(now);
		if (s.weather) {
			s.weather(now, network);
		}
		const auto& way = network.settings;
		if (!network.dark && pings.Run(now, way.delay_us, s.back ? s.back(now) : 1500, way.unrest_us + way.clump_us, way.lost_single + way.lost_runs, clock)) {
			for (auto& e: ends) {
				e->receiver.BestTrip(pings.Best());
			}
		}
		if (now >= block_at && now < end) {
			for (auto& e: ends) {
				const auto until = static_cast<uint32_t>((block + 1) * s.block * e->stream.format.rate / 48000 / e->stream.format.frames);
				while (e->made < until) {
					const auto   piece = Made(e->stream.pad, e->made, BytesOf(e->stream.format));
					const size_t size  = e->Send(now, piece, buffer);
					CHECK(size != 0);
					e->given.push_back(now);
					e->made++;
					heard.sent++;
					heard.datagrams++;
					heard.bytes += size + MadeUpNetwork::WIRE_BYTES;
					network.Send(now, std::span<const uint8_t>(buffer).first(size));
				}
			}
			block++;
			block_at = std::max(now + 100, 1000 + static_cast<uint64_t>(static_cast<double>(block) * block_us) + dice.Below(s.uneven_us + 1));
			if (now >= 5000000 && now < 5000000 + s.pause_ms * uint64_t {1000}) {
				block_at = 5000000 + s.pause_ms * uint64_t {1000};
			}
		}
		for (;;) {
			const auto datagram = network.Arrive(now, buffer);
			if (datagram.empty()) {
				break;
			}
			if (app.Open(datagram, opened)) {
				for (auto& e: ends) {
					e->receiver.Receive(app_clock, opened);
				}
			}
		}
		if (now < ask_at) {
			continue;
		}
		asked++;
		ask_at = s.device ? 10000 + s.ask_us + static_cast<uint64_t>(static_cast<double>(asked) * each_us) : now + s.ask_us;
		for (auto& e: ends) {
			PadSoundPiece piece;
			bool          took = false;
			while (!(s.device && took) && e->receiver.Take(app_clock, piece)) {
				took       = true;
				uint32_t n = 0;
				std::memcpy(&n, piece.bytes.data(), sizeof(n));
				const bool right = n < e->made && n + 1 == piece.number && piece.number > e->last && piece.format == e->stream.format &&
				                   (e->last == 0 || piece.missing == std::min(piece.number - e->last - 1, PadSoundReceiver::MOST_MISSING)) && std::ranges::equal(piece.bytes, Made(e->stream.pad, n, piece.bytes.size()));
				heard.wrong += right ? 0 : 1;
				const auto late = static_cast<uint32_t>(right ? now - e->given[n] : 0);
				heard.late_us.push_back(late);
				auto& worst       = heard.worst[right ? e->given[n] / 1000000 : 0];
				worst             = std::max(worst, late);
				heard.longest_gap = std::max(heard.longest_gap, e->last == 0 ? 0 : now - e->last_at);
				e->last    = piece.number;
				e->last_at = now;
			}
			heard.holes += !took && e->last != 0 && now < end ? 1 : 0;
		}
	}
	for (auto& e: ends) {
		const auto& c = e->receiver.Counts();
		heard.missing += c.missing;
		heard.mended += c.mended;
		heard.too_late += c.late;
		heard.slow += c.slow;
		heard.wrong += c.refused;
	}
	std::sort(heard.late_us.begin(), heard.late_us.end());
	CHECK(heard.wrong == 0);
	return heard;
}

void Print(const char* name, const Settings& s, const Heard& h) {
	std::printf("  %-34s %5.2f Mbit/s, %4.0f datagrams/s; later by %4.1f ms (99 %%: %4.1f, most %4.1f); left out %5.2f %%, mended %5.2f %%\n", name,
	            static_cast<double>(h.bytes) * 8 / 1e6 / s.seconds, static_cast<double>(h.datagrams) / s.seconds, h.Percent(50) / 1000.0, h.Percent(99) / 1000.0,
	            h.Percent(100) / 1000.0, h.LeftOut(), 100.0 * static_cast<double>(h.mended) / static_cast<double>(std::max<uint64_t>(h.sent, 1)));
}

const Stream WAVEFORM {PadSound::Waveform, 0, PAD_WAVEFORM_FORMAT, PAD_WAVEFORM_WAITS};
const Stream SPEAKER {PadSound::Speaker, 0, PAD_SPEAKER_FORMAT, PAD_SPEAKER_WAITS};
const Stream HEADPHONES {PadSound::Speaker, 0, PAD_HEADPHONES_FORMAT, PAD_SPEAKER_WAITS};
const Stream MICROPHONE {PadSound::Microphone, 0, PAD_MICROPHONE_FORMAT, PAD_MICROPHONE_WAITS};

// Every kind over every network. The delay of the way itself, 1.5 ms, is in the numbers.
void Networks() {
	struct Weather {
		const char*     name;
		NetworkSettings network;
		double          most_left_out; // of the waveform, in per cent
	};
	const std::array<Weather, 9> weathers {{
	    {"nothing lost", {}, 0},
	    {"unrest of 3 ms", {.unrest_us = 3000}, 0},
	    {"1 % lost", {.lost_single = 0.01}, 0.1},
	    {"5 % lost", {.lost_single = 0.05}, 0.6},
	    {"3 % lost, two or three in a row", {.lost_runs = 0.03, .run = 2}, 3},
	    {"1 % lost, unrest of 3 ms", {.unrest_us = 3000, .lost_single = 0.01}, 0.6},
	    {"handed over every 4 ms", {.clump_us = 4000}, 0},
	    {"5 % later by up to 6 ms, 2 % twice", {.disorder = 0.05, .disorder_us = 6000, .doubled = 0.02}, 0.1},
	    {"handed over every 15 ms", {.clump_us = 15000}, 100},
	}};
	struct Kind {
		const char* name;
		Stream      stream;
	};
	for (const auto& kind: {Kind {"waveform", WAVEFORM}, Kind {"speaker", SPEAKER}, Kind {"headphones", HEADPHONES}, Kind {"microphone", MICROPHONE}}) {
		std::printf(" %s, held for %.0f ms, not later than %.0f ms\n", kind.name, kind.stream.waits.hold_us / 1000.0, kind.stream.waits.late_us / 1000.0);
		for (const auto& w: weathers) {
			Settings s {.network = w.network, .streams = {kind.stream}};
			const auto h = Run(s);
			Print(w.name, s, h);
			CHECK(kind.stream.what != PadSound::Waveform || h.LeftOut() <= w.most_left_out);
			// Never late: the way at its fastest, what it is held at most, and that a block has more than one piece.
			CHECK(h.Percent(100) <= s.network.delay_us + kind.stream.waits.late_us + 5400);
			// Held for as long as said, also when all the network does is to lose some: one that was made up for keeps its own time.
			const uint32_t place = s.network.delay_us + kind.stream.waits.hold_us;
			CHECK(h.Percent(0) >= place);
			const uint32_t second = kind.stream.format.frames == 128 ? 2700 : 0; // the other piece of the block
			const bool     even   = w.network.unrest_us + w.network.clump_us + w.network.disorder_us == 0;
			CHECK(!even || h.Percent(100) <= place + s.ask_us + second);
			CHECK(h.missing + h.too_late <= h.sent && h.late_us.size() + h.missing + h.too_late <= h.sent);
		}
	}
}

// The waveform with other waits, for the choice of PAD_WAVEFORM_WAITS.
void Waits() {
	std::printf(" waveform with other waits, 1 %% lost and 1 ms of unrest\n");
	for (const PadSoundWaits waits: {PadSoundWaits {0, 4000}, PadSoundWaits {3000, 7000}, PAD_WAVEFORM_WAITS, PadSoundWaits {12000, 16000}}) {
		Settings s {.network = {.unrest_us = 1000, .lost_single = 0.01}, .streams = {WAVEFORM}};
		s.streams[0].waits = waits;
		char name[64];
		std::snprintf(name, sizeof(name), "held for %.0f ms, at most %.0f", waits.hold_us / 1000.0, waits.late_us / 1000.0);
		Print(name, s, Run(s));
	}
}

void Titles() {
	std::printf(" what titles and clocks do, waveform\n");
	const auto run = [](const char* name, Settings s, double most_left_out) {
		const auto h = Run(s);
		Print(name, s, h);
		CHECK(h.LeftOut() <= most_left_out);
		return h;
	};
	const Settings even {.streams = {WAVEFORM}};
	Settings       s = even;
	for (const uint32_t block: {512u, 1024u, 2048u}) {
		s.block = block;
		run(("blocks of " + std::to_string(block) + " frames").c_str(), s, 0);
	}
	s.streams = {HEADPHONES};
	run("the same, headphones", s, 0);
	s           = even;
	s.uneven_us = 3000;
	run("blocks up to 3 ms late", s, 0);
	for (const double ppm: {-1000.0, -500.0, -300.0, 300.0, 500.0, 1000.0}) { // a system sets its clock right by 500 at most
		s         = even;
		s.app_ppm = ppm;
		s.seconds = 600;
		run(("clocks apart by " + std::to_string(static_cast<int>(ppm)) + " ppm, 10 min").c_str(), s, 0);
	}
	for (const double slower: {0.999, 1.001}) {
		s        = even;
		s.slower = slower;
		run(slower < 1 ? "its sound clock is 0.1 % faster" : "its sound clock is 0.1 % slower", s, 0);
	}
	s         = even;
	s.seconds = 20;
	s.weather = [](uint64_t now, MadeUpNetwork& n) { n.settings.delay_us = now > 10000000 ? 31500 : 1500; };
	const auto longer = run("the way gets 30 ms longer, once", s, 3);
	std::printf("    nothing was felt for %.0f ms\n", static_cast<double>(longer.longest_gap) / 1000);
	CHECK(longer.longest_gap < 560000);
	s.weather = [](uint64_t now, MadeUpNetwork& n) { n.dark = now > 10000000 && now < 10300000; };
	const auto dark = run("300 ms of nothing", s, 1.7);
	CHECK(dark.longest_gap < 320000);
}

// Four pads with everything at once on one network. No pad hears another's.
void Together() {
	std::printf(" four pads at once, waveform and speaker each, 100 Mbit/s, 1 %% lost, 1 ms of unrest\n");
	Settings s {.network = {.mbit = 100, .unrest_us = 1000, .lost_single = 0.01}};
	for (uint8_t pad = 12; pad < MAX_PADS; pad++) {
		for (Stream one: {WAVEFORM, SPEAKER}) {
			one.pad = pad;
			s.streams.push_back(one);
		}
	}
	const auto h = Run(s);
	Print("all", s, h);
	CHECK(h.LeftOut() < 0.2);
}

struct Joined {
	PassThroughCipher cipher;
	DatagramEnd       host {SESSION, Side::Host, cipher}, app {SESSION, Side::App, cipher};
	Buffer            buffer {};

	Opened OpenAt(DatagramEnd& end, size_t size) {
		Opened opened;
		CHECK(size != 0 && end.Open(std::span<uint8_t>(buffer).first(size), opened));
		return opened;
	}
};

// Nothing goes to a pad that did not say that it can, and that may change at any time.
void OnlyWhatItCan() {
	Joined         j;
	const auto     felt = Made(1, 1, BytesOf(PAD_WAVEFORM_FORMAT)), spoken = Made(1, 1, BytesOf(PAD_SPEAKER_FORMAT));
	PadSoundSender waveform(PadSound::Waveform, 3, j.host), speaker(PadSound::Speaker, 3, j.host);
	const auto     feels  = [&] { return waveform.Send(0, PAD_WAVEFORM_FORMAT, felt, j.buffer) != 0; };
	const auto     speaks = [&] { return speaker.Send(0, PAD_SPEAKER_FORMAT, spoken, j.buffer) != 0; };
	const auto     says   = [&](uint8_t pad, uint32_t can) {
		// As it arrives over the connection, not as it was made.
		std::array<uint8_t, 512> message {};
		PadDescription           there;
		CHECK(ReadPadDescription(std::span<const uint8_t>(message).first(WritePadDescription(Pad(pad, can), message)), there));
		waveform.Described(there);
		speaker.Described(there);
	};
	CHECK(!feels() && !speaks());
	says(2, ~0u);
	CHECK(!feels() && !speaks());
	says(3, ~(PAD_WAVEFORM | PAD_SPEAKER | PAD_HEADPHONES)); // an app of today, and all else that there may ever be
	CHECK(!feels() && !speaks());
	says(3, PAD_WAVEFORM);
	CHECK(feels() && !speaks());
	says(3, PAD_SPEAKER);
	CHECK(!feels() && speaks());
	says(3, PAD_HEADPHONES);
	CHECK(!feels() && speaks());
	says(2, 0);
	waveform.Gone(2);
	speaker.Gone(2);
	CHECK(speaks());
	speaker.Gone(3);
	CHECK(!speaks());
	says(3, PAD_WAVEFORM | PAD_SPEAKER);
	CHECK(feels() && speaks());

	// Pieces that are not what is said of them.
	const auto sends = [&](PadSoundSender& sender, SoundFormat format, size_t size) {
		return sender.Send(0, format, std::vector<uint8_t>(size, 1), j.buffer) != 0;
	};
	CHECK(sends(waveform, PAD_WAVEFORM_FORMAT, 64) && !sends(waveform, PAD_WAVEFORM_FORMAT, 63) && !sends(waveform, PAD_WAVEFORM_FORMAT, 0));
	CHECK(!sends(waveform, {.rate = 3000, .channels = 1, .frames = 16}, 32) && sends(speaker, {.rate = 3000, .channels = 1, .frames = 16}, 32));
	CHECK(sends(waveform, {.rate = 48000, .channels = 2, .frames = 128}, 512));                                                                  // as titles have it
	CHECK(!sends(speaker, {.coding = static_cast<SoundCoding>(2), .rate = 48000, .channels = 1, .frames = 16}, 32));
	CHECK(!sends(speaker, {.rate = 0, .channels = 1, .frames = 16}, 32) && !sends(speaker, {.rate = 48000, .channels = 3, .frames = 16}, 96));
	CHECK(!sends(speaker, {.rate = 48000, .channels = 0, .frames = 16}, 0) && !sends(speaker, {.rate = 1000, .channels = 1, .frames = 23}, 46)); // longer than a piece may be
	CHECK(sends(speaker, {.rate = 48000, .channels = 1, .frames = 320}, MAX_PAD_SOUND_BYTES) && !sends(speaker, {.rate = 48000, .channels = 1, .frames = 321}, MAX_PAD_SOUND_BYTES + 2));
	CHECK(speaker.Send(0, PAD_SPEAKER_FORMAT, spoken, std::span<uint8_t>(j.buffer).first(300)) == 0); // no room
	PadSoundSender none(PadSound::Speaker, MAX_PADS, j.host);
	none.Described(Pad(MAX_PADS, ~0u));
	CHECK(!sends(none, PAD_SPEAKER_FORMAT, 512));

	// Two of the largest fit, and a reader that wants another pad's or another kind takes none.
	CHECK(sends(speaker, {.rate = 48000, .channels = 1, .frames = 320}, MAX_PAD_SOUND_BYTES));
	const size_t size = speaker.Send(0, {.rate = 48000, .channels = 1, .frames = 320}, std::vector<uint8_t>(MAX_PAD_SOUND_BYTES, 1), j.buffer);
	const auto   opened = j.OpenAt(j.app, size);
	CHECK(size > 2 * MAX_PAD_SOUND_BYTES && opened.header.kind == PadSoundKind(PadSound::Speaker, 3));
	PadSoundReceiver other(PadSound::Speaker, 4, {0, 90000}), kind(PadSound::Waveform, 3, {0, 90000}), right(PadSound::Speaker, 3, {0, 90000});
	SoundReceiver    title(1000); // the title's own sound, as builds before this one have it
	PadSoundPiece    piece;
	SoundPiece       sound;
	other.Receive(0, opened);
	kind.Receive(0, opened);
	right.Receive(0, opened);
	title.Receive(0, opened);
	CHECK(!other.Take(90000, piece) && !kind.Take(90000, piece) && !title.Take(90000, sound) && title.Counts().refused == 0 && right.Take(90000, piece));

	// A pad that cannot be: what its number would come to is another kind of another pad.
	PadSoundSender first(PadSound::Speaker, 1, j.host);
	first.Described(Pad(1, PAD_SPEAKER));
	const auto of_first = j.OpenAt(j.app, first.Send(0, PAD_SPEAKER_FORMAT, spoken, j.buffer));
	for (const uint8_t pad: {MAX_PADS, uint8_t {17}, uint8_t {33}, uint8_t {255}}) {
		PadSoundReceiver not_there(PadSound::Waveform, pad, {0, 90000});
		not_there.Receive(0, of_first);
		CHECK(!not_there.Take(0, piece) && not_there.Counts().refused == 0);
	}
	PadSoundReceiver there(PadSound::Speaker, 1, {0, 90000});
	there.Receive(0, of_first);
	CHECK(there.Take(0, piece));

	// A microphone that no PadMicrophone watches over.
	PadSoundSender hears(PadSound::Microphone, 3, j.app);
	hears.Described(Pad(3, ~0u));
	CHECK(!hears.Can() || hears.Send(0, PAD_MICROPHONE_FORMAT, spoken, j.buffer) == 0);
	CHECK(hears.Send(0, PAD_MICROPHONE_FORMAT, spoken, j.buffer) == 0);
}

// What a title hands over too much of at once does not stay late, and a pad that plays evenly gets all of it.
void AtOnce() {
	std::printf(" titles that stand still, or are faster than their samples say\n");
	struct Kind {
		const char* name;
		Stream      stream;
		uint32_t    even_again_s; // seconds after the pause
	};
	for (const auto& kind: {Kind {"waveform", WAVEFORM, 1}, Kind {"speaker", SPEAKER, 3}, Kind {"headphones", HEADPHONES, 3}}) {
		Settings   s {.streams = {kind.stream}, .block = 512, .seconds = 15};
		const auto usual = Run(s).Percent(100);
		s.pause_ms       = 43; // four of its blocks
		const auto h     = Run(s);
		std::printf("  %-10s after 43 ms of standing still later by %4.1f ms, a second later by %4.1f, then %4.1f, %4.1f, %4.1f; before %4.1f\n", kind.name, h.worst[5] / 1000.0,
		            h.worst[6] / 1000.0, h.worst[7] / 1000.0, h.worst[8] / 1000.0, h.worst[9] / 1000.0, usual / 1000.0);
		CHECK(h.worst[5] > usual + 20000 && h.worst[5 + kind.even_again_s] <= usual + 1000);
		CHECK(h.late_us.size() == h.sent);
		s        = {.streams = {kind.stream}, .slower = 1 / 1.01};
		const auto faster = Run(s);
		Print((std::string(kind.name) + ", 1 % faster").c_str(), s, faster);
		CHECK(faster.Percent(100) <= s.network.delay_us + kind.stream.waits.hold_us + 4000 && faster.LeftOut() == 0);
	}
}

// A pad that takes one piece each time it has played one, whenever that is between two pieces.
void Devices() {
	std::printf(" pads that ask once for each piece\n");
	for (const Stream& stream: {WAVEFORM, SPEAKER, HEADPHONES}) {
		const auto each_us = static_cast<uint32_t>(stream.format.frames * uint64_t {1000000} / stream.format.rate);
		for (const uint32_t pause_ms: {0u, 21u}) {
			double   most_left_out = 0;
			uint64_t most_holes    = 0;
			uint32_t latest        = 0;
			for (uint32_t from = 0; from < each_us; from += each_us / 16) {
				const auto h  = Run({.network = {.unrest_us = 500}, .streams = {stream}, .seconds = 20, .ask_us = from, .device = true, .pause_ms = pause_ms});
				most_left_out = std::max(most_left_out, h.LeftOut());
				most_holes    = std::max(most_holes, h.holes);
				latest        = std::max(latest, h.Percent(50));
			}
			std::printf("  kind %d, title stands still for %2u ms: left out %.2f %% at most, %u holes in 20 s, later by %.1f ms\n", static_cast<int>(stream.what), pause_ms, most_left_out,
			            static_cast<uint32_t>(most_holes), latest / 1000.0);
			CHECK(most_left_out < 0.4 && most_holes <= (pause_ms == 0 ? 1u : 10u));
		}
	}
}

// The other end may say anything, and a Pong may bring back a number that was never asked with.
void WrongPings() {
	Dice    dice(11);
	BestWay best;
	CHECK(!best.Trip());
	best.Note(5, 6, 0); // not asked yet
	best.Note(100000000, 1, 0); // or long ago
	CHECK(!best.Trip());
	best.Note(1000, 900, UINT64_MAX);
	CHECK(best.Trip() == 1001);
	uint64_t now = 1000;
	for (int i = 0; i < 200000; i++) {
		now += dice.Below(4000000);
		const std::array<uint64_t, 6> any {0, UINT64_MAX, uint64_t {1} << 63u, dice.Next(), now - std::min<uint64_t>(now, dice.Below(100000)), now + 1};
		best.Note(now, any[dice.Below(6)], any[dice.Below(6)]);
	}
	// And from then on the right ones count.
	for (int i = 0; i < 20; i++) {
		now += 500000;
		best.Note(now, now, now - 777);
	}
	CHECK(best.Trip() == 777);
}

// What the trips alone cannot tell from two clocks that run apart, and the pings can. Haptics come back as soon as the way is short again, and are not
// late for long however slowly it became longer.
void Ways() {
	constexpr uint32_t USUAL = 1500, MS = 1000;
	constexpr double   S     = 1e6;
	struct Way {
		const char*                       name;
		uint32_t                          seconds;
		std::function<double(double)>     longer; // by so many us, at this second
		std::function<double(double)>     back;
		double                            most_silent; // of the time in which it is no more than 25 ms longer, in per cent
	};
	const auto none  = [](double) { return 0.0; };
	const auto falls = [](double ms, double per_second) {
		return [=](double s) { return s < 60 ? 0 : s < 120 ? ms * 1000 : std::max(0.0, ms - (s - 120) * per_second) * 1000; };
	};
	const std::array<Way, 9> ways {{
	    {"60 ms, back by 0.2 ms a second", 900, falls(60, 0.2), none, 1},
	    {"60 ms, back by 0.4 ms a second", 900, falls(60, 0.4), none, 1},
	    {"60 ms, back by 3 ms a second", 900, falls(60, 3), none, 1},
	    {"20 ms at once and back, each minute", 1200, [](double s) { return s < 60 ? 0 : std::max(0.0, 20 - std::fmod(s, 60) * 0.45) * MS; }, none, 1},
	    {"10 min of 40 to 46 ms, unevenly", 1500, [](double s) { return s < 300 || s > 900 ? 0 : (43 + 3 * std::sin(s / 7) * std::sin(s / 31)) * MS; }, none, 1},
	    {"up by 0.5 ms a second, to 200", 900, [](double s) { return s < 60 ? 0 : std::min(200.0, (s - 60) * 0.5) * MS; }, none, 1},
	    {"40 ms, and 18 more little by little, again and again", 1200, [](double s) { return s < 60 ? 0 : (40 + std::fmod(s, 40) * 0.45) * MS; }, none, 1},
	    {"only the way back, 100 ms", 900, none, [](double s) { return s < 60 || s > 600 ? 0.0 : 100.0 * MS; }, 1},
	    {"both, 80 ms, back by 0.3 ms a second", 900, falls(80, 0.3), falls(80, 0.3), 1},
	}};
	std::printf(" ways that change slowly, with 1 ms of unrest and 1 %% lost\n");
	for (const auto& way: ways) {
		for (const double ppm: {-100.0, 0.0, 100.0, 700.0}) {
			Settings s {.network = {.unrest_us = 1000, .lost_single = 0.01}, .streams = {WAVEFORM}, .seconds = way.seconds, .app_ppm = ppm};
			s.weather     = [&](uint64_t now, MadeUpNetwork& n) { n.settings.delay_us = USUAL + static_cast<uint32_t>(way.longer(static_cast<double>(now) / S)); };
			s.back        = [&](uint64_t now) { return USUAL + static_cast<uint32_t>(way.back(static_cast<double>(now) / S)); };
			const auto h  = Run(s);
			uint32_t short_seconds = 0, silent = 0;
			for (uint32_t second = 1; second < way.seconds; second++) {
				const bool is_short = way.longer(second - 1) <= 25 * MS && way.longer(second) <= 25 * MS && way.longer(second + 0.999) <= 25 * MS;
				short_seconds += is_short ? 1 : 0;
				silent += is_short && h.worst[second] == 0 ? 1 : 0;
			}
			std::printf("  %-52s %5.0f ppm: %5.1f %% left out; silent for %u of %u s with a short way; the latest %.1f ms after the title\n", way.name, ppm, h.LeftOut(),
			            silent, short_seconds, h.Percent(100) / 1000.0);
			CHECK(silent * 100 <= way.most_silent * short_seconds);
			CHECK(h.Percent(100) <= USUAL + PAD_WAVEFORM_WAITS.longer_us + PAD_WAVEFORM_WAITS.late_us + 5000);
		}
	}
}

// The way gets longer and stays so. What is felt is left out rather than late, and the counts say why; as soon as the way is short again, it is there.
void LongerForGood() {
	std::printf(" the way gets longer after 10 s and stays so\n");
	constexpr uint32_t USUAL = 1500, MOST_LATE = USUAL + PAD_WAVEFORM_WAITS.longer_us + PAD_WAVEFORM_WAITS.late_us + 1000;
	const auto         run   = [](Stream stream, uint32_t seconds, double ppm, std::function<uint32_t(uint64_t)> way) {
		Settings s {.streams = {stream}, .seconds = seconds, .app_ppm = ppm};
		s.weather = [way](uint64_t now, MadeUpNetwork& n) { n.settings.delay_us = way(now); };
		return Run(s);
	};
	const auto to = [](uint32_t us, uint64_t until = UINT64_MAX) { return [=](uint64_t now) { return now > 10000000 && now < until ? us : USUAL; }; };
	const auto felt_after = [](const Heard& h, uint32_t second) {
		return std::count_if(h.worst.begin() + second, h.worst.end(), [](uint32_t worst) { return worst != 0; });
	};
	for (const uint32_t us: {25000u, 31000u}) { // still little enough
		const auto h = run(WAVEFORM, 60, 0, to(us));
		CHECK(felt_after(h, 11) == 49 && h.slow == 0 && h.LeftOut() < 1.5);
	}
	for (const double ppm: {-50.0, 0.0, 50.0}) {
		for (const uint32_t us: {61500u, 201500u}) {
			const auto h = run(WAVEFORM, 1200, ppm, to(us));
			std::printf("  to %3.0f ms, clocks apart by %3.0f ppm: %5.1f %% left out, for the way's sake %llu pieces; the latest came %.1f ms after the title\n", us / 1000.0, ppm, h.LeftOut(),
			            static_cast<unsigned long long>(h.slow), h.Percent(100) / 1000.0);
			CHECK(h.Percent(100) <= MOST_LATE && felt_after(h, 10) == 0);
			CHECK(h.slow > 1190 * 187 - 200 && h.slow <= h.too_late);
		}
	}
	{ // Little by little.
		const auto h = run(WAVEFORM, 60, 0, [](uint64_t now) { return USUAL + static_cast<uint32_t>(std::min<uint64_t>(now > 10000000 ? (now - 10000000) / 50 : 0, 200000)); });
		CHECK(h.Percent(100) <= MOST_LATE && felt_after(h, 14) == 0 && h.slow > 45 * 187);
	}
	for (const double ppm: {-50.0, 0.0, 50.0}) { // and short again
		const auto h = run(WAVEFORM, 60, ppm, to(201500, 40000000));
		CHECK(h.Percent(100) <= MOST_LATE && felt_after(h, 10) == 20 && h.longest_gap < 30300000);
	}
	{ // Again and again, with clocks that run apart: what they did while it changed does not add up.
		const auto h = run(WAVEFORM, 3600, 100, [](uint64_t now) { return now / 20000000 % 2 == 1 ? 61500 : USUAL; });
		CHECK(h.Percent(100) <= MOST_LATE && felt_after(h, 3581) == 0 && felt_after(h, 3541) == 20);
	}
	Ways();

	// What is heard follows the way.
	const auto h = run(SPEAKER, 60, 0, to(201500));
	CHECK(felt_after(h, 11) == 49 && h.slow == 0);

	// Another sender in the same connection, and a long pause: neither makes the longer way the best one.
	Joined           j;
	PadSoundReceiver receiver(PadSound::Waveform, 0, PAD_WAVEFORM_WAITS);
	PadSoundPiece    piece;
	uint64_t         now   = 1000000;
	Pings            pings(1);
	const auto       same  = [](uint64_t t) { return t; };
	const auto       feels = [&](PadSoundSender& sender, uint32_t way) {
		sender.Described(Pad(0, PAD_WAVEFORM));
		uint32_t got = 0;
		for (uint32_t i = 0; i < 200; i++) {
			now += 5333;
			if (pings.Run(now, way, 1500, 0, 0, same)) {
				receiver.BestTrip(pings.Best());
			}
			receiver.Receive(now + way, j.OpenAt(j.app, sender.Send(now, PAD_WAVEFORM_FORMAT, Made(0, i, 64), j.buffer)));
			got += receiver.Take(now + way + 7000, piece) ? 1 : 0;
		}
		now += 1000000;
		return got;
	};
	PadSoundSender first(PadSound::Waveform, 0, j.host), next(PadSound::Waveform, 0, j.host);
	CHECK(feels(first, 1500) > 190 && feels(next, 101500) == 0 && receiver.Counts().slow > 190);
	now += 60000000;
	CHECK(feels(next, 101500) == 0 && feels(next, 1500) > 190);

	// Titles have little to feel: a third of a second now and then. For half an hour with clocks that run apart, and a way that gets longer after ten minutes
	// for ten and once more at the end.
	for (const int64_t ppm: {-100, 0, 100}) {
		for (const uint64_t every_us: {3000000u, 20000000u, 90000000u}) {
			PadSoundReceiver rare(PadSound::Waveform, 0, PAD_WAVEFORM_WAITS);
			PadSoundSender   sender(PadSound::Waveform, 0, j.host);
			Pings            asked(7);
			const auto       clock = [&](uint64_t t) { return t + static_cast<uint64_t>(static_cast<int64_t>(t) * ppm / 1000000); };
			uint64_t         ping_at = 990000000;
			sender.Described(Pad(0, PAD_WAVEFORM));
			uint32_t missed = 0, late = 0;
			for (uint64_t burst = 0; burst * every_us < 1800000000; burst++) {
				const uint64_t minute = burst * every_us / 60000000;
				const bool     longer = (minute >= 10 && minute < 20) || minute >= 28;
				for (; ping_at < 1000000000 + burst * every_us; ping_at += 5000) { // they go on while there is nothing to feel
					if (asked.Run(ping_at, longer ? 61500 : 1500, 1500, 1000, 0.01, clock)) {
						rare.BestTrip(asked.Best());
					}
				}
				for (uint64_t i = 0; i < 60; i++) {
					const uint64_t at      = 1000000000 + burst * every_us + i * 5333;
					const uint64_t arrives = at + (longer ? 61500 : 1500);
					const uint64_t app     = clock(arrives);
					rare.Receive(app, j.OpenAt(j.app, sender.Send(at, PAD_WAVEFORM_FORMAT, Made(0, 1, 64), j.buffer)));
					const bool felt = rare.Take(app + 7000, piece);
					missed += !longer && !felt ? 1 : 0;
					late += longer && felt ? 1 : 0;
				}
			}
			CHECK(missed == 0 && late == 0);
		}
	}
}

// A title that has nothing to play sends silence all the time. It is not passed on, and the last sound before it is still made up for.
void Silence() {
	Joined                     j;
	PadSoundSender             sender(PadSound::Waveform, 0, j.host);
	PadSoundReceiver           receiver(PadSound::Waveform, 0, {0, 12000});
	const std::vector<uint8_t> silent(64);
	PadSoundPiece              piece;
	sender.Described(Pad(0, PAD_WAVEFORM));
	uint64_t   now  = 1000;
	const auto send = [&](std::span<const uint8_t> what) {
		now += 5333;
		return sender.Send(now, PAD_WAVEFORM_FORMAT, what, j.buffer);
	};
	const auto count = [&](int pieces) {
		int sent = 0;
		for (int i = 0; i < pieces; i++) {
			sent += send(silent) != 0 ? 1 : 0;
		}
		return sent;
	};
	CHECK(count(1000) == 1);
	send(Made(0, 0, 64));
	receiver.Receive(now, j.OpenAt(j.app, send(Made(0, 1, 64))));
	CHECK(receiver.Take(now, piece) && receiver.Take(now, piece) && !receiver.Take(now, piece));
	send(Made(0, 2, 64)); // lost
	const size_t size = send(silent);
	receiver.Receive(now, j.OpenAt(j.app, size));
	CHECK(receiver.Take(now, piece) && piece.missing == 0 && std::ranges::equal(piece.bytes, Made(0, 2, 64)) && receiver.Counts().mended == 2);
	CHECK(receiver.Take(now, piece) && count(5000) == 0);
	// After the pause it goes on with nothing missing and nothing old, and at its time.
	receiver.Receive(now + 7, j.OpenAt(j.app, send(Made(0, 3, 64))));
	CHECK(receiver.Take(now + 7, piece) && piece.missing == 0 && std::ranges::equal(piece.bytes, Made(0, 3, 64)) && !receiver.Take(now + 7, piece));
}

// Another sender, another format, a receiver that comes late, one that nobody asks.
void Changes() {
	Joined           j;
	PadSoundReceiver receiver(PadSound::Speaker, 0, {0, 10000});
	PadSoundPiece    piece;
	uint64_t         now = 0;
	const auto       plays = [&](PadSoundSender& sender, const SoundFormat& format, uint32_t pieces) {
		uint32_t good = 0;
		sender.Described(Pad(0, PAD_SPEAKER));
		now += 10000;
		for (uint32_t i = 0; i < pieces; i++) {
			now += format.frames * uint64_t {1000000} / format.rate;
			receiver.Receive(now, j.OpenAt(j.app, sender.Send(now, format, Made(0, i, BytesOf(format)), j.buffer)));
			while (receiver.Take(now, piece)) {
				good += piece.missing == 0 && piece.format == format && std::ranges::equal(piece.bytes, Made(0, i, BytesOf(format))) ? 1 : 100000;
			}
		}
		return good == pieces;
	};
	PadSoundSender first(PadSound::Speaker, 0, j.host), next(PadSound::Speaker, 0, j.host);
	CHECK(plays(first, PAD_SPEAKER_FORMAT, 500) && plays(first, PAD_HEADPHONES_FORMAT, 500) && plays(first, PAD_SPEAKER_FORMAT, 5));
	CHECK(plays(next, PAD_SPEAKER_FORMAT, 100));
	now += 10000;
	for (uint32_t i = 0; i < 100; i++) { // nobody asks: the newest are kept
		now += 1000;
		receiver.Receive(now, j.OpenAt(j.app, next.Send(now, {.rate = 48000, .channels = 1, .frames = 48}, Made(0, i, 96), j.buffer)));
	}
	const auto before = receiver.Counts();
	CHECK(before.late == 100 - PadSoundReceiver::PIECES && before.missing == 0);
	CHECK(receiver.Take(now, piece) && piece.missing == 100 - 11 && std::ranges::equal(piece.bytes, Made(0, 89, 96)));
	for (uint32_t i = 0; i < PadSoundReceiver::MOST_MISSING + 50; i++) {
		now += 1000;
		next.Send(now, {.rate = 48000, .channels = 1, .frames = 48}, Made(0, i, 96), j.buffer);
	}
	now += 1000;
	receiver.Receive(now, j.OpenAt(j.app, next.Send(now, PAD_SPEAKER_FORMAT, Made(0, 7, 512), j.buffer)));
	CHECK(receiver.Take(now, piece) && piece.missing == 0 && std::ranges::equal(piece.bytes, Made(0, 7, 512)));
}

// Cut, made longer, with something new in it, altered, and nothing but dice.
void Broken() {
	Joined         j;
	Dice           dice(3);
	PadSoundSender sender(PadSound::Speaker, 1, j.host);
	const Stream   stream {PadSound::Speaker, 1, {.rate = 48000, .channels = 1, .frames = 64}, {0, 10000}};
	sender.Described(Pad(1, PAD_SPEAKER));
	const auto fresh = [&] { return PadSoundReceiver(stream.what, stream.pad, stream.waits); };
	std::vector<uint8_t> body;
	for (uint32_t i = 0; i < 5; i++) {
		const auto opened = j.OpenAt(j.app, sender.Send(1000 + i * 1333, stream.format, Made(1, i, 128), j.buffer));
		body.assign(opened.body.begin(), opened.body.end());
	}
	uint64_t      sequence = 100;
	PadSoundPiece piece;
	const auto    refused = [&](PadSoundReceiver& at, std::span<const uint8_t> bytes, uint64_t now = 7000) {
		const uint64_t before = at.Counts().refused;
		at.Receive(now, {{SESSION, Side::Host, Channel::Sound, PadSoundKind(stream.what, stream.pad), ++sequence}, bytes});
		return at.Counts().refused != before;
	};
	const auto as_sent = [&](PadSoundReceiver& at) { // the last one, and the one before it again
		uint32_t n = 3;
		while (at.Take(7000, piece)) {
			CHECK(piece.number == n + 1 && std::ranges::equal(piece.bytes, Made(1, n, 128)));
			n++;
		}
		return n == 5;
	};
	{
		auto at = fresh();
		CHECK(!refused(at, body) && as_sent(at));
	}
	for (size_t cut = 0; cut < body.size(); cut++) {
		auto at = fresh();
		CHECK(refused(at, std::span<const uint8_t>(body).first(cut)) && !at.Take(7000, piece));
	}
	auto longer = body;
	longer.push_back(0);
	auto at = fresh();
	CHECK(refused(at, longer));
	{ // Entries of a later build, before and after what is known.
		const std::vector<uint8_t> unknown {50, 0, 3, 0, 1, 2, 3, 0x60, 0xea, 0, 0};
		for (const bool in_front: {true, false}) {
			auto newer = body;
			newer.insert(in_front ? newer.begin() + 2 : newer.end(), unknown.begin(), unknown.end());
			const size_t size = newer.size() - 2;
			newer[0]          = static_cast<uint8_t>(size);
			newer[1]          = static_cast<uint8_t>(size >> 8u);
			auto takes        = fresh();
			CHECK(!refused(takes, newer) && as_sent(takes));
		}
	}
	// Each entry has to be there but the last, and an earlier piece has to have been.
	const auto with = [&](uint32_t leave_out, uint32_t number, size_t earlier, uint8_t kept = 128) {
		std::vector<uint8_t> out(MAX_BODY);
		ByteWriter           w(out);
		WriteBlock<uint16_t>(w, [&](EntryWriter<uint16_t>& e) {
			const std::vector<uint8_t> bytes(1000, 9);
			if (leave_out != 1) {
				e.Add(1).U32(number);
			}
			if (leave_out != 2) {
				e.Add(2).U64(5000);
				w.U16(0);
			}
			if (leave_out != 3) {
				e.Add(3).U16(1);
				w.U32(48000);
				w.U8(1);
				w.U16(64);
			}
			if (leave_out != 4) {
				e.Add(4).Bytes(std::span<const uint8_t>(bytes).first(kept));
			}
			e.Add(5).Bytes(std::span<const uint8_t>(bytes).first(earlier));
		});
		out.resize(w.Written());
		auto takes = fresh();
		return !refused(takes, out);
	};
	CHECK(with(0, 9, 0) && with(0, 9, 130) && with(0, 9, 390) && with(0, 4, 390) && !with(0, 3, 390) && !with(0, 9, 129) && !with(0, 9, 0, 127));
	CHECK(!with(1, 9, 0) && !with(2, 9, 0) && !with(3, 9, 0) && !with(4, 9, 0) && !with(0, 0, 0) && !with(0, UINT32_MAX, 0) && with(0, UINT32_MAX - 1, 0));

	// Altered ones to one receiver, among good ones: whatever is handed out could have been sent, and afterwards all is well again.
	uint32_t   handed_out = 0, not_taken = 0;
	uint64_t   now = 0;
	const auto takes_all = [&](uint32_t most) {
		uint32_t taken = 0;
		uint32_t last  = 0;
		while (at.Take(now, piece)) {
			CHECK(piece.bytes.size() == BytesOf(piece.format) && piece.bytes.size() <= MAX_PAD_SOUND_BYTES && piece.format.rate >= 1000 && piece.number > last &&
			      piece.missing <= PadSoundReceiver::MOST_MISSING);
			last = piece.number;
			taken++;
		}
		CHECK(taken <= most);
		return taken;
	};
	for (uint32_t i = 0; i < 200000; i++) {
		now += 1333;
		std::vector<uint8_t> bad;
		if (i % 4 == 0) {
			bad.resize(dice.Below(static_cast<uint32_t>(i % 8 == 0 ? 60 : MAX_BODY)));
			for (auto& b: bad) {
				b = static_cast<uint8_t>(dice.Next());
			}
		} else {
			const auto opened = j.OpenAt(j.app, sender.Send(now, stream.format, Made(1, i, 128), j.buffer));
			bad.assign(opened.body.begin(), opened.body.end());
			for (uint32_t n = 1 + dice.Below(3); n > 0 && i % 4 != 3; n--) {
				bad[dice.Below(static_cast<uint32_t>(dice.Happens(0.5) ? 60 : bad.size()))] = static_cast<uint8_t>(dice.Next());
			}
		}
		not_taken += refused(at, bad, now) ? 1 : 0;
		handed_out += takes_all(PadSoundReceiver::PIECES);
	}
	CHECK(not_taken > 60000 && handed_out > 1000);
	for (uint32_t i = 0; i < 1000; i++) {
		now += 1333;
		const auto opened = j.OpenAt(j.app, sender.Send(now, stream.format, Made(1, i, 128), j.buffer));
		CHECK(!refused(at, opened.body, now));
		const uint32_t taken = takes_all(PadSoundReceiver::PIECES);
		CHECK(i < 400 || taken == 1); // as long as a wrong time counts for the fastest way
	}
	std::printf(" 200000 altered ones: %u refused, %u pieces handed out in between\n", not_taken, handed_out);
}

// Whatever crosses on the way: when all has arrived and the title does not listen, the app does not send.
void MicrophoneStops() {
	Joined                  j;
	std::array<uint8_t, 64> message {};
	const auto              says = [&](PadListener& title, uint64_t now, std::vector<MicrophoneAsk>& to_app) {
		while (const size_t size = title.Next(now, message)) {
			to_app.emplace_back();
			CHECK(ReadMicrophoneAsk(std::span<const uint8_t>(message).first(size), to_app.back()));
		}
	};
	{ // The word that it still listens is on its way while the app says that it may not, and that it may again; just then the title ends it.
		PadListener                title(0);
		PadMicrophone              pad(0, j.app);
		std::vector<MicrophoneAsk> asks;
		pad.Described(Pad(0, PAD_MICROPHONE));
		title.Described(Pad(0, PAD_MICROPHONE));
		title.Listen(true);
		says(title, 0, asks);
		CHECK(asks.size() == 1);
		pad.Asked(5000, asks.back());
		says(title, 1000000, asks);
		CHECK(asks.size() == 2);
		pad.Described(Pad(0, 0));
		pad.Described(Pad(0, PAD_MICROPHONE));
		pad.Asked(1005000, asks.back());
		CHECK(pad.On(1005000));
		title.Described(Pad(0, 0));
		title.Listen(false);
		title.Described(Pad(0, PAD_MICROPHONE));
		says(title, 1006000, asks);
		CHECK(asks.size() == 3 && !asks.back().listen);
		pad.Asked(1010000, asks.back());
		CHECK(!pad.On(1010000));
	}
	// The same with dice, each way in order and any time on its way.
	Dice     dice(11);
	uint32_t listened = 0;
	for (uint32_t round = 0; round < 3000; round++) {
		PadListener                title(0);
		PadMicrophone              pad(0, j.app);
		std::vector<MicrophoneAsk> asks;
		std::vector<uint32_t>      cans;
		size_t                     asks_there = 0, cans_there = 0;
		uint64_t                   now     = 1;
		bool                       listens = false;
		const auto                 arrive  = [&](bool all) {
			while (cans_there < cans.size() && (all || dice.Happens(0.3))) {
				title.Described(Pad(0, cans[cans_there++]));
			}
			if (all || dice.Happens(0.7)) {
				says(title, now, asks);
			}
			while (asks_there < asks.size() && (all || dice.Happens(0.3))) {
				pad.Asked(now, asks[asks_there++]);
			}
		};
		for (uint32_t step = 0; step < 40; step++) {
			now += dice.Below(400000);
			if (dice.Happens(0.4)) {
				cans.push_back(dice.Happens(0.6) ? uint32_t {PAD_MICROPHONE} : 0);
				pad.Described(Pad(0, cans.back()));
			}
			if (dice.Happens(0.3)) {
				listens = !listens;
				title.Listen(listens);
			}
			arrive(false);
		}
		arrive(true);
		CHECK(pad.On(now) == (listens && !cans.empty() && cans.back() != 0));
		listened += pad.On(now) ? 1 : 0;
	}
	CHECK(listened > 500);
}

// Another host within the three seconds: what the first one asked for does not count for it, whatever the app does with the object it has.
void AnotherHost() {
	static_assert(!std::is_copy_assignable_v<PadMicrophone> && !std::is_move_assignable_v<PadMicrophone>);
	PassThroughCipher cipher;
	DatagramEnd       to_a(1, Side::App, cipher), a(1, Side::Host, cipher), to_b(2, Side::App, cipher), b(2, Side::Host, cipher);
	Buffer            buffer {};
	Opened            opened;
	const auto        spoken = Made(0, 1, BytesOf(PAD_MICROPHONE_FORMAT));
	PadMicrophone     for_a(0, to_a), for_b(0, to_b);
	for_a.Described(Pad(0, PAD_MICROPHONE));
	for_a.Asked(1000, {0, true});
	size_t size = for_a.Send(2000, PAD_MICROPHONE_FORMAT, spoken, buffer);
	CHECK(size != 0 && a.Open(std::span<uint8_t>(buffer).first(size), opened));
	for_a.Described(Pad(0, PAD_MICROPHONE)); // for the second one's sake
	for_b.Described(Pad(0, PAD_MICROPHONE));
	for (uint64_t now = 500000; now < 5000000; now += 5333) {
		CHECK(!for_b.On(now) && for_b.Send(now, PAD_MICROPHONE_FORMAT, spoken, buffer) == 0);
		size = for_a.Send(now, PAD_MICROPHONE_FORMAT, spoken, buffer);
		CHECK(size == 0 || !b.Open(std::span<uint8_t>(buffer).first(size), opened));
	}
	for_b.Asked(5000000, {0, true});
	size = for_b.Send(5000000, PAD_MICROPHONE_FORMAT, spoken, buffer);
	CHECK(size != 0 && b.Open(std::span<uint8_t>(buffer).first(size), opened));
}

// Only from the host's start to its stop, only while the player allows it, and not for a host that says nothing any more.
void Microphones() {
	Joined        j;
	PadListener   title(2);
	PadMicrophone pad(2, j.app);
	uint64_t      now = 5000000;
	bool          cut = false; // the connection hangs
	uint32_t      messages = 0;
	std::array<uint8_t, 64> message {};
	PadSoundPiece piece;
	const auto    allows = [&](uint32_t can, uint8_t which = 2) {
		const auto description = Pad(which, can);
		pad.Described(description);
		title.Described(description);
	};
	const auto talk = [&] {
		while (const size_t size = title.Next(now, message)) {
			MicrophoneAsk ask;
			CHECK(ReadMicrophoneAsk(std::span<const uint8_t>(message).first(size), ask));
			messages++;
			if (!cut) {
				pad.Asked(now, ask);
			}
		}
	};
	// So many of the pieces that were spoken in this time left the app, and how many the title heard.
	uint32_t   spoken = 0, heard = 0;
	const auto speak = [&](uint32_t ms) {
		uint32_t left = 0;
		heard         = 0;
		for (const uint64_t until = now + ms * uint64_t {1000}; now < until; now += 1000) {
			talk();
			if (now % 5000 == 0) {
				const size_t size = pad.Send(now, {.rate = 48000, .channels = 1, .frames = 240}, Made(2, spoken++, 480), j.buffer);
				CHECK((size != 0) == pad.On(now));
				if (size != 0) {
					left++;
					title.Receive(now, j.OpenAt(j.host, size));
				}
			}
			while (title.Take(now, piece)) {
				heard++;
			}
		}
		return left;
	};
	CHECK(speak(2000) == 0);
	allows(PAD_MICROPHONE);
	CHECK(speak(2000) == 0 && messages == 0); // allowed, but nobody listens
	title.Listen(true);
	CHECK(speak(10000) == 2000 && messages == 10 && heard > 1990);
	title.Listen(false);
	CHECK(speak(5000) == 0 && messages == 11 && heard == 0);
	title.Listen(true);
	CHECK(speak(2500) == 500);
	allows(0); // the player takes it back
	CHECK(speak(5000) == 0);
	allows(PAD_MICROPHONE);
	CHECK(speak(100) == 20);
	allows(0); // and at once gives it again
	allows(PAD_MICROPHONE);
	CHECK(speak(100) == 20);
	title.Listen(false); // the title closes it and opens it: nothing of before
	title.Listen(true);
	CHECK(!title.Take(now + 12000, piece));
	allows(0, 3); // another pad
	CHECK(speak(100) == 20);
	pad.Gone(2);
	title.Gone(2);
	CHECK(speak(5000) == 0);
	allows(PAD_MICROPHONE); // another one with the same number
	CHECK(speak(100) == 20);
	cut = true;
	CHECK(speak(10000) == 580 && !pad.On(now)); // 3 s after the last word, which was 100 ms ago
	cut = false;
	CHECK(speak(2000) > 190);
	// The app said that it is not allowed, and a start was on its way.
	pad.Described(Pad(2, 0));
	pad.Asked(now, {2, true});
	CHECK(!pad.On(now) && pad.Send(now, PAD_MICROPHONE_FORMAT, Made(2, 1, 512), j.buffer) == 0);
	pad.Described(Pad(2, PAD_MICROPHONE));
	CHECK(!pad.On(now)); // only the host's next word starts it
	pad.Asked(now, {3, true});
	CHECK(!pad.On(now));
	CHECK(title.Next(now + 5000000, std::span<uint8_t>(message).first(5)) == 0 && title.Next(now + 5000000, message) != 0); // no room: it is still due

	// The message.
	for (const bool listen: {true, false}) {
		const size_t  size = WriteMicrophoneAsk({7, listen}, message);
		MicrophoneAsk back;
		const auto    in = [&](size_t count) { return std::span<const uint8_t>(message).first(count); };
		CHECK(size != 0 && ReadMicrophoneAsk(in(size), back) && back == (MicrophoneAsk {7, listen}));
		for (size_t less = 0; less < size; less++) {
			CHECK(!ReadMicrophoneAsk(in(less), back) && back == MicrophoneAsk {});
		}
		const auto good = message;
		for (size_t byte = 0; byte < size; byte++) {
			for (uint32_t value = 0; value < 256; value++) {
				message[byte] = static_cast<uint8_t>(value);
				if (ReadMicrophoneAsk(in(size), back)) {
					// All but the pad and the flag are as they were: nothing else can become a start.
					CHECK(value == good[byte] || (back.pad < MAX_PADS && (back.pad != 7 || back.listen != listen)));
				}
			}
			message = good;
		}
	}
	CHECK(WriteMicrophoneAsk({MAX_PADS, true}, message) == 0);
	const size_t only_pad = WriteControl(ControlKind::Microphone, message, [](ByteWriter& w) {
		EntryWriter<uint16_t> e(w);
		e.Add(1).U8(3);
		e.End();
	});
	MicrophoneAsk back;
	CHECK(only_pad != 0 && !ReadMicrophoneAsk(std::span<const uint8_t>(message).first(only_pad), back));
}

constexpr double PI = 3.14159265358979323846;

int16_t Sample(std::span<const uint8_t> bytes, size_t n) {
	return static_cast<int16_t>(static_cast<uint16_t>(bytes[2 * n] | bytes[2 * n + 1] << 8u));
}

// What the title's waveform is after the step to 3000 samples a second.
void Filter() {
	constexpr size_t STEP = WaveformFilter::ONE_OF;
	// The left channel out of blocks as titles have them; the right one is the same, turned over.
	const auto filtered = [](const std::vector<int16_t>& left, size_t block = 256) {
		WaveformFilter       filter;
		std::vector<int16_t> out;
		for (size_t at = 0; at < left.size(); at += block) {
			std::vector<int16_t> both;
			for (size_t i = at; i < std::min(at + block, left.size()); i++) {
				both.push_back(left[i]);
				both.push_back(static_cast<int16_t>(-1 - left[i]));
			}
			std::vector<uint8_t> piece(block / STEP * 4 + 4);
			const size_t         size = filter.Filter(both, piece);
			CHECK(size % 4 == 0 && (block % STEP != 0 || left.size() % block != 0 || size == block / STEP * 4));
			for (size_t n = 0; n < size / 2; n += 2) {
				out.push_back(Sample(piece, n));
				CHECK(std::abs(out.back() + Sample(piece, n + 1) + 1) <= 2);
			}
		}
		return out;
	};
	const auto tone = [](double hz, double strength, size_t frames, double from = 0) {
		std::vector<int16_t> samples(frames);
		for (size_t i = 0; i < frames; i++) {
			samples[i] = static_cast<int16_t>(std::lround(strength * std::sin(2 * PI * hz * (static_cast<double>(i) - from) / 48000)));
		}
		return samples;
	};

	// Tones. All that is felt stays; what 3000 samples a second cannot hold does not come back as another tone.
	const auto stays = [&](double hz) { // so much of its strength
		const auto out = filtered(tone(hz, 20000, 48000, 7.3));
		double     sum = 0;
		for (size_t n = 100; n < out.size(); n++) {
			sum += static_cast<double>(out[n]) * out[n];
		}
		return std::sqrt(2 * sum / static_cast<double>(out.size() - 100)) / 20000;
	};
	double least = 1, most = 1, back = 0, between = 0;
	for (int hz = 20; hz <= 1000; hz += 20) {
		const double part = stays(hz);
		least             = std::min(least, part);
		most              = std::max(most, part);
	}
	for (int hz = 1510; hz < 2000; hz += 20) {
		between = std::max(between, stays(hz));
	}
	for (int hz = 2000; hz < 24000; hz += hz < 4000 ? 20 : 190) {
		back = std::max(back, stays(hz));
	}
	std::printf(" filter: of tones to 1000 Hz %.1f to %.1f %% stay, of those from 1500 to 2000 Hz %.1f %% at most, of those above %.2f %%\n", least * 100, most * 100, between * 100, back * 100);
	CHECK(least > 0.97 && most < 1.01 && back < 0.0041);

	// A knock of 12 ms at 208 Hz, wherever it begins between two samples: its shape, its place in time, and nothing before or after it.
	constexpr double DELAY = WaveformFilter::DELAY_US * 0.048; // in frames of the title
	double           worst = 0, least_peak = 1;
	for (size_t begins = 4800; begins < 4816; begins++) {
		constexpr size_t LONG  = 576;
		auto             knock = tone(208, 20000, 9600, static_cast<double>(begins));
		for (size_t i = 0; i < knock.size(); i++) {
			knock[i] = i >= begins && i < begins + LONG ? knock[i] : int16_t {0};
		}
		const auto out  = filtered(knock);
		double     peak = 0;
		for (size_t n = 0; n < out.size(); n++) {
			const double at   = static_cast<double>(n * STEP) - DELAY - static_cast<double>(begins);
			const double as_it_was = at >= 0 && at < LONG ? 20000 * std::sin(2 * PI * 208 * at / 48000) : 0;
			worst                  = std::max(worst, std::abs(out[n] - as_it_was) / 20000);
			peak                   = std::max(peak, std::abs(out[n] / 20000.0));
			CHECK((at > -64 && at < LONG + 64) || out[n] == 0);
		}
		least_peak = std::min(least_peak, peak);
	}
	std::printf(" a knock of 12 ms at 208 Hz: %.1f %% of its strength, nowhere off by more than %.1f %%, %.2f ms later\n", least_peak * 100, worst * 100, WaveformFilter::DELAY_US / 1000.0);
	CHECK(least_peak > 0.95 && worst < 0.06);

	// As loud as can be, and with each sample at the end that makes the sum largest: it stops at the end and does not turn over.
	std::vector<int16_t> loud(9600, INT16_MIN);
	CHECK(filtered(loud).back() == INT16_MIN);
	WaveformFilter       one;
	std::vector<int16_t> hit(256);
	std::vector<uint8_t> piece(64);
	std::vector<bool>    up; // the weights' signs, by what becomes of single samples
	for (size_t i = 0; i < 128; i++) {
		WaveformFilter fresh;
		std::fill(hit.begin(), hit.end(), int16_t {0});
		hit[2 * i] = 32767;
		CHECK(fresh.Filter(std::span<const int16_t>(hit), piece) == 32);
		up.push_back(Sample(piece, 14) >= 0);
	}
	for (size_t i = 0; i < 128; i++) {
		hit[2 * i]     = up[i] ? INT16_MAX : INT16_MIN;
		hit[2 * i + 1] = up[i] ? INT16_MIN : INT16_MAX;
	}
	CHECK(one.Filter(hit, piece) == 32 && Sample(piece, 14) == INT16_MAX && Sample(piece, 15) == INT16_MIN);

	// Silence is silence as soon as the last sound is out, whatever that was: PadSoundSender does not send it.
	Dice                 dice(4);
	std::vector<int16_t> noise(4800);
	for (auto& sample: noise) {
		sample = static_cast<int16_t>(dice.Next());
	}
	const auto whole = filtered(noise);
	noise.resize(9600);
	const auto then_silent = filtered(noise);
	CHECK(whole.size() == 300 && std::equal(whole.begin(), whole.end(), then_silent.begin()));
	CHECK(std::all_of(then_silent.begin() + 308, then_silent.end(), [](int16_t s) { return s == 0; }) && then_silent[306] != 0);
	// Blocks of any size give the same.
	for (const size_t block: {1u, 7u, 16u, 255u, 512u, 4800u}) {
		CHECK(filtered(noise, block) == then_silent);
	}
	// No room, or half a frame: nothing was taken.
	WaveformFilter       filter;
	std::vector<uint8_t> small(64);
	const auto           samples = std::span<const int16_t>(noise);
	CHECK(filter.Filter(samples.first(512), std::span<uint8_t>(small).first(63)) == 0 && filter.Filter(samples.first(511), small) == 0 && filter.Filter({}, small) == 0);
	CHECK(filter.Filter(samples.first(512), small) == 64);
	WaveformFilter       same;
	std::vector<uint8_t> as_well(64);
	CHECK(same.Filter(samples.first(512), as_well) == 64 && as_well == small);
	// What comes out is what the sender takes.
	Joined         j;
	PadSoundSender sender(PadSound::Waveform, 0, j.host);
	sender.Described(Pad(0, PAD_WAVEFORM));
	CHECK(sender.Send(0, PAD_WAVEFORM_FORMAT, small, j.buffer) != 0);
}

} // namespace

int main() {
	OnlyWhatItCan();
	Filter();
	Silence();
	Changes();
	Broken();
	Microphones();
	MicrophoneStops();
	AnotherHost();
	Networks();
	Waits();
	Titles();
	AtOnce();
	Devices();
	WrongPings();
	LongerForGood();
	Together();
	std::printf(" memory for one kind of one pad: %zu bytes to send, %zu to receive; the filter %zu\n", sizeof(PadSoundSender), sizeof(PadSoundReceiver),
	            sizeof(WaveformFilter));
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
