#include "transport/handshake.h"

#include <algorithm>

namespace KytyLink {

namespace {

constexpr std::array<uint8_t, 8> NAME = {'K', 'y', 't', 'y', 'L', 'i', 'n', 'k'};

using Prologue = std::array<uint8_t, NAME.size() + Handshake::HEAD_BYTES>;

Prologue PrologueOf(Handshake::Way way) {
	Prologue prologue = {};
	std::copy(NAME.begin(), NAME.end(), prologue.begin());
	prologue[NAME.size()]     = Handshake::VERSION;
	prologue[NAME.size() + 1] = static_cast<uint8_t>(way);
	return prologue;
}

const Noise::Pattern& PatternOf(Handshake::Way way) {
	return way == Handshake::Way::Paired ? Noise::IK : Noise::NN_PSK0;
}

CipherKind BestOf(int ciphers) {
	return (ciphers & static_cast<int>(CipherKind::Aes256Gcm)) != 0          ? CipherKind::Aes256Gcm
	       : (ciphers & static_cast<int>(CipherKind::ChaCha20Poly1305)) != 0 ? CipherKind::ChaCha20Poly1305
	                                                                         : CipherKind::None;
}

constexpr char NO_CIPHER[] = "the two ends have no cipher in common";

} // namespace

void Handshake::Forget() {
	m_noise.Forget();
	m_to_app.Forget();
	m_to_host.Forget();
	m_cipher = CipherKind::None;
	m_way    = Way::None;
}

size_t Handshake::Ask(const SessionSecret& secret, CipherSet ciphers, std::span<uint8_t> out, Error& error) {
	if (!secret.Is()) {
		error.Set("there is no secret for this session");
		return 0;
	}
	return Ask(Way::Secret, {.psk = &secret.m_key}, ciphers, out, error);
}

size_t Handshake::Ask(const DeviceKey& own, const PublicKey& host, CipherSet ciphers, std::span<uint8_t> out, Error& error) {
	if (!own.Is()) {
		error.Set("this device has no key of its own: it is not paired");
		return 0;
	}
	return Ask(Way::Paired, {.s = &own.m_pair, .rs = &host}, ciphers, out, error);
}

size_t Handshake::Ask(Way way, const Noise::HandshakeState::Known& known, CipherSet ciphers, std::span<uint8_t> out, Error& error) {
	const WipesStack wipes;
	const size_t size     = way == Way::Paired ? PAIRED_ASKS : SECRET_ASKS;
	const auto   prologue = PrologueOf(way);
	m_way                 = way;
	m_ciphers             = static_cast<CipherSet>(ciphers & CiphersHere());
	m_cipher              = CipherKind::None;
	if (m_ciphers == 0) {
		error.Set(NO_CIPHER);
		return 0;
	}
	if (out.size() < size || !m_noise.Initialize(PatternOf(way), true, prologue, known)) {
		error.Set("the connection cannot begin");
		return 0;
	}
	std::copy_n(prologue.end() - HEAD_BYTES, HEAD_BYTES, out.begin());
	if (m_noise.WriteMessage(std::span(&m_ciphers, 1), out.subspan(HEAD_BYTES, size - HEAD_BYTES)) != size - HEAD_BYTES) {
		error.Set("what is kept as the host's key is none");
		return 0;
	}
	return size;
}

bool Handshake::Answered(const Answer& answer, Here& here, Error& error) {
	const WipesStack wipes;
	uint8_t chosen = 0;
	if (!m_noise.ReadMessage(answer, std::span(&chosen, 1)) || !m_noise.Split(m_to_host, m_to_app)) {
		error.Set("the other end is not the one that this device knows, or the answer was changed on its way");
		return false;
	}
	m_cipher = BestOf(chosen);
	if (static_cast<uint8_t>(m_cipher) != chosen || (chosen & m_ciphers) == 0) { // zero is the host's word for: none in common
		error.Set(NO_CIPHER);
		return false;
	}
	return Record::Seal(m_to_host, Record::Kind::Here, {}, here) == here.size();
}

size_t Handshake::AskedBytes(std::span<const uint8_t, HEAD_BYTES> head, const Admits& admits, Error& error) {
	const auto way = static_cast<Way>(head[1]);
	if (head[0] != VERSION) {
		error.Set("it speaks another version, or is not KytyLink's");
	} else if (way == Way::Secret && admits.secret != nullptr && admits.secret->Is()) {
		return SECRET_ASKS;
	} else if (way == Way::Paired && admits.own != nullptr && admits.own->Is() && admits.devices != nullptr) {
		return PAIRED_ASKS;
	} else if (way == Way::Asks && admits.asks != nullptr && *admits.asks) {
		return PAIRING_ASK_BYTES;
	} else {
		error.Set("it wants to come in by a way that is not open");
	}
	return 0;
}

bool Handshake::Asked(std::span<const uint8_t> asked, const Admits& admits, CipherSet ciphers, Answer& answer, Error& error) {
	const WipesStack wipes;
	Forget();
	const size_t wanted = asked.size() < HEAD_BYTES ? 0 : AskedBytes(asked.first<HEAD_BYTES>(), admits, error);
	if (wanted == 0 || wanted != asked.size() || static_cast<Way>(asked[1]) == Way::Asks) {
		if (!error.Any()) {
			error.Set("that is no first message");
		}
		return false;
	}
	m_way               = static_cast<Way>(asked[1]);
	const bool paired   = m_way == Way::Paired;
	uint8_t    theirs   = 0;
	const auto prologue = PrologueOf(m_way);
	if (!m_noise.Initialize(PatternOf(m_way), false, prologue,
	                        paired ? Noise::HandshakeState::Known {.s = &admits.own->m_pair} : Noise::HandshakeState::Known {.psk = &admits.secret->m_key}) ||
	    !m_noise.ReadMessage(asked.subspan(HEAD_BYTES), std::span(&theirs, 1))) {
		error.Set(paired ? "it does not know this host's key" : "it does not know this session's secret");
		return false;
	}
	if (paired && admits.devices->Find(Other()) == nullptr) {
		error.Set("it is not paired with this host, or no longer");
		return false;
	}
	m_cipher            = BestOf(ciphers & CiphersHere() & theirs);
	const auto   chosen = static_cast<uint8_t>(m_cipher);
	if (m_noise.WriteMessage(std::span(&chosen, 1), answer) != answer.size() || !m_noise.Split(m_to_host, m_to_app)) {
		error.Set("the connection cannot begin");
		return false;
	}
	return true;
}

bool Handshake::IsHere(Here& here, Error& error) {
	const WipesStack wipes;
	Record::Kind             kind = Record::Kind::Last;
	std::span<const uint8_t> nothing;
	if (m_cipher == CipherKind::None) {
		error.Set(NO_CIPHER);
		return false;
	}
	if (ByteReader(here).U16() != here.size() - Record::SIZE_BYTES || !Record::Open(m_to_host, std::span(here).subspan(Record::SIZE_BYTES), kind, nothing) ||
	    kind != Record::Kind::Here) {
		error.Set("it did not understand the answer: something recorded, or changed on its way");
		return false;
	}
	return true;
}

} // namespace KytyLink
