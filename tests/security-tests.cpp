// Who gets in and who does not: the Noise protocol against published values, the handshake against somebody in between, the door against strangers, the keys
// for datagrams, and the files with lasting keys.
#include "protocol/bytes.h"
#include "tests/acquaintance.h"
#include "tests/noise-vectors.h"
#include "transport/controlWay.h"
#include "transport/datagramWay.h"
#include "transport/devices.h"
#include "transport/door.h"
#include "transport/handshake.h"
#include "transport/noise.h"
#include "transport/offer.h"
#include "transport/record.h"
#include "transport/sleeper.h"
#include "transport/system.h"
#include "transport/tcpSocket.h"

#include <sodium.h>

#ifndef _WIN32
#include <ctime>
#include <pthread.h>
#include <sys/stat.h>
#ifdef __linux__
#include <cerrno>
#include <cstddef>
#include <iterator>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#else
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

// Only a build with optimisation leaves no key on the stack (WipeStack), and sanitizers have a stack of their own making.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define KYTYLINK_SANITIZED
#endif
#endif
#if !defined(_WIN32) && defined(__OPTIMIZE__) && !defined(KYTYLINK_SANITIZED) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define KYTYLINK_LOOKS_AT_STACK
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

using namespace KytyLink;

// The published values say what the throwaway key is. Only this program can do that.
namespace KytyLink::Noise {
struct FixedEphemeral {
	static void Set(HandshakeState& state, const Key& secret) {
		state.m_e     = KeyPair::From(secret);
		state.m_has_e = true;
	}
};
} // namespace KytyLink::Noise

namespace KytyLink {
struct HandshakeKeys {
	static Noise::CipherState& ToApp(Handshake& handshake) { return handshake.m_to_app; }
};
} // namespace KytyLink

