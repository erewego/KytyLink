// A host without an emulator, to try the app with: moving pictures, a tone, a menu that the Start button opens, and pads that shake while their lower
// button is held. The pictures are really coded when it was built with PyroWave and there is a graphics card for it; otherwise they are made-up bytes, as
// many and as large as real ones, and no decoder makes anything of them.
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for strcpy and fopen
#endif
#include "made-up-library.h"
#include "made-up-title.h"
#include "session/announcer.h"
#include "session/calendar.h"
#include "session/hostPairing.h"
#include "session/hostSession.h"
#include "session/secretFile.h"
#include "session/titleAtService.h"
#include "transport/sleeper.h"
#ifdef KYTYLINK_MADE_UP_VIDEO
#include "made-up-video.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace KytyLink;

namespace {

constexpr char USAGE[] =
    "made_up_host --keys FOLDER [...]    waits for the app and sends to it, until Ctrl+C\n"
    "\n"
    "  --keys FOLDER       for this host's key and the devices that are paired with it; it has to be there. A new device asks for a code, which is\n"
    "                      written here. Apps find this host by themselves when it listens in a network. \"devices\", typed here, lists the\n"
    "                      paired ones, \"unpair NAME\" removes one, \"unpair\" all of them\n"
    "  --secret FILE       in place of that: both ends need the same; \"two_ends secret FILE\" makes one\n"
    "  --name TEXT         for the apps\n"
    "  --tells-at ADDRESS:PORT   only there it says where it is, UDP: for a test on one machine, and \"kytylink --asks-at\" with the same\n"
    "  --at ADDRESS:PORT   where it listens, 127.0.0.1:47800 if not said; [ADDRESS]:PORT when it is IPv6. Twice for one of each\n"
    "  --datagram-port N   UDP; if not said, the system chooses one for each app\n"
    "  --mark-video        its datagrams are marked as moving pictures (DSCP AF41)\n"
    "  --size WxH          of the title's picture, 1920x1080 if not said\n"
    "  --eyes WxH          and both eyes, for an app that shows two\n"
    "  --hdr               the picture is HDR, for an app whose screen shows that; with --hdr-turns N another way every N seconds\n"
    "  --half-colour       4:2:0 also for an app that wants full colour\n"
    "  --rate N            pictures a second, 60 if not said\n"
    "  --late N:MS         one in N pictures goes out so many ms late, as from a title that stutters\n"
    "  --bytes N           of a coded picture at that size; if not said, one bit a pixel, in HDR a quarter more. In full colour half as much again\n"
    "  --bytes-only        made-up bytes in any case\n"
    "  --seconds N         ends after that\n"
    "  --service SOCKET    where the service has its socket: while there is one, apps come from it, and this title has no door of its own\n"
    "  --title ID          and --title-name TEXT: what it is called there; --headset: it is played in one\n"
    "  --does WORD         something that a title should not do: slow, crash, memory, stop, no-answer or absent (made_up_service says what they are)\n"
    "  --trace FILE        writes there when each picture was sent: its number and NowUs\n";

constexpr SoundFormat SOUND {.frames = 120};
constexpr double      PI = 3.14159265358979323846;

std::atomic<bool> g_over {false};
std::atomic<bool> g_closed {false}; // by the service

// Where the emulator would draw over the title.
class Screen final: public PairingScreen {
public:
	void ShowCode(const char* code, const char* device, uint32_t seconds) override {
		std::printf("code %s, good for %u s\n  asked for by a device that calls itself \"%s\"\n", code, seconds, device);
		std::fflush(stdout);
	}
	void TakeAway(CodeGone why) override {
		constexpr std::array WORDS = {"it was right", "it was wrong", "nobody typed it", "it was turned away", "the device left", "it could not be saved", "it is over"};
		std::printf("the code is gone: %s\n", WORDS[static_cast<size_t>(why)]);
		std::fflush(stdout);
	}
	void Paired(const KnownDevice& device) override {
		std::printf("paired with \"%s\"\n", device.name.data());
		std::fflush(stdout);
	}
	void Unpaired(const KnownDevice& device) override {
		std::printf("unpaired by \"%s\"\n", device.name.data());
		std::fflush(stdout);
	}
};

// What the emulator's own page for this would do.
void Obey(OwnFolder& own) {
	for (std::string line; std::getline(std::cin, line);) {
		const std::lock_guard lock(own.mutex);
		if (own.Pairing() == nullptr) { // the service has the list
			continue;
		}
		HostPairing& pairing = *own.Pairing();
		while (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		if (line == "devices") {
			for (const auto& device: pairing.Devices()) {
				const int  days = DaysBetween(device.seen_s, WallSeconds());
				const auto when = device.connected ? "connected" : days < 0 ? "it is not known when it was here" : "last here " + std::to_string(days) + " days ago";
				std::printf("device \"%s\": %s\n", device.name.data(), when.c_str());
			}
			std::printf("devices: %zu\n", pairing.Devices().size());
		} else if (line.starts_with("unpair")) {
			const std::string name = line.size() > 7 ? line.substr(7) : "";
			for (const auto& device: pairing.Devices()) {
				Error error;
				if ((name.empty() || name == device.name.data()) && pairing.Remove(device.key, error)) {
					std::printf("unpaired here: \"%s\"\n", device.name.data());
				}
			}
		}
		std::fflush(stdout);
	}
}

void Play(HostSession& host) {
	constexpr size_t               BLOCK = 512;
	std::array<int16_t, BLOCK * 2> block;
	Sleeper                        sleeper;
	uint64_t                       sample = 0;
	for (uint64_t at = NowUs(); !g_over; at += BLOCK * 1000000 / SOUND.rate) {
		sleeper.Until(at);
		for (size_t i = 0; i < BLOCK; i++, sample++) {
			block[i * 2] = block[i * 2 + 1] = static_cast<int16_t>(1000 * std::sin(static_cast<double>(sample % SOUND.rate) * 440 * 2 * PI / SOUND.rate));
		}
		host.SendSound({reinterpret_cast<const uint8_t*>(block.data()), sizeof(block)});
	}
}

// The title's end of the service: who has the door, and what it says of itself.
class AtService {
public:
	std::string socket, title = "MADE00001", name = "Made-up title", does;
	bool        headset = false;

	bool Begin(TitleAtService& service, Error& error) {
		AtServiceSettings settings {.socket = socket};
		SetText(settings.attach.title, title.c_str());
		SetText(settings.attach.name, name.c_str());
		m_begin = NowUs();
		return service.Begin(settings, error);
	}
	// Whether it draws by now.
	[[nodiscard]] bool Loaded() const { return NowUs() > m_begin + (does == "slow" ? 10000000 : 1000000); }
	void               Step(TitleAtService& service, HostSession& host, OwnFolder& own, const std::filesystem::path& folder, const std::array<Address, 2>& doors, PairingScreen& screen, const char* host_name) {
		const uint64_t now = NowUs();
#ifndef _WIN32
		if (now > m_begin + 5000000) {
			if (does == "crash") {
				std::raise(SIGKILL);
			} else if (does == "memory") {
				std::_Exit(12);
			} else if (does == "stop") {
				std::raise(SIGSTOP);
			}
		}
#endif
		service.Say({.step = Loaded() ? RunStep::Running : RunStep::Loading, .takes_app = now > m_begin + (does == "slow" ? 3000000 : 300000), .headset = headset, .second = headset ? PlaceTwo::InVr : PlaceTwo::Free, .watch = true});
		if (LibraryText who; service.Asked(who)) {
			std::printf("closed by \"%s\"\n", who.data());
			std::fflush(stdout);
			g_closed = does != "no-answer";
			g_over   = g_over || g_closed;
		}
		const auto state = service.Now();
		if (state != m_state) {
			std::printf("the service: %s\n", state == TitleAtService::State::Alone ? "there is none" : state == TitleAtService::State::Attached ? "it is there" : state == TitleAtService::State::Waits ? "gone for a moment" : "switched off");
			std::fflush(stdout);
			m_state = state;
			m_try   = now;
		}
		Error error;
		if (state == TitleAtService::State::Alone && !m_door && now >= m_try) {
			m_try  = now + 1000000;
			m_door = own.Take(folder, host_name, screen, error) && host.Listen(doors, own.Pairing(), error);
			std::printf("it has the door%s%s\n", m_door ? "" : " not: ", m_door ? "" : error.Text());
			std::fflush(stdout);
		} else if (state == TitleAtService::State::Attached && own.Pairing() != nullptr) {
			host.Listen({}, nullptr, error);
			own.Leave();
			m_door = false;
		}
	}

private:
	TitleAtService::State m_state = TitleAtService::State::Attached;
	uint64_t              m_begin = 0, m_try = 0;
	bool                  m_door = false;
};

// The title's picture.
class Pictures {
public:
	PictureFacts facts;

	explicit Pictures(bool bytes_only) {
#ifdef KYTYLINK_MADE_UP_VIDEO
		m_real = !bytes_only && m_coder.Begin();
#else
		(void)bytes_only;
#endif
		std::printf("%s\n", m_real ? "the pictures are coded by PyroWave" : "the pictures are made-up bytes");
	}
	// False: there is none to send now.
	bool Next(const PictureWanted& wanted, CoderOutput& out) {
		if (!m_real) {
			out   = m_bytes.Next(wanted);
			facts = m_bytes.facts;
			return true;
		}
#ifdef KYTYLINK_MADE_UP_VIDEO
		if (wanted.width != m_width || wanted.height != m_height || wanted.eyes != m_eyes || wanted.colour != m_colour || wanted.codec != m_codec) {
			Make(wanted);
		}
		if (m_round.empty()) {
			return false;
		}
		const auto& one = m_round[m_at++ % m_round.size()];
		facts           = one.facts;
		facts.frame     = m_at;
		out             = {.bytes = one.bytes, .packets = one.packets, .coarse = one.coarse};
		return true;
#else
		return false;
#endif
	}
	// How it went. The session cuts packets that are too large for the way, but not without end: then they are made anew, small enough. Not at once, because
	// in the first moment every way is taken for a narrow one.
	void Sent(PictureSent how, [[maybe_unused]] const PictureWanted& wanted) {
		m_refused = how == PictureSent::NoRoom ? m_refused + 1 : 0;
#ifdef KYTYLINK_MADE_UP_VIDEO
		if (m_real && m_refused == REFUSED && wanted.most_packet < m_packet) {
			m_packet  = wanted.most_packet;
			m_width   = 0;
			m_refused = 0;
		}
#endif
		if (m_refused == REFUSED) {
			std::printf("the pictures have too many packets for this app or this network\n");
			std::fflush(stdout);
			m_refused = 0;
		}
	}

private:
	static constexpr uint32_t REFUSED = 60; // in a row

	MadeUpPictures m_bytes;
	uint32_t       m_refused = 0;
	bool           m_real    = false;
#ifdef KYTYLINK_MADE_UP_VIDEO
	struct Coded {
		PictureFacts             facts;
		std::vector<uint8_t>     bytes;
		std::vector<PacketPlace> packets;
		uint32_t                 coarse = 0;
	};
	// Drawing them takes longer than a refresh, so a second of them is made first and goes round and round. When the network gives less than was asked, they
	// do not become smaller as the emulator's do.
	void Make(const PictureWanted& wanted) {
		m_width  = wanted.width;
		m_height = wanted.height;
		m_eyes   = wanted.eyes;
		m_colour = wanted.colour;
		m_codec  = wanted.codec;
		m_round.clear();
		const bool hdr = wanted.colour == Colour::Hdr10;
		std::printf("making pictures of %ux%u%s%s, with packets of %u bytes\n", wanted.width, wanted.height, hdr ? " in HDR" : "", IsFullColour(m_codec) ? " in full colour" : "", m_packet);
		std::fflush(stdout);
		const MadeUpVideo video {.width = wanted.eyes ? wanted.width / 2 : wanted.width, .height = wanted.height, .eyes = wanted.eyes, .full = IsFullColour(m_codec), .hdr = hdr};
		for (uint32_t i = 0; i < 60 && !g_over; i++) {
			MadeUpPicture picture;
			if (!m_coder.Make(video, i, wanted.bytes, picture, m_packet)) {
				std::printf("the graphics card did not make it\n");
				m_round.clear();
				return;
			}
			auto& one = m_round.emplace_back(Coded {.facts = picture.facts, .bytes = {}, .packets = {}, .coarse = picture.coarse});
			for (const auto& p: picture.packets) {
				one.packets.push_back({static_cast<uint32_t>(one.bytes.size()), static_cast<uint32_t>(p.size())});
				one.bytes.insert(one.bytes.end(), p.begin(), p.end());
			}
		}
	}

	MadeUpCoder        m_coder;
	std::vector<Coded> m_round;
	uint32_t           m_at     = 0;
	uint32_t           m_packet = PIECE_BYTES; // at most
	uint32_t           m_width  = 0;
	uint32_t           m_height = 0;
	bool               m_eyes   = false;
	Colour             m_colour = Colour::Sdr709;
	Codec              m_codec  = Codec::PyroWave1;
#endif
};

// What the emulator would do with the pads and its menu.
class Answers {
public:
	explicit Answers(HostSession& host): m_host(host) {}

	void Step() {
		const uint64_t now = NowUs();
		for (uint8_t i = 0; i < MAX_PADS; i++) {
			HostPad pad;
			auto&   before = m_pads[i];
			if (!m_host.Pads().Look(now, i, pad)) {
				before = {};
				continue;
			}
			if (pad.plugged != before.plugged) {
				before.state = {};
			}
			if (pad.described != before.described) {
				std::printf("pad %u: %s (%04x:%04x), can %x\n", static_cast<unsigned>(i), pad.about.name.data(), pad.about.maker, pad.about.product, pad.about.can);
			}
			for (uint8_t b = 0; b < PAD_BUTTONS; b++) {
				if (const auto count = PressesBetween(before.state, pad.state, static_cast<PadButton>(b)); count != 0) {
					std::printf("pad %u: button %u pressed%s\n", static_cast<unsigned>(i), static_cast<unsigned>(b), count > 1 ? " more than once" : "");
					m_open = static_cast<PadButton>(b) == PadButton::Start ? !m_open : m_open;
				}
			}
			const uint16_t motor = pad.state.IsHeld(PadButton::South) ? 30000 : 0;
			m_host.Pads().SetEffects(now, i, {.low_motor = motor, .high_motor = motor});
			before = pad;
		}
		if (m_open) {
			m_menu.Step();
			if (m_host.SetOverlay(m_menu.Bar(true)) == OverlayTaken::Whole) {
				m_host.SetOverlay(m_menu.Whole(true));
			}
		} else if (m_shown) {
			m_open_again = m_host.SetOverlay({}) == OverlayTaken::Later;
		}
		m_shown = m_open || std::exchange(m_open_again, false);
	}

private:
	HostSession&                  m_host;
	std::array<HostPad, MAX_PADS> m_pads;
	MadeUpMenu                    m_menu;
	bool                          m_open       = false;
	bool                          m_shown      = false;
	bool                          m_open_again = false; // it was not taken away yet
};

// What the emulator would tell its title.
void TellCovered(HostSession& host, bool& covered) {
	if (const bool now = host.Status().covered; now != std::exchange(covered, now)) {
		std::printf("%s\n", now ? "something of the app's system lies over the title" : "nothing lies over the title any more");
		std::fflush(stdout);
	}
}

void Tell(HostSession& host, uint32_t& connection) {
	const auto s = host.Status();
	if (s.connection != connection) {
		if (s.connection != 0) {
			std::printf("%s is here: %ux%u%s, %u pictures/s, and wants %.2f at most%s\n", s.app.name[0] != '\0' ? s.app.name.data() : "an app", s.agreed.width, s.agreed.height,
			            s.agreed.eyes ? " for both eyes" : "", s.agreed.rate / 1000, s.app.rate / 1000.0, s.app.player == 2 ? ", as player 2" : s.app.player == 0 ? ", to watch" : "");
		} else {
			std::printf("it is gone: %s\n", s.last.text[0] != '\0' ? s.last.text.data() : s.last.reason == CloseReason::Left ? "it left" : s.last.reason == CloseReason::Unpaired ? "it is not paired any more" : "it was lost");
		}
		connection = s.connection;
	} else if (s.connection != 0) {
		std::printf("%u pictures, %u left out, %u not whole, %.1f Mbit/s (%s), trip %.2f ms\n", s.pictures, s.left_out, s.not_whole, s.kbit / 1000.0, s.rate.data(),
		            s.trip_us / 1000.0);
	}
	std::fflush(stdout);
}

bool ReadSize(const char* text, uint32_t& width, uint32_t& height) {
	char* end = nullptr;
	width     = static_cast<uint32_t>(std::strtoul(text, &end, 10));
	height    = *end == 'x' ? static_cast<uint32_t>(std::strtoul(end + 1, &end, 10)) : 0;
	return *end == '\0' && width >= 16 && height >= 16 && width <= MAX_PICTURE_SIZE && height <= MAX_PICTURE_SIZE;
}

} // namespace

int main(int argc, char** argv) {
	HostSettings settings;
	HostOffer    offer {.width = 1920, .height = 1080, .full_colour = true, .sound = SOUND};
	settings.players = {.last = 2, .watch = true};
	std::string  secret, keys, trace, name = "Made-up host";
	AtService    at_service;
	Address      tells_at;
	uint32_t     rate = 60, seconds = 0, turns = 0, late_one = 0, late_ms = 0;
	bool         understood = true, bytes_only = false;
	for (int i = 1; i < argc; i += 2) {
		const std::string word  = argv[i];
		if (word == "--bytes-only") {
			bytes_only = true;
			i--;
			continue;
		}
		if (word == "--headset") {
			at_service.headset = true;
			i--;
			continue;
		}
		if (word == "--mark-video") {
			settings.marked = true;
			continue;
		}
		if (word == "--half-colour") {
			offer.full_colour = false;
			i--;
			continue;
		}
		if (word == "--hdr") {
			offer.colour = Colour::Hdr10;
			i--;
			continue;
		}
		const char*       value = i + 1 < argc ? argv[i + 1] : "";
		const auto        number = [&](uint32_t least, uint32_t most) {
			const auto n = static_cast<uint32_t>(std::strtoul(value, nullptr, 10));
			understood   = understood && n >= least && n <= most;
			return n;
		};
		if (word == "--secret") {
			secret = value;
		} else if (word == "--keys") {
			keys = value;
		} else if (word == "--name") {
			name = value;
		} else if (word == "--service") {
			at_service.socket = value;
		} else if (word == "--title") {
			at_service.title = value;
		} else if (word == "--title-name") {
			at_service.name = value;
		} else if (word == "--does") {
			at_service.does = value;
		} else if (word == "--tells-at") {
			understood = understood && ReadAddress(value, tells_at);
		} else if (word == "--trace") {
			trace = value;
		} else if (word == "--at") {
			Address at;
			understood                                             = understood && ReadAddress(value, at);
			settings.doors[at.family == Family::V6 ? 1 : 0] = at;
		} else if (word == "--datagram-port") {
			settings.datagram_port = static_cast<uint16_t>(number(1, 65535));
		} else if (word == "--size") {
			understood = understood && ReadSize(value, offer.width, offer.height);
		} else if (word == "--eyes") {
			understood = understood && ReadSize(value, offer.eyes_width, offer.eyes_height);
		} else if (word == "--rate") {
			rate = number(1, 240);
		} else if (word == "--late") {
			char* end  = nullptr;
			late_one   = static_cast<uint32_t>(std::strtoul(value, &end, 10));
			late_ms    = *end == ':' ? static_cast<uint32_t>(std::strtoul(end + 1, &end, 10)) : 0;
			understood = understood && *end == '\0' && late_one != 0 && late_ms != 0 && late_ms <= 1000;
		} else if (word == "--hdr-turns") {
			turns        = number(1, 3600);
			offer.colour = Colour::Hdr10;
		} else if (word == "--bytes") {
			offer.picture_bytes = number(2000, 20000000);
		} else if (word == "--seconds") {
			seconds = number(1, 86400);
		} else {
			understood = false;
		}
	}
	if (!understood || (secret.empty() && keys.empty())) {
		std::printf("%s", USAGE);
		return 2;
	}
	if (settings.doors[0].family == Family::None && settings.doors[1].family == Family::None) {
		settings.doors[0] = Address::Loopback(Family::V4, DEFAULT_PORT);
	}
	std::snprintf(settings.name.data(), settings.name.size(), "%s", name.c_str());
	offer.rate = rate * 1000;
	Error          error;
	Screen         screen;
	OwnFolder      own;
	TitleAtService service;
	HostSession    host;
	Announcer      announcer;
	const auto     doors = settings.doors;
	const auto     folder = std::filesystem::path(keys);
	std::signal(SIGINT, [](int) { g_over = true; });
	std::signal(SIGTERM, [](int) { g_over = true; });
	if (at_service.does == "absent") {
		for (Sleeper sleeper; !g_over;) {
			sleeper.Until(NowUs() + 100000);
		}
		return 0;
	}
	if (!at_service.socket.empty()) {
		if (!at_service.Begin(service, error)) {
			std::printf("%s\n", error.Text());
			return 1;
		}
		settings.service = &service;
		settings.doors   = {}; // Step opens them when there is no service
	} else if (!keys.empty()) {
		if (!own.Take(folder, name.c_str(), screen, error)) {
			std::printf("%s\n", error.Text());
			return 1;
		}
		settings.pairing = own.Pairing();
	}
	if ((!secret.empty() && !ReadSecretFile(secret, settings.secret, error)) || !host.Begin(settings, offer, error)) {
		std::printf("%s\n", error.Text());
		return 1;
	}
	for (size_t i = 0; i < settings.doors.size(); i++) {
		if (host.Door(i).family != Family::None) {
			std::printf("waits at %s\n", AddressText(host.Door(i)).data());
		}
	}
	// On the loopback nobody could come to where it calls them.
	const auto calls = [&](const Address& at) { return at.family != Family::None && at.bytes != Address::Loopback(at.family, 0).bytes; };
	if (own.Pairing() != nullptr && (tells_at.family != Family::None || calls(settings.doors[0]) || calls(settings.doors[1]))) {
		const Address door = host.Door(settings.doors[0].family != Family::None ? 0 : 1);
		if (!announcer.Begin({.key = own.Pairing()->Shown(), .name = settings.name, .port = door.port, .only = tells_at}, error)) {
			std::printf("apps do not find it: %s\n", error.Text());
		}
	}
	std::fflush(stdout);
	std::FILE* const traced = !trace.empty() ? std::fopen(trace.c_str(), "wb") : nullptr;
#ifdef SIGTTIN
	std::signal(SIGTTIN, SIG_IGN); // in the background nothing can be typed, and that is no reason to stop
#endif
	if (!keys.empty()) {
		std::thread(Obey, std::ref(own)).detach();
	}

	std::thread    sound([&] { Play(host); });
	Sleeper        sleeper;
	Pictures       pictures(bytes_only);
	Answers        answers(host);
	uint32_t       connection = 0;
	const uint64_t begin      = NowUs();
	uint64_t       tell_at    = begin;
	uint32_t       count      = 0;
	bool           covered    = false;
	for (uint64_t at = begin; !g_over && (seconds == 0 || NowUs() < begin + seconds * uint64_t {1000000}); at += 1000000 / rate) {
		const bool     late   = late_one != 0 && ++count % late_one == 0;
		const uint64_t now    = sleeper.Until(late ? at + uint64_t {late_ms} * 1000 : at);
		const bool     hdr    = (now - begin) / 1000000 / std::max(turns, 1u) % 2 == 0;
		if (const auto colour = hdr ? Colour::Hdr10 : Colour::Sdr709; turns != 0 && colour != offer.colour) {
			offer.colour = colour;
			host.Offer(offer);
		}
		if (settings.service != nullptr) {
			at_service.Step(service, host, own, folder, doors, screen, name.c_str());
			if (!at_service.Loaded()) {
				continue;
			}
		}
		const auto     wanted = host.NextPicture(now);
		if (CoderOutput coded; wanted.connection != 0 && pictures.Next(wanted, coded)) {
			const uint64_t begun = NowUs();
			if (wanted.due_times) { // (one that --late holds up was due before that)
				pictures.facts.due_us = static_cast<uint32_t>(at);
			}
			const auto     how   = host.SendPicture(begun, wanted, pictures.facts, {}, coded);
			pictures.Sent(how, wanted);
			if (how == PictureSent::Yes && traced != nullptr) {
				std::fprintf(traced, "%llu %llu\n", static_cast<unsigned long long>(pictures.facts.frame), static_cast<unsigned long long>(begun));
			}
		}
		answers.Step();
		TellCovered(host, covered);
		if (now >= tell_at) {
			tell_at += 1000000;
			Tell(host, connection);
		}
	}
	g_over = true;
	sound.join();
	announcer.End();
	host.End();
	service.End({.why = g_closed ? RunEnd::Asked : RunEnd::Quit});
	if (traced != nullptr) {
		std::fclose(traced);
	}
	std::fflush(stdout);
	std::_Exit(0); // somebody may still wait for what is typed
}
