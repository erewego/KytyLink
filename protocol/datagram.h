#ifndef KYTYLINK_PROTOCOL_DATAGRAM_H_
#define KYTYLINK_PROTOCOL_DATAGRAM_H_

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

// What every UDP packet between the two ends looks like: a header that can be read by anyone but not changed, a body, and the
// cipher's tag. Nothing in this library knows sockets, threads or a clock: datagrams and the time come in from outside.
namespace KytyLink {

// Ethernet's 1,500 bytes less the headers of IPv6 and UDP, so that no datagram is cut up on its way.
inline constexpr size_t MAX_DATAGRAM = 1452;
inline constexpr size_t HEADER_BYTES = 16;
inline constexpr size_t TAG_BYTES    = 16;
inline constexpr size_t MAX_BODY     = MAX_DATAGRAM - HEADER_BYTES - TAG_BYTES;

// What is late or lost is treated differently on each. Control goes over a connection that keeps order, not in datagrams.
enum class Channel : uint8_t { Control = 0, Picture = 1, Sound = 2, Input = 3, Effects = 4 };

enum class Side : uint8_t { Host = 0, App = 1 };

// `sequence` counts what one side has sent in this session, over all channels. No number is used twice, so side and sequence
// together are the cipher's nonce, for a key that belongs to this session alone.
struct Header {
	uint32_t session  = 0;
	Side     from     = Side::Host;
	Channel  channel  = Channel::Control;
	uint8_t  kind     = 0; // the channel's own
	uint64_t sequence = 0;
};

// Makes a body unreadable and says whether one arrived as it was sent. The 16 bytes of the header are covered by the tag. Seal is
// called by every thread that sends, at the same time.
class Cipher {
public:
	Cipher()                         = default;
	Cipher(const Cipher&)            = delete;
	Cipher& operator=(const Cipher&) = delete;
	virtual ~Cipher()                = default;

	virtual bool Seal(const Header& header, std::span<const uint8_t, HEADER_BYTES> header_bytes, std::span<uint8_t> body,
	                  std::span<uint8_t, TAG_BYTES> tag) = 0;
	virtual bool Open(const Header& header, std::span<const uint8_t, HEADER_BYTES> header_bytes, std::span<uint8_t> body,
	                  std::span<const uint8_t, TAG_BYTES> tag) = 0;
};

struct Opened {
	Header                   header;
	std::span<const uint8_t> body; // inside the datagram it came in
	uint64_t                 came_us = 0; // when the system had it, by the caller's clock: before now when his thread came late. 0: the system does not say. The caller fills it in
};

// One end of the way. All that an end sends in a session goes through one of these: it hands out the sequence numbers. Seal may
// be called from several threads at once, Open from one at a time.
class DatagramEnd {
public:
	// One that comes so many later than the newest is refused: a tenth of a second at full speed.
	static constexpr uint64_t WINDOW = 8192;

	DatagramEnd(uint32_t session, Side side, Cipher& cipher): m_cipher(cipher), m_session(session), m_side(side) {}

	// Where a body is written before Seal.
	static std::span<uint8_t> BodyOf(std::span<uint8_t> datagram);

	// Finishes the datagram whose body of `body_bytes` is in its place. The datagram's size, or 0: it must not be sent.
	size_t Seal(Channel channel, uint8_t kind, std::span<uint8_t> datagram, size_t body_bytes);

	// False: not from the other end of this session, changed on the way, here before, or too old to know that. Reads the body in
	// place, so `datagram` changes.
	bool Open(std::span<uint8_t> datagram, Opened& out);

private:
	[[nodiscard]] bool WasHere(uint64_t sequence) const;
	void               NoteHere(uint64_t sequence);

	Cipher&               m_cipher;
	std::atomic<uint64_t> m_next {1};
	uint32_t              m_session;
	Side                  m_side;

	uint64_t                          m_newest = 0; // that came
	std::array<uint64_t, WINDOW / 64> m_here   = {}; // a bit for each of the last ones
};

// The pictures, or the sound pieces, that one sender object sends are counted from 1. That count never falls while the sequence
// rises, so when it does, another sender has taken over in the same session, and its receiver starts afresh. A count that is wrong
// once does the same, and costs what was arriving at the time, not the channel.
class SenderWatch {
public:
	enum class Is : uint8_t { Same, Another, OneBefore }; // the last: it comes late, from a sender that is gone

	Is Note(uint64_t sequence, uint32_t number);

private:
	uint64_t m_from     = 0; // where this sender began
	uint64_t m_sequence = 0;
	uint32_t m_number   = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_DATAGRAM_H_