namespace {

int g_failed = 0;

void Check(bool ok, const char* what) {
	if (!ok) {
		g_failed++;
		std::printf("FAILED: %s\n", what);
	}
}

using Bytes = std::vector<uint8_t>;

Bytes Hex(std::string_view text) {
	Bytes  bytes(text.size() / 2);
	size_t size = 0;
	sodium_hex2bin(bytes.data(), bytes.size(), text.data(), text.size(), nullptr, &size, nullptr);
	Check(size == bytes.size() && text.size() % 2 == 0, "digits");
	return bytes;
}

template <typename T>
T KeyOf(const Bytes& bytes) {
	T key;
	Check(bytes.size() == key.bytes.size(), "a key's size");
	std::copy_n(bytes.begin(), key.bytes.size(), key.bytes.begin());
	return key;
}

Bytes Random(size_t size) {
	Bytes bytes(size);
	if (size != 0) {
		randombytes_buf(bytes.data(), bytes.size());
	}
	return bytes;
}

uint64_t In(uint32_t ms) {
	return NowUs() + ms * uint64_t {1000};
}

uint64_t ProcessorUs() { // of this thread
#ifdef _WIN32
	FILETIME   made, ended, kernel, user;
	const auto us = [](const FILETIME& t) { return (uint64_t {t.dwHighDateTime} << 32u | t.dwLowDateTime) / 10; };
	return GetThreadTimes(GetCurrentThread(), &made, &ended, &kernel, &user) != 0 ? us(kernel) + us(user) : 0;
#else
	timespec t = {};
	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
	return static_cast<uint64_t>(t.tv_sec) * 1000000 + static_cast<uint64_t>(t.tv_nsec) / 1000;
#endif
}

// ---- the Noise protocol by itself

void Published(const NoiseVector& v) {
	const auto&           pattern = std::strcmp(v.protocol_name, Noise::IK.protocol_name) == 0 ? Noise::IK : Noise::NN_PSK0;
	const Bytes           prologue = Hex(v.prologue);
	Noise::HandshakeState init, resp;
	Noise::CipherState    init_first, init_second, resp_first, resp_second;
	Noise::KeyPair        init_s, resp_s;
	Key                   psk;
	Check(std::strcmp(v.protocol_name, pattern.protocol_name) == 0, "the pattern");
	if (v.psk != nullptr) {
		psk = KeyOf<Key>(Hex(v.psk));
	}
	if (v.init_static != nullptr) {
		init_s = Noise::KeyPair::From(KeyOf<Key>(Hex(v.init_static)));
		resp_s = Noise::KeyPair::From(KeyOf<Key>(Hex(v.resp_static)));
	}
	Check(init.Initialize(pattern, true, prologue, {.s = &init_s, .rs = &resp_s.shown, .psk = &psk}) &&
	          resp.Initialize(pattern, false, prologue, {.s = &resp_s, .psk = &psk}),
	      "both begin");
	Noise::FixedEphemeral::Set(init, KeyOf<Key>(Hex(v.init_ephemeral)));
	Noise::FixedEphemeral::Set(resp, KeyOf<Key>(Hex(v.resp_ephemeral)));
	for (size_t i = 0; i < v.messages.size(); i++) {
		const Bytes payload = Hex(v.messages[i].payload), ciphertext = Hex(v.messages[i].ciphertext);
		const bool  from_init = i % 2 == 0;
		Bytes       said(ciphertext.size()), heard(payload.size());
		bool        ok = false;
		if (i < 2) {
			ok = (from_init ? init : resp).WriteMessage(payload, said) == said.size() && (from_init ? resp : init).ReadMessage(ciphertext, heard);
			if (i == 1) {
				ok = ok && init.Split(init_first, init_second) && resp.Split(resp_first, resp_second);
				Check(Bytes(init.GetHandshakeHash().begin(), init.GetHandshakeHash().end()) == Hex(v.handshake_hash) &&
				          init.GetHandshakeHash() == resp.GetHandshakeHash(),
				      "the hash of the handshake as published");
				Check(v.init_static == nullptr || resp.RemoteStatic() == init_s.shown, "who called");
			}
		} else {
			ok = (from_init ? init_first : resp_second).EncryptWithAd({}, payload, said) &&
			     (from_init ? resp_first : init_second).DecryptWithAd({}, ciphertext, heard);
		}
		Check(ok && said == ciphertext, "what is said is as published");
		Check(ok && heard == payload, "and what is heard");
	}
	std::printf("as published: %s\n", v.protocol_name);
}

void CipherStates() {
	const Key          key = KeyOf<Key>(Random(KEY_BYTES));
	Noise::CipherState to, from;
	const Bytes        text = Random(40);
	Bytes              sealed(text.size() + Noise::SEAL_BYTES), back(text.size());
	to.InitializeKey(key);
	from.InitializeKey(key);
	Check(to.EncryptWithAd({}, text, sealed), "encrypted");
	Bytes changed = sealed;
	changed[3] ^= 1;
	Check(!from.DecryptWithAd({}, changed, back) && !from.DecryptWithAd(text, sealed, back), "something else is refused");
	Check(from.DecryptWithAd({}, sealed, back) && back == text, "and the count did not go on for it");
	Check(!from.DecryptWithAd({}, sealed, back), "the same again is refused");

	// Rekey by the definition: ENCRYPT(k, 2^64 - 1, nothing, 32 zeros), its first 32 bytes; the number goes on.
	std::array<uint8_t, 48> by_hand = {};
	const Bytes             nonce   = Hex("00000000ffffffffffffffff");
	const Bytes             zeros(32), second = Hex("000000000100000000000000");
	crypto_aead_chacha20poly1305_ietf_encrypt(by_hand.data(), nullptr, zeros.data(), zeros.size(), nullptr, 0, nullptr, nonce.data(), key.bytes.data());
	Bytes right(sealed.size());
	crypto_aead_chacha20poly1305_ietf_encrypt(right.data(), nullptr, text.data(), text.size(), nullptr, 0, nullptr, second.data(), by_hand.data());
	to.Rekey();
	Check(to.EncryptWithAd({}, text, sealed) && sealed == right, "the changed key as the specification has it");
	Check(!from.DecryptWithAd({}, sealed, back), "one who did not change it understands nothing");
	from.Rekey();
	Check(from.DecryptWithAd({}, sealed, back) && back == text, "one who did does");

	to.SetNonce(UINT64_MAX - 1);
	Check(to.EncryptWithAd({}, text, sealed) && !to.EncryptWithAd({}, text, sealed) && !to.EncryptWithAd({}, text, sealed), "the last number is not used");
	from.SetNonce(UINT64_MAX);
	Check(!from.DecryptWithAd({}, sealed, back), "nor heard");
	Noise::CipherState moved;
	moved = std::move(from);
	Check(moved.HasKey() && !from.HasKey(), "a key that was given away is gone"); // NOLINT
	static_assert(!std::is_copy_constructible_v<Noise::CipherState> && !std::is_copy_assignable_v<Noise::CipherState>, "a key with its count is not copied");
}

void WrongUse() {
	const auto            own = Noise::KeyPair::Generate(), other = Noise::KeyPair::Generate();
	Key                   psk = KeyOf<Key>(Random(KEY_BYTES));
	Noise::HandshakeState a, b;
	Noise::CipherState    first, second;
	Bytes                 room(200), none;
	Check(!a.Initialize(Noise::NN_PSK0, true, {}, {}) && !a.Initialize(Noise::IK, true, {}, {.s = &own}) &&
	          !a.Initialize(Noise::IK, true, {}, {.rs = &other.shown}) && !a.Initialize(Noise::IK, false, {}, {.psk = &psk}),
	      "not without what the pattern needs");
	Check(a.WriteMessage({}, room) == 0, "nothing is said by one who did not begin");
	Check(b.Initialize(Noise::NN_PSK0, false, {}, {.psk = &psk}) && b.WriteMessage({}, room) == 0, "nor out of turn");
	Check(!b.ReadMessage(Random(48), none), "and then it is over");
	Check(a.Initialize(Noise::NN_PSK0, true, {}, {.psk = &psk}) && !a.Split(first, second) && !first.HasKey(), "no keys before the end");
	Check(a.Initialize(Noise::NN_PSK0, true, {}, {.psk = &psk}) && a.WriteMessage({}, std::span(room).first(47)) == 0, "no room");
	Check(a.Initialize(Noise::NN_PSK0, true, {}, {.psk = &psk}) && a.WriteMessage({}, room) == 48, "a message");
	const Bytes one(room.begin(), room.begin() + 48);
	Check(a.Initialize(Noise::NN_PSK0, true, {}, {.psk = &psk}) && a.WriteMessage({}, room) == 48 && !std::equal(one.begin(), one.end(), room.begin()),
	      "is another one each time");
}

// Points for which the result does not depend on the secret, also written in the other ways that a receiver takes for the same.
std::vector<PublicKey> LowPoints() {
	std::vector<PublicKey> points;
	for (const char* hex: {"0000000000000000000000000000000000000000000000000000000000000000", "0100000000000000000000000000000000000000000000000000000000000000",
	                       "e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800", "5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157",
	                       "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f", "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
	                       "eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"}) {
		points.push_back(KeyOf<PublicKey>(Hex(hex)));
		points.push_back(points.back());
		points.back().bytes[31] |= 0x80;
	}
	return points;
}

void LowOrder() {
	const auto own  = Noise::KeyPair::Generate();
	const Key  psk  = KeyOf<Key>(Random(KEY_BYTES));
	bool       ok   = true;
	size_t     tried = 0;
	for (const auto& low: LowPoints()) {
		Key          shared;
		KnownDevices devices;
		PublicKey    read;
		Error        error;
		ok = ok && !Noise::Dh(own.secret, low, shared) && !devices.Add(low, std::string_view("x"), 1, error) && devices.All().empty() &&
		     !ReadKey(std::string_view(TextOf(low).data()), read);
		// A host whose key is one, and a throwaway key that is one.
		Noise::HandshakeState a, b;
		Bytes                 room(200), none;
		ok = ok && a.Initialize(Noise::IK, true, {}, {.s = &own, .rs = &low}) && a.WriteMessage({}, room) == 0;
		ok = ok && a.Initialize(Noise::NN_PSK0, true, {}, {.psk = &psk}) && a.WriteMessage({}, room) == 48;
		Bytes answer(low.bytes.begin(), low.bytes.end());
		answer.resize(48);
		ok = ok && !a.ReadMessage(answer, none);
		ok = ok && b.Initialize(Noise::IK, false, {}, {.s = &own});
		Bytes asked(low.bytes.begin(), low.bytes.end());
		asked.resize(96);
		ok = ok && !b.ReadMessage(asked, none);
		tried++;
	}
	Check(ok && tried == 14, "points of low order are refused everywhere");
}

// What an object leaves in its memory when it goes.
template <typename T, typename Use>
bool LeavesNothing(const std::vector<Bytes>& secrets, Use use) {
	alignas(T) static std::array<uint8_t, sizeof(T)> memory;
	const auto                                       has = [&](const Bytes& secret) {
		return std::search(memory.begin(), memory.end(), secret.begin(), secret.end()) != memory.end();
	};
	auto* object = new (memory.data()) T();
	use(*object);
	const bool there = std::any_of(secrets.begin(), secrets.end(), has); // else this test would see nothing
	object->~T();
	return there && std::none_of(secrets.begin(), secrets.end(), has);
}

void Wiped() {
	const auto  own = Noise::KeyPair::Generate();
	const Key   psk = KeyOf<Key>(Random(KEY_BYTES));
	const Bytes s(own.secret.bytes.begin(), own.secret.bytes.end()), p(psk.bytes.begin(), psk.bytes.end());
	Error       error;
	Check(LeavesNothing<Noise::HandshakeState>({s, p}, [&](auto& h) { h.Initialize(Noise::NN_PSK0, true, {}, {.s = &own, .psk = &psk}); }),
	      "a handshake leaves no secret");
	Check(LeavesNothing<Noise::CipherState>({p}, [&](auto& c) { c.InitializeKey(psk); }), "nor does a cipher");
	Check(LeavesNothing<SessionSecret>({p}, [&](auto& c) { c.Set(p, error); }), "nor a secret itself");
}

// ---- the handshake without a socket

constexpr std::array<Handshake::Way, 2> BOTH = {Handshake::Way::Secret, Handshake::Way::Paired};

Acquaintance New(Handshake::Way way) {
	return way == Handshake::Way::Paired ? Acquaintance::Paired() : Acquaintance::BySecret();
}

const char* Name(Handshake::Way way) {
	return way == Handshake::Way::Paired ? "paired" : "by a secret";
}

Bytes Ask(Handshake& app, const Acquaintance& know, Error& error, CipherSet ciphers = CiphersHere()) {
	Bytes asked(Handshake::MOST_ASKED);
	asked.resize(know.by == Handshake::Way::Paired ? app.Ask(know.app_key, know.host, ciphers, asked, error) : app.Ask(know.secret, ciphers, asked, error));
	return asked;
}

void Messages(Handshake::Way way) {
	const auto know = New(way), others = New(way);
	Error      error;
	Handshake  app, host;
	Handshake::Answer answer = {}, ignored = {};
	Handshake::Here   here = {};
	const Bytes       asked = Ask(app, know, error);
	Check(asked.size() == (way == Handshake::Way::Paired ? size_t {99} : size_t {51}) && answer.size() == 49 && here.size() == 19, "how long they are");
	const auto refused = [&](Bytes bytes, const Acquaintance& by) {
		Handshake h;
		error.Clear();
		return !h.Asked(bytes, by.Admits(), CiphersHere(), ignored, error) && error.Any() && ignored == Handshake::Answer {};
	};
	bool all = true;
	for (size_t i = 0; i < asked.size() * 8; i++) {
		Bytes changed = asked;
		changed[i / 8] ^= static_cast<uint8_t>(1u << (i % 8));
		all = all && refused(changed, know);
	}
	Check(all, "each bit of the first message counts");
	for (size_t size = 0; size < asked.size(); size++) {
		all = all && refused(Bytes(asked.begin(), asked.begin() + static_cast<ptrdiff_t>(size)), know);
	}
	Bytes longer = asked;
	longer.push_back(0);
	Check(all && refused(longer, know), "and its length");
	Check(refused(asked, others), "another host, or another secret, does nothing with it");
	Check(refused(asked, New(way == Handshake::Way::Paired ? Handshake::Way::Secret : Handshake::Way::Paired)), "nor one who takes only the other way");

	Check(host.Asked(asked, know.Admits(), CiphersHere(), answer, error), error.Text());
	Check(host.By() == way && (way != Handshake::Way::Paired || host.Other() == know.app_key.Shown()), "the host knows who it is");
	for (size_t i = 0; i < answer.size() * 8 + 1; i++) {
		// The app has one try. So one with the same first message for each: a copy is not to be had, and the published values are fixed ones.
		Handshake         a, h;
		Handshake::Answer to = {};
		h.Asked(Ask(a, know, error), know.Admits(), CiphersHere(), to, error);
		if (i < answer.size() * 8) {
			to[i / 8] ^= static_cast<uint8_t>(1u << (i % 8));
		}
		all = all && a.Answered(to, here, error) == (i == answer.size() * 8);
	}
	Check(all, "each bit of the answer counts");
	{
		Handshake a;
		Ask(a, know, error);
		Check(!a.Answered(answer, here, error), "the answer to another one is refused");
		Handshake         b;
		Handshake::Answer back = {};
		const Bytes       own  = Ask(b, know, error);
		std::copy_n(own.begin() + Handshake::HEAD_BYTES, back.size(), back.begin());
		Check(!b.Answered(back, here, error), "one's own message sent back is no answer");
	}
	Check(app.Answered(answer, here, error) && app.Cipher() == host.Cipher() && app.Cipher() != CipherKind::None, error.Text());
	for (size_t i = 0; i <= here.size() * 8; i++) {
		Handshake         a, h;
		Handshake::Answer to   = {};
		Handshake::Here   last = {};
		h.Asked(Ask(a, know, error), know.Admits(), CiphersHere(), to, error);
		a.Answered(to, last, error);
		if (i < here.size() * 8) {
			last[i / 8] ^= static_cast<uint8_t>(1u << (i % 8));
		}
		all = all && h.IsHere(last, error) == (i == here.size() * 8);
	}
	Check(all, "each bit of the third message counts");
	{ // The first message again, and all that the app said then.
		Handshake         again;
		Handshake::Answer other = {};
		Handshake::Here   old   = here;
		Check(again.Asked(asked, know.Admits(), CiphersHere(), other, error) && other != answer && !again.IsHere(old, error),
		      "a recording gets another answer, and what the app said to the first does not fit");
	}
	Handshake::Here once = here;
	Check(host.IsHere(once, error), error.Text());
	once = here;
	Check(!host.IsHere(once, error), "nor is it taken twice");

	for (const CipherSet set: {CipherSet {1}, CipherSet {2}, CipherSet {3}}) {
		if ((set & CiphersHere()) == 0) {
			continue;
		}
		Handshake         a, h;
		Handshake::Answer to = {};
		Check(h.Asked(Ask(a, know, error, set), know.Admits(), CiphersHere(), to, error) && a.Answered(to, here, error) && a.Cipher() == h.Cipher() &&
		          h.Cipher() == ((set & CiphersHere() & 1) != 0 ? CipherKind::Aes256Gcm : CipherKind::ChaCha20Poly1305),
		      "AES where both have it");
	}
	{
		Handshake         a, h;
		Handshake::Answer to = {};
		error.Clear();
		Check(h.Asked(Ask(a, know, error), know.Admits(), 0, to, error) && h.Cipher() == CipherKind::None && !a.Answered(to, here, error), "none in common");
		std::printf("%s, no cipher in common: \"%s\"\n", Name(way), error.Text());
	}
}

// Somebody who has stolen the host's key and knows the public key of a paired device. He can write that device's first message, because "ss" can be worked out
// from either end. He cannot read the answer, so he does not come in. This is why a host lets nobody in before the third message.
void StolenHostKey() {
	const auto            host = Noise::KeyPair::Generate(), device = Noise::KeyPair::Generate(), e = Noise::KeyPair::Generate();
	const Bytes           prologue = {'K', 'y', 't', 'y', 'L', 'i', 'n', 'k', Handshake::VERSION, 2};
	const Bytes           ciphers(1, 2);
	Noise::SymmetricState thief;
	Noise::HandshakeState real;
	Key                   shared;
	Bytes                 asked(e.shown.bytes.begin(), e.shown.bytes.end()), heard(1), answer(49), payload(1);
	const auto            add = [&](std::span<const uint8_t> what) {
		const size_t at = asked.size();
		asked.resize(at + what.size() + thief.Added());
		return thief.EncryptAndHash(what, std::span(asked).subspan(at));
	};
	thief.InitializeSymmetric({reinterpret_cast<const uint8_t*>(Noise::IK.protocol_name), std::strlen(Noise::IK.protocol_name)});
	thief.MixHash(prologue);
	thief.MixHash(host.shown.bytes);
	thief.MixHash(e.shown.bytes);
	Check(Noise::Dh(e.secret, host.shown, shared), "es");
	thief.MixKey(shared.bytes);
	Check(add(device.shown.bytes) && Noise::Dh(host.secret, device.shown, shared), "s, ss");
	thief.MixKey(shared.bytes);
	Check(add(ciphers) && asked.size() == 97, "his first message");
	Check(real.Initialize(Noise::IK, false, prologue, {.s = &host}) && real.ReadMessage(asked, heard) && real.RemoteStatic() == device.shown,
	      "is one that the device could have written");
	Check(real.WriteMessage(ciphers, answer) == answer.size(), "it is answered");
	PublicKey re;
	std::copy_n(answer.begin(), re.bytes.size(), re.bytes.begin());
	thief.MixHash(re.bytes);
	Check(Noise::Dh(e.secret, re, shared), "ee");
	thief.MixKey(shared.bytes);
	Check(Noise::Dh(host.secret, re, shared), "in place of se, for which he would need the device's own key or the host's throwaway one");
	thief.MixKey(shared.bytes);
	Check(!thief.DecryptAndHash(std::span(answer).subspan(32), payload), "but he cannot read the answer");
}

// A real app of another version, made by hand: `shown` stands in the clear, `meant` is in its prologue.
Bytes AskAs(uint8_t shown, uint8_t meant, uint8_t shown_way, uint8_t meant_way, const Acquaintance& know, const Key& psk) {
	Bytes                 prologue = {'K', 'y', 't', 'y', 'L', 'i', 'n', 'k', meant, meant_way};
	const auto            own      = Noise::KeyPair::Generate();
	const bool            paired   = know.by == Handshake::Way::Paired;
	Noise::HandshakeState noise;
	const uint8_t         ciphers = CiphersHere();
	Bytes                 asked(paired ? Handshake::PAIRED_ASKS : Handshake::SECRET_ASKS);
	noise.Initialize(paired ? Noise::IK : Noise::NN_PSK0, true, prologue, {.s = &own, .rs = &know.host, .psk = &psk});
	asked[0] = shown;
	asked[1] = shown_way;
	Check(noise.WriteMessage(std::span(&ciphers, 1), std::span(asked).subspan(2)) == asked.size() - 2, "made by hand");
	return asked;
}

void Versions() {
	const Key    psk  = KeyOf<Key>(Random(KEY_BYTES));
	Acquaintance know;
	Error        error;
	Check(know.secret.Set(psk.bytes, error), error.Text());
	know.by           = Handshake::Way::Secret;
	const auto refused = [&](const Bytes& asked) {
		Handshake         host;
		Handshake::Answer answer = {};
		error.Clear();
		return !host.Asked(asked, know.Admits(), CiphersHere(), answer, error);
	};
	constexpr uint8_t V = Handshake::VERSION;
	Check(!refused(AskAs(V, V, 1, 1, know, psk)), "one of this version, made by hand, is taken");
	Check(refused(AskAs(V + 1, V + 1, 1, 1, know, psk)), "another version is refused");
	std::printf("another version: \"%s\"\n", error.Text());
	Check(refused(AskAs(V, V + 1, 1, 1, know, psk)) && refused(AskAs(V + 1, V, 1, 1, know, psk)), "also when somebody in between makes the numbers fit");
	Check(refused(AskAs(V, V, 1, 2, know, psk)) && refused(AskAs(V, V, 2, 1, know, psk)) && refused(AskAs(V, V, 0, 0, know, psk)) &&
	          refused(AskAs(V, V, 3, 3, know, psk)),
	      "or the way");
}

// ---- with sockets

const Address HERE = Address::Loopback(Family::V4, 0);

// A host at its door in a thread of its own. Whoever comes in hears again what he says.
class Hosting {
public:
	explicit Hosting(const Acquaintance& know) {
		Error error;
		Check(m_door.Open(HERE, know.Admits(), m_answered, error), error.Text());
		m_at     = m_door.Local();
		m_thread = std::thread([this] { Run(); });
	}
	~Hosting() {
		m_stop = true;
		m_thread.join();
	}

