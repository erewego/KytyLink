#include "session/hostOverlay.h"

#include "protocol/overlayCode.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint32_t MOST_MESSAGES = 64; // one behind the other, before the connection's thread listens again

} // namespace

void HostOverlay::Begin() {
	const std::lock_guard lock(m_mutex);
	m_there   = true;
	m_nothing = true;
	m_due     = false;
	m_change  = {};
	m_sender.emplace();
}

void HostOverlay::End() {
	const std::lock_guard lock(m_mutex);
	m_there = false;
	m_sender.reset();
	m_pixels.Release();
	m_coded.Release();
}

OverlayTaken HostOverlay::Set(const OverlayPicture& p) {
	const std::unique_lock lock(m_mutex, std::try_to_lock);
	if (!lock.owns_lock()) {
		return OverlayTaken::Later;
	}
	if (!m_there) {
		return OverlayTaken::Nobody;
	}
	if (p.width == 0) {
		m_due     = m_due || !m_nothing;
		m_nothing = true;
		m_change  = {};
		return OverlayTaken::Yes;
	}
	const bool part = p.part_width != 0;
	const auto& a = p.apart;
	if (p.width > MAX_OVERLAY_SIZE || p.height == 0 || p.height > MAX_OVERLAY_SIZE || uint64_t {p.width} * p.height > MAX_OVERLAY_PIXELS ||
	    (part && (p.rgba == nullptr || p.stride < size_t {p.width} * 4 || p.part_height == 0 || p.x >= p.width || p.y >= p.height ||
	              p.part_width > p.width - p.x || p.part_height > p.height - p.y)) ||
	    (a.width == 0 ? a != OverlayArea {} : a.height == 0 || a.x >= p.width || a.y >= p.height || a.width > p.width - a.x || a.height > p.height - a.y || a.width_mm > MAX_FIGURES_MM)) {
		return OverlayTaken::Wrong;
	}
	const bool whole = part && p.part_width == p.width && p.part_height == p.height;
	if (!whole && (m_nothing || p.width != m_change.width || p.height != m_change.height)) {
		return OverlayTaken::Whole;
	}
	const size_t row = size_t {p.width} * 4;
	if (whole && !m_pixels.AtLeast(row * p.height)) {
		m_due     = m_due || !m_nothing;
		m_nothing = true;
		m_change  = {};
		return OverlayTaken::NoRoom;
	}
	for (uint32_t y = p.y; part && y < p.y + p.part_height; y++) {
		std::memcpy(m_pixels.Data() + row * y + size_t {p.x} * 4, p.rgba + p.stride * y + size_t {p.x} * 4, size_t {p.part_width} * 4);
	}
	auto&      c      = m_change;
	const bool others = !whole && c.part_width != 0; // that were not coded yet
	if (part && others) {
		const uint32_t right  = std::max(c.x + c.part_width, p.x + p.part_width);
		const uint32_t bottom = std::max(c.y + c.part_height, p.y + p.part_height);
		c.x                   = std::min(c.x, p.x);
		c.y                   = std::min(c.y, p.y);
		c.part_width          = right - c.x;
		c.part_height         = bottom - c.y;
	} else if (part) {
		c = {.width = p.width, .height = p.height, .x = p.x, .y = p.y, .part_width = p.part_width, .part_height = p.part_height, .wants_input = c.wants_input, .apart = c.apart};
	}
	m_due         = m_due || part || c.wants_input != p.wants_input || c.apart != p.apart;
	c.wants_input = p.wants_input;
	c.apart       = p.apart;
	m_nothing     = false;
	return OverlayTaken::Yes;
}

bool HostOverlay::Code() {
	const std::lock_guard lock(m_mutex);
	if (!m_there || !m_due) {
		return false;
	}
	m_due            = false;
	OverlayHead head = m_change;
	size_t      size = 0;
	if (m_nothing) {
		m_pixels.Release();
		m_coded.Release();
	} else if (head.part_width != 0) {
		const size_t row = size_t {head.width} * 4;
		if (m_coded.AtLeast(OverlayCodeRoom(head.part_width, head.part_height))) {
			size = EncodeOverlay(m_pixels.Data() + row * head.y + size_t {head.x} * 4, row, head.part_width, head.part_height, {m_coded.Data(), m_coded.Count()});
		}
		if (size == 0) { // no memory: the menu goes away in the app, and the emulator is asked for the whole again
			m_nothing = true;
			head      = {};
			m_change  = {};
			m_pixels.Release();
		}
	}
	head.coded_bytes = static_cast<uint32_t>(size);
	m_change.x = m_change.y = m_change.part_width = m_change.part_height = 0;
	return m_sender->Begin(head, {m_coded.Data(), size});
}

bool HostOverlay::Send(Line& line) {
	std::array<uint8_t, MAX_CONTROL> message;
	if (!m_sender || (m_sender->Done() && !Code())) {
		return false;
	}
	for (uint32_t i = 0; i < MOST_MESSAGES && !m_sender->Done(); i++) {
		if (!line.Say(std::span<const uint8_t>(message).first(m_sender->Next(message)))) {
			return false;
		}
	}
	return true;
}

} // namespace KytyLink
