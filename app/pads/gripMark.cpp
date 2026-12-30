#include "app/pads/gripMark.h"

#include <fstream>
#include <system_error>

namespace KytyLink {

void GripMark::Open(const std::filesystem::path& file) {
	const std::lock_guard lock(m_mutex);
	std::error_code       error;
	m_file    = file;
	m_there   = !file.empty() && std::filesystem::exists(file, error);
	m_left_on = m_there;
}

void GripMark::End() {
	const std::lock_guard lock(m_mutex);
	if (m_there && m_on == 0 && !m_left_on) {
		std::error_code ignored;
		std::filesystem::remove(m_file, ignored);
		m_there = false;
	}
}

bool GripMark::IsLeftOn() {
	const std::lock_guard lock(m_mutex);
	return m_left_on;
}

bool GripMark::HasCured() {
	const std::lock_guard lock(m_mutex);
	return m_cured;
}

void GripMark::Cured() {
	const std::lock_guard lock(m_mutex);
	m_left_on = false;
	m_cured   = true;
}

void GripMark::On() {
	const std::lock_guard lock(m_mutex);
	m_on++;
	if (!m_there && !m_file.empty()) { // (once in a start: it stays until the end, or a disk would have to do with every knock)
		m_there = std::ofstream(m_file).good();
	}
}

void GripMark::Off() {
	const std::lock_guard lock(m_mutex);
	m_on--;
}

void GripMark::Lost() {
	const std::lock_guard lock(m_mutex);
	m_on--;
	m_left_on = true;
}

} // namespace KytyLink
