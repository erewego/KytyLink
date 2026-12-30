#include "app/player/soundStore.h"

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {

constexpr double PI            = 3.14159265358979323846;
constexpr float  FOLLOWS_MS    = 500.0f; // how fast the average follows
constexpr float  MOST_FILLED_MS = 20.0f; // a longer gap is not made up: it would only be delay afterwards

double Bessel(double x) {
	double sum  = 1;
	double term = 1;
	for (int k = 1; k < 32; k++) {
		term *= (x / (2 * k)) * (x / (2 * k));
		sum += term;
	}
	return sum;
}

// 0 to 1, without a bend at either end.
float Rise(float x) {
	return 0.5f - 0.5f * std::cos(static_cast<float>(PI) * std::clamp(x, 0.0f, 1.0f));
}

float Sample(std::span<const uint8_t> piece, size_t i) {
	return static_cast<float>(static_cast<int16_t>(static_cast<uint16_t>(piece[i * 2] | piece[i * 2 + 1] << 8u))) / 32768.0f;
}

} // namespace

SoundStore::SoundStore(): m_ring(SAMPLES), m_shares(size_t {PHASES + 1} * TAPS) {
	// A sinc in Kaiser's window. In the middle of a sample it gives that sample alone.
	constexpr double BETA = 8.0;
	for (uint32_t phase = 0; phase <= PHASES; phase++) {
		const double part = static_cast<double>(phase) / PHASES;
		double       sum  = 0;
		for (int pass = 0; pass < 2; pass++) {
			for (uint32_t k = 0; k < TAPS; k++) {
				const double x      = static_cast<double>(k) - (TAPS / 2 - 1) - part;
				const double t      = x / (TAPS / 2.0);
				const double window = Bessel(BETA * std::sqrt(std::max(1 - t * t, 0.0))) / Bessel(BETA);
				const double share  = (std::fabs(x) < 1e-9 ? 1.0 : std::sin(PI * x) / (PI * x)) * window;
				if (pass == 0) {
					sum += share;
				} else {
					m_shares[size_t {phase} * TAPS + k] = static_cast<float>(share / sum);
				}
			}
		}
	}
}

void SoundStore::Stop() {
	if (m_plays) {
		m_ends      = FADE;
		m_said_last = m_said_count;
	}
	m_plays    = false;
	m_crossing = 0;
}

void SoundStore::Begin(uint32_t rate, uint32_t channels) {
	Stop();
	m_rate     = rate;
	m_channels = channels;
	m_frames   = SAMPLES / channels;
	m_end      = TAPS; // some silence before the first one, for the filter
	m_at       = TAPS;
	m_part     = 0;
	m_level    = TARGET_MS;
	m_looked   = 0;
	std::fill(m_ring.begin(), m_ring.end(), 0.0f);
}

bool SoundStore::Put(const SoundFormat& format, uint32_t missing, std::span<const uint8_t> piece) {
	const uint32_t channels = format.channels;
	const uint32_t out      = channels == 6 || channels == 8 ? channels : 2; // of any other number the first two
	if (format.coding != SoundCoding::Pcm16 || format.rate < LEAST_RATE || format.rate > MOST_RATE || channels == 0 || piece.size() < size_t {channels} * 2 ||
	    uint64_t {format.rate} * out > uint64_t {MOST_RATE} * 2) {
		return false;
	}
	if (format.rate != m_rate || out != m_channels) {
		Begin(format.rate, out);
	}
	const auto frames = static_cast<uint32_t>(std::min<size_t>(piece.size() / (size_t {channels} * 2), m_frames / 8));
	m_pieces++;
	m_missing += missing;
	if (missing != 0 && m_end > TAPS) {
		Fill(static_cast<uint32_t>(std::min<uint64_t>(uint64_t {missing} * frames, Frames(MOST_FILLED_MS))), piece, channels);
	}
	for (uint32_t i = 0; i < frames; i++) {
		float* const slot = Slot(m_end++);
		for (uint32_t c = 0; c < m_channels; c++) {
			slot[c] = Sample(piece, size_t {i} * channels + (channels > 1 ? c : 0));
		}
	}
	// Nobody has taken anything for long, a title's film standing still in a window that is moved perhaps: the newest counts.
	if (Waiting() + TAPS > m_frames / 2) {
		m_at       = m_end - Frames(TARGET_MS);
		m_crossing = 0;
		m_cut++;
	}
	return true;
}

// What came before the gap goes on backwards and becomes quiet, and what comes after it comes in the same way: both join without a step.
void SoundStore::Fill(uint32_t frames, std::span<const uint8_t> piece, uint32_t channels) {
	const auto     after = static_cast<uint32_t>(piece.size() / (size_t {channels} * 2));
	const uint32_t fade  = std::max(std::min(frames, FADE), 1u);
	const uint64_t start = m_end;
	for (uint32_t i = 0; i < frames; i++) {
		Frame now = {};
		if (i < fade) {
			const float        share  = 1 - Rise(static_cast<float>(i + 1) / static_cast<float>(fade + 1));
			const float* const before = Slot(start - 1 - i);
			for (uint32_t c = 0; c < m_channels; c++) {
				now[c] = before[c] * share;
			}
		}
		const uint32_t to_end = frames - 1 - i;
		if (to_end < fade && to_end < after) {
			const uint32_t room  = std::min(fade, after);
			const float    share = 1 - Rise(static_cast<float>(to_end + 1) / static_cast<float>(room + 1));
			for (uint32_t c = 0; c < m_channels; c++) {
				now[c] += Sample(piece, size_t {to_end} * channels + (channels > 1 ? c : 0)) * share;
			}
		}
		std::copy_n(now.begin(), m_channels, Slot(m_end++));
	}
}