	[[nodiscard]] const Address& At() const { return m_at; }
	std::atomic<int>             in {0}, refused {0}, told {0}; // refused: with those who had to go for others
	std::atomic<uint64_t>        processor_us {0};

private:
	void Run() {
		std::vector<std::thread> talks;
		while (!m_stop) {
			auto       way = std::make_unique<ControlWay>();
			Address    from;
			Error      error;
			const auto got = m_door.Next(In(20), *way, from, error);
			told += got == Door::Got::Refused;
			refused      = static_cast<int>(m_door.SentAway());
			processor_us = ProcessorUs();
			if (got == Door::Got::App) {
				in++;
				talks.emplace_back([way = std::move(way)] {
					std::span<const uint8_t> message;
					Error                    e;
					while (way->Receive(In(5000), message, e) == ControlWay::Got::Message && way->Send(message, e)) {
					}
					way->End(In(100));
				});
			}
		}
		for (auto& t: talks) {
			t.join();
		}
	}

	Door              m_door;
	FirstMessages     m_answered;
	Address           m_at;
	std::thread       m_thread;
	std::atomic<bool> m_stop {false};
};

// Comes in, says something and hears it again. `took_us`: until it was sure of the host.
bool Works(const Address& at, const Acquaintance& know, Error& error, uint64_t* took_us = nullptr) {
	TcpSocket                connection;
	ControlWay               way;
	std::span<const uint8_t> message;
	const Bytes              say = Random(100);
	const uint64_t           before = NowUs();
	if (!connection.Connect(at, In(3000), error) || !know.Begin(way, std::move(connection), CiphersHere(), In(3000), error)) {
		return false;
	}
	if (took_us != nullptr) {
		*took_us = NowUs() - before;
	}
	const bool ok = way.Send(say, error) && way.Receive(In(3000), message, error) == ControlWay::Got::Message &&
	                std::equal(message.begin(), message.end(), say.begin(), say.end());
	way.End(In(1000));
	return ok;
}

// What a stranger hears who says this, until he is sent away.
Bytes Hears(const Address& at, const Bytes& say, uint32_t ms = 1000, bool* sent_away = nullptr) {
	TcpSocket connection;
	Error     error;
	Bytes     heard, some(1000);
	Check(connection.Connect(at, In(1000), error), error.Text());
	connection.Send(say, In(1000), error);
	const uint64_t until = In(ms);
	error.Clear();
	while (!error.Any() && NowUs() < until) {
		const size_t got = connection.Receive(some, until, error);
		heard.insert(heard.end(), some.begin(), some.begin() + static_cast<ptrdiff_t>(got));
		if (!heard.empty() && got != 0 && ms < 1000) {
			break;
		}
	}
	if (sent_away != nullptr) {
		*sent_away = error.Any();
	}
	return heard;
}

void Strangers(Handshake::Way way) {
	const auto know = New(way);
	Error      error;
	Handshake  app;
	const Bytes recorded = Ask(app, know, error);
	Bytes       rubbish = Random(500), with_head = Random(recorded.size());
	std::copy_n(recorded.begin(), Handshake::HEAD_BYTES, with_head.begin());
	auto somebody = New(way); // who has a key or a secret, but another one
	somebody.host = know.host;
	Handshake   other;
	const Bytes unknown = Ask(other, somebody, error);
	{
		Hosting host(know);
		bool    away = false;
		for (const auto& say: {rubbish, with_head, unknown}) {
			Check(Hears(host.At(), say, 1500, &away).empty() && away, "a stranger is sent away and hears nothing");
		}
		Check(!Works(host.At(), somebody, error), "nor does a whole app that is unknown come in");
		std::printf("%s, unknown: the app says \"%s\"\n", Name(way), error.Text());
		error.Clear();
		Check(Works(host.At(), know, error), error.Text());
		Check(Hears(host.At(), recorded, 300).size() == Handshake::ANSWER_BYTES, "a first message that was not here yet is answered");
		Check(Hears(host.At(), recorded, 1500, &away).empty() && away, "the same again is not");
		for (const uint64_t until = In(2000); host.refused < 5 && NowUs() < until;) { // it counts after it hung up
			Sleeper().Until(In(5));
		}
		Check(host.in == 1 && host.refused >= 5, "and nobody else came in");
	}
	Hosting again(know);
	Check(Hears(again.At(), recorded, 300).size() == Handshake::ANSWER_BYTES && again.in == 0,
	      "a host that was started again does not know the recording: it answers, and that is all");
}

// A device that is taken from the list: before it comes, and while it is at the door.
void Removed() {
	auto          know = Acquaintance::Paired();
	Door          door;
	FirstMessages answered;
	ControlWay    way;
	Address       from;
	Error         error;
	Check(door.Open(HERE, know.Admits(), answered, error), error.Text());
	const auto call = [&](bool remove_between) {
		TcpSocket         connection;
		Handshake         app;
		Handshake::Answer answer = {};
		Handshake::Here   here   = {};
		Error             why;
		connection.Connect(door.Local(), In(1000), why);
		connection.Send(Ask(app, know, why), In(1000), why);
		auto got = door.Next(In(100), way, from, error);
		if (got != Door::Got::Nothing) {
			return got;
		}
		for (size_t have = 0; have < answer.size() && !why.Any();) {
			have += connection.Receive(std::span(answer).subspan(have), In(1000), why);
		}
		Check(app.Answered(answer, here, why), why.Text());
		if (remove_between) {
			Check(know.devices.Remove(know.app_key.Shown()), "it was there");
		}
		connection.Send(here, In(1000), why);
		got = door.Next(In(1000), way, from, error);
		return got;
	};
	Check(call(false) == Door::Got::App && way.Device() != nullptr && *way.Device() == know.app_key.Shown(), "a paired device comes in, and is known by its key");
	Check(call(true) == Door::Got::Refused, "one that is removed while it comes in does not");
	std::printf("removed: \"%s\"", error.Text());
	Sleeper().Until(NowUs() + Door::TELL_US); // sooner it would not tell of the next one
	Check(call(false) == Door::Got::Refused, "nor one that was removed before");
	std::printf(", \"%s\"\n", error.Text());
	door.Close();
	error.Clear();
	Check(door.Next(In(1000), way, from, error) == Door::Got::Nothing && error.Any(), "a door that is shut");
}

// A connection from one of this machine's many own addresses that says nothing.
System::Socket Silent(uint8_t from, const Address& to) {
	Error   error;
	Address own = HERE;
	own.bytes[3] = from;
	System::Socket socket = System::OpenSocket(true, Family::V4, error);
	Check(System::Bind(socket, own, error), error.Text());
	const int code = System::Connect(socket, to);
	Check(code == 0 || System::WouldWait(code), "the system has a port left for one more connection");
	return socket;
}

// An app that goes through the handshake step by step, while the door's thread is somewhere else.
struct SlowApp {
	TcpSocket         connection;
	Handshake         handshake;
	Handshake::Answer answer = {};
	Handshake::Here   here   = {};
	Error             error;

