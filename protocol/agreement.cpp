#include "protocol/agreement.h"

#include "protocol/sound.h"

#include <algorithm>

namespace KytyLink {

namespace {

enum class Item : uint16_t { Session = 1, Coding = 2, Size = 3, Eyes = 4, Rate = 5, PictureBytes = 6, PicturePieces = 7, Sound = 8, TitleHdr = 9, TitleLight = 10 };
enum class WayItem : uint16_t { Session = 1, Port = 2, Addresses = 3 };

constexpr uint32_t LEAST_RATE = 1000; // one picture a second
constexpr uint32_t MOST_RATE  = 1000000;

bool IsRight(const SoundFormat& f) {
	const bool some = f.coding != SoundCoding {} && f.rate >= 8000 && f.rate <= 192000 && f.channels >= 1 && f.channels <= 8 && f.frames != 0;
	return some && (f.coding != SoundCoding::Pcm16 || size_t {f.frames} * f.channels * 2 <= MAX_SOUND_BYTES);
}

bool IsRight(const Agreement& a) {
	return a.session != 0 && a.codec != Codec {} && a.colour != Colour {} && a.width != 0 && a.width <= MAX_PICTURE_SIZE && a.height != 0 &&
	       a.height <= MAX_PICTURE_SIZE && a.rate >= LEAST_RATE && a.rate <= MOST_RATE && a.picture_bytes != 0 && a.picture_pieces != 0 &&
	       a.picture_pieces <= MAX_FACTS_PIECES + MAX_PACKETS && (!a.sound || IsRight(*a.sound));
}

// One that a datagram can be sent to. Not to a whole group: a wrong message must not make us call out to everyone in the network.
bool IsRight(const AddressBytes& address) {
	const auto zeros = static_cast<size_t>(std::find_if(address.begin(), address.end(), [](uint8_t b) { return b != 0; }) - address.begin());
	if (zeros == 10 && address[10] == 0xff && address[11] == 0xff) {
		return address[12] != 0 && address[12] < 224; // 224 and up: groups, and everyone
	}
	return zeros < address.size() && address[0] != 0xff;
}

bool IsRight(const MediaWay& w) {
	return w.session != 0 && w.port != 0 && w.count != 0 && w.count <= w.addresses.size() &&
	       std::all_of(w.addresses.begin(), w.addresses.begin() + w.count, [](const AddressBytes& a) { return IsRight(a); });
}

} // namespace

size_t WriteAgreement(const Agreement& a, std::span<uint8_t> out) {
	return !IsRight(a) ? 0 : WriteControl(ControlKind::Agreement, out, [&](ByteWriter& w) {
		EntryWriter<Item> e(w);
		e.Add(Item::Session).U32(a.session);
		e.Add(Item::Coding).U16(static_cast<uint16_t>(a.codec));
		w.U16(static_cast<uint16_t>(a.colour));
		e.Add(Item::Size).U32(a.width);
		w.U32(a.height);
		e.Add(Item::Eyes).U8(a.eyes ? 1 : 0);
		e.Add(Item::Rate).U32(a.rate);
		e.Add(Item::PictureBytes).U32(a.picture_bytes);
		e.Add(Item::PicturePieces).U32(a.picture_pieces);
		if (a.sound) {
			e.Add(Item::Sound).U16(static_cast<uint16_t>(a.sound->coding));
			w.U32(a.sound->rate);
			w.U8(a.sound->channels);
			w.U16(a.sound->frames);
		}
		if (a.title_hdr) {
			e.Add(Item::TitleHdr).U8(*a.title_hdr ? 1 : 0);
		}
		if (a.title_light && IsRight(*a.title_light)) {
			e.Add(Item::TitleLight).U32(a.title_light->peak);
			w.U32(a.title_light->frame);
			w.U32(a.title_light->least);
		}
		e.End();
	});
}

bool ReadAgreement(std::span<const uint8_t> message, Agreement& agreement) {
	std::span<const uint8_t> entries;
	Agreement                a;
	const bool               ok = ReadControl(message, ControlKind::Agreement, entries) && ReadEntries<Item>(entries, [&](Item id, ByteReader& v) {
		switch (id) {
			case Item::Session: a.session = v.U32(); break;
			case Item::Coding:
				a.codec  = static_cast<Codec>(v.U16());
				a.colour = static_cast<Colour>(v.U16());
				break;
			case Item::Size:
				a.width  = v.U32();
				a.height = v.U32();
				break;
			case Item::Eyes: a.eyes = v.Flag(); break;
			case Item::Rate: a.rate = v.U32(); break;
			case Item::PictureBytes: a.picture_bytes = v.U32(); break;
			case Item::PicturePieces: a.picture_pieces = v.U32(); break;
			case Item::Sound: {
				auto& s    = a.sound.emplace();
				s.coding   = static_cast<SoundCoding>(v.U16());
				s.rate     = v.U32();
				s.channels = v.U8();
				s.frames   = v.U16();
				break;
			}
			case Item::TitleHdr: a.title_hdr = v.Flag(); break;
			case Item::TitleLight: {
				ScreenLight light;
				light.peak  = v.U32();
				light.frame = v.U32();
				light.least = v.U32();
				a.title_light = IsRight(light) ? std::optional(light) : std::nullopt; // what cannot be is as if it were not said
				break;
			}
			default: return false;
		}
		return true;
	}) && IsRight(a);
	agreement = ok ? a : Agreement {};
	return ok;
}

size_t WriteMediaWay(const MediaWay& m, std::span<uint8_t> out) {
	return !IsRight(m) ? 0 : WriteControl(ControlKind::MediaWay, out, [&](ByteWriter& w) {
		EntryWriter<WayItem> e(w);
		e.Add(WayItem::Session).U32(m.session);
		e.Add(WayItem::Port).U16(m.port);
		e.Add(WayItem::Addresses);
		for (size_t i = 0; i < m.count; i++) {
			w.Bytes(m.addresses[i]);
		}
		e.End();
	});
}

bool ReadMediaWay(std::span<const uint8_t> message, MediaWay& way) {
	std::span<const uint8_t> entries;
	MediaWay                 m;
	const bool               ok = ReadControl(message, ControlKind::MediaWay, entries) && ReadEntries<WayItem>(entries, [&](WayItem id, ByteReader& v) {
		switch (id) {
			case WayItem::Session: m.session = v.U32(); break;
			case WayItem::Port: m.port = v.U16(); break;
			case WayItem::Addresses:
				for (; v.Left() != 0 && m.count < m.addresses.size(); m.count++) { // more than there is room for: some is left, and it is refused
					const auto one = v.Bytes(sizeof(AddressBytes));
					std::copy(one.begin(), one.end(), m.addresses[m.count].begin());
				}
				break;
			default: return false;
		}
		return true;
	}) && IsRight(m);
	way = ok ? m : MediaWay {};
	return ok;
}

} // namespace KytyLink
