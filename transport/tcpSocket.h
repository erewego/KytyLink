#ifndef KYTYLINK_TRANSPORT_TCPSOCKET_H_
#define KYTYLINK_TRANSPORT_TCPSOCKET_H_

#include "transport/address.h"
#include "transport/error.h"
#include "transport/system.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace KytyLink {

// Either listens or is a connection. What waits does so until a time (NowUs) at most; when that has passed and nothing is wrong, it says
// "nothing" and leaves the error empty. One thread may send while another receives.
class TcpSocket {
public:
	TcpSocket() = default;
	~TcpSocket() { Close(); }
	TcpSocket(TcpSocket&& other) noexcept: m_socket(std::exchange(other.m_socket, System::NO_SOCKET)), m_was_cut(other.m_was_cut.load()) {}
	TcpSocket& operator=(TcpSocket&& other) noexcept {
		std::swap(m_socket, other.m_socket);
		m_was_cut = other.m_was_cut.exchange(m_was_cut);
		return *this;
	}

	bool Listen(const Address& local, Error& error); // port 0: the system chooses one
	bool Accept(uint64_t until_us, TcpSocket& connection, Address& from, Error& error);

	bool Connect(const Address& to, uint64_t until_us, Error& error);

	// All of it, else the connection is of no more use.
	bool Send(std::span<const uint8_t> bytes, uint64_t until_us, Error& error);
	// What is there, at least one byte. 0 with an error: the connection is over.
	size_t Receive(std::span<uint8_t> into, uint64_t until_us, Error& error);

	void Close() { System::CloseSocket(m_socket); }
	// So that the other end sees that it was not an end: WasCut.
	void Cut() { System::CutSocket(m_socket); }

	// Between two programs of one machine, on Linux (handOver.h). From another program: takes it in any case. False: it is no connection.
	bool              Take(int descriptor);
	[[nodiscard]] int Descriptor() const { return System::DescriptorOf(m_socket); } // to be sent there; -1: there is none
	// Ends the connection itself, also for another program that has it, and closes this end. Close would not do that: the other one holds it open.
	void EndForAll();

	void KeepShort(uint32_t bytes) { System::LimitUnsent(m_socket, bytes); } // ControlWay::KeepShort

	[[nodiscard]] bool    IsOpen() const { return m_socket != System::NO_SOCKET; }
	// Something can be received, or the connection is over.
	[[nodiscard]] bool    HasMore() const { return System::WaitFor(m_socket, false, 0); }
	[[nodiscard]] Address Local() const { return System::LocalAddress(m_socket); }
	// The connection did not end but was cut by the other end, or by what is in between. Stays until the next Connect.
	[[nodiscard]] bool    WasCut() const { return m_was_cut; }

private:
	friend class Door; // waits for several at once

	System::Socket    m_socket = System::NO_SOCKET;
	std::atomic<bool> m_was_cut {false}; // (one sends while another receives)
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_TCPSOCKET_H_
