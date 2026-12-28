#include "transport/controlWay.h"

#include "protocol/bytes.h"
#include "transport/offer.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t SEND_US = 5000000; // so long the other end may take nothing

constexpr size_t SAID_KEYS_BYTES = 8 + KEY_BYTES; // Record::Kind::Keys: the number, the random bytes

} // namespace

ControlWay::~ControlWay() {
	Forget();
}

template <typename Ask>
bool ControlWay::Begin(TcpSocket connection, uint64_t until_us, Error& error, Ask ask) {
	Handshake                                  handshake;
	std::array<uint8_t, Handshake::MOST_ASKED> asked = {};
	m_over                                           = true;
	m_connection.Close();
	Forget();
	const size_t size = ask(handshake, std::span<uint8_t>(asked));
	const bool   ok   = size != 0 && Shake(connection, handshake, std::span(asked).first(size), until_us, error);
	m_was_cut         = connection.WasCut();
	if (ok) {
		Start(std::move(connection), Side::App, handshake);
	} else if (m_was_cut) {
		error.Set("the other end cut the connection: too many may be calling it");
	}
	return ok;
}

bool ControlWay::Shake(TcpSocket& connection, Handshake& handshake, std::span<const uint8_t> asked, uint64_t until_us, Error& error) {
	Handshake::Answer answer = {};
	Handshake::Here   here   = {};
	if (!connection.Send(asked, until_us, error)) {
		return false;
	}
	for (auto left = std::span<uint8_t>(answer); !left.empty();) {
		Error        why;
		const size_t got = connection.Receive(left, until_us, why);
		if (got == 0) {
			error.Set(!why.Any()                                 ? "the other end says nothing"
			          : handshake.By() == Handshake::Way::Paired ? "the other end hung up: this device may no longer be paired, or the versions differ"
			                                                     : "the other end hung up: it may know another secret, or the versions differ");
			return false;
		}
		left = left.subspan(got);
	}
	return handshake.Answered(answer, here, error) && connection.Send(here, until_us, error);
}

bool ControlWay::Begin(TcpSocket connection, const SessionSecret& secret, CipherSet ciphers, uint64_t until_us, Error& error) {
	return Begin(std::move(connection), until_us, error,
	             [&](Handshake& handshake, std::span<uint8_t> asked) { return handshake.Ask(secret, ciphers, asked, error); });
}

bool ControlWay::Begin(TcpSocket connection, const DeviceKey& own, const PublicKey& host, CipherSet ciphers, uint64_t until_us, Error& error) {
	return Begin(std::move(connection), until_us, error,
	             [&](Handshake& handshake, std::span<uint8_t> asked) { return handshake.Ask(own, host, ciphers, asked, error); });
}

bool ControlWay::Answer(TcpSocket connection, const SessionSecret& secret, uint64_t until_us, Error& error) {
	Handshake                                   handshake;
	std::array<uint8_t, Handshake::SECRET_ASKS> asked  = {};
	Handshake::Answer                           answer = {};
	Handshake::Here                             here   = {};
	m_over                                             = true;
	m_connection.Close();
	Forget();
	const auto read = [&](std::span<uint8_t> left) {
		while (!left.empty()) {
			Error        why;
			const size_t got = connection.Receive(left, until_us, why);
			if (got == 0) {
				error.Set(why.Any() ? "it went away" : "it says nothing");
				return false;
			}
			left = left.subspan(got);
		}
		return true;
	};
	if (!read(asked) || !handshake.Asked(asked, {.secret = &secret}, CiphersHere(), answer, error) || !connection.Send(answer, until_us, error) || !read(here) ||
	    !handshake.IsHere(here, error)) {
		return false;
	}
	Start(std::move(connection), Side::Host, handshake);
	return true;
}

void ControlWay::Start(TcpSocket connection, Side own, Handshake& handshake) {
	Forget();
	m_connection = std::move(connection);
	m_own        = own;
	m_cipher     = handshake.m_cipher;
	m_hash       = handshake.m_noise.GetHandshakeHash();
	m_to_send    = std::move(own == Side::Host ? handshake.m_to_app : handshake.m_to_host);
	m_to_receive = std::move(own == Side::Host ? handshake.m_to_host : handshake.m_to_app);
	if (own == Side::Host && handshake.By() == Handshake::Way::Paired) {
		m_device = handshake.Other();
	}
	m_ended = false;
	m_over  = false;
}

void ControlWay::Forget() {
	const std::lock_guard lock(m_keys_mutex);
	m_to_send.Forget();
	m_to_receive.Forget();
	m_keys    = {};
	m_number  = 0;
	m_open    = false;
	m_in_here = 0;
	m_device.reset();
	Wipe(m_out);
	Wipe(m_in);
}

SessionKeys ControlWay::TakeKeys() {
	if (m_own == Side::App) {
		const std::lock_guard lock(m_keys_mutex);
		return m_over || m_ended ? SessionKeys() : std::exchange(m_keys, SessionKeys());
	}
	Offered                  offer = {};
	SecretBytes<SHARE_BYTES> share;
	SessionKeys              keys;
	Error                    ignored;
	const bool               told = OfferKeys(offer, ignored) && MakeKeys(offer, keys, share.bytes, ignored) && TellKeys(share.bytes, ignored);
	return told ? std::move(keys) : SessionKeys();
}