	void Ask(const Address& at, const Acquaintance& know) {
		connection.Connect(at, In(1000), error);
		connection.Send(::Ask(handshake, know, error), In(1000), error);
		Check(!error.Any(), error.Text());
	}
	bool Hears() {
		for (size_t have = 0; have < answer.size() && !error.Any();) {
			const size_t got = connection.Receive(std::span(answer).subspan(have), In(500), error);
			have += got;
			if (got == 0) {
				return false;
			}
		}
		return !error.Any() && handshake.Answered(answer, here, error);
	}
};

// Those who say a right first message that is a recording, from `address` on, four from each. They stay and hope.
std::vector<System::Socket> Recordings(size_t count, uint8_t address, const Address& at, const Acquaintance& know) {
	std::vector<System::Socket> all;
	for (size_t i = 0; i < count; i++) {
		Handshake app;
		Error     error;
		all.push_back(Silent(static_cast<uint8_t>(address + i / Door::MAX_OF_ONE_ADDRESS), at));
		Check(System::WaitFor(all.back(), true, In(1000)) && System::Send(all.back(), Ask(app, know, error)) > 0, "a recording is played");
	}
	return all;
}

void CloseAll(std::vector<System::Socket>& all) {
	for (auto& s: all) {
		System::CloseSocket(s);
	}
	all.clear();
}

// Recordings that a host does not know yet, as after it was started again: they are answered, and they hold no place for which an app comes.
void Played(Handshake::Way way) {
	const auto know = New(way);
	for (const bool own_address: {false, true}) { // the app's
		Hosting host(know);
		auto    thieves = Recordings(own_address ? Door::MAX_OF_ONE_ADDRESS : Door::MAX_GUESTS, own_address ? 1 : 20, host.At(), know);
		Sleeper().Until(In(200));
		Error    error;
		uint64_t took = 0;
		const bool ok = Works(host.At(), know, error, &took);
		Check(ok && took < 500000, "an app comes in while recordings that were answered have all places");
		std::printf("%s, %zu answered recordings from %s: the app was in after %.2f ms %s\n", Name(way), thieves.size(), own_address ? "its own address" : "others",
		            static_cast<double>(took) / 1000, error.Text());
		Check(host.in == 1, "and none of them");
		CloseAll(thieves);
	}
}

// Both at once: the recordings have all places, and silent callers come between an app's connection and each of its messages.
void Together(Handshake::Way way) {
	const auto    know = New(way);
	Door          door;
	FirstMessages answered;
	ControlWay    host;
	Address       from;
	Error         error;
	SlowApp       app;
	Check(door.Open(HERE, know.Admits(), answered, error), error.Text());
	auto                        thieves = Recordings(Door::MAX_GUESTS, 20, door.Local(), know);
	std::vector<System::Socket> silent;
	const auto                  come = [&] {
		for (int i = 0; i < 6; i++) {
			silent.push_back(Silent(static_cast<uint8_t>(60 + silent.size() / 2), door.Local()));
		}
		Sleeper().Until(In(20));
		Check(door.Next(In(50), host, from, error) == Door::Got::Nothing, error.Text());
	};
	Check(door.Next(In(100), host, from, error) == Door::Got::Nothing && door.SentAway() == 0, "recordings have all places");
	Check(app.connection.Connect(door.Local(), In(1000), app.error), app.error.Text());
	Check(door.Next(In(20), host, from, error) == Door::Got::Nothing && door.SentAway() == 1, "the app has one of them");
	come();
	app.connection.Send(Ask(app.handshake, know, app.error), In(1000), app.error);
	Check(door.Next(In(50), host, from, error) == Door::Got::Nothing && app.Hears(), "its first message is heard");
	come();
	app.connection.Send(app.here, In(1000), app.error);
	Check(door.Next(In(500), host, from, error) == Door::Got::App, "and its last one");
	CloseAll(thieves);
	CloseAll(silent);
}

// Who has to make room is cut off, who is refused is hung up on: the app says so to the player.
void CutOrRefused() {
	const auto know = Acquaintance::BySecret();
	Hosting    host(know);
	const auto after = [&](const Bytes& say, int others) {
		TcpSocket connection;
		Bytes     some(100);
		Error     error;
		Check(connection.Connect(host.At(), In(1000), error), error.Text());
		connection.Send(say, In(100), error);
		Sleeper().Until(In(20));
		std::vector<System::Socket> all;
		for (int i = 0; i < others; i++) {
			all.push_back(Silent(1, host.At()));
		}
		const bool nothing = connection.Receive(some, In(3000), error) == 0;
		Check(nothing && error.Any(), "it is over");
		CloseAll(all);
		return connection.WasCut();
	};
	Handshake app;
	Error     error;
	Bytes     altered = Ask(app, know, error), later = altered;
	altered.back() ^= 1u;
	later[0]++;
	Check(after({}, 4), "one who had to go for others was cut off");
	Check(after({}, 0) && after({Handshake::VERSION}, 0), "and one who took too long");
	Check(!after(altered, 0) && !after(later, 0) && !after(Random(1000), 0), "not one who said something wrong, however much of it");

	auto       other = Acquaintance::BySecret();
	TcpSocket  connection;
	ControlWay way;
	Check(connection.Connect(host.At(), In(1000), error) && !other.Begin(way, std::move(connection), CiphersHere(), In(1000), error) && !way.WasCut(), error.Text());
}

// More callers than there are places come before the door's thread looks again. What an app has said by then counts.
void Unheard(Handshake::Way way) {
	const auto know = New(way);
	for (const bool same_address: {false, true}) {
		Door          door;
		FirstMessages answered;
		ControlWay    host;
		Address       from;
		Error         error;
		SlowApp       app;
		Check(door.Open(HERE, know.Admits(), answered, error), error.Text());
		app.Ask(door.Local(), know);
		std::vector<System::Socket> others;
		for (uint8_t i = 0; i < 40; i++) {
			others.push_back(Silent(same_address ? uint8_t {1} : static_cast<uint8_t>(20 + i / Door::MAX_OF_ONE_ADDRESS), door.Local()));
		}
		Sleeper().Until(In(50));
		Check(door.Next(In(100), host, from, error) == Door::Got::Nothing, error.Text());
		const bool heard = app.Hears();
		Check(heard, "a first message that is there is heard, however many come after it");
		if (heard) { // the same for its last message. These others are answered as well, and it has waited longest
			app.connection.Send(app.here, In(1000), app.error);
			auto thieves = Recordings(24, same_address ? 1 : 40, door.Local(), know);
			Sleeper().Until(In(50));
			Check(door.Next(In(500), host, from, error) == Door::Got::App, "and so is its last one");
			CloseAll(thieves);
		}
		CloseAll(others);
	}
}

void Remembered() {
	FirstMessages answered;
	const Bytes   first = Random(Noise::DH_BYTES);
	const auto    key   = [](const Bytes& bytes) { return std::span<const uint8_t>(bytes).first<Noise::DH_BYTES>(); };
	Check(!answered.Has(key(Bytes(Noise::DH_BYTES))) && !answered.Has(key(first)) && answered.Add(key(first)) && answered.Has(key(first)) && !answered.Add(key(first)),
	      "a first message is new once");
	bool all = true;
	for (size_t i = 1; i < FirstMessages::REMEMBERED; i++) {
		all = all && answered.Add(key(Random(Noise::DH_BYTES)));
	}
	Check(all && FirstMessages::REMEMBERED >= 4096 && answered.Has(key(first)), "and remembered while 4095 others come");
	Check(answered.Add(key(Random(Noise::DH_BYTES))) && !answered.Has(key(first)), "but not for ever");

	// Two doors of one host, as for the two families of addresses.
	const auto    know = Acquaintance::Paired();
	FirstMessages both;
	Door          one, other;
	ControlWay    way;
	Address       from;
	Error         error;
	Handshake     app;
	const Bytes   recorded = Ask(app, know, error);
	Check(one.Open(HERE, know.Admits(), both, error) && other.Open(HERE, know.Admits(), both, error), error.Text());
	const auto hears = [&](Door& door) {
		TcpSocket connection;
		Bytes     answer(100);
		Error     why;
		connection.Connect(door.Local(), In(1000), why);
		connection.Send(recorded, In(1000), why);
		door.Next(In(100), way, from, error);
		return connection.Receive(answer, In(100), why);
	};
	Check(hears(one) == Handshake::ANSWER_BYTES && hears(other) == 0 && hears(one) == 0, "what one door has answered the other one does not");
}

// Whoever calls without end does not fill the host's log.
void Told() {
	const auto     know = Acquaintance::Paired();
	Hosting        host(know);
	const uint64_t at = NowUs();
	const Bytes    rubbish(Handshake::HEAD_BYTES, 0xff);
	for (int i = 0; i < 200; i++) {
		Hears(host.At(), rubbish, 1000);
	}
	for (const uint64_t until = In(2000); host.refused < 200 && NowUs() < until;) {
		Sleeper().Until(In(5));
	}
	const auto seconds = static_cast<int>((NowUs() - at) / Door::TELL_US);
	Check(host.refused == 200 && host.told >= 1 && host.told <= seconds + 1, "all are counted, and one in a second is told");
}

void Crowds() {
	const auto know = Acquaintance::Paired();
	Error      error;
	for (const bool one_address: {true, false}) {
		Hosting                     host(know);
		std::vector<System::Socket> silent;
		uint64_t                    took = 0;
		for (uint8_t i = 0; i < 40; i++) {
			silent.push_back(Silent(one_address ? uint8_t {1} : static_cast<uint8_t>(i + 2), host.At()));
		}
		const int away = one_address ? 36 : 24;
		for (const uint64_t until = In(2000); host.refused < away && NowUs() < until;) {
			Sleeper().Until(In(5));
		}
		const int  before = host.refused;
		const bool ok     = Works(host.At(), know, error, &took);
		Check(ok && took < 500000, "an app comes in while 40 silent ones are there");
		Check(before == away, "and no more of them have a place than there are");
		std::printf("40 silent ones from %s: %d sent away, the app was in after %.2f ms\n", one_address ? "one address" : "40 addresses", before,
		            static_cast<double>(took) / 1000);
		for (auto& s: silent) {
			System::CloseSocket(s);
		}
	}
	{ // One who says nothing, and one who says a byte now and then.
		Hosting host(know);
		for (const bool drips: {false, true}) {
			TcpSocket      connection;
			Bytes          some(10);
			const uint64_t at = NowUs();
			error.Clear();
			Check(connection.Connect(host.At(), In(1000), error), error.Text());
			const Bytes head {Handshake::VERSION, 2};
			if (drips) {
				connection.Send(head, In(100), error);
			}
			while (!error.Any() && NowUs() < at + 4000000) {
				connection.Receive(some, In(100), error);
				if (drips && !error.Any()) {
					connection.Send(Bytes(1), In(100), error);
				}
			}
			const uint64_t took = NowUs() - at;
			Check(took >= 1900000 && took < 2500000, "two seconds and no more");
			std::printf("%s: sent away after %.2f s\n", drips ? "a byte each tenth of a second" : "nothing said", static_cast<double>(took) / 1e6);
		}
	}
	{ // Four apps at the same time.
		Hosting                  host(know);
		std::vector<std::thread> apps;
		std::atomic<int>         ok {0};
		for (int i = 0; i < 4; i++) {
			apps.emplace_back([&] {
				Error e;
				ok += Works(host.At(), know, e);
			});
		}
		for (auto& t: apps) {
			t.join();
		}
		Check(ok == 4 && host.in == 4, "four at the same time");
	}
}

// How long it takes to come in, and what somebody costs the host who may not.
void Costs() {
	for (const auto way: BOTH) {
		const auto            know = New(way);
		Error                 error;
		std::vector<uint64_t> times;
		{
			Hosting host(know);
			for (int i = 0; i < 200; i++) {
				uint64_t took = 0;
				Check(Works(host.At(), know, error, &took), error.Text());
				times.push_back(took);
			}
		}
		std::sort(times.begin(), times.end());
		std::printf("%s: in after %.2f ms in the middle, 99 %% within %.2f (200 times, on this machine's own network)\n", Name(way),
		            static_cast<double>(times[100]) / 1000, static_cast<double>(times[198]) / 1000);

		// The work of the host for a first message, without the network.
		auto somebody = New(way);
		somebody.host = know.host;
		Handshake   app;
		Bytes       rubbish = Random(way == Handshake::Way::Paired ? Handshake::PAIRED_ASKS : Handshake::SECRET_ASKS);
		const Bytes right = Ask(app, know, error), unknown = Ask(app, somebody, error);
		std::copy_n(right.begin(), Handshake::HEAD_BYTES, rubbish.begin());
		const auto cost = [&](const Bytes& asked) {
			constexpr int N  = 2000;
			const uint64_t at = NowUs();
			for (int i = 0; i < N; i++) {
				Handshake         host;
				Handshake::Answer answer;
				host.Asked(asked, know.Admits(), CiphersHere(), answer, error);
			}
			return static_cast<double>(NowUs() - at) / N;
		};
		std::printf("%s: a first message costs the host %.1f us when it is rubbish, %.1f from somebody unknown, %.1f from an app\n", Name(way), cost(rubbish),
		            cost(unknown), cost(right));

		// Somebody who calls as fast as he can, and an app in between.
		Hosting           host(know);
		std::atomic<bool> stop {false};
		int               calls = 0;
		std::thread       flood([&] {
			while (!stop) {
				auto connection = Silent(9, host.At());
				if (System::WaitFor(connection, true, In(3000)) && System::Send(connection, unknown) > 0) {
					calls++;
				}
				System::CloseSocket(connection);
			}
		});
		uint64_t worst = 0;
		int      ok    = 0;
		const uint64_t at = NowUs(), processor = host.processor_us;
		for (int i = 0; i < 20; i++) {
			uint64_t took = 0;
			ok += Works(host.At(), know, error, &took);
			worst = std::max(worst, took);
			Sleeper().Until(In(20));
		}
		stop = true;
		flood.join();
		const double seconds = static_cast<double>(NowUs() - at) / 1e6;
		Check(ok == 20, "an app comes in while somebody calls without end");
		std::printf("%s: %.0f calls a second from another address, which cost the host %.0f %% of one processor; the app was in after %.2f ms at most\n",
		            Name(way), calls / seconds, static_cast<double>(host.processor_us - processor) / seconds / 1e4, static_cast<double>(worst) / 1000);
	}
}

// ---- after the handshake

struct Pair {
	ControlWay host, app;
};

void Meet(Pair& pair, const Acquaintance& know) {
	Door          door;
	FirstMessages answered;
	TcpSocket     connection;
	Address       from;
	Error         error, app_error;
	Check(door.Open(HERE, know.Admits(), answered, error) && connection.Connect(door.Local(), In(1000), error), error.Text());
	std::thread app([&] { know.Begin(pair.app, std::move(connection), CiphersHere(), In(3000), app_error); });
	Check(door.Next(In(3000), pair.host, from, error) == Door::Got::App, error.Text());
	app.join();
	Check(!app_error.Any(), app_error.Text());
}

// A host made by hand, which says what a real one never would.
struct WrongHost {
	TcpSocket          connection;
	Noise::CipherState to_app, to_host;
	ControlWay         app;

