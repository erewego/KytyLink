#include "protocol/local.h"

#include "protocol/entries.h"
#include "protocol/text.h"

#include <algorithm>

namespace KytyLink {

namespace {

enum class AttachItem : uint16_t { Handed = 1, Title = 2, Name = 3, GoesOn = 4, Yields = 5 };
enum class WelcomeItem : uint16_t { Run = 1, Door = 2 };
enum class NowItem : uint16_t { Step = 1, TakesApp = 2, Headset = 3, App = 4, Device = 5, Second = 6, Watch = 7 };
enum class EndItem : uint16_t { Who = 1 };
enum class DeviceItem : uint16_t { Key = 1 };
enum class EndingItem : uint16_t { Why = 1, GoesOn = 2, Text = 3 };
enum class LeavingItem : uint16_t { Off = 1 };
enum class TakenItem : uint16_t { Number = 1 };

template <size_t N>
std::span<const uint8_t> UpToZero(const std::array<char, N>& text) {
	return {reinterpret_cast<const uint8_t*>(text.data()), static_cast<size_t>(std::find(text.begin(), text.end(), '\0') - text.begin())};
}

void ReadKeyOf(ByteReader& v, LocalKey& key) {
	const auto bytes = v.Bytes(key.size());
	std::copy(bytes.begin(), bytes.end(), key.begin());
}

bool IsRight(const Attach& a) {
	return a.handed != 0 && IsTitleId(a.title);
}
bool IsRight(const Welcome& w) {
	return w.run != 0;
}
bool IsRight(const TitleNow& n) {
	return n.step == RunStep::Loading || n.step == RunStep::Running || n.step == RunStep::Closing;
}
bool IsRight(const EndTitle& /*end*/) {
	return true;
}
bool IsRight(const LocalDevice& d) {
	return d != LocalDevice {};
}
bool IsRight(const Ending& /*ending*/) {
	return true;
}
bool IsRight(const Leaving& /*leaving*/) {
	return true;
}
bool IsRight(const Taken& t) {
	return t.number != 0;
}

template <typename Id, typename T, typename Fill>
size_t Write(LocalKind kind, const T& what, std::span<uint8_t> out, Fill fill) {
	return !IsRight(what) ? 0 : WriteControl(static_cast<ControlKind>(kind), out, [&](ByteWriter& w) {
		EntryWriter<Id> e(w);
		fill(e);
		e.End();
	});
}

template <typename Id, typename T, typename Take>
bool Read(LocalKind kind, std::span<const uint8_t> packet, T& what, Take take) {
	std::span<const uint8_t> entries;
	T                        one;
	const bool right = ReadControl(packet, static_cast<ControlKind>(kind), entries) && ReadEntries<Id>(entries, [&](Id id, ByteReader& v) { return take(one, id, v); }) && IsRight(one);
	what             = right ? one : T {};
	return right;
}

} // namespace

bool ReadLocalKind(std::span<const uint8_t> packet, LocalKind& kind) {
	ControlHead head;
	const bool  right = ReadControlHead(packet, head) && head.size == packet.size() && head.kind >= static_cast<uint16_t>(LocalKind::Attach);
	kind              = right ? static_cast<LocalKind>(head.kind) : LocalKind {0};
	return right;
}

size_t WriteAttach(const Attach& attach, std::span<uint8_t> out) {
	return Write<AttachItem>(LocalKind::Attach, attach, out, [&](auto& e) {
		e.Add(AttachItem::Handed).U16(attach.handed);
		e.Add(AttachItem::Title).Bytes(UpToZero(attach.title));
		e.Add(AttachItem::Name).Bytes(UpToZero(attach.name));
		e.Add(AttachItem::GoesOn).U8(attach.goes_on ? 1 : 0);
		if (attach.yields) {
			e.Add(AttachItem::Yields).U8(1);
		}
	});
}

bool ReadAttach(std::span<const uint8_t> packet, Attach& attach) {
	return Read<AttachItem>(LocalKind::Attach, packet, attach, [](Attach& one, AttachItem id, ByteReader& v) {
		switch (id) {
			case AttachItem::Handed: one.handed = v.U16(); break;
			case AttachItem::Title: {
				const auto bytes = v.Rest();
				if (bytes.size() < one.title.size()) { // else it stays empty, which is none
					std::copy(bytes.begin(), bytes.end(), one.title.begin());
				}
				break;
			}
			case AttachItem::Name: PlainText(v.Rest(), one.name); break;
			case AttachItem::GoesOn: one.goes_on = v.Flag(); break;
			case AttachItem::Yields: one.yields = v.Flag(); break;
			default: return false;
		}
		return true;
	});
}

size_t WriteWelcome(const Welcome& welcome, std::span<uint8_t> out) {
	return Write<WelcomeItem>(LocalKind::Welcome, welcome, out, [&](auto& e) {
		e.Add(WelcomeItem::Run).U32(welcome.run);
		e.Add(WelcomeItem::Door).U8(welcome.door ? 1 : 0);
	});
}

bool ReadWelcome(std::span<const uint8_t> packet, Welcome& welcome) {
	return Read<WelcomeItem>(LocalKind::Welcome, packet, welcome, [](Welcome& one, WelcomeItem id, ByteReader& v) {
		switch (id) {
			case WelcomeItem::Run: one.run = v.U32(); break;
			case WelcomeItem::Door: one.door = v.Flag(); break;
			default: return false;
		}
		return true;
	});
}

size_t WriteTitleNow(const TitleNow& now, std::span<uint8_t> out) {
	return Write<NowItem>(LocalKind::TitleNow, now, out, [&](auto& e) {
		e.Add(NowItem::Step).U8(static_cast<uint8_t>(now.step));
		e.Add(NowItem::TakesApp).U8(now.takes_app ? 1 : 0);
		e.Add(NowItem::Headset).U8(now.headset ? 1 : 0);
		e.Add(NowItem::App).U8(now.app || now.device ? 1 : 0);
		if (now.device) {
			e.Add(NowItem::Device).Bytes(*now.device);
		}
		if (now.second != PlaceTwo::NotOffered) {
			e.Add(NowItem::Second).U8(static_cast<uint8_t>(now.second));
		}
		if (now.watch) {
			e.Add(NowItem::Watch).U8(1);
		}
	});
}

bool ReadTitleNow(std::span<const uint8_t> packet, TitleNow& now) {
	bool       stepped = false;
	const bool right   = Read<NowItem>(LocalKind::TitleNow, packet, now, [&](TitleNow& one, NowItem id, ByteReader& v) {
		switch (id) {
			case NowItem::Step:
				one.step = static_cast<RunStep>(v.U8());
				one.step = one.step > RunStep::NoAnswer ? RunStep::Loading : one.step;
				stepped  = true;
				break;
			case NowItem::TakesApp: one.takes_app = v.Flag(); break;
			case NowItem::Headset: one.headset = v.Flag(); break;
			case NowItem::App: one.app = v.Flag(); break;
			case NowItem::Device: ReadKeyOf(v, one.device.emplace()); break;
			case NowItem::Second:
				one.second = static_cast<PlaceTwo>(v.U8());
				one.second = one.second > PlaceTwo::InVr ? PlaceTwo::NotOffered : one.second;
				break;
			case NowItem::Watch: one.watch = v.Flag(); break;
			default: return false;
		}
		return true;
	}) && stepped;
	now     = right ? now : TitleNow {};
	now.app = now.app || now.device;
	return right;
}

size_t WriteEndTitle(const EndTitle& end, std::span<uint8_t> out) {
	return Write<EndItem>(LocalKind::EndTitle, end, out, [&](auto& e) { e.Add(EndItem::Who).Bytes(UpToZero(end.who)); });
}

bool ReadEndTitle(std::span<const uint8_t> packet, EndTitle& end) {
	return Read<EndItem>(LocalKind::EndTitle, packet, end, [](EndTitle& one, EndItem id, ByteReader& v) {
		if (id != EndItem::Who) {
			return false;
		}
		PlainText(v.Rest(), one.who);
		return true;
	});
}

size_t WriteLocalDevice(LocalKind drop_or_left, const LocalDevice& device, std::span<uint8_t> out) {
	return Write<DeviceItem>(drop_or_left, device, out, [&](auto& e) { e.Add(DeviceItem::Key).Bytes(device.key); });
}

bool ReadLocalDevice(std::span<const uint8_t> packet, LocalKind drop_or_left, LocalDevice& device) {
	return Read<DeviceItem>(drop_or_left, packet, device, [](LocalDevice& one, DeviceItem id, ByteReader& v) {
		if (id != DeviceItem::Key) {
			return false;
		}
		ReadKeyOf(v, one.key);
		return true;
	});
}

size_t WriteEnding(const Ending& ending, std::span<uint8_t> out) {
	return Write<EndingItem>(LocalKind::Ending, ending, out, [&](auto& e) {
		e.Add(EndingItem::Why).U8(static_cast<uint8_t>(ending.why));
		e.Add(EndingItem::GoesOn).U8(ending.goes_on ? 1 : 0);
		e.Add(EndingItem::Text).Bytes(UpToZero(ending.text));
	});
}

bool ReadEnding(std::span<const uint8_t> packet, Ending& ending) {
	return Read<EndingItem>(LocalKind::Ending, packet, ending, [](Ending& one, EndingItem id, ByteReader& v) {
		switch (id) {
			case EndingItem::Why:
				one.why = static_cast<RunEnd>(v.U8());
				one.why = one.why > RunEnd::Stopped ? RunEnd::Unknown : one.why;
				break;
			case EndingItem::GoesOn: one.goes_on = v.Flag(); break;
			case EndingItem::Text: PlainText(v.Rest(), one.text); break;
			default: return false;
		}
		return true;
	});
}

size_t WriteLeaving(const Leaving& leaving, std::span<uint8_t> out) {
	return Write<LeavingItem>(LocalKind::Leaving, leaving, out, [&](auto& e) { e.Add(LeavingItem::Off).U8(leaving.off ? 1 : 0); });
}

bool ReadLeaving(std::span<const uint8_t> packet, Leaving& leaving) {
	return Read<LeavingItem>(LocalKind::Leaving, packet, leaving, [](Leaving& one, LeavingItem id, ByteReader& v) {
		if (id != LeavingItem::Off) {
			return false;
		}
		one.off = v.Flag();
		return true;
	});
}

size_t WriteTaken(const Taken& taken, std::span<uint8_t> out) {
	return Write<TakenItem>(LocalKind::Taken, taken, out, [&](auto& e) { e.Add(TakenItem::Number).U32(taken.number); });
}

bool ReadTaken(std::span<const uint8_t> packet, Taken& taken) {
	return Read<TakenItem>(LocalKind::Taken, packet, taken, [](Taken& one, TakenItem id, ByteReader& v) {
		if (id != TakenItem::Number) {
			return false;
		}
		one.number = v.U32();
		return true;
	});
}

} // namespace KytyLink
