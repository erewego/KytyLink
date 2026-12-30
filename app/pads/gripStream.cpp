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
constexpr std::array<uint8_t, 2> CHANNELS = {2, 5};

constexpr uint16_t CABLE = 0x1302, BLUETOOTH = 0x1303, RECEIVER = 0x1304;

constexpr uint32_t FROM  = 48000; // what PieceBuffer gives
constexpr float    LEVEL = 0.56f; // -5 dB
constexpr float    FELT  = 16.0f / 32768; // twice the finest step that mu-law has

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

// The high shelf of Robert Bristow-Johnson's "Audio EQ Cookbook", as steep as it goes without a hump.
GripStream::Shelf::Shelf(uint32_t rate) {
	constexpr float HZ = 650, DB = -15;
	const float     a     = std::pow(10.0f, DB / 40);
	const float     w     = 2 * std::numbers::pi_v<float> * HZ / static_cast<float>(rate);
	const float     c     = std::cos(w);
	const float     s     = std::sin(w) / std::numbers::sqrt2_v<float> * 2 * std::sqrt(a);
	const float     whole = (a + 1) - (a - 1) * c + s;
	b0 = LEVEL * a * ((a + 1) + (a - 1) * c + s) / whole;
	b1 = LEVEL * -2 * a * ((a - 1) + (a + 1) * c) / whole;
	b2 = LEVEL * a * ((a + 1) + (a - 1) * c - s) / whole;
	a1 = 2 * ((a - 1) - (a + 1) * c) / whole;
	a2 = ((a + 1) - (a - 1) * c - s) / whole;
}

float GripStream::Shelf::Pass(float x) {
	const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
	x2 = std::exchange(x1, x);
	y2 = std::exchange(y1, y);
	return y;
}

bool GripStream::Put(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece) {
	bool felt = false;
	for (size_t i = 0; i + 1 < piece.size() && !felt; i += 2) {
		const auto x = static_cast<int16_t>(static_cast<uint16_t>(piece[i] | piece[i + 1] << 8));
		felt         = std::abs(int {x}) > static_cast<int>(FELT * 32768);
	}
	const std::lock_guard lock(m_mutex);
	if (m_ends || IsBroken() || (!felt && !m_on && !m_wanted)) { // (silence that waited here would only make what follows late)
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
	m_command = true;
	report = {SWITCH, m_switch_on ? ON : OFF, CHANNELS[m_commands], m_format.code};
	return 4;
}

size_t GripStream::Next(uint64_t now_us, std::array<uint8_t, REPORT>& report, uint64_t& at_us) {
	at_us = now_us;
	if (IsBroken()) {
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
			m_shelves     = {Shelf(m_format.rate), Shelf(m_format.rate)};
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
	report    = {SOUND, static_cast<uint8_t>(SAMPLES)};
	bool felt = false;
	for (size_t i = 0; i < SAMPLES; i++) {
		for (size_t side = 0; side < 2; side++) {
			const float x                    = m_shelves[side].Pass(all[i * step * 2 + side]);
			report[2 + side * SAMPLES + i] = MuLaw(x);
			felt                             = felt || std::abs(x) > FELT;
		}
	}
	return felt;
}

void GripStream::Wrote(uint64_t now_us, bool well) {
	const bool command = std::exchange(m_command, false);
	m_refused          = well ? 0 : m_refused + 1;
	if (!well) {
		m_try_at = now_us + REFUSED_US;
		m_again  = m_again || !command;
		m_commands += command ? 1 : 0; // the same one again
	} else if (command && m_commands == 0 && !m_switch_on) {
		m_plays = false;
	}
}

} // namespace KytyLink