SoundStore::Frame SoundStore::At(uint64_t frame, float part) const {
	const float  place = part * PHASES;
	const auto   phase = std::min(static_cast<uint32_t>(place), PHASES - 1);
	const float  between = place - static_cast<float>(phase);
	const float* a     = &m_shares[size_t {phase} * TAPS];
	const float* b     = a + TAPS;
	const uint64_t first = frame - (TAPS / 2 - 1);
	Frame        sum = {};
	for (uint32_t k = 0; k < TAPS; k++) {
		const float        share = a[k] + (b[k] - a[k]) * between;
		const float* const f     = &m_ring[(first + k) % m_frames * m_channels];
		for (uint32_t c = 0; c < m_channels; c++) {
			sum[c] += f[c] * share;
		}
	}
	return sum;
}

void SoundStore::CutTo(float ms) {
	m_from     = m_at;
	m_at       = m_end - Frames(ms);
	m_crossing = FADE;
	m_cut++;
	m_level  = ms;
	m_looked = 0;
}

void SoundStore::LookAtLevel(uint32_t frames) {
	const float waiting = Ms(Waiting());
	if (!m_plays) {
		if (waiting < TARGET_MS) {
			return;
		}
		m_at     = m_end - Frames(TARGET_MS);
		m_part   = 0;
		m_plays  = true;
		m_begins = FADE;
		m_level  = TARGET_MS;
		m_looked = 0;
		return;
	}
	m_level += (waiting - m_level) * (1 - std::exp(-Ms(frames) / FOLLOWS_MS));
	m_least = m_looked == 0 ? waiting : std::min(m_least, waiting);
	m_looked += std::max(frames, 1u);
	if (waiting > TARGET_MS + FAR_TOO_LONG_MS) {
		CutTo(TARGET_MS);
	} else if (Ms(m_looked) >= LOOK_MS) {
		m_looked = 0;
		if (m_least > TARGET_MS + TOO_LONG_MS) {
			CutTo(waiting - (m_least - TARGET_MS)); // so that the least will be the target
		}
	}
}

void SoundStore::Take(std::span<float> out) {
	const auto frames = static_cast<uint32_t>(out.size() / m_channels);
	if (m_rate != 0) {
		LookAtLevel(frames);
	}
	const double speed = 1.0 + static_cast<double>(MOST_SPEED * std::clamp((m_level - TARGET_MS) / TARGET_MS, -1.0f, 1.0f));
	const float  step  = 1.0f / static_cast<float>(2 * FADE);
	for (uint32_t i = 0; i < frames; i++) {
		Frame now = {};
		if (m_plays && m_at + TAPS / 2 >= m_end) {
			m_dry++;
			Stop();
		}
		if (m_plays) {
			now = At(m_at, static_cast<float>(m_part));
			if (m_crossing != 0) {
				const float share = Rise(static_cast<float>(m_crossing) / static_cast<float>(FADE + 1));
				const Frame old   = At(m_from, static_cast<float>(m_part));
				for (uint32_t c = 0; c < m_channels; c++) {
					now[c] = now[c] + (old[c] - now[c]) * share;
				}
				m_crossing--;
			}
			if (m_begins != 0) {
				const float share = 1 - Rise(static_cast<float>(m_begins) / static_cast<float>(FADE + 1));
				for (uint32_t c = 0; c < m_channels; c++) {
					now[c] *= share;
				}
				m_begins--;
			}
			m_part += speed;
			const auto whole = static_cast<uint64_t>(m_part);
			m_at += whole;
			m_from += whole;
			m_part -= static_cast<double>(whole);
			m_said[m_said_count++ % m_said.size()] = now;
		}
		if (m_ends != 0) { // what was said last goes on backwards and becomes quiet
			const uint32_t back  = FADE - m_ends;
			const float    share = Rise(static_cast<float>(m_ends) / static_cast<float>(FADE + 1));
			if (back < m_said_last) {
				const Frame& last = m_said[(m_said_last - 1 - back) % m_said.size()];
				for (uint32_t c = 0; c < m_channels; c++) { // (also what was said in another number of channels: what those had more is silent)
					now[c] += last[c] * share;
				}
			}
			m_ends--;
		}
		m_loud             = std::clamp(m_loud + (m_silent ? -step : step), 0.0f, 1.0f);
		for (uint32_t c = 0; c < m_channels; c++) {
			out[size_t {i} * m_channels + c] = now[c] * m_loud;
		}
	}
}

} // namespace KytyLink