	WrongHost() {
		const auto            know = Acquaintance::BySecret();
		const Bytes           psk = Random(KEY_BYTES);
		SessionSecret         secret;
		const Key             key = KeyOf<Key>(psk);
		TcpSocket             door, there;
		Address               from;
		Error                 error, app_error;
		Noise::HandshakeState noise;
		const Bytes           prologue = {'K', 'y', 't', 'y', 'L', 'i', 'n', 'k', Handshake::VERSION, 1};
		Bytes                 asked(Handshake::SECRET_ASKS), answer(Handshake::ANSWER_BYTES), here(Record::HERE_BYTES);
		uint8_t               ciphers = 0;
		const auto            chosen  = static_cast<uint8_t>(CipherKind::ChaCha20Poly1305);
		Check(secret.Set(psk, error) && door.Listen(HERE, error) && there.Connect(door.Local(), In(1000), error) && door.Accept(In(1000), connection, from, error),
		      error.Text());
		std::thread begins([&] { app.Begin(std::move(there), secret, CiphersHere(), In(3000), app_error); });
		const auto  read = [&](Bytes& into) {
			for (size_t have = 0; have < into.size() && !error.Any();) {
				have += connection.Receive(std::span(into).subspan(have), In(1000), error);
			}
		};
		read(asked);
		Check(noise.Initialize(Noise::NN_PSK0, false, prologue, {.psk = &key}) && noise.ReadMessage(std::span(asked).subspan(2), std::span(&ciphers, 1)) &&
		          noise.WriteMessage(std::span(&chosen, 1), answer) == answer.size() && noise.Split(to_host, to_app) && connection.Send(answer, In(1000), error),
		      "a host made by hand");
		read(here);
		begins.join();
		Check(!app_error.Any(), app_error.Text());
	}
	Bytes Make(Record::Kind kind, const Bytes& what) {
		Bytes record(Record::MAX_BYTES);
		record.resize(Record::Seal(to_app, kind, what, record));
		return record;
	}
	void Say(const Bytes& bytes) {
		Error error;
		connection.Send(bytes, In(1000), error);
	}
	void SayKeys(uint64_t number, const Bytes& random) {
		Bytes      what(8 + random.size());
		ByteWriter w(what);
		w.U64(number);
		w.Bytes(random);
		Say(Make(Record::Kind::Keys, what));
	}
	ControlWay::Got Hears() {
		std::span<const uint8_t> message;
		Error                    error;
		return app.Receive(In(1000), message, error);
	}
};

using Got = ControlWay::Got;

void Records() {
	const Bytes some = Random(20);
	const auto  hears = [&](auto say) { // what the app makes of the last one
		WrongHost host;
		const Bytes one = host.Make(Record::Kind::Message, some), two = host.Make(Record::Kind::Message, some), three = host.Make(Record::Kind::Message, some);
		const std::vector<Bytes> said = say(one, two, three);
		Got                      got  = Got::Nothing;
		for (const auto& bytes: said) {
			host.Say(bytes);
			got = host.Hears();
		}
		return got;
	};
	using Many = std::vector<Bytes>;
	Check(hears([](auto& a, auto& b, auto& c) { return Many {a, b, c}; }) == Got::Message, "in their order");
	Check(hears([](auto& a, auto&, auto&) { return Many {a, a}; }) == Got::Broken, "the same again");
	Check(hears([](auto&, auto& b, auto&) { return Many {b}; }) == Got::Broken, "the second first");
	Check(hears([](auto& a, auto&, auto& c) { return Many {a, c}; }) == Got::Broken, "one left out");
	for (const auto kind: {Record::Kind::Message, Record::Kind::Here, Record::Kind {4}, Record::Kind {255}}) {
		WrongHost host;
		host.Say(host.Make(kind, {}));
		Check(host.Hears() == Got::Broken, "what cannot be said ends it");
	}
	WrongHost host;
	host.Say(host.Make(Record::Kind::Last, {}));
	Check(host.Hears() == Got::Ended, "the end");
	WrongHost cut;
	cut.connection.Close();
	Check(cut.Hears() == Got::Broken, "is another thing than a cut");
}

constexpr size_t SIZE = 32;

Bytes First(DatagramWay& way, uint8_t what) { // the first datagram that this one sends
	Bytes datagram(MAX_DATAGRAM);
	std::fill_n(DatagramEnd::BodyOf(datagram).begin(), SIZE, what);
	datagram.resize(way.End().Seal(Channel::Picture, 7, datagram, SIZE));
	return datagram;
}

bool Opens(DatagramWay& way, Bytes datagram) {
	Opened opened;
	return way.End().Open(datagram, opened);
}

// Two first datagrams with 'a' and with 'b': the same key and number, and what they say falls out.
bool SameKey(DatagramWay& one, DatagramWay& other) {
	const Bytes a = First(one, 'a'), b = First(other, 'b');
	bool        all = a.size() == HEADER_BYTES + SIZE + TAG_BYTES && a.size() == b.size();
	for (size_t i = 0; all && i < SIZE; i++) {
		all = (a[HEADER_BYTES + i] ^ b[HEADER_BYTES + i]) == ('a' ^ 'b');
	}
	return all;
}

// What the keys for datagrams were made of does not stay where the message came in.
void KeysNotKept() {
	for (const uint64_t number: {uint64_t {1}, uint64_t {0}}) { // a right one, and one that is refused
		WrongHost   host;
		const Bytes random = Random(KEY_BYTES);
		host.SayKeys(number, random);
		std::span<const uint8_t> message;
		Error                    error;
		const auto               got = host.app.Receive(In(100), message, error);
		Check(got == (number != 0 ? Got::Nothing : Got::Broken) && host.app.TakeKeys().Is() == (number != 0), "keys, and nothing after them");
		const std::span<const uint8_t> memory(reinterpret_cast<const uint8_t*>(&host.app), sizeof(host.app));
		Check(std::search(memory.begin(), memory.end(), random.begin() + 16, random.end()) == memory.end(), "the random bytes are wiped");
	}
}

#ifdef KYTYLINK_LOOKS_AT_STACK
// Runs it in a thread of its own. What that left on its stack stays, to be looked at.
class Stack {
public:
	explicit Stack(const std::function<void()>& run) {
		std::memset(m_memory, 0, BYTES);
		pthread_attr_t about;
		pthread_t      thread;
		pthread_attr_init(&about);
		Check(pthread_attr_setstack(&about, m_memory, BYTES) == 0 &&
		          pthread_create(
		              &thread, &about,
		              [](void* what) -> void* {
			              (*static_cast<const std::function<void()>*>(what))();
			              return nullptr;
		              },
		              const_cast<std::function<void()>*>(&run)) == 0 &&
		          pthread_join(thread, nullptr) == 0,
		      "a thread");
		pthread_attr_destroy(&about);
	}
	~Stack() { std::free(m_memory); }
	Stack(const Stack&)            = delete;
	Stack& operator=(const Stack&) = delete;

