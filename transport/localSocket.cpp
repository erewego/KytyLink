#include "transport/localSocket.h"

#ifdef __linux__
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace KytyLink {

#ifdef __linux__

namespace {

constexpr size_t MOST_WITH = 4; // descriptors with one packet that are taken, so that they can be closed. The system closes what is over that

#ifndef SO_PEERPIDFD
constexpr int SO_PEERPIDFD = 77; // Linux 6.5
#endif
#ifndef SYS_pidfd_open
constexpr long SYS_pidfd_open = 434;
#endif

int Open() {
	return socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
}

bool AddressOf(const std::filesystem::path& path, sockaddr_un& address, Error& error) {
	const auto& text = path.native();
	address            = {};
	address.sun_family = AF_UNIX;
	if (text.empty() || text.size() >= sizeof(address.sun_path)) {
		error.Set("the socket's path is too long for the system");
		return false;
	}
	std::memcpy(address.sun_path, text.c_str(), text.size());
	return true;
}

bool Peer(int socket, ucred& who) {
	socklen_t size = sizeof(who);
	return getsockopt(socket, SOL_SOCKET, SO_PEERCRED, &who, &size) == 0;
}

bool IsThisUser(int socket) {
	ucred who = {};
	return Peer(socket, who) && who.uid == geteuid();
}

} // namespace

void Descriptor::Close() {
	if (m_descriptor >= 0) {
		close(m_descriptor);
		m_descriptor = -1;
	}
}

Descriptor OpenToRead(const std::filesystem::path& file, uint64_t& bytes) {
	Descriptor  one(open(file.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC));
	struct stat about = {};
	if (!one.Is() || fstat(one.Get(), &about) != 0 || !S_ISREG(about.st_mode)) {
		return {};
	}
	bytes = static_cast<uint64_t>(about.st_size);
	return one;
}

bool ReadAll(const Descriptor& file, std::span<uint8_t> into) {
	while (!into.empty()) {
		const ssize_t got = read(file.Get(), into.data(), into.size());
		if (got == 0 || (got < 0 && errno != EINTR)) {
			return false;
		}
		into = into.subspan(static_cast<size_t>(std::max<ssize_t>(got, 0)));
	}
	return true;
}

bool LocalSocket::Listen(const std::filesystem::path& at, Error& error) {
	Close();
	sockaddr_un address;
	if (!AddressOf(at, address, error)) {
		return false;
	}
	unlink(at.c_str());
	Descriptor made(Open());
	if (!made.Is() || bind(made.Get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 || chmod(at.c_str(), 0600) != 0 || listen(made.Get(), 16) != 0) {
		error.Set("the socket cannot be made", errno);
		return false;
	}
	m_socket = std::move(made);
	return true;
}

bool LocalSocket::Accept(LocalSocket& connection) {
	for (;;) {
		Descriptor one(accept4(m_socket.Get(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC));
		if (!one.Is()) {
			if (errno == EINTR || errno == ECONNABORTED) {
				continue;
			}
			return false;
		}
		if (IsThisUser(one.Get())) {
			connection.m_socket = std::move(one);
			return true;
		}
	}
}

// A socket that did not connect is good for the next try, so looking again and again costs one call each time.
bool LocalSocket::Connect(const std::filesystem::path& to, Error& error) {
	sockaddr_un address;
	if (!AddressOf(to, address, error)) {
		return false;
	}
	if (!m_socket.Is()) {
		m_socket = Descriptor(Open());
	}
	if (connect(m_socket.Get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
		error.Set("nobody is at the socket", errno);
		return false;
	}
	if (!IsThisUser(m_socket.Get())) {
		error.Set("the socket is another user's");
		Close();
		return false;
	}
	return true;
}

bool LocalSocket::Send(int socket, std::span<const uint8_t> packet, int with) {
	if (packet.empty()) { // which would be taken for the end
		return false;
	}
	iovec  part = {.iov_base = const_cast<uint8_t*>(packet.data()), .iov_len = packet.size()};
	msghdr message                                     = {};
	alignas(cmsghdr) char beside[CMSG_SPACE(sizeof(int))] = {};
	message.msg_iov                                    = &part;
	message.msg_iovlen                                 = 1;
	if (with >= 0) {
		message.msg_control    = beside;
		message.msg_controllen = sizeof(beside);
		cmsghdr* const head    = CMSG_FIRSTHDR(&message);
		head->cmsg_level       = SOL_SOCKET;
		head->cmsg_type        = SCM_RIGHTS;
		head->cmsg_len         = CMSG_LEN(sizeof(with));
		std::memcpy(CMSG_DATA(head), &with, sizeof(with));
	}
	ssize_t sent = 0;
	do {
		sent = sendmsg(socket, &message, MSG_NOSIGNAL | MSG_DONTWAIT);
	} while (sent < 0 && errno == EINTR);
	return sent == static_cast<ssize_t>(packet.size());
}

LocalSocket::Got LocalSocket::Receive(std::span<uint8_t> into, size_t& size, Descriptor& with) {
	iovec  part    = {.iov_base = into.data(), .iov_len = into.size()};
	msghdr message = {};
	alignas(cmsghdr) char beside[CMSG_SPACE(sizeof(int) * MOST_WITH)] = {};
	message.msg_iov        = &part;
	message.msg_iovlen     = 1;
	message.msg_control    = beside;
	message.msg_controllen = sizeof(beside);
	size                   = 0;
	with.Close();
	ssize_t got = 0;
	do {
		got = recvmsg(m_socket.Get(), &message, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
	} while (got < 0 && errno == EINTR);
	if (got < 0) {
		return errno == EAGAIN || errno == EWOULDBLOCK ? Got::Nothing : Got::Over;
	}
	size_t count = 0;
	for (cmsghdr* head = CMSG_FIRSTHDR(&message); head != nullptr; head = CMSG_NXTHDR(&message, head)) {
		if (head->cmsg_level != SOL_SOCKET || head->cmsg_type != SCM_RIGHTS) {
			continue;
		}
		for (size_t at = 0; at + sizeof(int) <= head->cmsg_len - CMSG_LEN(0); at += sizeof(int)) {
			int one = -1;
			std::memcpy(&one, CMSG_DATA(head) + at, sizeof(one));
			with = Descriptor(one); // the one before goes
			count++;
		}
	}
	if (count > 1) { // no message has two
		with.Close();
	}
	if (got == 0 || (message.msg_flags & MSG_TRUNC) != 0) {
		with.Close();
		return Got::Over;
	}
	size = static_cast<size_t>(got);
	return Got::Packet;
}

Descriptor LocalSocket::Program() const {
	int       program = -1;
	socklen_t size    = sizeof(program);
	if (getsockopt(m_socket.Get(), SOL_SOCKET, SO_PEERPIDFD, &program, &size) == 0) {
		return Descriptor(program);
	}
	ucred who = {}; // An older system: it is at the other end now, so the number is still its own
	return Descriptor(Peer(m_socket.Get(), who) ? static_cast<int>(syscall(SYS_pidfd_open, who.pid, 0)) : -1);
}

Waker::Waker(): m_event(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {}

void Waker::Ring() {
	const uint64_t one = 1;
	while (write(m_event.Get(), &one, sizeof(one)) < 0 && errno == EINTR) {
	}
}

void Waker::Quiet() {
	uint64_t all = 0;
	while (read(m_event.Get(), &all, sizeof(all)) < 0 && errno == EINTR) {
	}
}

bool OwnLock::Take(const std::filesystem::path& file_or_folder, Error& error) {
	Release();
	Descriptor file(open(file_or_folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
	if (!file.Is() && (errno == ENOENT || errno == ENOTDIR)) {
		file = Descriptor(open(file_or_folder.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600));
	}
	if (!file.Is()) {
		error.Set("the lock cannot be had", errno);
		return false;
	}
	int got = 0;
	do {
		got = flock(file.Get(), LOCK_EX | LOCK_NB);
	} while (got != 0 && errno == EINTR);
	if (got != 0) {
		error.Set(errno == EWOULDBLOCK ? "another program has the lock" : "the lock cannot be had", errno == EWOULDBLOCK ? 0 : errno);
		return false;
	}
	m_file = std::move(file);
	return true;
}

#else

namespace {

constexpr char NOT_HERE[] = "there is no service on this system";

} // namespace

void Descriptor::Close() {
	m_descriptor = -1;
}

Descriptor OpenToRead(const std::filesystem::path& /*file*/, uint64_t& /*bytes*/) {
	return {};
}

bool ReadAll(const Descriptor& /*file*/, std::span<uint8_t> /*into*/) {
	return false;
}

bool LocalSocket::Listen(const std::filesystem::path& /*at*/, Error& error) {
	error.Set(NOT_HERE);
	return false;
}

bool LocalSocket::Accept(LocalSocket& /*connection*/) {
	return false;
}

bool LocalSocket::Connect(const std::filesystem::path& /*to*/, Error& error) {
	error.Set(NOT_HERE);
	return false;
}

bool LocalSocket::Send(int /*socket*/, std::span<const uint8_t> /*packet*/, int /*with*/) {
	return false;
}

LocalSocket::Got LocalSocket::Receive(std::span<uint8_t> /*into*/, size_t& size, Descriptor& /*with*/) {
	size = 0;
	return Got::Over;
}

Descriptor LocalSocket::Program() const {
	return {};
}

Waker::Waker() = default;
void Waker::Ring() {}
void Waker::Quiet() {}

bool OwnLock::Take(const std::filesystem::path& /*file_or_folder*/, Error& error) {
	error.Set(NOT_HERE);
	return false;
}

#endif

} // namespace KytyLink
