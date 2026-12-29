#include "transport/tcpSocket.h"

namespace KytyLink {

bool TcpSocket::Listen(const Address& local, Error& error) {
	Close();
	m_socket = System::OpenSocket(true, local.family, error);
	if (m_socket == System::NO_SOCKET || !System::Bind(m_socket, local, error)) {
		Close();
		return false;
	}
	if (!System::BeginListening(m_socket)) {
		error.Set("the port cannot be opened", System::LastCode());
		Close();
		return false;
	}
	return true;
}

bool TcpSocket::Accept(uint64_t until_us, TcpSocket& connection, Address& from, Error& error) {
	connection.Close();
	if (!System::WaitFor(m_socket, false, until_us)) {
		return false;
	}
	connection.m_socket = System::Accept(m_socket, from);
	if (!connection.IsOpen()) {
		const int code = System::LastCode();
		if (!System::WouldWait(code)) { // that would be one who is gone again
			error.Set("a connection was not taken", code);
		}
		return false;
	}
	System::SetUpConnection(connection.m_socket);
	return true;
}

bool TcpSocket::Connect(const Address& to, uint64_t until_us, Error& error) {
	Close();
	m_was_cut = false;
	m_socket  = System::OpenSocket(true, to.family, error);
	if (m_socket == System::NO_SOCKET) {
		return false;
	}
	int code = System::Connect(m_socket, to);
	if (System::WouldWait(code)) {
		if (!System::WaitFor(m_socket, true, until_us)) {
			error.Set("no connection: no answer");
			Close();
			return false;
		}
		code = System::PendingCode(m_socket);
	}
	if (code != 0) {
		m_was_cut = System::IsCut(code);
		error.Set("no connection", code);
		Close();
		return false;
	}
	System::SetUpConnection(m_socket);
	return true;
}

bool TcpSocket::Take(int descriptor) {
	Close();
	m_was_cut = false;
	m_socket  = System::TakeConnection(descriptor);
	return IsOpen();
}

void TcpSocket::EndForAll() {
	System::EndConnection(m_socket);
	Close();
}

bool TcpSocket::Send(std::span<const uint8_t> bytes, uint64_t until_us, Error& error) {
	while (!bytes.empty()) {
		const auto sent = System::Send(m_socket, bytes);
		if (sent > 0) {
			bytes = bytes.subspan(static_cast<size_t>(sent));
			continue;
		}
		const int code = System::LastCode();
		if (!System::WouldWait(code)) {
			m_was_cut = m_was_cut || System::IsCut(code);
			error.Set("the connection is over", code);
			return false;
		}
		if (!System::WaitFor(m_socket, true, until_us)) {
			error.Set("the connection is over: the other end takes nothing");
			return false;
		}
	}
	return true;
}

size_t TcpSocket::Receive(std::span<uint8_t> into, uint64_t until_us, Error& error) {
	for (;;) {
		const auto got = System::Receive(m_socket, into);
		if (got > 0) {
			return static_cast<size_t>(got);
		}
		const int code = got == 0 ? 0 : System::LastCode();
		if (got == 0) {
			error.Set("the connection is over: the other end closed it");
			return 0;
		}
		if (!System::WouldWait(code)) {
			m_was_cut = m_was_cut || System::IsCut(code);
			error.Set("the connection is over", code);
			return 0;
		}
		if (!System::WaitFor(m_socket, false, until_us)) {
			return 0;
		}
	}
}

} // namespace KytyLink
