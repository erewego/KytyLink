#ifndef KYTYLINK_TRANSPORT_DOOR_H_
#define KYTYLINK_TRANSPORT_DOOR_H_

#include "transport/address.h"
#include "transport/controlWay.h"
#include "transport/error.h"
#include "transport/handshake.h"
#include "transport/noise.h"
#include "transport/tcpSocket.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <utility>

namespace KytyLink {

// The first messages that a host has answered. The same one again is a recording and gets no answer. One for all doors of a host, and it stays when they
// close: a door that knew only its own would answer what another one has answered before. Any thread.
class FirstMessages {
public:
	static constexpr size_t REMEMBERED = 4096; // the last ones

	using Throwaway = std::span<const uint8_t, Noise::DH_BYTES>; // the app's key, which makes each first message another one

	[[nodiscard]] bool Has(Throwaway key) const;
	bool               Add(Throwaway key); // false: it was there

private:
	using Mark = std::array<uint8_t, Noise::DH_BYTES / 2>; // half of the key is enough: it is random

	static Mark        MarkOf(Throwaway key);
	[[nodiscard]] bool Find(const Mark& mark) const;

	mutable std::mutex           m_mutex;
	std::array<Mark, REMEMBERED> m_marks = {};
	size_t                       m_count = 0;
};

// Where a host waits for its app. Several may be at the door at once, each with little time, so that a stranger who says nothing keeps nobody out. When there
// is no more room, one has to go for the next: whoever has waited longest without a right first message, but when more than half of the places are held by those
// who have said one, whoever came first of these. They may be recordings, and an app says its last message as soon as it has the answer; without this rule they
// would leave so little room that silent callers push out an app before its first message is here. What somebody has said is always heard before he goes.
// Of one address only a few have room, and the next one takes the place of one of these: whoever calls without end from one device is in his own way first.
//
// Who has to go for another, or says nothing in time, has his connection cut; who said something wrong, or is a recording, has it ended. So an app can tell
// that it was not refused (TcpSocket::WasCut), and may try again.
//
// What it costs the host: a guest is some hundred bytes here; one who does not know the secret, a few hashes; one who does not know this host's lasting key,
// one multiplication on the curve, and one who knows it, two. It writes nothing down and answers nobody who may not come in.
//
// One thread, which should not stay away long: until it calls Next again, only the system's queue keeps those who come, and that has room for 64. What
// `admits` points to stays, and may be changed between two calls of Next.
class Door {
public:
	static constexpr size_t   MAX_GUESTS         = 16;
	static constexpr size_t   MAX_OF_ONE_ADDRESS = 4;
	static constexpr uint64_t GUEST_US           = 2000000; // from the connection to the last message of the handshake
	static constexpr uint64_t TELL_US            = 1000000; // Got::Refused comes no more often

	enum class Got : uint8_t {
		App,     // `way` is connected with one that may come in
		Asks,    // somebody wants to be paired: TakeAsker
		Refused, // somebody said something wrong, or nothing, and was sent away, `error` says why: for the log, he does not hear it. There may be thousands
		         // in a second, so it tells of one in each at most, and SentAway counts all
		Nothing  // until then; with an error when the system does not let anybody in
	};

	// Who asks for a code (protocol/pairing.h). He has said it whole, and has no answer yet.
	struct Asker {
		TcpSocket                              connection;
		Address                                from;
		std::array<uint8_t, PAIRING_ASK_BYTES> said = {};
	};

	// `answered` is the same for all doors of this host, and stays.
	bool Open(const Address& local, const Admits& admits, FirstMessages& answered, Error& error, CipherSet ciphers = CiphersHere());
	Got  Next(uint64_t until_us, ControlWay& way, Address& from, Error& error);
	void Close(); // sends away all who wait; nobody who is in
	// After Got::Asks, once.
	Asker TakeAsker() { return std::move(m_asker); }

	[[nodiscard]] Address Local() const { return m_listening.Local(); }
	// How many since it was opened: the refused ones, and those who had to go because others came.
	[[nodiscard]] uint64_t SentAway() const { return m_sent_away; }

private:
	struct Guest {
		TcpSocket                                  connection;
		Address                                    from;
		uint64_t                                   until_us = 0;
		Handshake                                  handshake;
		bool                                       answered = false; // he may come in, if he is not a recording
		size_t                                     wanted   = 0;
		size_t                                     here     = 0;
		std::array<uint8_t, Handshake::MOST_ASKED> in       = {};
	};
	enum class Step : uint8_t { Waits, In, Asks, Out };

	bool   LetCome(Error& error);
	Guest& PlaceFor(const Address& from);
	Step   Go(Guest& guest, Error& error);
	Step   Answer(Guest& guest, Error& error);
	void   LetGo(Guest& guest, bool cut = false);

	TcpSocket                     m_listening;
	Admits                        m_admits;
	CipherSet                     m_ciphers  = 0;
	FirstMessages*                m_answered = nullptr;
	std::array<Guest, MAX_GUESTS> m_guests; // one without a connection is a free place
	TcpSocket                     m_next;   // has no place yet: the one who is to go for him is heard first
	Address                       m_next_from;
	Asker                         m_asker;
	size_t                        m_turn      = 0; // whose is the next one: they are heard in turn
	uint64_t                      m_sent_away = 0;
	uint64_t                      m_tell_us   = 0; // when the next refusal may be told
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_DOOR_H_
