#include "protocol/figures.h"

#include "protocol/entries.h"

namespace KytyLink {

namespace {

enum class Item : uint16_t { Period = 1, Shown = 2, Display = 3, Total = 4, Gap = 5, NotShown = 6, SoundGaps = 7, HeadsetFrames = 8, HeadsetPose = 9 };
enum class NetworkItem : uint16_t { Share = 1, Pictures = 2 };

constexpr uint32_t MOST_PERIOD_US = 60000000;
constexpr uint32_t MOST_COUNT     = 1000000; // of anything in that time: so that nobody who adds them up has to think about it

bool IsRight(const std::optional<Times>& t) {
	return !t || (t->middle_us <= t->worst_us && t->worst_us <= MOST_PERIOD_US);
}

bool IsRight(const AppFigures& f) {
	for (const uint32_t count: {f.shown, f.lost, f.late, f.spare, f.sound_gaps, f.headset ? f.headset->frames : 0}) {
		if (count > MOST_COUNT) {
			return false;
		}
	}
	return f.period_us != 0 && f.period_us <= MOST_PERIOD_US && f.damaged <= f.shown && f.longest_gap_us <= MOST_PERIOD_US && IsRight(f.display) && IsRight(f.total) &&
	       (!f.headset || IsRight(f.headset->pose));
}

bool IsRight(const NetworkFigures& f) {
	return f.share <= 100 && f.pictures <= MOST_COUNT && f.left_out <= MOST_COUNT;
}

} // namespace

size_t WriteAppFigures(const AppFigures& f, std::span<uint8_t> out) {
	return !IsRight(f) ? 0 : WriteControl(ControlKind::Figures, out, [&](ByteWriter& w) {
		EntryWriter<Item> e(w);
		const auto        times = [&](Item id, const std::optional<Times>& t) {
			if (t) {
				e.Add(id).U32(t->middle_us);
				w.U32(t->worst_us);
			}
		};
		e.Add(Item::Period).U32(f.period_us);
		e.Add(Item::Shown).U32(f.shown);
		w.U32(f.damaged);
		times(Item::Display, f.display);
		times(Item::Total, f.total);
		e.Add(Item::Gap).U32(f.longest_gap_us);
		e.Add(Item::NotShown).U32(f.lost);
		w.U32(f.late);
		w.U32(f.spare);
		e.Add(Item::SoundGaps).U32(f.sound_gaps);
		if (f.headset) {
			e.Add(Item::HeadsetFrames).U32(f.headset->frames);
			times(Item::HeadsetPose, f.headset->pose);
		}
		e.End();
	});
}

bool ReadAppFigures(std::span<const uint8_t> message, AppFigures& figures) {
	std::span<const uint8_t> entries;
	AppFigures               f;
	std::optional<Times>     pose;
	const bool               ok = ReadControl(message, ControlKind::Figures, entries) && ReadEntries<Item>(entries, [&](Item id, ByteReader& v) {
		const auto times = [&](std::optional<Times>& t) {
			t.emplace().middle_us = v.U32();
			t->worst_us           = v.U32();
		};
		switch (id) {
			case Item::Period: f.period_us = v.U32(); break;
			case Item::Shown:
				f.shown   = v.U32();
				f.damaged = v.U32();
				break;
			case Item::Display: times(f.display); break;
			case Item::Total: times(f.total); break;
			case Item::Gap: f.longest_gap_us = v.U32(); break;
			case Item::NotShown:
				f.lost  = v.U32();
				f.late  = v.U32();
				f.spare = v.U32();
				break;
			case Item::SoundGaps: f.sound_gaps = v.U32(); break;
			case Item::HeadsetFrames: f.headset.emplace().frames = v.U32(); break;
			case Item::HeadsetPose: times(pose); break;
			default: return false;
		}
		return true;
	});
	if (f.headset) {
		f.headset->pose = pose;
	}
	const bool right = ok && IsRight(f);
	figures          = right ? f : AppFigures {};
	return right;
}

size_t WriteNetworkFigures(const NetworkFigures& f, std::span<uint8_t> out) {
	return !IsRight(f) ? 0 : WriteControl(ControlKind::Network, out, [&](ByteWriter& w) {
		EntryWriter<NetworkItem> e(w);
		e.Add(NetworkItem::Share).U32(f.share);
		e.Add(NetworkItem::Pictures).U32(f.pictures);
		w.U32(f.left_out);
		e.End();
	});
}

bool ReadNetworkFigures(std::span<const uint8_t> message, NetworkFigures& figures) {
	std::span<const uint8_t> entries;
	NetworkFigures           f;
	const bool               ok = ReadControl(message, ControlKind::Network, entries) && ReadEntries<NetworkItem>(entries, [&](NetworkItem id, ByteReader& v) {
		switch (id) {
			case NetworkItem::Share: f.share = v.U32(); break;
			case NetworkItem::Pictures:
				f.pictures = v.U32();
				f.left_out = v.U32();
				break;
			default: return false;
		}
		return true;
	});
	const bool right = ok && IsRight(f);
	figures          = right ? f : NetworkFigures {};
	return right;
}

} // namespace KytyLink
