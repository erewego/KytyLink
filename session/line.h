#ifndef KYTYLINK_SESSION_LINE_H_
#define KYTYLINK_SESSION_LINE_H_

#include "protocol/control.h"
#include "transport/controlWay.h"
#include "transport/heartbeat.h"
#include "transport/sleeper.h"
#include "transport/tcpSocket.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// Ended by a zero, and cut when it is too long.
template <size_t N>
void SetText(std::array<char, N>& to, const char* text) {
	size_t i = 0;
	for (; i + 1 < N && text[i] != '\0'; i++) {
		to[i] = text[i];
	}
	to[i] = '\0';
}

// A close with a few words for the player.
Close Closing(CloseReason reason, const char* text = "");

// The connection that keeps order as both ends use it: the pings, and how it ends. One thread has it; what any thread may call is said.
class Line {
public:
	enum class Got : uint8_t {
		Message,
		Nothing, // until then
		Closed,  // the other end said so: Word() has why
		Lost     // it is gone without a word: Why() says what is known
	};

	// The app's end.
	bool Begin(TcpSocket connection, const SessionSecret& secret, uint64_t until_us, Error& error);
	// The host's: its Door connects Way(), and then it begins.
	void                      Begin();
	[[nodiscard]] ControlWay& Way() { return m_way; }

	// The next message that is for somebody else, until then. To be called again and again: it also sends what the pings need. The bytes stay until
	// the next call.
	Got Hear(uint64_t until_us, std::span<const uint8_t>& message);
	// Waits only when the other end takes nothing for so long that the system has no room left. False: it is over, and Hear will say so. A size of 0,
	// which is a message that could not be written, is false too.
	bool Say(std::span<const uint8_t> message);
	// The last word, or when the other end has said it, the answer. Waits a little for the other end, and then the connection is closed.
	void Finish(const Close& word);

	[[nodiscard]] const Close& Word() const { return m_word; }
	[[nodiscard]] const Error& Why() const { return m_why; }
	[[nodiscard]] bool         WasCut() const { return m_way.WasCut(); }
	[[nodiscard]] SessionKeys  TakeKeys() { return m_way.TakeKeys(); }

	// Any thread.

	// Datagrams of the other end were opened.
	void                   Heard(uint64_t now_us);
	[[nodiscard]] uint32_t TripUs() const;
	// What the other end's clock says when ours says `our_us`; 0: not known yet.
	[[nodiscard]] uint64_t TheirClock(uint64_t our_us) const;
	// For PadSoundReceiver::BestTrip.
	[[nodiscard]] std::optional<int64_t> BestTrip() const;

private:
	static constexpr uint64_t GOODBYE_US = 300000;

	ControlWay m_way;
	Close      m_word;
	Error      m_why;
	bool       m_closed = false; // by the other end
	bool       m_lost   = false;

	mutable std::mutex m_mutex;
	Heartbeat          m_beat {0};
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_LINE_H_
