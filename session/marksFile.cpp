#include "session/marksFile.h"

#include <array>
#include <cinttypes>

namespace KytyLink {

MarksFile::MarksFile(std::FILE* file): m_file(file) {
	if (m_file != nullptr) {
		std::fprintf(m_file, "kytylink marks 1\n");
	}
}

bool MarksFile::More() {
	return m_file != nullptr && ++m_lines < MOST_LINES;
}

void MarksFile::Agreed(const Agreement& a, uint64_t at_us) {
	if (a.session != 0 && a != m_agreed && More()) {
		std::fprintf(m_file, "agreed %" PRIu64 " %u %u %u %u\n", at_us, a.width, a.height, a.rate, a.picture_bytes);
		m_agreed = a;
	}
}

void MarksFile::Picture(const PictureToShow& p, uint64_t taken_us, uint64_t shown_us) {
	if (!More()) {
		return;
	}
	size_t bytes = 0;
	for (const auto& packet: p.packets) {
		bytes += packet.size();
	}
	const auto& f = p.facts;
	std::fprintf(m_file, "picture %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %u %" PRId64 " %u %u %u %s %s %zu\n", p.number, f.frame, p.times.sent_us, p.times.whole_us, taken_us, shown_us,
	             p.missing, p.times.apart_us, p.times.trip_us, f.flat_width, f.flat_height, IsFullColour(f.codec) ? "444" : "420", f.colour == Colour::Hdr10 ? "hdr" : "sdr", bytes);
}

void MarksFile::Seen(uint32_t number, uint64_t at_us) {
	if (More()) {
		std::fprintf(m_file, "seen %u %" PRIu64 "\n", number, at_us);
	}
}

void MarksFile::Mark(uint32_t number, const MarkSeen& seen) {
	if (!More()) {
		return;
	}
	std::array<char, 32> bar = {'-', ' ', '-'};
	if (seen.bar) {
		std::snprintf(bar.data(), bar.size(), "%.3f %.2f", static_cast<double>(seen.bar_at), static_cast<double>(seen.bar_wide));
	}
	const auto& m = seen.mark;
	if (seen.what == MarkSeen::What::Mark) {
		std::fprintf(m_file, "mark %u %s %u %u %u %u %u %s %.2f\n", number, m.generated ? "made" : "real", m.frame, m.before, m.phase, m.shown, m.at_us, bar.data(), static_cast<double>(seen.worst));
	} else {
		std::fprintf(m_file, "mark %u %s - - - - - %s -\n", number, seen.what == MarkSeen::What::Broken ? "broken" : "none", bar.data());
	}
}

} // namespace KytyLink
