#include "protocol/pads.h"

#include "protocol/entries.h"
#include "protocol/meanTurning.h"
#include "protocol/pose.h"
#include "protocol/text.h"

#include <algorithm>

namespace KytyLink {

namespace {

enum class About : uint16_t { Pad = 1, Usb = 2, Type = 3, Can = 4, Name = 5, Profile = 6, Way = 7, HandButtons = 8, HandFeels = 9, HandGrips = 10 };
enum class Item : uint16_t { Held = 1, Presses = 2, Sticks = 3, Triggers = 4, Grips = 5, Touches = 6, Motion = 7, Battery = 8, Heard = 9, Felt = 10, Nearness = 11, SecondStages = 12 };
enum class Effect : uint16_t { Motors = 1, Haptics = 2, LeftTrigger = 3, RightTrigger = 4, Light = 5, PlayerLights = 6, MuteLight = 7 };

constexpr uint16_t MOST_TRIGGER = 32767;
constexpr float    MOST_MOTION  = 10000; // far more than any pad's sensors can tell
constexpr float    MOST_HZ      = 20000;

bool AreRight(const std::array<uint16_t, 2>& triggers) {
	return triggers[0] <= MOST_TRIGGER && triggers[1] <= MOST_TRIGGER;
}

bool AreRight(const std::array<float, 3>& motion) {
	return std::all_of(motion.begin(), motion.end(), [](const float& x) { return IsWithin(x, -MOST_MOTION, MOST_MOTION); });
}

bool IsRight(const PadState& s) {
	return AreRight(s.triggers) && AreRight(s.grips) && AreRight(s.second_stages) && (!s.motion || (AreRight(s.motion->gyro) && AreRight(s.motion->acceleration))) &&
	       (!s.battery || s.battery->percent <= 100);
}

bool IsRight(const PadEffects& e) {
	return std::all_of(e.haptics.begin(), e.haptics.end(), [](const auto& h) { return IsWithin(h.strength, 0, 1) && IsWithin(h.hz, 0, MOST_HZ); }) &&
	       std::all_of(e.triggers.begin(), e.triggers.end(), [](const auto& t) { return t.size <= t.bytes.size(); }) &&
	       e.player_lights.value_or(0) <= MOST_PLAYER_LIGHTS && e.mute_light.value_or(MuteLight::Off) <= MuteLight::Breathing;
}

template <size_t N>
void AddText(EntryWriter<About>& e, About id, const std::array<char, N>& text) {
	const auto size = static_cast<size_t>(std::find(text.begin(), text.end(), '\0') - text.begin());
	if (size != 0) {
		e.Add(id).Bytes({reinterpret_cast<const uint8_t*>(text.data()), size});
	}
}

// Of the left and the right hand; what is 0 for both is not said.
template <typename Id>
void AddHands(ByteWriter& w, EntryWriter<Id>& e, Id id, const std::array<uint32_t, 2>& bits) {
	if (bits != std::array<uint32_t, 2> {}) {
		e.Add(id).U32(bits[0]);
		w.U32(bits[1]);
	}
}

void ReadHands(ByteReader& v, std::array<uint32_t, 2>& bits) {
	bits[0] = v.U32();
	bits[1] = v.U32();
}

} // namespace

size_t WritePadDescription(const PadDescription& pad, std::span<uint8_t> out) {
	return pad.pad >= MAX_PADS ? 0 : WriteControl(ControlKind::Pad, out, [&](ByteWriter& w) {
		EntryWriter<About> e(w);
		e.Add(About::Pad).U8(pad.pad);
		e.Add(About::Usb).U16(pad.maker);
		w.U16(pad.product);
		e.Add(About::Type).U16(pad.type);
		e.Add(About::Can).U32(pad.can);
		AddText(e, About::Name, pad.name);
		AddText(e, About::Profile, pad.profile);
		e.Add(About::Way).U16(static_cast<uint16_t>(pad.way));
		AddHands(w, e, About::HandButtons, pad.hand_buttons);
		AddHands(w, e, About::HandFeels, pad.hand_feels);
		if (pad.hand_grips != std::array<GripKind, 2> {}) {
			e.Add(About::HandGrips).U8(static_cast<uint8_t>(pad.hand_grips[0]));
			w.U8(static_cast<uint8_t>(pad.hand_grips[1]));
		}
		e.End();
	});
}

bool ReadPadDescription(std::span<const uint8_t> message, PadDescription& pad) {
	std::span<const uint8_t> entries;
	PadDescription           p;
	pad     = {};
	p.pad   = MAX_PADS; // it has to say which one
	bool ok = ReadControl(message, ControlKind::Pad, entries) && ReadEntries<About>(entries, [&](About id, ByteReader& v) {
		switch (id) {
			case About::Pad: p.pad = v.U8(); break;
			case About::Usb:
				p.maker   = v.U16();
				p.product = v.U16();
				break;
			case About::Type: p.type = v.U16(); break;
			case About::Can: p.can = v.U32(); break;
			case About::Name: PlainText(v.Rest(), p.name); break;
			case About::Profile: PlainText(v.Rest(), p.profile); break;
			case About::Way: p.way = static_cast<PadWay>(v.U16()); break;
			case About::HandButtons: ReadHands(v, p.hand_buttons); break;
			case About::HandFeels: ReadHands(v, p.hand_feels); break;
			case About::HandGrips:
				for (GripKind& grip: p.hand_grips) {
					grip = static_cast<GripKind>(v.U8());
				}
				break;
			default: return false;
		}
		return true;
	});
	ok = ok && p.pad < MAX_PADS;
	pad = ok ? p : pad;
	return ok;
}

size_t WritePadGone(uint8_t pad, std::span<uint8_t> out) {
	return pad >= MAX_PADS ? 0 : WriteControl(ControlKind::PadGone, out, [&](ByteWriter& w) {
		EntryWriter<About> e(w);
		e.Add(About::Pad).U8(pad);
		e.End();
	});
}

bool ReadPadGone(std::span<const uint8_t> message, uint8_t& pad) {
	std::span<const uint8_t> entries;
	pad = MAX_PADS;
	return ReadControl(message, ControlKind::PadGone, entries) && ReadEntries<About>(entries, [&](About id, ByteReader& v) {
		if (id != About::Pad) {
			return false;
		}
		pad = v.U8();
		return true;
	}) && pad < MAX_PADS;
}

void PadState::Set(PadButton b, bool down) {
	const auto i = static_cast<size_t>(b);
	if (i < presses.size() && down != IsHeld(b)) {
		held ^= 1u << i;
		presses[i] = static_cast<uint8_t>(presses[i] + (down ? 1 : 0));
	}
}

void PadState::SetTouch(size_t finger, bool down, uint16_t x, uint16_t y) {
	if (finger < touches.size()) {
		auto& t = touches[finger];
		t       = {down, static_cast<uint8_t>(t.count + (down && !t.down ? 1 : 0)), x, y};
	}
}

uint8_t PressesBetween(const PadState& before, const PadState& now, PadButton b) {
	const auto i = static_cast<size_t>(b);
	return i < PAD_BUTTONS ? static_cast<uint8_t>(now.presses[i] - before.presses[i]) : uint8_t {0};
}

void PadInput::Described() {
	if (!m_there) {
		m_there    = true;
		m_before   = {};
		m_now      = {};
		m_turned   = {};
		m_heard_us = 0;
	}
}

uint8_t PadInput::Touched(size_t finger) const {
	return finger < m_now.touches.size() ? static_cast<uint8_t>(m_now.touches[finger].count - m_before.touches[finger].count) : uint8_t {0};
}

bool PadInput::Receive(uint64_t now_us, const Opened& message) {
	std::span<const uint8_t> bytes;
	PadState                 state;
	uint32_t                 heard_us = 0;
	if (!m_there || !m_states.Receive(now_us, message, bytes) || !ReadPadState(bytes, state, &heard_us)) {
		return false;
	}
	if (state.motion && m_now.motion) {
		const uint32_t us = state.motion->at_us - m_now.motion->at_us; // (the clock wraps around)
		for (size_t i = 0; us <= MeanTurning::BREAK_US && i < m_turned.size(); i++) {
			m_turned[i] += static_cast<double>(state.motion->gyro[i]) * us / 1e6;
		}
	}
	m_before   = m_now;
	m_now      = state;
	m_heard_us = heard_us;
	return true;
}

bool IsMoved(const PadState& before, const PadState& now) {
	return before.held != now.held || before.presses != now.presses || before.sticks != now.sticks || before.triggers != now.triggers || before.grips != now.grips ||
	       before.second_stages != now.second_stages || before.touches != now.touches;
}

size_t WritePadState(const PadState& s, std::span<uint8_t> out, uint32_t heard_us) {
	if (!IsRight(s)) {
		return 0;
	}
	ByteWriter w(out);
	WriteBlock<Item>(w, [&](EntryWriter<Item>& e) {
		const auto two = [&](Item id, const std::array<uint16_t, 2>& values) {
			e.Add(id).U16(values[0]);
			w.U16(values[1]);
		};
		e.Add(Item::Held).U32(s.held);
		e.Add(Item::Presses).Bytes(s.presses);
		e.Add(Item::Sticks);
		for (const int16_t x: s.sticks) {
			w.U16(static_cast<uint16_t>(x));
		}
		two(Item::Triggers, s.triggers);
		two(Item::Grips, s.grips);
		e.Add(Item::Touches);
		for (const auto& t: s.touches) {
			w.U8(t.down ? 1 : 0);
			w.U8(t.count);
			w.U16(t.x);
			w.U16(t.y);
		}
		if (s.motion) {
			e.Add(Item::Motion).U32(s.motion->at_us);
			for (const auto* v: {&s.motion->gyro, &s.motion->acceleration}) {
				for (const float x: *v) {
					w.F32(x);
				}
			}
		}
		if (s.battery) {
			e.Add(Item::Battery).U8(s.battery->percent);
			w.U8(s.battery->charging ? 1 : 0);
		}
		if (heard_us != 0) {
			e.Add(Item::Heard).U32(heard_us);
		}
		AddHands(w, e, Item::Felt, s.felt);
		if (s.nearness) {
			e.Add(Item::Nearness).Bytes(*s.nearness);
		}
		if (s.second_stages != std::array<uint16_t, 2> {}) {
			two(Item::SecondStages, s.second_stages);
		}
	});
	return w.Ok() ? w.Written() : 0;
}

bool ReadPadState(std::span<const uint8_t> in, PadState& state, uint32_t* heard_us) {
	PadState   s;
	uint32_t   heard = 0;
	const bool ok = ReadBlock<Item>(in, [&](Item id, ByteReader& v) {
		const auto two = [&](std::array<uint16_t, 2>& values) {
			values[0] = v.U16();
			values[1] = v.U16();
		};
		switch (id) {
			case Item::Held: s.held = v.U32(); break;
			case Item::Presses:
				for (uint8_t& n: s.presses) {
					n = v.U8();
				}
				break;
			case Item::Sticks:
				for (int16_t& x: s.sticks) {
					x = static_cast<int16_t>(v.U16());
				}
				break;
			case Item::Triggers: two(s.triggers); break;
			case Item::Grips: two(s.grips); break;
			case Item::Touches:
				for (auto& t: s.touches) {
					t.down  = v.Flag();
					t.count = v.U8();
					t.x     = v.U16();
					t.y     = v.U16();
				}
				break;
			case Item::Motion:
				s.motion.emplace().at_us = v.U32();
				for (auto* part: {&s.motion->gyro, &s.motion->acceleration}) {
					for (float& x: *part) {
						v.F32(x);
					}
				}
				break;
			case Item::Heard: heard = v.U32(); break;
			case Item::Battery:
				s.battery.emplace().percent = v.U8();
				s.battery->charging         = v.Flag();
				break;
			case Item::Felt: ReadHands(v, s.felt); break;
			case Item::Nearness:
				for (uint8_t& how: s.nearness.emplace()) {
					how = v.U8();
				}
				break;
			case Item::SecondStages: two(s.second_stages); break;
			default: return false;
		}
		return true;
	});
	state = ok && IsRight(s) ? s : PadState {};
	if (heard_us != nullptr) {
		*heard_us = ok && IsRight(s) ? heard : 0;
	}
	return ok && IsRight(s);
}

size_t WritePadEffects(const PadEffects& effects, std::span<uint8_t> out) {
	if (!IsRight(effects)) {
		return 0;
	}
	ByteWriter w(out);
	WriteBlock<Effect>(w, [&](EntryWriter<Effect>& e) {
		e.Add(Effect::Motors).U16(effects.low_motor);
		w.U16(effects.high_motor);
		e.Add(Effect::Haptics);
		for (const auto& h: effects.haptics) {
			w.F32(h.strength);
			w.F32(h.hz);
		}
		for (size_t i = 0; i < effects.triggers.size(); i++) {
			e.Add(i == 0 ? Effect::LeftTrigger : Effect::RightTrigger).Bytes(std::span<const uint8_t>(effects.triggers[i].bytes).first(effects.triggers[i].size));
		}
		if (effects.light) {
			e.Add(Effect::Light).Bytes(*effects.light);
		}
		if (effects.player_lights) {
			e.Add(Effect::PlayerLights).U8(*effects.player_lights);
		}
		if (effects.mute_light) {
			e.Add(Effect::MuteLight).U8(static_cast<uint8_t>(*effects.mute_light));
		}
	});
	return w.Ok() ? w.Written() : 0;
}

bool ReadPadEffects(std::span<const uint8_t> in, PadEffects& effects) {
	PadEffects e;
	const bool ok = ReadBlock<Effect>(in, [&](Effect id, ByteReader& v) {
		switch (id) {
			case Effect::Motors:
				e.low_motor  = v.U16();
				e.high_motor = v.U16();
				break;
			case Effect::Haptics:
				for (auto& h: e.haptics) {
					v.F32(h.strength);
					v.F32(h.hz);
				}
				break;
			case Effect::LeftTrigger:
			case Effect::RightTrigger: {
				auto& t = e.triggers[id == Effect::LeftTrigger ? 0 : 1];
				t.size  = static_cast<uint8_t>(std::min(v.Left(), t.bytes.size())); // a longer one is refused: some of it is left
				std::ranges::copy(v.Bytes(t.size), t.bytes.begin());
				break;
			}
			case Effect::Light:
				for (uint8_t& c: e.light.emplace()) {
					c = v.U8();
				}
				break;
			case Effect::PlayerLights: e.player_lights = v.U8(); break;
			case Effect::MuteLight: // one of a later build: as the app has it
				if (const uint8_t how = v.U8(); how <= static_cast<uint8_t>(MuteLight::Breathing)) {
					e.mute_light = static_cast<MuteLight>(how);
				}
				break;
			default: return false;
		}
		return true;
	});
	effects = ok && IsRight(e) ? e : PadEffects {};
	return ok && IsRight(e);
}

} // namespace KytyLink