bool ControlWay::OfferKeys(std::span<uint8_t, OFFER_BYTES> offer, Error& error) {
	const std::lock_guard lock(m_keys_mutex);
	if (m_over || m_ended || m_own != Side::Host) {
		error.Set("there is no connection to an app");
		return false;
	}
	m_number++;
	m_open = true;
	Offer {.cipher = m_cipher, .number = m_number}.Write(offer, m_hash);
	return true;
}

bool ControlWay::TellKeys(std::span<uint8_t> share, Error& error) {
	const std::lock_guard        lock(m_keys_mutex); // until it is said: the numbers have to go up at the app as well
	SecretBytes<SAID_KEYS_BYTES> say;
	Share                        read;
	Offered                      offer = {};
	const bool                   ours  = Share::Read(share, read) && m_open && read.number == m_number;
	Wipe(share);
	Offer {.cipher = m_cipher, .number = m_number}.Write(offer, m_hash);
	if (!ours || SessionKeys::From(offer, read.random, Side::App).Session() != read.session) { // the last: of another connection's offer
		error.Set("these keys were not asked for, or were said before");
		return false;
	}
	m_open = false;
	ByteWriter w(say.bytes);
	w.U64(read.number);
	w.Bytes(read.random.bytes);
	return SendSealed(Record::Kind::Keys, say.bytes, NEVER, error);
}

// App: only upwards, so that no number, and with it no key, is there a second time.
bool ControlWay::NoteKeys(std::span<const uint8_t> said) {
	const std::lock_guard lock(m_keys_mutex);
	ByteReader            r(said);
	const uint64_t        number = r.U64();
	const auto            bytes  = r.Bytes(KEY_BYTES);
	if (m_own != Side::App || !r.Ok() || r.Left() != 0 || number <= m_number) {
		return false;
	}
	Key     random;
	Offered offer = {};
	std::copy(bytes.begin(), bytes.end(), random.bytes.begin());
	Offer {.cipher = m_cipher, .number = number}.Write(offer, m_hash);
	m_number = number;
	m_keys   = SessionKeys::From(offer, random, Side::App);
	return true;
}

bool ControlWay::SendSealed(Record::Kind kind, std::span<const uint8_t> what, uint64_t until_us, Error& error) {
	const std::lock_guard lock(m_sending);
	if (m_over) {
		error.Set("the connection is over");
		return false;
	}
	const size_t size = Record::Seal(m_to_send, kind, what, m_out);
	if (size == 0 || !m_connection.Send(std::span(m_out).first(size), std::min(until_us, NowUs() + SEND_US), error)) {
		m_over = true;
		return false;
	}
	return true;
}

bool ControlWay::Send(std::span<const uint8_t> message, Error& error) {
	if (message.empty() || message.size() > MAX_CONTROL) {
		error.Set("a message has 1 to 4096 bytes");
		return false;
	}
	return SendSealed(Record::Kind::Message, message, NEVER, error);
}

ControlWay::Got ControlWay::Receive(uint64_t until_us, std::span<const uint8_t>& message, Error& error) {
	message = {};
	if (m_ended) {
		return Got::Ended;
	}
	if (m_over) {
		error.Set("the connection is over");
		return Got::Broken;
	}
	for (;;) {
		size_t sealed = 0;
		if (m_in_here >= Record::SIZE_BYTES) {
			sealed = ByteReader(m_in).U16();
			if (sealed < Record::ADDED_BYTES || sealed > MAX_CONTROL + Record::ADDED_BYTES) {
				break;
			}
		}
		const size_t wanted = Record::SIZE_BYTES + sealed;
		if (m_in_here < wanted) {
			Error        why;
			const size_t got = m_connection.Receive(std::span(m_in).subspan(m_in_here, wanted - m_in_here), until_us, why);
			if (why.Any()) {
				error  = why;
				m_over = true;
				return Got::Broken;
			}
			if (got == 0) {
				return Got::Nothing;
			}
			m_in_here += got;
			continue;
		}
		Record::Kind             kind = Record::Kind::Here;
		std::span<const uint8_t> what;
		m_in_here = 0;
		if (!Record::Open(m_to_receive, std::span(m_in).subspan(Record::SIZE_BYTES, sealed), kind, what)) {
			break;
		}
		if (kind == Record::Kind::Last && what.empty()) {
			m_ended = true;
			return Got::Ended;
		}
		if (kind == Record::Kind::Message && !what.empty()) {
			message = what;
			return Got::Message;
		}
		const bool noted = kind == Record::Kind::Keys && NoteKeys(what);
		Wipe(std::span(m_in).subspan(Record::SIZE_BYTES, sealed)); // what the keys were made of
		if (!noted) {
			m_over = true;
			error.Set("the connection is over: the other end said what cannot be");
			return Got::Broken;
		}
	}
	error.Set("the connection is over: a message was changed on its way");
	m_over = true;
	return Got::Broken;
}

void ControlWay::End(uint64_t until_us) {
	Error                    ignored;
	std::span<const uint8_t> message;
	if (SendSealed(Record::Kind::Last, {}, until_us, ignored)) {
		// Closed with something unread, the system would throw away what is still on its way to the other end.
		while (NowUs() < until_us && Receive(until_us, message, ignored) == Got::Message) {
		}
	}
	m_over = true;
	m_connection.Close();
	Forget();
}

} // namespace KytyLink
