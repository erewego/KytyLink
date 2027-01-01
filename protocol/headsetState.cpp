#include "protocol/headsetState.h"

#include "protocol/entries.h"

#include <algorithm>

namespace KytyLink {

namespace {

enum class Item : uint16_t { Number = 1, Worn = 2, Head = 3, Seat = 4, LeftHand = 5, RightHand = 6, Gaze = 7, Lenses = 8, LeftAim = 9, RightAim = 10, HandsAre = 11 };

bool IsRight(const HeadsetState& s) {
	const auto pose = [](const std::optional<Pose>& p) { return !p || IsRight(*p); };
	return s.number != 0 && pose(s.head) && pose(s.seat_in_room) && pose(s.hands[0]) && pose(s.hands[1]) && pose(s.aims[0]) && pose(s.aims[1]) && (!s.gaze || IsDirection(*s.gaze)) &&
	       (!s.lenses || IsRight(*s.lenses));
}

} // namespace

size_t WriteHeadsetState(const HeadsetState& s, std::span<uint8_t> out) {
	if (!IsRight(s)) {
		return 0;
	}
	ByteWriter w(out);
	WriteBlock<Item>(w, [&](EntryWriter<Item>& e) {
		const auto pose = [&](Item id, const std::optional<Pose>& p) {
			if (p) {
				WritePose(*p, e.Add(id));
			}
		};
		e.Add(Item::Number).U64(s.number);
		e.Add(Item::Worn).U8(s.worn ? 1 : 0);
		pose(Item::Head, s.head);
		pose(Item::Seat, s.seat_in_room);
		pose(Item::LeftHand, s.hands[0]);
		pose(Item::RightHand, s.hands[1]);
		if (s.gaze) {
			e.Add(Item::Gaze);
			for (const float x: *s.gaze) {
				w.F32(x);
			}
		}
		if (s.lenses) {
			WriteLenses(*s.lenses, e.Add(Item::Lenses));
		}
		pose(Item::LeftAim, s.aims[0]);
		pose(Item::RightAim, s.aims[1]);
		if (s.hands_are) {
			e.Add(Item::HandsAre);
			for (const HandIs is: *s.hands_are) {
				w.U8(static_cast<uint8_t>(is));
			}
		}
	});
	return w.Ok() ? w.Written() : 0;
}

bool ReadHeadsetState(std::span<const uint8_t> in, HeadsetState& state) {
	HeadsetState s;
	const bool   ok = ReadBlock<Item>(in, [&](Item id, ByteReader& v) {
		switch (id) {
			case Item::Number: s.number = v.U64(); break;
			case Item::Worn: s.worn = v.Flag(); break;
			case Item::Head: s.head = ReadPose(v); break;
			case Item::Seat: s.seat_in_room = ReadPose(v); break;
			case Item::LeftHand: s.hands[0] = ReadPose(v); break;
			case Item::RightHand: s.hands[1] = ReadPose(v); break;
			case Item::Gaze:
				for (float& x: s.gaze.emplace()) {
					v.F32(x);
				}
				break;
			case Item::Lenses: s.lenses = ReadLenses(v); break;
			case Item::LeftAim: s.aims[0] = ReadPose(v); break;
			case Item::RightAim: s.aims[1] = ReadPose(v); break;
			case Item::HandsAre:
				for (HandIs& is: s.hands_are.emplace()) {
					is = static_cast<HandIs>(std::min(v.U8(), static_cast<uint8_t>(HandIs::Seen))); // (a later one says more than the last of these)
				}
				break;
			default: return false;
		}
		return true;
	});
	state = ok && IsRight(s) ? s : HeadsetState {};
	return ok && IsRight(s);
}

} // namespace KytyLink
