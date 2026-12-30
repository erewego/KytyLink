#include "app/headset/gripNotes.h"

#include <algorithm>
#include <cstdio>
#include <numeric>

namespace KytyLink {

bool GripNotes::See(const Grip& now) {
	if (now.touched && !m_felt) {
		m_felt    = true;
		m_felt_at = now.value;
	}
	if ((now.touched || now.value > LEAST) && !now.second) {
		m_held[std::min(static_cast<size_t>(now.value * static_cast<float>(m_held.size())), m_held.size() - 1)]++;
	}
	m_most = std::max(m_most, now.value);
	if (now.second != m_last.second) {
		(now.second ? m_on_at : m_off_at) = now.value;
		m_clicks += now.second ? 0 : 1;
	}
	const bool pulled = now.value > (m_pulled ? LET_GO : PULLED);
	m_pulls += m_pulled && !pulled ? 1 : 0;
	m_pulled = pulled;
	m_last   = now;
	return std::accumulate(m_held.begin(), m_held.end(), 0u) >= LONG_ENOUGH && (m_clicks != 0 || m_pulls >= (now.stages ? MOST_PULLS : 1));
}

std::string GripNotes::Line() const {
	std::array<char, 160> text;
	const auto            put = [&](const char* format, auto... values) {
		std::snprintf(text.data(), text.size(), format, values...);
		return std::string(text.data());
	};
	const auto  number = [](float x) { return static_cast<double>(x); };
	const auto  all    = std::max(std::accumulate(m_held.begin(), m_held.end(), 0u), 1u);
	std::string line   = !m_last.feels ? "it feels no finger" : m_felt ? put("a finger was felt from %.2f on", number(m_felt_at)) : "no finger was felt";
	line += "; held and not pressed on it was at";
	for (size_t i = 0; i < m_held.size(); i++) {
		if (const uint32_t share = (m_held[i] * 100 + all / 2) / all; share != 0) {
			line += put(" %.1f: %u %%,", static_cast<double>(i) / 10, share);
		}
	}
	line.back() = ';';
	line += put(" the most was %.2f; ", number(m_most));
	line += !m_last.stages ? "it has no second stage" : m_clicks != 0 ? put("the second stage was pressed at %.2f and let go at %.2f", number(m_on_at), number(m_off_at))
	                                                                  : put("%u pulls did not press the second stage", m_pulls);
	return line;
}

} // namespace KytyLink