	[[nodiscard]] std::span<const uint8_t> Memory() const { return {m_memory, BYTES}; }

private:
	static constexpr size_t BYTES    = size_t {1} << 20u;
	uint8_t*                m_memory = static_cast<uint8_t*>(std::aligned_alloc(4096, BYTES));
};

// After a step of the handshake the first key of neither direction may lie there: all later ones follow from it. Whoever has it can open the first message
// of that direction, so each 32 bytes on the stack are tried.
void HandshakeLeavesNoKey(Handshake::Way way) {
	const auto        know = New(way);
	const auto        admits = know.Admits();
	Handshake         app, host;
	Handshake::Answer answer = {};
	Handshake::Here   here   = {};
	Error             error;
	bool              ok = true;
	const Bytes       asked = Ask(app, know, error);
	const Stack       of_host([&] { ok = ok && host.Asked(asked, admits, CiphersHere(), answer, error); });
	const Stack       of_app([&] { ok = ok && app.Answered(answer, here, error); });
	const auto        sealed = here;
	const Stack       of_host_again([&] { ok = ok && host.IsHere(here, error); });
	Handshake::Here   said = {}; // by the host, as short
	ok = Record::Seal(HandshakeKeys::ToApp(host), Record::Kind::Message, {}, said) == said.size() && ok;
	const auto opens = [&](std::span<const uint8_t> key) {
		std::array<uint8_t, 1>        plain = {};
		const std::array<uint8_t, 12> nonce = {};
		return std::ranges::any_of(std::array {sealed, said}, [&](const Handshake::Here& one) {
			return crypto_aead_chacha20poly1305_ietf_decrypt(plain.data(), nullptr, nullptr, one.data() + Record::SIZE_BYTES, one.size() - Record::SIZE_BYTES, nullptr, 0,
			                                                 nonce.data(), key.data()) == 0;
		});
	};
	Check(ok, error.Text());
	const std::pair<const Stack*, const char*> all[] = {{&of_host, "the host's answer"}, {&of_app, "the app's last message"}, {&of_host_again, "the host's last look"}};
	for (const auto& [stack, name]: all) {
		const auto memory = stack->Memory();
		size_t     tried  = 0;
		for (size_t at = 0; at + KEY_BYTES <= memory.size(); at += 8) {
			const auto some = memory.subspan(at, KEY_BYTES);
			if (sodium_is_zero(some.data(), some.size()) != 0) {
				continue;
			}
			tried++;
			if (opens(some)) {
				Check(false, "a key is left on the stack");
				std::printf("%s: after %s, %zu bytes below the top\n", Name(way), name, memory.size() - at);
			}
		}
		Check(tried > 0, "something was on the stack");
	}
}

// What a thread leaves on its stack that has made keys for datagrams, and used them or not.
void StackWiped(bool used) {
	struct Work {
		Offer                            offer;
		std::array<uint8_t, OFFER_BYTES> offered = {};
		Bytes                            random  = Bytes(KEY_BYTES);
		bool                             done    = false;
	};
	for (const auto cipher: {CipherKind::Aes256Gcm, CipherKind::ChaCha20Poly1305}) {
		if ((CiphersHere() & static_cast<CipherSet>(cipher)) == 0) {
			continue;
		}
		Work w {.offer = {.cipher = cipher, .number = 1}};
		w.offer.Write(w.offered, std::array<uint8_t, Offer::CONNECTION_BYTES> {1, 2, 3});
		const Stack stack([&] {
			std::array<uint8_t, SHARE_BYTES> share;
			SessionKeys                      keys;
			Error                            error;
			w.done = MakeKeys(w.offered, keys, share, error);
			std::copy_n(share.end() - KEY_BYTES, KEY_BYTES, w.random.begin());
			Wipe(share);
			if (used) {
				DatagramWay                       way(std::move(keys));
				std::array<uint8_t, MAX_DATAGRAM> datagram = {};
				w.done = way.End().Seal(Channel::Picture, 1, datagram, 32) != 0;
			}
		});
		Check(w.done, "a thread that has keys");
		// The same keys once more: as keys.cpp and datagramCipher.cpp make them.
		Bytes                    all(KEY_BYTES);
		std::vector<Bytes>       secrets {w.random};
		const auto               derive = [&](const Bytes& from, uint64_t id, const char* context) {
			Bytes key(KEY_BYTES);
			crypto_kdf_derive_from_key(key.data(), key.size(), id, context, from.data());
			secrets.push_back(key);
			return key;
		};
		crypto_generichash(all.data(), all.size(), w.offered.data(), w.offered.size(), w.random.data(), w.random.size());
		secrets.push_back(all);
		const Bytes of_host = derive(all, 1, "KLdatagr");
		derive(all, 2, "KLdatagr");
		derive(of_host, 0, "KLrounds");
		const auto memory = stack.Memory();
		for (size_t i = 0; i < secrets.size(); i++) {
			constexpr std::array NAMES = {"the random bytes", "what is made of them", "the host's key", "the app's key", "the key of the first round"};
			for (const size_t half: {size_t {0}, KEY_BYTES / 2}) { // a register holds half of one
				const auto begin = secrets[i].begin() + static_cast<ptrdiff_t>(half);
				if (std::search(memory.begin(), memory.end(), begin, begin + KEY_BYTES / 2) != memory.end()) {
					Check(false, "a key is left on the stack");
					std::printf("%s, %s: %s, from byte %zu\n", CipherName(cipher), used ? "used" : "made", NAMES[i], half);
				}
			}
		}
	}
}
#endif

// The app's side: a host that says keys again, downwards, or the same random bytes under another number.
void KeysSaid() {
	const Bytes random = Random(KEY_BYTES), some = Random(5);
	{
		WrongHost host;
		host.SayKeys(5, random);
		host.Say(host.Make(Record::Kind::Message, some));
		Check(!host.app.TakeKeys().Is() && host.Hears() == Got::Message, "keys, and then a message");
		DatagramWay first(host.app.TakeKeys());
		Check(first.Session() != 0 && !host.app.TakeKeys().Is(), "taken once");
		host.SayKeys(9, random);
		host.Say(host.Make(Record::Kind::Message, some));
		Check(host.Hears() == Got::Message, "a higher number");
		DatagramWay second(host.app.TakeKeys());
		Check(second.Session() != first.Session() && !SameKey(first, second), "the same random bytes under another number are another key");
		host.SayKeys(9, Random(KEY_BYTES));
		Check(host.Hears() == Got::Broken && !host.app.TakeKeys().Is(), "the same number again ends the connection");
	}
	{ // The same number and random bytes in two connections: this is what a host does that was set back to an earlier state.
		WrongHost one, other;
		for (auto* host: {&one, &other}) {
			host->SayKeys(5, random);
			host->Say(host->Make(Record::Kind::Message, some));
			host->Hears();
		}
		DatagramWay a(one.app.TakeKeys()), b(other.app.TakeKeys());
		Check(a.Session() != 0 && b.Session() != 0 && !SameKey(a, b), "and in another connection too");
	}
	for (const auto& [number, size]: {std::pair<uint64_t, size_t> {4, 32}, {5, 32}, {0, 32}, {6, 31}, {6, 33}, {6, 0}}) {
		WrongHost host;
		host.SayKeys(5, random);
		host.SayKeys(number, Random(size));
		Check(host.Hears() == Got::Broken && !host.app.TakeKeys().Is(), "downwards, again, or of another size");
	}
	{ // Two before the app looks: the newest counts.
		WrongHost host;
		host.SayKeys(1, random);
		host.SayKeys(2, random);
		host.Say(host.Make(Record::Kind::Message, some));
		host.Hears();
		Check(host.app.TakeKeys().Is() && !host.app.TakeKeys().Is(), "only the newest are kept");
	}
}

// The host's side: a service that has the connection, and another process that sends.
void HandedOver() {
	static_assert(!std::is_copy_constructible_v<SessionKeys>);
	Pair                          pair, elsewhere;
	const auto                    know = Acquaintance::Paired();
	Error                         error;
	std::array<uint8_t, OFFER_BYTES> offer = {}, foreign = {};
	std::array<uint8_t, SHARE_BYTES> share = {}, share_of_copy = {};
	SessionKeys                   keys, of_copy;
	std::span<const uint8_t>      message;
	const auto                    pass_on = [&] { return pair.host.Send(Random(3), error) && pair.app.Receive(In(1000), message, error) == Got::Message; };
	Meet(pair, know);
	Meet(elsewhere, know);
	Check(!pair.app.OfferKeys(offer, error) && !ControlWay().OfferKeys(offer, error), "only a host with a connection offers keys");
	Check(pair.host.OfferKeys(offer, error) && MakeKeys(offer, keys, share, error), error.Text());
	Check(MakeKeys(offer, of_copy, share_of_copy, error), "a copy of the offer, used by a second process or a second time");
	const auto kept = share;
	Check(pair.host.TellKeys(share, error) && share == decltype(share) {}, "said to the app, and wiped");
	auto again = kept;
	Check(!pair.host.TellKeys(share_of_copy, error) && !pair.host.TellKeys(again, error) && again == decltype(again) {}, "once for each offer");
	Check(pass_on(), "nothing happened to the connection");
	DatagramWay host(std::move(keys)), copy(std::move(of_copy)), app(pair.app.TakeKeys());
	Check(host.Own() == Side::Host && app.Own() == Side::App && host.Session() == app.Session() && host.Cipher() == app.Cipher() &&
	          copy.Session() != app.Session(),
	      "the one that was said is the app's");
	Check(!SameKey(host, copy), "the copy has other keys");
	Check(Opens(app, First(host, 1)) && Opens(host, First(app, 1)) && !Opens(app, First(copy, 1)), "the app understands the one and not the other");

	Check(pair.host.OfferKeys(offer, error) && MakeKeys(offer, keys, share, error), error.Text());
	const auto late = offer;
	auto       late_share = share;
	Check(pair.host.OfferKeys(offer, error) && offer != late && !pair.host.TellKeys(late_share, error), "an answer to an offer before the last is refused");
	Check(elsewhere.host.OfferKeys(foreign, error), error.Text());
	std::array<uint8_t, OFFER_BYTES> third = {};
	elsewhere.host.OfferKeys(foreign, error);
	elsewhere.host.OfferKeys(third, error); // the same number as the last one here
	Check(MakeKeys(third, keys, share, error) && !pair.host.TellKeys(share, error), "and one to an offer of another connection");
	Check(MakeKeys(offer, keys, share, error) && pair.host.TellKeys(share, error) && pass_on(), "the right one is taken all the same");
	DatagramWay host2(std::move(keys)), app2(pair.app.TakeKeys());
	Check(host2.Session() != host.Session() && Opens(app2, First(host2, 1)) && !Opens(app, First(host2, 1)), "a title that starts anew has new keys");

	bool all = true;
	for (size_t i = 0; i < OFFER_BYTES + 2; i++) {
		Bytes bad(offer.begin(), offer.end());
		if (i < 16) {
			bad[i] = i < 8 ? static_cast<uint8_t>(bad[i] ^ 0x42) : uint8_t {0}; // no number at all, once all of it is zero
		} else {
			bad.resize(i - 16);
		}
		std::fill(bad.begin() + static_cast<ptrdiff_t>(std::min<size_t>(bad.size(), 8)), bad.begin() + static_cast<ptrdiff_t>(std::min<size_t>(bad.size(), 16)),
		          uint8_t {0});
		all = all && !MakeKeys(bad, keys, share, error) && !keys.Is();
	}
	Check(all && !MakeKeys(offer, keys, std::span(share).first(47), error), "what is no offer is refused");
	pair.host.End(0);
	Check(!pair.host.OfferKeys(offer, error) && !pair.host.TakeKeys().Is(), "after the end there are none");
}

// ---- files

// A key that is written in another way is the same key for the curve, but would be a second device on the list.
void OneSpelling() {
	const auto   device = Noise::KeyPair::Generate();
	PublicKey    alias  = device.shown, above = {};
	KnownDevices devices;
	PublicKey    read;
	Key          a, b;
	Error        error;
	alias.bytes[31] |= 0x80;
	above.bytes.fill(0xff); // 2^255 - 19 + 9, and 9 is the point that all keys come from
	above.bytes[0]  = 0xf6;
	above.bytes[31] = 0x7f;
	const auto own = Noise::KeyPair::Generate();
	Check(Noise::Dh(own.secret, device.shown, a) && Noise::Dh(own.secret, alias, b) && a.bytes == b.bytes && Noise::Dh(own.secret, above, a) &&
	          std::equal(a.bytes.begin(), a.bytes.end(), own.shown.bytes.begin()),
	      "the curve takes both");
	for (const auto& other: {alias, above}) {
		Check(!devices.Add(other, std::string_view("again"), 1, error) && devices.All().empty() && !ReadKey(std::string_view(TextOf(other).data()), read),
		      "a key in another spelling is none");
	}
	above       = {};
	above.bytes = {9};
	Check(devices.Add(device.shown, std::string_view("once"), 1, error) && devices.Add(above, std::string_view("9"), 1, error) &&
	          ReadKey(std::string_view(TextOf(device.shown).data()), read) && read == device.shown,
	      "in the usual one it is");
}

void Files() {
	namespace fs = std::filesystem;
	std::error_code   ignored;
	const auto        folder = fs::temp_directory_path() / ("kytylink-test-" + std::string(TextOf(Noise::KeyPair::Generate().shown).data()).substr(0, 16));
	const auto        file = folder / "key", list = folder / "devices";
	DeviceKey         key, back;
	Error             error;
	fs::create_directory(folder, ignored);
	const auto read = [](const fs::path& p) {
		std::ifstream in(p, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), {});
	};
	const auto write = [](const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary | std::ios::trunc) << text; };

	Check(!key.Is() && !key.Store(file, error) && error.Any(), "there is no key from the start");
	error.Clear();
	Check(back.Load(file, error) == FileIs::NotThere && !error.Any() && !back.Is(), "no file is no error");
	Check(key.Make(error) && key.Store(file, error) && back.Load(file, error) == FileIs::Read && back.Shown() == key.Shown(), error.Text());
	const std::string right = read(file);
	DeviceKey         other;
	Check(other.Make(error) && !other.Store(file, error) && read(file) == right, "a key that is there is not lost to another");
	std::printf("a second key: \"%s\"\n", error.Text());
	Check(std::distance(fs::directory_iterator(folder), {}) == 1, "and nothing else is left lying");
	bool all = true;
	for (size_t i = 0; i < right.size(); i++) {
		std::string bad = right;
		bad[i]          = bad[i] == '0' ? '1' : '0';
		write(file, bad);
		// (five bits of a key do not count on this curve: with one of them changed it is still the same key)
		all = all && (back.Load(file, error) == FileIs::Unusable ? !back.Is() : back.Shown() == key.Shown());
	}
	for (const auto& bad: {right.substr(0, right.size() - 1), right + "\n", std::string(), std::string(100000, 'x')}) {
		write(file, bad);
		all = all && back.Load(file, error) == FileIs::Unusable && !back.Is();
	}
	Check(all, "a damaged one is not used");
	write(file, right);
	Check(back.Load(file, error) == FileIs::Read, error.Text());
