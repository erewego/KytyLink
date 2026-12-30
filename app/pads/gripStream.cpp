#include "app/pads/gripStream.h"

#include "app/pads/whichPads.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint8_t SWITCH = 0x86, SOUND = 0x88;
constexpr uint8_t OFF = 1, ON = 2;
// Any of them works, and it does not matter which grip is meant: these two are the ones that were tried most.
constexpr std::array<uint8_t, GripStream::SWITCHES> CHANNELS = {2, 5};

constexpr uint16_t CABLE = 0x1302, BLUETOOTH = 0x1303, RECEIVER = 0x1304;

constexpr uint32_t FROM  = 48000; // what PieceBuffer gives
constexpr float    LEVEL    = 0.56f; // -5 dB
constexpr float    STILL_HZ = 10;    // what is slower does not move anything: 3 dB less there, and 0.3 at 40 Hz
constexpr float    FELT  = 16.0f / 32768; // twice the finest step that mu-law has

// Whether something moves in a piece of sound: an offset that stays as it is would otherwise keep the grips switched on for nothing.
struct Moves {
	float least = 2, most = -2;

	void Take(float x) {
		least = std::min(least, x);
		most  = std::max(most, x);
	}
	[[nodiscard]] bool Felt() const { return most - least > FELT; }
};

} // namespace

std::optional<GripFormat> GripFormatOf(uint16_t maker, uint16_t product, bool windows) {
	if (maker != VALVE) {
		return std::nullopt;
	}
	switch (product) {
		case CABLE: return GripFormat {8, 8000};
		case RECEIVER: return GripFormat {9, 4000};
		case BLUETOOTH: return windows ? std::optional(GripFormat {9, 4000}) : std::nullopt;
		default: return std::nullopt;
	}
}

bool IsGripReceiver(uint16_t maker, uint16_t product) {
	return maker == VALVE && product == RECEIVER;
}

// It is a row of items: one byte, whose lowest two bits say how much belongs to it, and that. Only a "report id" counts, and not a value that looks like one.
bool KnowsGripReports(std::span<const uint8_t> descriptor) {
	constexpr uint8_t REPORT_ID = 0x84, LONG = 0xfe;
	bool              switches = false, sounds = false;
	for (size_t at = 0; at + 1 < descriptor.size();) {
		const uint8_t item = descriptor[at], first = descriptor[at + 1];
		const size_t  size = (item & 3) == 3 ? 4 : item & 3;
		if ((item & 0xfc) == REPORT_ID && size != 0) {
			switches = switches || first == SWITCH;
			sounds   = sounds || first == SOUND;
		}
		at += item == LONG ? size_t {3} + first : 1 + size;
	}
	return switches && sounds;
}

// Sign, three bits for the octave, four for the place in it, and all of them turned round.
uint8_t MuLaw(float x) {
	constexpr int BIAS = 132, MOST = 32635;
	const int     whole = std::isfinite(x) ? static_cast<int>(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767.0f)) : 0;
	const int     size  = std::min(std::abs(whole), MOST) + BIAS;
	int           octave = 7;
	while (octave > 0 && size < (BIAS - 4) << octave) {
		octave--;
	}
	return static_cast<uint8_t>(~((whole < 0 ? 0x80 : 0) | octave << 4 | (size >> (octave + 3) & 0x0f)));
}

// Three times the high shelf of Robert Bristow-Johnson's "Audio EQ Cookbook", each with a third of the 15 dB and with one of the Qs of a Butterworth filter of the sixth order: as steep as it
// has to be between 500 and 800 Hz, and without a hump.
GripStream::Level::Level(uint32_t rate): m_keeps(std::exp(-2 * std::numbers::pi_v<float> * STILL_HZ / static_cast<float>(rate))) {
	constexpr float HZ = 632, DB = -5; // (half way between the two, as one hears)
	const float     a  = std::pow(10.0f, DB / 40);
	const float     w  = 2 * std::numbers::pi_v<float> * HZ / static_cast<float>(rate);
	const float     c  = std::cos(w);
	for (size_t i = 0; i < m_shelves.size(); i++) {
		const float over_q = 2 * std::sin(static_cast<float>(2 * i + 1) * std::numbers::pi_v<float> / 12);
		const float s      = std::sin(w) * over_q * std::sqrt(a);
		const float whole  = (a + 1) - (a - 1) * c + s;
		Shelf&      shelf  = m_shelves[i];
		shelf.b0           = a * ((a + 1) + (a - 1) * c + s) / whole;
		shelf.b1           = -2 * a * ((a - 1) + (a + 1) * c) / whole;
		shelf.b2           = a * ((a + 1) + (a - 1) * c - s) / whole;
		shelf.a1           = 2 * ((a - 1) - (a + 1) * c) / whole;
		shelf.a2           = ((a + 1) - (a - 1) * c - s) / whole;
	}
}

float GripStream::Level::Pass(float x) {
	m_y     = (1 + m_keeps) / 2 * (x - std::exchange(m_x, x)) + m_keeps * m_y;
	float y = LEVEL * m_y;
	for (Shelf& s: m_shelves) {
		const float in = y;
		y              = s.b0 * in + s.b1 * s.x1 + s.b2 * s.x2 - s.a1 * s.y1 - s.a2 * s.y2;
		s.x2           = std::exchange(s.x1, in);
		s.y2           = std::exchange(s.y1, y);
	}
	return y;
}

