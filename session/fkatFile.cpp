#include "session/fkatFile.h"

#include <array>
#include <cinttypes>
#include <cmath>

namespace KytyLink {

FkatFile::FkatFile(std::FILE* file): m_file(file) {
	if (m_file != nullptr) {
		std::fprintf(m_file, "kytylink fkat 1\n");
	}
}

bool FkatFile::More() {
	return m_file != nullptr && ++m_lines < MOST_LINES;
}

void FkatFile::Agreed(const Agreement& a, uint64_t at_us) {
	if (a.session != 0 && a != m_agreed && More()) {
		std::fprintf(m_file, "agreed %" PRIu64 " %u %u %u %u\n", at_us, a.width, a.height, a.rate, a.picture_bytes);
		m_agreed = a;
	}
}

void FkatFile::Picture(const PictureToShow& p, uint64_t taken_us, uint64_t shown_us) {
	if (!More()) {
		return;
	}
	size_t bytes = 0;
	for (const auto& packet: p.packets) {
		bytes += packet.size();
	}
	const auto&          f   = p.facts;
	std::array<char, 16> due = {'-'};
	if (f.due_us) {
		std::snprintf(due.data(), due.size(), "%u", *f.due_us);
	}
	std::fprintf(m_file, "picture %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %u %" PRId64 " %u %u %u %s %s %zu %s %d\n", p.number, f.frame, p.times.sent_us, p.times.whole_us, taken_us, shown_us,
	             p.missing, p.times.apart_us, p.times.trip_us, f.flat_width, f.flat_height, IsFullColour(f.codec) ? "444" : "420", f.colour == Colour::Hdr10 ? "hdr" : "sdr", bytes, due.data(), p.times.paced ? 1 : 0);
}

void FkatFile::Seen(uint32_t number, uint64_t at_us) {
	if (More()) {
		std::fprintf(m_file, "seen %u %" PRIu64 "\n", number, at_us);
	}
}

void FkatFile::Mark(uint32_t number, const FkatSeen& seen, const FkatEdge& edge) {
	if (!More()) {
		return;
	}
	std::array<char, 32> bar = {'-', ' ', '-'};
	if (seen.bar) {
		std::snprintf(bar.data(), bar.size(), "%.3f %.2f", static_cast<double>(seen.bar_at), static_cast<double>(seen.bar_wide));
	}
	const auto& m = seen.mark;
	if (seen.what == FkatSeen::What::Read) {
		std::fprintf(m_file, "mark %u %s %u %u %u %u %u %s %.2f\n", number, m.generated ? "made" : "real", m.frame, m.before, m.phase, m.shown, m.at_us, bar.data(), static_cast<double>(seen.worst));
	} else {
		std::fprintf(m_file, "mark %u %s - - - - - %s -\n", number, seen.what == FkatSeen::What::Broken ? "broken" : "none", bar.data());
	}
	if (!More()) {
		return;
	}
	static constexpr const char* WHAT[] = {"none", "unread", "whole", "torn"}; // by FkatEdge::What
	std::fprintf(m_file, "edge %u %s %u", number, WHAT[static_cast<size_t>(edge.what)], edge.read);
	if (edge.what == FkatEdge::What::Whole || edge.what == FkatEdge::What::Torn) {
		for (uint32_t i = 0; i < edge.count; i++) {
			const auto& p = edge.parts[i];
			std::fprintf(m_file, " %ld:%s:%u", std::lround(p.from * 1000), p.generated ? "made" : "real", p.shown);
		}
	}
	std::fputc('\n', m_file);
}

} // namespace KytyLink