#ifndef _WIN32
	struct stat about = {};
	fs::remove(file, ignored);
	key.Store(file, error);
	Check(stat(file.c_str(), &about) == 0 && (about.st_mode & 07777) == 0600, "only this user reads it");
	for (const mode_t mode: {mode_t {0640}, mode_t {0604}, mode_t {0620}}) {
		chmod(file.c_str(), mode);
		Check(back.Load(file, error) == FileIs::Unusable, "one that others can read or change is not trusted");
	}
	std::printf("others can read it: \"%s\"\n", error.Text());
	Check(back.Load(folder, error) == FileIs::Unusable, "nor a folder");
	chmod(file.c_str(), 0600);
	fs::create_symlink(file, folder / "link");
	Check(back.Load(file, error) == FileIs::Read && back.Load(folder / "link", error) == FileIs::Unusable, "nor a link, wherever it leads");
	fs::remove(folder / "link");
#endif

	KnownDevices devices, loaded;
	const auto   one = Noise::KeyPair::Generate().shown, two = Noise::KeyPair::Generate().shown;
	error.Clear();
	Check(loaded.Load(list, error) == FileIs::NotThere && !error.Any(), "no list yet");
	Check(devices.Store(list, error) && loaded.Load(list, error) == FileIs::Read && loaded.All().empty(), "an empty list");
	Check(devices.Add(one, std::string_view("Gr\xc3\xbcnes \n Ger\xc3\xa4t\t\x1b[31m"), 1700000000, error) &&
	          devices.Add(two, std::string_view(), 0, error),
	      error.Text());
	Check(devices.All()[0].seen_s == 1700000000 && devices.Seen(one, 1700000777) && !devices.Seen(Noise::KeyPair::Generate().shown, 1), "only one that is on the list was seen");
	Check(devices.Store(list, error) && loaded.Load(list, error) == FileIs::Read && loaded.All().size() == 2, error.Text());
	Check(loaded.All()[0].key == one && std::strcmp(loaded.All()[0].name.data(), "Gr\xc3\xbcnes  Ger\xc3\xa4t[31m") == 0 &&
	          loaded.All()[0].paired_s == 1700000000 && loaded.All()[0].seen_s == 1700000777 && loaded.All()[1].seen_s == 0 &&
	          loaded.All()[1].key == two && loaded.All()[1].name[0] == '\0' && loaded.Find(two) == &loaded.All()[1],
	      "name, key and dates come back, and nothing in a name makes a second line");
	Check(loaded.Add(one, std::string_view("anew"), 5, error) && loaded.All().size() == 2 &&
	          std::strcmp(loaded.All()[0].name.data(), "anew") == 0 && loaded.All()[0].seen_s == 5,
	      "the same key again");
	Check(loaded.Remove(one) && !loaded.Remove(one) && loaded.All().size() == 1 && loaded.Find(one) == nullptr && loaded.Find(two) != nullptr, "one is removed");
	Check(loaded.Store(list, error) && devices.Load(list, error) == FileIs::Read && devices.Find(one) == nullptr, "also in the file");
	const std::string text = read(list);
	const std::string line = text.substr(text.find('\n') + 1, text.size() - text.find('\n') - 1 - 4);
	const std::string head = text.substr(0, text.find('\n') + 1);
	all                    = true;
	for (const auto& bad: {text.substr(0, text.size() - 1), text.substr(0, text.size() - 4), head + line + line + "end\n", head + "x" + line + "end\n", head,
	                       std::string("end\n"), std::string(), head + std::string(64, '0') + " 1 1 zeros\nend\n", head + line.substr(0, 65) + "1x 1 name\nend\n",
	                       head + line.substr(0, 65) + " 1 name\nend\n", head + line.substr(0, 65) + "99999999999999999999 1 name\nend\n",
	                       head + line.substr(0, 65) + "1 name\nend\n", head + line.substr(0, 65) + "1 -1 name\nend\n", head + line.substr(0, 65) + "1\nend\n",
	                       std::string(100000, '\n')}) {
		write(list, bad);
		all = all && devices.Load(list, error) == FileIs::Unusable && devices.All().empty();
	}
	Check(all, "a list with something wrong in it lets nobody in");
	KnownDevices full;
	bool         added = true;
	for (size_t i = 0; i < KnownDevices::MAX; i++) {
		added = added && full.Add(Noise::KeyPair::Generate().shown, std::string(200, 'n'), UINT64_MAX / 2, error);
	}
	added = added && full.Seen(full.All()[0].key, 9999999999999999999u); // as many digits as there can be
	Check(added && !full.Add(one, std::string_view("x"), 1, error) && full.Store(list, error) && loaded.Load(list, error) == FileIs::Read &&
	          loaded.All().size() == KnownDevices::MAX,
	      "the longest list there can be");
	std::printf("one too many: \"%s\"\n", [&] {
		full.Add(one, std::string_view("x"), 1, error);
		return error.Text();
	}());
	Check(!key.Store(folder / "none" / "key", error), "a folder that is not there");
	std::printf("no folder: \"%s\"\n", error.Text());
	fs::remove_all(folder, ignored);
}

} // namespace