bool GripStream::Put(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece) {
	std::array<Moves, 2> sides;
	for (size_t i = 0; i + 1 < piece.size(); i += 2) {
		sides[i / 2 % 2].Take(static_cast<float>(static_cast<int16_t>(static_cast<uint16_t>(piece[i] | piece[i + 1] << 8))) / 32768);
	}
	const bool            felt = sides[0].Felt() || sides[1].Felt();
	const std::lock_guard lock(m_mutex);
	if (m_ends || IsBroken(now_us) || (!felt && !m_on && !m_wanted)) { // (silence that waited here would only make what follows late)
		return false;
	}
	m_pieces.Put(now_us, format, piece);
	if (felt) {
		m_felt_at = now_us;
		m_wanted  = true;
	}
	return felt;
}

void GripStream::Silent() {
	const std::lock_guard lock(m_mutex);
	m_pieces.Clear();
	m_wanted = false;
}

void GripStream::End() {
	const std::lock_guard lock(m_mutex);
	m_pieces.Clear();
	m_wanted = false;
	m_ends   = true;
}

void GripStream::Switch(bool on) {
	m_switch_on = on;
	m_commands  = static_cast<uint8_t>(CHANNELS.size());
}

size_t GripStream::Command(std::array<uint8_t, REPORT>& report) {
	m_commands--;
	m_command  = true;
	m_there_on = m_there_on || m_switch_on;
	return SwitchReport(m_format, m_switch_on, m_commands, report);
}

size_t GripStream::SwitchReport(GripFormat format, bool on, size_t which, std::array<uint8_t, REPORT>& report) {
	report = {SWITCH, on ? ON : OFF, CHANNELS[which], format.code};
	return 4;
}

size_t GripStream::Next(uint64_t now_us, std::array<uint8_t, REPORT>& report, uint64_t& at_us) {
	const size_t size = Make(now_us, report, at_us);
	m_given_at        = size != 0 ? now_us : 0;
	return size;
}

size_t GripStream::Make(uint64_t now_us, std::array<uint8_t, REPORT>& report, uint64_t& at_us) {
	at_us = now_us;
	if (IsBroken(now_us)) {
		if (!std::exchange(m_parts, true)) { // it may take "off" all the same, and whether it vibrates simply while it is on nobody knows
			Switch(false);
		}
		if (m_there_on && m_commands != 0) {
			return Command(report);
		}
		const std::lock_guard lock(m_mutex);
		m_commands = 0;
		m_on       = false;
		m_wanted   = false;
		m_plays    = false;
		at_us      = NEVER;
		return 0;
	}
	if (now_us < m_try_at) {
		at_us = m_try_at;
		return 0;
	}
	if (m_commands != 0) {
		return Command(report);
	}
	{
		const std::lock_guard lock(m_mutex);
		if (!m_on) {
			if (!m_wanted || m_ends) {
				at_us = NEVER;
				return 0;
			}
			m_on          = true;
			m_plays       = true;
			m_next_ns     = now_us * 1000;
			m_switched_at = now_us;
			m_in_a_row    = 0;
			m_again       = false;
			m_levels      = {Level(m_format.rate), Level(m_format.rate)};
			Switch(true);
			return Command(report);
		}
		if (m_ends || now_us >= m_felt_at + TAIL_US) {
			m_pieces.Clear();
			m_on     = false;
			m_wanted = false;
			Switch(false);
			return Command(report);
		}
	}
	if (std::exchange(m_again, false) || now_us >= m_switched_at + AGAIN_US) {
		m_switched_at = now_us;
		Switch(true);
		return Command(report);
	}
	if (now_us * 1000 < m_next_ns) {
		at_us = (m_next_ns + 999) / 1000;
		return 0;
	}
	// The controller plays them as they come: more at once, to make up for what was late, would only be a stutter.
	m_next_ns += m_period_ns;
	if (m_next_ns + 3 * m_period_ns < now_us * 1000) {
		m_next_ns = now_us * 1000 + m_period_ns;
	}
	if (++m_in_a_row >= LEAVE_OUT) {
		m_in_a_row = 0;
		at_us      = (m_next_ns + 999) / 1000;
		return 0;
	}
	if (Sound(now_us, report)) {
		const std::lock_guard lock(m_mutex);
		m_felt_at = std::max(m_felt_at, now_us);
	}
	return REPORT;
}

bool GripStream::Sound(uint64_t now_us, std::array<uint8_t, REPORT>& report) {
	const size_t                       step = FROM / m_format.rate; // what is above half the rate was taken out by the host's WaveformFilter
	std::array<float, SAMPLES * 12 * 2> from;
	const auto                         all = std::span(from).first(SAMPLES * step * 2);
	m_pieces.Take(now_us, all);
	report = {SOUND, static_cast<uint8_t>(SAMPLES)};
	std::array<Moves, 2> sides;
	for (size_t i = 0; i < SAMPLES; i++) {
		for (size_t side = 0; side < 2; side++) {
			const float x = all[i * step * 2 + side];
			sides[side].Take(x);
			report[2 + side * SAMPLES + i] = MuLaw(m_levels[side].Pass(x));
		}
	}
	return sides[0].Felt() || sides[1].Felt();
}

void GripStream::Wrote(uint64_t now_us, bool well) {
	const bool command = std::exchange(m_command, false);
	m_slow             = IsSlow(now_us);
	m_given_at         = 0;
	m_refused_at       = well ? 0 : m_refused_at != 0 ? m_refused_at : now_us;
	m_refuses          = m_refuses || (!well && now_us >= m_refused_at + MOST_REFUSED_US);
	if (!well && m_parts) {
		m_commands = 0;
	} else if (!well) {
		m_try_at = now_us + REFUSED_US;
		m_again  = m_again || !command;
		m_commands += command ? 1 : 0; // the same one again
	} else if (command && m_commands == 0 && !m_switch_on) {
		m_plays    = false;
		m_there_on = false;
	}
}

} // namespace KytyLink
