#ifndef KYTYLINK_SESSION_MEDIAEND_H_
#define KYTYLINK_SESSION_MEDIAEND_H_

#include "protocol/clock.h"
#include "transport/datagramBatch.h"
#include "transport/datagramWay.h"
#include "transport/pathSize.h"
#include "transport/sleeper.h"
#include "transport/udpSocket.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <utility>

namespace KytyLink {

// One end's datagrams for one connection: the socket, the cipher, and how large they may be. One thread has it, which sends and receives. Others leave
// what they have to send, which takes the sealing of it and never a call of the system.
class MediaEnd {
public:
	// Opens the port. `port` 0: the system chooses one. `marked`: UdpSettings::marked.
	bool                   Open(const Address& local, uint16_t port, Error& error, bool marked = false);
	[[nodiscard]] bool     Marked() const { return m_socket.Got().marked; } // the system may have refused it
	[[nodiscard]] uint16_t Port() const { return m_socket.Local().port; }
	// From here on it can be used, until it goes.
	bool Begin(SessionKeys keys, const Address& to, Error& error);

	// What is sent with its own count (PadSoundSender) has to know this. It stays as long as this object.
	[[nodiscard]] DatagramEnd& Way() { return m_way->End(); }

	// Any thread. write(room) seals one datagram into `room` with Way() and returns its size, 0: there is none after all. False: none, or there is no
	// room, because more was left at once than goes out in a moment; then `write` is not called.
	template <typename Write>
	bool Leave(Write write) {
		const std::lock_guard lock(m_left_mutex);
		if (m_boxes[m_fill].Full()) {
			const size_t next = (m_fill + 1) % m_boxes.size();
			if (m_boxes[next].Count() != 0) {
				return false;
			}
			m_fill = next;
		}
		auto&        box   = m_boxes[m_fill];
		const size_t bytes = write(box.Next());
		if (bytes != 0) {
			box.Add(bytes);
		}
		return bytes != 0;
	}
	// The largest datagram that gets through.
	[[nodiscard]] size_t PathBytes() const { return m_path_bytes; }

	// The thread that has it.

	// Until then, or until something came: true.
	bool Wait(Sleeper& sleeper, uint64_t until_us) { return sleeper.Until(std::min(until_us, m_size.NextDue()), m_socket); }
	// Calls take(opened) for what is there. True: something came that the other end sent.
	template <typename Take>
	bool Receive(uint64_t now_us, Take take) {
		Error ignored; // whether the other end is there is the connection's to say
		bool  heard = false;
		for (uint32_t round = 0; round < MOST_ROUNDS; round++) {
			m_socket.Receive(m_in, ignored);
			if (const uint64_t dropped = m_socket.Counts().dropped; std::exchange(m_dropped, dropped) != dropped) {
				m_arrivals.RanOver(now_us);
			}
			for (size_t i = 0; i < m_in.Count(); i++) {
				const size_t bytes = m_in[i].size();
				Opened       opened;
				if (!m_way->End().Open(m_in[i], opened)) {
					continue;
				}
				opened.came_us = m_arrivals.Of(now_us, m_in.Came(i));
				heard = true;
				m_came++;
				m_came_bytes += bytes;
				m_newest = std::max(m_newest, opened.header.sequence);
				if (!m_size.Receive(now_us, opened)) {
					take(opened);
				}
			}
			if (!m_in.Full()) {
				break;
			}
		}
		return heard;
	}
	// As Leave, for this thread, into a batch that goes out with Flush. While it is Full nothing more fits.
	template <typename Write>
	bool Put(Write write) {
		if (m_out.Full()) {
			return false;
		}
		const size_t bytes = write(m_out.Next());
		if (bytes != 0) {
			m_out.Add(bytes);
		}
		return bytes != 0;
	}
	[[nodiscard]] bool Full() const { return m_out.Full(); }
	// Sends what was left and what was put.
	void Flush(uint64_t now_us);

	// Since the last call.
	struct Traffic {
		uint64_t came       = 0;
		uint64_t came_bytes = 0;
		uint64_t lost       = 0;
		uint64_t sent       = 0;
	};
	Traffic TakeTraffic();

private:
	static constexpr uint32_t MOST_ROUNDS = 64; // of receiving, before it is this end's turn again, however much comes

	void Send(DatagramBatch& batch, uint64_t now_us);

	UdpSocket                  m_socket;
	std::optional<DatagramWay> m_way;
	PathSize                   m_size;
	std::atomic<size_t>        m_path_bytes {PathSize::LEAST};
	DatagramBatch              m_in;
	DatagramBatch              m_out;

	Arrivals m_arrivals;
	uint64_t m_dropped       = 0; // UdpCounts::dropped
	uint64_t m_came          = 0;
	uint64_t m_came_bytes    = 0;
	uint64_t m_newest        = 0; // number of the other end's datagrams
	uint64_t m_newest_before = 0;
	uint64_t m_sent_before   = 0;

	std::mutex                   m_left_mutex;
	std::array<DatagramBatch, 4> m_boxes; // a ring: some are filled while one is sent. A block of a title's sound and that for its pads are 30 at once
	size_t                       m_fill = 0;
	size_t                       m_send = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_MEDIAEND_H_