#ifdef __linux__
// Android refuses to give a file a second name, and so do some file systems: a key is kept all the same, and never takes the place of another one.
void FilesWithoutLinks() {
	const auto folder = std::filesystem::temp_directory_path() / ("kytylink-links-" + std::to_string(getpid()));
	std::filesystem::create_directory(folder);
	const pid_t child = fork();
	if (child == 0) { // only this one is not allowed to
		constexpr sock_filter REFUSED = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
		sock_filter           rules[] = {
            BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
#ifdef __NR_link
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_link, 0, 1), REFUSED,
#endif
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_linkat, 0, 1), REFUSED,
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        };
		const sock_fprog all = {static_cast<unsigned short>(std::size(rules)), rules};
		if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &all) != 0) {
			_exit(77);
		}
		Error      error;
		DeviceKey  key, other, back;
		const auto file   = folder / "key";
		const bool linked = link(folder.c_str(), (folder / "x").c_str()) == 0 || errno != EPERM;
		const bool stored = !linked && key.Make(error) && other.Make(error) && key.Store(file, error);
		const bool kept   = stored && !other.Store(file, error) && back.Load(file, error) == FileIs::Read && back.Shown() == key.Shown();
		_exit(linked ? 1 : !stored ? 2 : !kept ? 3 : std::filesystem::exists(folder / "key.new") ? 4 : 0);
	}
	int how = -1;
	Check(child > 0 && waitpid(child, &how, 0) == child && WIFEXITED(how), "the program that may not link");
	Check(WEXITSTATUS(how) == 0 || WEXITSTATUS(how) == 77, "a key without a second name");
	std::filesystem::remove_all(folder);
}
#endif

int main() {
	Error error;
	Check(CryptoReady(error), error.Text());
	for (const auto& vector: NOISE_VECTORS) {
		Published(vector);
	}
	CipherStates();
	WrongUse();
	LowOrder();
	Wiped();
	for (const auto way: BOTH) {
		Messages(way);
		Strangers(way);
	}
	StolenHostKey();
	Versions();
	OneSpelling();
	Remembered();
	for (const auto way: BOTH) {
		Unheard(way);
		Played(way);
		Together(way);
	}
	CutOrRefused();
	Told();
	Removed();
	Records();
	KeysSaid();
	KeysNotKept();
#ifdef KYTYLINK_LOOKS_AT_STACK
	StackWiped(false);
	StackWiped(true);
	for (const auto way: BOTH) {
		HandshakeLeavesNoKey(way);
	}
#endif
	HandedOver();
	Files();
#ifdef __linux__
	FilesWithoutLinks();
#endif
	Crowds();
	Costs();
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
