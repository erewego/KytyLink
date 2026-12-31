#include "session/mediaEnd.h"

namespace KytyLink {

bool MediaEnd::Open(const Address& local, uint16_t port, Error& error, bool marked) {
	UdpSettings settings;
	settings.local      = local;
	settings.local.port = port;
	settings.marked     = marked;
	return m_socket.Open(settings, error);
}

bool MediaEnd::Begin(SessionKeys keys, const Address& to, Error& error) {
	if (!keys.Is()) {
		error.Set("there are no keys for the datagrams");
		return false;
	}
	m_way.emplace(std::move(keys));
	return m_socket.Connect(to, error);
}

void MediaEnd::Send(DatagramBatch& batch, uint64_t now_us) {
	if (batch.Count() != 0) {
		Error ignored;
		m_socket.Send(batch, ignored);
		batch.Clear();
		if (const size_t bytes = m_socket.TakeTooLarge(); bytes != 0) {
			m_size.TooLarge(now_us, bytes);
		}
	}
}

void MediaEnd::Flush(uint64_t now_us) {
	for (size_t i = 0; i < m_boxes.size(); i++) {
		auto& box = m_boxes[m_send];
		{
			const std::lock_guard lock(m_left_mutex);
			if (box.Count() == 0) {
				break;
			}
			m_send = (m_send + 1) % m_boxes.size();
			m_fill = &box == &m_boxes[m_fill] ? m_send : m_fill; // nobody writes to it from here on
		}
		Error ignored;
		m_socket.Send(box, ignored);
		const std::lock_guard lock(m_left_mutex);
		box.Clear();
	}
	Send(m_out, now_us);
	while (Put([&](std::span<uint8_t> room) { return m_size.Next(now_us, Way(), room); })) {
	}
	Send(m_out, now_us);
	m_path_bytes = m_size.Bytes();
}

MediaEnd::Traffic MediaEnd::TakeTraffic() {
	const uint64_t sent = m_newest - std::exchange(m_newest_before, m_newest);
	Traffic        t {.came = std::exchange(m_came, 0), .came_bytes = std::exchange(m_came_bytes, 0)};
	t.lost = sent - std::min(sent, t.came);
	t.sent = m_socket.Counts().sent - std::exchange(m_sent_before, m_socket.Counts().sent);
	return t;
}

} // namespace KytyLink
