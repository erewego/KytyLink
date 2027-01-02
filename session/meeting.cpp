#include "session/meeting.h"

#include "protocol/pads.h"
#include "protocol/pictureMessages.h"
#include "protocol/sound.h"

#include <algorithm>
#include <sodium.h>

namespace KytyLink {

namespace {

constexpr uint32_t USUAL_RATE = 60000; // of an app that does not say it
constexpr uint32_t LEAST_SIZE = 16;
// What goes over the network for each 5 bytes of the coder's, with some room: heads and seals, and the coarse parts once more. PyroWave's pictures take 1.10 times their bytes,
// and 1.17 with small datagrams and many coarse parts. What was lost and is sent again comes on top.
constexpr uint64_t OF_FIVE    = 6;
constexpr uint32_t MOST_APART = 10; // so many of the title's pictures from one to the next
constexpr size_t   ROOM_BYTES   = 8;    // RoomSize, as it is sent
constexpr uint64_t USUAL_PACKET = 1000; // bytes in one of the coder's
constexpr uint32_t MOST_BYTES = MAX_PACKETS * static_cast<uint32_t>(PIECE_BYTES);

uint32_t Number(const GreetingReader& r, Capability id, uint32_t otherwise) {
	return static_cast<uint32_t>(std::min<uint64_t>(r.Number(id, otherwise), UINT32_MAX));
}

bool Has(const GreetingReader& r, Capability list, uint16_t value) {
	std::array<uint16_t, 16> values = {};
	const size_t             count  = r.List(list, values);
	return std::find(values.begin(), values.begin() + static_cast<ptrdiff_t>(count), value) != values.begin() + static_cast<ptrdiff_t>(count);
}

} // namespace

size_t WriteAppGreeting(const AppCan& can, std::span<uint8_t> out) {
	constexpr std::array CODECS  = {static_cast<uint16_t>(Codec::PyroWave1Full), static_cast<uint16_t>(Codec::PyroWave1)};
	constexpr std::array COLOURS = {static_cast<uint16_t>(Colour::Hdr10), static_cast<uint16_t>(Colour::Sdr709)};
	constexpr std::array SOUNDS  = {static_cast<uint16_t>(SoundCoding::Pcm16)};
	GreetingWriter       w(out);
	w.Text(Capability::Name, std::span(can.name).first(static_cast<size_t>(std::find(can.name.begin(), can.name.end(), '\0') - can.name.begin())));
	w.Bytes(Capability::Instance, can.instance);
	if (can.pyrowave) {
		w.List(Capability::Codecs, std::span(CODECS).subspan(can.full_colour ? 0 : 1));
	}
	w.List(Capability::Colours, std::span(COLOURS).subspan(can.hdr ? 0 : 1, (can.hdr ? 1 : 0) + (can.sdr ? 1 : 0)));
	w.Number(Capability::PictureWidth, can.width);
	w.Number(Capability::PictureHeight, can.height);
	if (can.eyes_width != 0 && can.eyes_height != 0) {
		w.Number(Capability::EyesWidth, can.eyes_width);
		w.Number(Capability::EyesHeight, can.eyes_height);
	}
	if (can.rate != 0) {
		w.Number(Capability::PictureRate, can.rate);
	}
	w.Number(Capability::PicturePieces, can.pieces);
	w.Number(Capability::PictureBytes, can.picture_bytes);
	if (can.sound) {
		w.List(Capability::SoundFormats, SOUNDS);
	}
	if (can.sound && can.sound_channels > 2) { // (one with two says nothing, as one of before)
		w.Number(Capability::SoundChannels, can.sound_channels);
	}
	w.Number(Capability::Pads, can.pads);
	if (can.player != 1) {
		w.Number(Capability::Player, can.player);
	}
	if (can.fine) { // (one without it says nothing, as one of before)
		w.Number(Capability::Fine, 1);
	}
	if (can.due_times) { // (the same)
		w.Number(Capability::DueTimes, 1);
	}
	if (can.recentres) {
		w.Number(Capability::Recentres, 1);
	}
	if (can.apart) {
		w.Number(Capability::Apart, 1);
	}
	if (can.head && can.chooses_tv) {
		w.Number(Capability::TvPicture, static_cast<uint16_t>(can.tv));
	}
	if (can.head && can.room.Is()) {
		std::array<uint8_t, ROOM_BYTES> bytes = {};
		ByteWriter                      b(bytes);
		b.U32(can.room.width_mm);
		b.U32(can.room.depth_mm);
		w.Bytes(Capability::Room, bytes);
	}
	if (can.choice != 0) {
		w.Number(Capability::Choice, can.choice);
	}
	w.Number(Capability::Head, can.head ? 1 : 0);
	w.Number(Capability::Eyes, can.eyes ? 1 : 0);
	w.Number(Capability::TwoEyes, can.two_eyes ? 1 : 0);
	w.Number(Capability::Ceiling, can.ceiling_kbit);
	w.Number(Capability::SdrWhite, can.look.white_nits);
	w.Number(Capability::Tone, static_cast<uint16_t>(can.look.tone));
	if (can.light) {
		std::array<uint8_t, SCREEN_LIGHT_BYTES> bytes = {};
		ByteWriter                              l(bytes);
		l.U32(can.light->peak);
		l.U32(can.light->frame);
		l.U32(can.light->least);
		w.Bytes(Capability::Light, bytes);
	}
	return w.Finish();
}

bool ReadAppGreeting(std::span<const uint8_t> message, const HostPlayers& players, AppCan& can) {
	GreetingReader r;
	can = {};
	if (!r.Read(message)) {
		return false;
	}
	std::span<const uint8_t> instance;
	r.Text(Capability::Name, can.name);
	if (r.Find(Capability::Instance, instance) && instance.size() == can.instance.size()) {
		std::copy(instance.begin(), instance.end(), can.instance.begin());
	}
	can.width         = Number(r, Capability::PictureWidth, 0);
	can.height        = Number(r, Capability::PictureHeight, 0);
	can.eyes_width    = Number(r, Capability::EyesWidth, 0);
	can.eyes_height   = Number(r, Capability::EyesHeight, 0);
	can.rate          = CheckedPictureRate(r.Number(Capability::PictureRate, 0));
	can.pieces        = Number(r, Capability::PicturePieces, 0);
	can.picture_bytes = Number(r, Capability::PictureBytes, 0);
	can.pyrowave      = Has(r, Capability::Codecs, static_cast<uint16_t>(Codec::PyroWave1));
	can.full_colour   = can.pyrowave && Has(r, Capability::Codecs, static_cast<uint16_t>(Codec::PyroWave1Full));
	can.sdr           = Has(r, Capability::Colours, static_cast<uint16_t>(Colour::Sdr709));
	can.hdr           = Has(r, Capability::Colours, static_cast<uint16_t>(Colour::Hdr10));
	can.sound         = Has(r, Capability::SoundFormats, static_cast<uint16_t>(SoundCoding::Pcm16));
	can.sound_channels = can.sound ? CheckedSoundChannels(r.Number(Capability::SoundChannels, 2)) : uint8_t {2};
	can.two_eyes      = Number(r, Capability::TwoEyes, 0) != 0;
	can.head          = Number(r, Capability::Head, 0) != 0;
	can.eyes          = Number(r, Capability::Eyes, 0) != 0;
	can.fine          = Number(r, Capability::Fine, 0) != 0;
	can.due_times     = Number(r, Capability::DueTimes, 0) != 0;
	can.recentres     = Number(r, Capability::Recentres, 0) != 0;
	can.apart         = Number(r, Capability::Apart, 0) != 0;
	can.chooses_tv    = can.head && r.Has(Capability::TvPicture);
	can.tv            = can.head ? CheckedTvShows(r.Number(Capability::TvPicture, 0)) : TvShows::NotSaid;
	if (std::span<const uint8_t> bytes; can.head && r.Find(Capability::Room, bytes) && bytes.size() == ROOM_BYTES) {
		ByteReader b(bytes);
		can.room.width_mm = b.U32();
		can.room.depth_mm = b.U32();
		can.room          = CheckedRoom(can.room);
	}
	can.pads          = static_cast<uint8_t>(std::min<uint32_t>(Number(r, Capability::Pads, 0), MAX_PADS));
	const uint64_t player = r.Number(Capability::Player, 1);
	can.player            = player <= 2 && players.Has(static_cast<uint8_t>(player)) ? static_cast<uint8_t>(player) : uint8_t {1};
	can.choice            = static_cast<uint32_t>(r.Number(Capability::Choice, 0));
	can.ceiling_kbit  = CheckedCeiling(r.Number(Capability::Ceiling, 0));
	const SdrLook usual;
	can.look = Checked({Number(r, Capability::SdrWhite, usual.white_nits), static_cast<ToneMapping>(std::min<uint32_t>(Number(r, Capability::Tone, 0), UINT16_MAX))});
	if (std::span<const uint8_t> bytes; r.Find(Capability::Light, bytes) && bytes.size() == SCREEN_LIGHT_BYTES) {
		ByteReader  l(bytes);
		ScreenLight light;
		light.peak  = l.U32();
		light.frame = l.U32();
		light.least = l.U32();
		can.light   = IsRight(light) ? std::optional(light) : std::nullopt;
	}
	return true;
}

bool IsGreeting(std::span<const uint8_t> message) {
	ControlHead head;
	return ReadControlHead(message, head) && head.kind == static_cast<uint16_t>(ControlKind::Greeting);
}

uint64_t UsualBytes(Colour colour, uint64_t width, uint64_t height) {
	const uint64_t bytes = width * height / 8;
	return colour == Colour::Hdr10 ? bytes + bytes / 4 : bytes;
}

uint64_t CeilingBytes(const AppCan& can) {
	return uint64_t {can.ceiling_kbit} * 125 * 5 / OF_FIVE; // kbit/s are 125 bytes
}

uint32_t NextPace(uint32_t pace, uint32_t makes) {
	return pace <= makes && uint64_t {makes} * 4 <= uint64_t {pace} * 5 ? pace : makes / 20 * 19;
}

bool Settle(const HostOffer& offer, const AppCan& can, uint32_t session, Agreement& agreement, HalfColour* half, uint32_t pace) {
	const bool     eyes = can.two_eyes && offer.eyes_width != 0;
	const uint64_t full_width = eyes ? offer.eyes_width : offer.width, full_height = eyes ? offer.eyes_height : offer.height;
	const bool     hdr = offer.colour == Colour::Hdr10 && can.hdr;
	agreement          = {};
	if (!can.pyrowave || (!hdr && !can.sdr) || full_width < LEAST_SIZE || full_height < LEAST_SIZE || can.pieces == 0) {
		return false;
	}
	const bool     apart       = eyes && can.eyes_width != 0 && can.eyes_height != 0;
	const uint32_t can_width   = apart ? can.eyes_width : can.width;
	const uint32_t can_height  = apart ? can.eyes_height : can.height;
	const uint64_t most_width  = std::min<uint64_t>(can_width != 0 ? can_width : full_width, MAX_PICTURE_SIZE);
	const uint64_t most_height = std::min<uint64_t>(can_height != 0 ? can_height : full_height, MAX_PICTURE_SIZE);
	uint64_t       width       = std::min(full_width, most_width);
	uint64_t       height      = full_height * width / full_width;
	if (height > most_height) {
		height = most_height;
		width  = full_width * height / full_height;
	}
	// The colour has half the size each way, and each eye has to have a whole number of that.
	width  = std::max<uint64_t>(width, LEAST_SIZE) & ~(eyes ? uint64_t {3} : uint64_t {1});
	height = std::max<uint64_t>(height, LEAST_SIZE) & ~uint64_t {1};
	if (width > most_width || height > most_height) {
		return false;
	}
	const uint64_t full_bytes = offer.picture_bytes != 0 ? offer.picture_bytes : UsualBytes(hdr ? Colour::Hdr10 : Colour::Sdr709, full_width, full_height);
	uint64_t       bytes      = full_bytes * (width * height) / (full_width * full_height);
	const uint32_t rate  = std::clamp(std::min(offer.rate, can.rate != 0 ? can.rate : USUAL_RATE), LEAST_PICTURE_RATE, MOST_PICTURE_RATE);
	uint32_t       every = 1; // so many of the title's pictures from one to the next
	const uint64_t each  = can.ceiling_kbit != 0 ? CeilingBytes(can) * 1000 / rate : UINT64_MAX;
	const uint64_t enough = LeastFullColourBytes(bytes);
	HalfColour     why    = HalfColour::No;
	if (!can.full_colour) {
		why = HalfColour::Wanted;
	} else if (!offer.full_colour) {
		why = HalfColour::Host;
	} else if (eyes) {
		why = HalfColour::Eyes;
	} else if (width * height > MOST_FULL_COLOUR_PIXELS) {
		why = HalfColour::Size;
	} else if (std::min(can.pieces, MAX_PACKETS) * USUAL_PACKET < enough) {
		why = HalfColour::Room;
	} else if (each < enough || (can.picture_bytes != 0 && can.picture_bytes < enough)) {
		why = HalfColour::Bitrate;
	}
	const bool full = why == HalfColour::No;
	bytes           = full ? FullColourBytes(bytes) : bytes;
	if (half != nullptr) {
		*half = why;
	}
	if (can.picture_bytes != 0) {
		bytes = std::min<uint64_t>(bytes, can.picture_bytes);
	}
	if (can.ceiling_kbit != 0) {
		const uint64_t least = std::min(width * height * LEAST_MILLIBITS / 8000, bytes);
		while (each * every < least && every < MOST_APART && rate / (every + 1) >= LEAST_PICTURE_RATE) {
			every++;
		}
		const bool slower = pace != 0 && uint64_t {pace} * 10 < uint64_t {rate / every} * 9;
		bytes             = std::min(bytes, slower ? CeilingBytes(can) * 1000 / std::max(pace, LEAST_PICTURE_RATE) : each * every);
	}
	agreement.session        = session;
	agreement.codec          = full ? Codec::PyroWave1Full : Codec::PyroWave1;
	agreement.colour         = hdr ? Colour::Hdr10 : Colour::Sdr709;
	agreement.width          = static_cast<uint32_t>(width);
	agreement.height         = static_cast<uint32_t>(height);
	agreement.eyes           = eyes;
	agreement.rate           = rate / every;
	agreement.picture_bytes  = static_cast<uint32_t>(std::clamp<uint64_t>(bytes, 1000, MOST_BYTES));
	agreement.picture_pieces = std::min(can.pieces, MAX_FACTS_PIECES + MAX_PACKETS);
	agreement.sound          = can.sound ? offer.sound : std::nullopt;
	agreement.title_hdr      = offer.title_hdr;
	agreement.title_light    = offer.title_light;
	return true;
}

size_t WriteHostGreeting(std::span<const char> name, const HostPlayers& players, std::span<uint8_t> out) {
	constexpr std::array SOUNDS = {static_cast<uint16_t>(SoundCoding::Pcm16)};
	GreetingWriter       w(out);
	w.Text(Capability::Name, name.first(static_cast<size_t>(std::find(name.begin(), name.end(), '\0') - name.begin())));
	w.List(Capability::SoundFormats, SOUNDS); // of microphones
	w.Number(Capability::Pads, MAX_PADS);
	if (players.last > 1) {
		w.Number(Capability::Player, players.last);
	}
	if (players.watch) {
		w.Number(Capability::Watch, 1);
	}
	return w.Finish();
}

HostPlayers ReadHostPlayers(std::span<const uint8_t> greeting) {
	GreetingReader r;
	if (!r.Read(greeting)) {
		return {};
	}
	return {.last = static_cast<uint8_t>(std::clamp<uint64_t>(r.Number(Capability::Player, 1), 1, UINT8_MAX)), .watch = r.Number(Capability::Watch, 0) != 0};
}

size_t WriteWay(const Address& local, uint16_t port, uint32_t session, std::span<uint8_t> out) {
	MediaWay way {.session = session, .port = port, .count = 1};
	auto&    address = way.addresses[0];
	if (local.family == Family::V4) {
		address[10] = address[11] = 0xff;
		std::copy_n(local.bytes.begin(), 4, address.begin() + 12);
	} else {
		address = local.bytes;
	}
	return WriteMediaWay(way, out);
}

bool ReadWay(std::span<const uint8_t> message, uint32_t session, uint16_t& port) {
	MediaWay way;
	if (!ReadMediaWay(message, way) || way.session != session) {
		return false;
	}
	port = way.port;
	return true;
}

AppInstance NewInstance() {
	AppInstance instance = {};
	Error       ignored;
	CryptoReady(ignored); // libsodium's first call has to be this one when there may be several threads
	randombytes_buf(instance.data(), instance.size());
	return instance;
}

} // namespace KytyLink
