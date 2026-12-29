#ifndef KYTYLINK_TRANSPORT_SYSTEM_H_
#define KYTYLINK_TRANSPORT_SYSTEM_H_

#include "transport/address.h"
#include "transport/error.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Where Linux and Windows name the same things differently. For the files of this library.
namespace KytyLink::System {

using Socket                      = uintptr_t;
inline constexpr Socket NO_SOCKET = ~uintptr_t {0};

struct SocketAddress { // a sockaddr of either family
	alignas(8) std::array<uint8_t, 128> bytes = {};
	int size                                  = 0;
};
SocketAddress ToSystem(const Address& address);
Address       FromSystem(const SocketAddress& address);

[[nodiscard]] int         LastCode();
[[nodiscard]] bool        WouldWait(int code); // not an error: nothing is there yet, or the buffer is full
[[nodiscard]] bool        IsCut(int code);     // the other end cut the connection, or had nothing more to do with it
[[nodiscard]] const char* Words(int code);     // null: none for this one

// Never waits, is not handed on to programs that this one starts, and a V6 one takes no V4.
Socket                OpenSocket(bool tcp, Family family, Error& error);
void                  CloseSocket(Socket& socket);
void                  CutSocket(Socket& socket); // TCP: the other end gets an error instead of an end
bool                  Bind(Socket socket, const Address& local, Error& error);
[[nodiscard]] Address LocalAddress(Socket socket);
bool                  SetOption(Socket socket, int level, int name, int value);
[[nodiscard]] int     GetOption(Socket socket, int level, int name); // -1: it has none
// 0, or the system's code.
int Connect(Socket socket, const Address& to);

// TCP. What waits does so until then at most, and returns false when it was for nothing.
bool   BeginListening(Socket socket);
Socket Accept(Socket listening, Address& from);
void   SetUpConnection(Socket socket);
bool   WaitFor(Socket socket, bool to_send, uint64_t until_us);
// Until something came on one of them, 32 at most; ready[i] says on which.
bool   WaitForAny(std::span<const Socket> sockets, std::span<bool> ready, uint64_t until_us);
int    PendingCode(Socket socket);
// At most about so many bytes that the other end has not taken yet; what is more waits at the sender.
void LimitUnsent(Socket socket, uint32_t bytes);
// Both directions are over, for every program that has it.
void EndConnection(Socket socket);
// Linux: one that came from another program, NO_SOCKET and closed when it is no TCP connection. Elsewhere none ever comes.
Socket            TakeConnection(int descriptor);
[[nodiscard]] int DescriptorOf(Socket socket); // -1: none
// How many bytes; -1: LastCode() has the reason. 0 from Receive: the other end closed.
ptrdiff_t Send(Socket socket, std::span<const uint8_t> bytes);
ptrdiff_t Receive(Socket socket, std::span<uint8_t> into);

} // namespace KytyLink::System

#endif // KYTYLINK_TRANSPORT_SYSTEM_H_
