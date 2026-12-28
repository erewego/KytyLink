#include "protocol/waveformFilter.h"

#include "protocol/bytes.h"

#include <algorithm>

namespace KytyLink {

namespace {

// A low-pass filter as in any textbook: sin(x)/x, faded out at both ends with Kaiser's window. A longer one would cut off more sharply and delay more.
constexpr double PI         = 3.14159265358979323846;
constexpr double RATE       = 48000;
constexpr double CUT_OFF_HZ = 1450; // half as strong
constexpr double WINDOW     = 4.5;  // Kaiser's beta
constexpr int    ONE        = 32768;

// Both as their power series, since the library's functions are not for the compiler to work out.
constexpr double SinOverX(double x) {
	double sum = 1, term = 1;
	for (int k = 1; k < 40; k++) {
		term *= -x * x / (2 * k * (2 * k + 1));
		sum += term;
	}
	return sum;
}
constexpr double Bessel0(double x_squared) {
	double sum = 1, term = 1;
	for (int k = 1; k < 30; k++) {
		term *= x_squared / (4.0 * k * k);
		sum += term;
	}
	return sum;
}

template <size_t TAPS>
constexpr std::array<int16_t, TAPS> Weights() {
	std::array<double, TAPS> exact {};
	double                   all = 0;
	for (size_t i = 0; i < TAPS; i++) {
		const double from_middle = static_cast<double>(i) - (TAPS - 1) / 2.0;
		const double part        = from_middle / ((TAPS - 1) / 2.0);
		exact[i]                 = SinOverX(2 * PI * CUT_OFF_HZ / RATE * from_middle) * Bessel0(WINDOW * WINDOW * (1 - part * part));
		all += exact[i];
	}
	std::array<int16_t, TAPS> weights {};
	int                       left = ONE;
	for (size_t i = 0; i < TAPS; i++) {
		const double w = exact[i] / all * ONE;
		weights[i]     = static_cast<int16_t>(w < 0 ? w - 0.5 : w + 0.5);
		left -= weights[i];
	}
	// What rounding left over, to the two in the middle: together they are exactly ONE.
	weights[TAPS / 2 - 1] = static_cast<int16_t>(weights[TAPS / 2 - 1] + left / 2);
	weights[TAPS / 2]     = static_cast<int16_t>(weights[TAPS / 2] + left - left / 2);
	return weights;
}

// The largest that a sum of samples with these weights can be.
template <size_t TAPS>
constexpr int64_t Most(const std::array<int16_t, TAPS>& weights) {
	int64_t most = ONE / 2;
	for (const int16_t w: weights) {
		most += int64_t {w < 0 ? -w : w} * 32768;
	}
	return most;
}

} // namespace

size_t WaveformFilter::Filter(std::span<const int16_t> samples, std::span<uint8_t> piece) {
	static constexpr auto WEIGHTS = Weights<TAPS>();
	static_assert(Most(WEIGHTS) <= INT32_MAX);

	const size_t frames = samples.size() / CHANNELS;
	if (samples.size() % CHANNELS != 0 || (m_new + frames) / ONE_OF * CHANNELS * sizeof(int16_t) > piece.size()) {
		return 0;
	}
	ByteWriter w(piece);
	for (size_t frame = 0; frame < frames; frame++) {
		for (size_t c = 0; c < CHANNELS; c++) {
			m_last[c][m_at] = m_last[c][m_at + TAPS] = samples[frame * CHANNELS + c];
		}
		m_at = (m_at + 1) % TAPS;
		if (++m_new != ONE_OF) {
			continue;
		}
		m_new = 0;
		for (const auto& last: m_last) {
			int32_t sum = ONE / 2;
			for (size_t i = 0; i < TAPS; i++) {
				sum += int32_t {WEIGHTS[i]} * last[m_at + i];
			}
			// A title that goes from one end to the other at once makes more of it than fits.
			w.U16(static_cast<uint16_t>(static_cast<int16_t>(std::clamp<int32_t>(sum >> 15, INT16_MIN, INT16_MAX))));
		}
	}
	return w.Written();
}

} // namespace KytyLink
