#ifndef KYTYLINK_TRANSPORT_LOCALSOCKET_H_
#define KYTYLINK_TRANSPORT_LOCALSOCKET_H_

#include "transport/error.h"
#include "transport/system.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <utility>

// What two programs of one user on one machine have between them: the service and a running title (docs/SERVICE.md). Linux only: elsewhere nothing of it comes about, and says so.
namespace KytyLink {

// A descriptor of the system's, closed when it goes.
class Descriptor {
public:
	Descriptor() = default;
	explicit Descriptor(int descriptor): m_descriptor(descriptor) {}
	~Descriptor() { Close(); }
	Descriptor(Descriptor&& other) noexcept: m_descriptor(other.Release()) {}
	Descriptor& operator=(Descriptor&& other) noexcept {
		std::swap(m_descriptor, other.m_descriptor);
		return *this;
	}

	[[nodiscard]] bool Is() const { return m_descriptor >= 0; }
	[[nodiscard]] int  Get() const { return m_descriptor; } // -1: none
	int                Release() { return std::exchange(m_descriptor, -1); }
	void               Close();

private:
	int m_descriptor = -1;
};

// A file as it is now, and how large: it can be read to its end also when it is deleted meanwhile. None: it is not there, or is no file.
Descriptor OpenToRead(const std::filesystem::path& file, uint64_t& bytes);
// The next so many bytes of it. False: there are not so many.
bool ReadAll(const Descriptor& file, std::span<uint8_t> into);

// Either listens or is a connection. Each packet comes whole and in order, and a descriptor may come with it. Nothing here waits: System::WaitForAny does, for several at once.
class LocalSocket {
public:
	enum class Got : uint8_t {
		Packet,
		Nothing, // yet
		Over     // the other end is gone, or sent more than there is room for
	};

	// Takes the place of a socket that lies there: only for the one who has the lock that belongs to it (OwnLock).
	bool Listen(const std::filesystem::path& at, Error& error);
	// The next one who has come and is this user, too; anybody else is hung up on.
	bool Accept(LocalSocket& connection);
	// False: nobody listens there, or another user does.
	bool Connect(const std::filesystem::path& to, Error& error);

	bool Send(std::span<const uint8_t> packet) const { return Send(m_socket.Get(), packet, -1); }
	// `with`: a descriptor that goes with it, or -1; it stays the sender's as well. False: there is no room, or nobody.
	static bool Send(int socket, std::span<const uint8_t> packet, int with);
	Got         Receive(std::span<uint8_t> into, size_t& size, Descriptor& with);
	void        Close() { m_socket.Close(); }

	[[nodiscard]] bool IsOpen() const { return m_socket.Is(); }
	[[nodiscard]] int  Get() const { return m_socket.Get(); }
	// For System::WaitFor and WaitForAny.
	[[nodiscard]] System::Socket Handle() const { return m_socket.Is() ? static_cast<System::Socket>(m_socket.Get()) : System::NO_SOCKET; }
	// The program at the other end, as a pidfd: it stays that one's, whoever gets its number later.
	[[nodiscard]] Descriptor Program() const;

private:
	Descriptor m_socket;
};

// Wakes a thread that waits for sockets.
class Waker {
public:
	Waker();

	[[nodiscard]] bool           Is() const { return m_event.Is(); } // false: the system had none to give
	void                         Ring();
	void                         Quiet(); // what rang until now was heard
	[[nodiscard]] System::Socket Handle() const { return m_event.Is() ? static_cast<System::Socket>(m_event.Get()) : System::NO_SOCKET; }

private:
	Descriptor m_event;
};

// A lock on a file, which is made when it is not there and never deleted, or on a folder. The system takes it away when the program ends, however that happens.
class OwnLock {
public:
	// False: another program has it, or this one already from somewhere else; or the file cannot be had.
	bool               Take(const std::filesystem::path& file_or_folder, Error& error);
	void               Release() { m_file.Close(); }
	[[nodiscard]] bool Is() const { return m_file.Is(); }

private:
	Descriptor m_file;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_LOCALSOCKET_H_
