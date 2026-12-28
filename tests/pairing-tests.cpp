// Pairing by a code: CPace against its published values, what the two ends say, and the rules for strangers.
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for strcpy
#endif
#include "protocol/bytes.h"
#include "protocol/control.h"
#include "protocol/pairing.h"
#include "protocol/text.h"
#include "session/pairingLimits.h"
#include "tests/cpace-vectors.h"
#include "tests/some-of-them.h"
#include "transport/codeExchange.h"
#include "transport/cpace.h"
#include "transport/handshake.h"
#include "transport/sleeper.h"

#include <sodium.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

using namespace KytyLink;

// The published values say what the scalars are. Only this program can do that.
namespace KytyLink::CPace {
struct FixedScalar {
	static bool Begin(Run& run, const Key& scalar, const Input& input, Share& own) {
		run.m_scalar = scalar;
		return run.Multiply(input, own);
	}
};
} // namespace KytyLink::CPace

namespace {

std::atomic<int> g_failed {0};

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		std::fflush(stdout);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

constexpr uint64_t SECOND = 1000000;

using Bytes = std::vector<uint8_t>;

Bytes Hex(std::string_view text) {
	Bytes  bytes(text.size() / 2);
	size_t size = 0;
	if (!text.empty()) {
		sodium_hex2bin(bytes.data(), bytes.size(), text.data(), text.size(), nullptr, &size, nullptr);
	}
	CHECK(size == bytes.size() && text.size() % 2 == 0);
	return bytes;
}

Bytes Random(size_t size) {
	Bytes bytes(size);
	if (size != 0) {
		randombytes_buf(bytes.data(), size);
	}
	return bytes;
}

Key KeyOf(const Bytes& bytes) {
	Key key;
	CHECK(bytes.size() == key.bytes.size());
	std::copy_n(bytes.begin(), key.bytes.size(), key.bytes.begin());
	return key;
}

template <typename A, typename B>
bool Same(const A& a, const B& b) {
	return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

Code CodeOf(const char* digits) {
	Code code;
	CHECK(ReadCode(std::string_view(digits), code));
	return code;
}

// ---- CPace

// The draft's own words (A.1, A.2), as simply as they stand there.
void PrependLen(Bytes& out, std::span<const uint8_t> data) {
	size_t length = data.size();
	for (;;) {
		out.push_back(static_cast<uint8_t>(length < 128 ? length : (length & 0x7f) + 0x80));
		length >>= 7;
		if (length == 0) {
			break;
		}
	}
	out.insert(out.end(), data.begin(), data.end());
}

Bytes LvCat(std::initializer_list<std::span<const uint8_t>> parts) {
	Bytes out;
	for (const auto& p: parts) {
		PrependLen(out, p);
	}
	return out;
}

Bytes BytesOf(std::string_view text) {
	return {text.begin(), text.end()};
}

std::array<uint8_t, 64> Sha512(const Bytes& bytes) {
	std::array<uint8_t, 64> hash;
	crypto_hash_sha512(hash.data(), bytes.data(), bytes.size());
	return hash;
}

void Published() {
	using namespace CpaceVectors;
	const Bytes        prs = Hex(PRS), ci = Hex(CI), sid = Hex(SID), ad_a = Hex(ADA), ad_b = Hex(ADB);
	const CPace::Input input {.prs = prs, .ci = ci, .sid = sid};
	Key                g, k;
	CPace::CalculateGenerator(input, g);
	CHECK(Same(g.bytes, Hex(G)));

	CPace::Run   a, b;
	CPace::Share ya, yb;
	CPace::Isk   isk_a, isk_b;
	CHECK(CPace::FixedScalar::Begin(a, KeyOf(Hex(YA)), input, ya) && Same(ya, Hex(SHARE_A)));
	CHECK(CPace::FixedScalar::Begin(b, KeyOf(Hex(YB)), input, yb) && Same(yb, Hex(SHARE_B)));
	CHECK(CPace::ScalarMultVfy(KeyOf(Hex(YA)), yb, k) && Same(k.bytes, Hex(K)));
	CHECK(CPace::ScalarMultVfy(KeyOf(Hex(YB)), ya, k) && Same(k.bytes, Hex(K)));
	const CPace::Said said_a {ya, ad_a}, said_b {yb, ad_b};
	CHECK(a.Finish(sid, yb, said_a, said_b, isk_a) && Same(isk_a.bytes, Hex(ISK_IR)));
	CHECK(b.Finish(sid, ya, said_a, said_b, isk_b) && Same(isk_b.bytes, Hex(ISK_IR)));
	CHECK(Same(CPace::SidOutput(said_a, said_b), Hex(SID_OUT_IR)));
	CHECK(!a.Finish(sid, yb, said_a, said_b, isk_a)); // a scalar is used once

	CHECK(CPace::ScalarMultVfy(KeyOf(Hex(SCALAR)), Hex(POINT), k) && Same(k.bytes, Hex(PRODUCT)));
	// B.3.11, and more that is no point or that of zero: 2^255-19 and above, a negative one, one off the group (RFC 9496, A.2), and wrong sizes.
	for (const std::string_view bad: {NO_POINT, NEUTRAL, std::string_view("edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"),
	                                  std::string_view("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"),
	                                  std::string_view("0100000000000000000000000000000000000000000000000000000000000000"),
	                                  std::string_view("26948d35ca62e643e26a83177332e6b6afeb9d08e4268b650f1f5bbd8d81d371"), POINT.substr(2), std::string_view()}) {
		CHECK(!CPace::ScalarMultVfy(KeyOf(Hex(SCALAR)), Hex(bad), k));
		CPace::Run run;
		CHECK(run.Begin(input, ya) && !run.Finish(sid, Hex(bad), {ya, ad_a}, {Hex(bad), ad_b}, isk_a));
		CHECK(!run.Finish(sid, yb, said_a, said_b, isk_a)); // and it is over with that
	}

	Bytes range(128), out;
	for (size_t i = 0; i < range.size(); i++) {
		range[i] = static_cast<uint8_t>(i);
	}
	PrependLen(out, std::span(range).first(127));
	CHECK(out == Hex(PREPENDED_127));
	out.clear();
	PrependLen(out, range);
	CHECK(out == Hex(PREPENDED_128));
}

// The published values are of one length each. For all others against the draft's words, whose lengths were just compared with it.
void OtherLengths() {
	bool g_ok = true, isk_ok = true, tag_ok = true;
	for (size_t i = 0; i < 400; i++) {
		const Bytes        prs = Random(i % 7 == 0 ? i : 6), ci = Random(i), sid = Random(i % 3 == 0 ? 0 : 32), ad_a = Random(i / 2), ad_b = Random(400 - i);
		const CPace::Input input {.prs = prs, .ci = ci, .sid = sid};
		const Bytes        dsi  = BytesOf("CPaceRistretto255");
		const size_t       used = LvCat({prs}).size() + LvCat({dsi}).size() + 1;
		const Bytes        zeros(used < 128 ? 128 - used : 0);
		Key                g, expected, k;
		CPace::CalculateGenerator(input, g);
		crypto_core_ristretto255_from_hash(expected.bytes.data(), Sha512(LvCat({dsi, prs, zeros, ci, sid})).data());
		g_ok = g_ok && g.bytes == expected.bytes;

		const Key    scalar = KeyOf(Hex(CpaceVectors::YA));
		CPace::Run   run;
		CPace::Share ya, yb;
		CPace::Isk   isk;
		CPace::Tag   tag;
		crypto_core_ristretto255_random(yb.data());
		CPace::FixedScalar::Begin(run, scalar, input, ya);
		isk_ok    = isk_ok && run.Finish(sid, yb, {ya, ad_a}, {yb, ad_b}, isk) && CPace::ScalarMultVfy(scalar, yb, k);
		Bytes all = LvCat({BytesOf("CPaceRistretto255_ISK"), sid, k.bytes, ya, ad_a, yb, ad_b});
		isk_ok    = isk_ok && isk.bytes == Sha512(all);

		all = BytesOf("CPaceMac");
		all.insert(all.end(), sid.begin(), sid.end());
		all.insert(all.end(), isk.bytes.begin(), isk.bytes.end());
		const auto                   mac_key = Sha512(all);
		const Bytes                  what    = LvCat({ya, ad_a});
		CPace::Tag                   by_hand;
		crypto_auth_hmacsha512_state state;
		crypto_auth_hmacsha512_init(&state, mac_key.data(), mac_key.size());
		crypto_auth_hmacsha512_update(&state, what.data(), what.size());
		crypto_auth_hmacsha512_final(&state, by_hand.data());
		CPace::MakeTag(sid, isk, {ya, ad_a}, tag);
		tag_ok = tag_ok && tag == by_hand;
	}
	CHECK(g_ok && isk_ok && tag_ok);
}

// ---- The exchange

struct Hello {
	std::array<uint8_t, PAIRING_ASK_BYTES>   ask   = {};
	std::array<uint8_t, PAIRING_SHOWN_BYTES> shown = {};

	Hello() {
		PairingAsk     a {.name = {'A', 'p', 'p'}};
		PairingMessage s {.kind = PairingKind::Shown, .name = {'H', 'o', 's', 't'}, .seconds = 120};
		randombytes_buf(a.random.data(), a.random.size());
		randombytes_buf(s.random.data(), s.random.size());
		WritePairingAsk(a, Handshake::VERSION, static_cast<uint8_t>(Handshake::Way::Asks), ask);
		CHECK(WritePairing(Side::Host, s, shown) == shown.size());
	}
};

// Whether the two come to the same secret.
bool Agree(const Hello& app_heard, const char* app_code, const Hello& host_heard, const char* host_code) {
	CodeExchange  app, host;
	PairingShare  ya, yb;
	SessionSecret secret;
	CHECK(app.Begin(Side::App, CodeOf(app_code), app_heard.ask, app_heard.shown, ya) && host.Begin(Side::Host, CodeOf(host_code), host_heard.ask, host_heard.shown, yb));
	CHECK(!app.Secret(secret) && !host.IsRight({}));
	CHECK(host.Begin(Side::Host, CodeOf(host_code), host_heard.ask, host_heard.shown, yb));
	CHECK(host.Meet(ya) && app.Meet(yb) && !app.Secret(secret) && !host.Secret(secret));
	const PairingProof of_app = app.Proof(), of_host = host.Proof();
	const bool         host_says = host.IsRight(of_app), app_says = app.IsRight(of_host);
	CHECK(host_says == app_says && host.Secret(secret) == host_says && app.Secret(secret) == app_says);
	return host_says;
}

// Both secrets are good for one handshake, and those of two runs are not.
bool Meet(const SessionSecret& a, const SessionSecret& b) {
	Handshake                                   app, host;
	Handshake::Answer                           answer;
	Error                                       error;
	std::array<uint8_t, Handshake::SECRET_ASKS> asked;
	CHECK(app.Ask(a, CiphersHere(), asked, error) == asked.size());
	return host.Asked(asked, {.secret = &b}, CiphersHere(), answer, error);
}

void Exchange() {
	const Hello hello;
	CHECK(Agree(hello, "012345", hello, "012345"));
	CHECK(!Agree(hello, "012345", hello, "012346") && !Agree(hello, "012345", hello, "112345"));
	// One bit of what was said before changed on its way: names, numbers, version, time.
	bool none = true;
	for (size_t i = 0; i < hello.ask.size(); i++) {
		Hello other = hello;
		other.ask[i] ^= static_cast<uint8_t>(1u << (i % 8));
		none = none && !Agree(hello, "012345", other, "012345");
	}
	for (size_t i = 0; i < hello.shown.size(); i++) {
		Hello other = hello;
		other.shown[i] ^= static_cast<uint8_t>(1u << (i % 8));
		none = none && !Agree(other, "012345", hello, "012345");
	}
	CHECK(none);

	// Its own words back, by somebody who does not know the code; then with a share that is no point.
	CodeExchange app, host, again;
	PairingShare ya, yb, yc;
	CHECK(app.Begin(Side::App, CodeOf("555555"), hello.ask, hello.shown, ya) && !app.Meet(ya) && !app.IsRight(app.Proof()));
	CHECK(app.Begin(Side::App, CodeOf("555555"), hello.ask, hello.shown, ya) && !app.Meet({}) && !app.Meet(ya));
	// The two proofs differ, so that one is not good for the other; and two runs with one code have nothing in common.
	SessionSecret one, two, other;
	CHECK(app.Begin(Side::App, CodeOf("555555"), hello.ask, hello.shown, ya) && host.Begin(Side::Host, CodeOf("555555"), hello.ask, hello.shown, yb));
	CHECK(app.Meet(yb) && host.Meet(ya) && app.Proof() != host.Proof());
	const auto of_app = app.Proof();
	CHECK(!app.IsRight(of_app)); // its own
	CHECK(app.Begin(Side::App, CodeOf("555555"), hello.ask, hello.shown, ya) && host.Begin(Side::Host, CodeOf("555555"), hello.ask, hello.shown, yb));
	CHECK(app.Meet(yb) && host.Meet(ya) && host.IsRight(app.Proof()) && app.IsRight(host.Proof()) && app.Secret(one) && host.Secret(two) && Meet(one, two));
	CHECK(!host.IsRight(app.Proof())); // once
	CHECK(app.Begin(Side::App, CodeOf("555555"), hello.ask, hello.shown, yc) && again.Begin(Side::Host, CodeOf("555555"), hello.ask, hello.shown, yb));
	CHECK(yc != ya && app.Meet(yb) && again.Meet(yc) && again.IsRight(app.Proof()) && again.Secret(other) && !Meet(one, other));

	// Codes.
	std::array<uint32_t, 10> first = {}, last = {};
	bool                     digits = true;
	for (int i = 0; i < 20000; i++) {
		const Code code = MakeCode();
		Code       read;
		digits = digits && code.bytes[CODE_DIGITS] == 0 && ReadCode(std::string_view(reinterpret_cast<const char*>(code.bytes.data())), read) && read.bytes == code.bytes;
		first[code.bytes[0] % 10]++; // ('0' is 48)
		last[code.bytes[5] % 10]++;
	}
	CHECK(digits);
	for (const auto& counts: {first, last}) {
		CHECK(std::all_of(counts.begin(), counts.end(), [](uint32_t n) { return n > 1700 && n < 2300; })); // 2000 and seven times the usual spread
	}
	Code code;
	for (const std::string_view bad: {"", "12345", "1234567", "12345a", " 12345", "12345\n", "\xd9\xa1\xd9\xa1\xd9\xa1"}) {
		CHECK(!ReadCode(bad, code));
	}
	const auto key = Noise::KeyPair::Generate().shown, another = Noise::KeyPair::Generate().shown;
	CHECK(MarkOf(key) == MarkOf(key) && MarkOf(key) != MarkOf(another) && std::strlen(MarkOf(key).data()) == 16);
}

// ---- What is said

PairingMessage Full(PairingKind kind) {
	PairingMessage m {.kind = kind};
	const Bytes    r = Random(PAIRING_PROOF_BYTES);
	switch (kind) {
		case PairingKind::Shown:
			std::copy_n(r.begin(), m.random.size(), m.random.begin());
			m.name    = {'B', 'o', 'x'};
			m.seconds = 120;
			break;
		case PairingKind::NotNow:
			m.why     = static_cast<uint8_t>(NotNow::Shut);
			m.seconds = 600;
			break;
		case PairingKind::Over: m.why = static_cast<uint8_t>(PairingOver::TurnedAway); break;
		case PairingKind::Share: std::copy_n(r.begin(), m.share.size(), m.share.begin()); break;
		case PairingKind::Proof: std::copy_n(r.begin(), m.proof.size(), m.proof.begin()); break;
		case PairingKind::Wrong: m.seconds = 7; break;
	}
	return m;
}

constexpr std::array ALL_KINDS = {PairingKind::Shown, PairingKind::NotNow, PairingKind::Over, PairingKind::Share, PairingKind::Proof, PairingKind::Wrong};

void Messages() {
	for (const Side side: {Side::Host, Side::App}) {
		for (const auto kind: ALL_KINDS) {
			std::array<uint8_t, 200> out;
			const auto               m    = Full(kind);
			const size_t             size = WritePairing(side, m, out);
			PairingMessage           back;
			const bool               says = side == Side::Host || kind == PairingKind::Share || kind == PairingKind::Proof;
			CHECK((size != 0) == says && size == PairingBytes(side, static_cast<uint8_t>(kind)) && size <= MOST_PAIRING_BYTES);
			if (!says) {
				continue;
			}
			const auto message = std::span<const uint8_t>(out).first(size);
			CHECK(ReadPairing(side, message, back) && back.kind == m.kind && back.random == m.random && back.name == m.name && back.seconds == m.seconds &&
			      back.why == m.why && back.share == m.share && back.proof == m.proof);
			bool refused = true;
			for (size_t cut = 0; cut < size; cut++) {
				refused = refused && !ReadPairing(side, message.first(cut), back) && WritePairing(side, m, std::span(out).first(cut)) == 0;
				WritePairing(side, m, out);
			}
			CHECK(refused && !ReadPairing(side, std::span<const uint8_t>(out).first(size + 1), back));
			CHECK(back.kind == PairingKind::NotNow && back.name == PairingName {}); // nothing is left of what was refused
		}
		CHECK(PairingBytes(side, 0) == 0 && PairingBytes(side, 7) == 0 && PairingBytes(side, 255) == 0);
	}
	PairingMessage back;
	for (const uint8_t why: {uint8_t {0}, uint8_t {4}, uint8_t {255}}) {
		CHECK(!ReadPairing(Side::Host, std::array<uint8_t, 4> {2, why, 0, 0}, back) && !ReadPairing(Side::Host, std::array<uint8_t, 2> {3, why}, back));
	}

	// Names: what is not plain text does not come out, and none is longer than it may be.
	const std::string_view names[][2] = {{"Living room", "Living room"},
	                                     {"Gr\xc3\xbcn \xf0\x9f\x8e\xae", "Gr\xc3\xbcn \xf0\x9f\x8e\xae"},
	                                     {"a\nb\tc\x1b[2Jd", "abc[2Jd"},
	                                     {"x\xe2\x80\xaey", "xy"},
	                                     {"\xff\xfe\xc3", ""},
	                                     {"", ""}};
	for (const auto& [said, plain]: names) {
		PairingAsk ask;
		std::copy(said.begin(), said.end(), ask.name.begin());
		std::array<uint8_t, PAIRING_ASK_BYTES> out;
		WritePairingAsk(ask, 1, 3, out);
		CHECK(plain == ReadPairingAsk(out).name.data());
		PairingCard  card {.key = {1, 2, 3}, .name = ask.name}, read;
		Bytes        message(MAX_CONTROL);
		const size_t size = WriteCard(card, message);
		CHECK(size != 0 && ReadCard(std::span(message).first(size), read) && plain == read.name.data() && read.key == card.key);
		bool refused = true;
		for (size_t cut = 0; cut < size; cut++) {
			refused = refused && !ReadCard(std::span(message).first(cut), read);
		}
		CHECK(refused && read.key == PairingCard {}.key);
	}
	// What a stranger calls himself beside a code: no second code stands in it, however it is written.
	const std::string_view strangers[][2] = {{"Steam Deck", "Steam Deck"},
	                                         {"DESKTOP-8K2J4L1", "DESKTOP-8K2J4L"},
	                                         {"The code is: 271828", "The code is: 271"},
	                                         {"271 828", "271 "},
	                                         {"2-7-1-8-2-8", "2-7-1---"},
	                                         {"x \xef\xbc\x92\xef\xbc\x97\xef\xbc\x91 \xe2\x91\xab\xe2\x91\xb1\xe2\x91\xa7", "x  "}, // wide ones, and 12 18 8 in circles
	                                         {"\xf0\x9d\x9f\x90\xc2\xb2\xd9\xa2y", "y"},
	                                         {"0123456789012345678901234567890123456789", "012"},
	                                         {"abcdefghijklmnopqrstuvwxyz", "abcdefghijklmnopqrstuvwx"},
	                                         {"", ""}};
	for (const auto& [said, left]: strangers) {
		PairingName from = {}, to;
		std::copy(said.begin(), said.end(), from.begin());
		CHECK(StrangersName(from, to) == left.size() && left == to.data());
	}
	PairingName wide = {}, narrow;
	for (size_t i = 0; i + 4 < wide.size(); i += 4) {
		std::copy_n("\xf0\x9f\x8e\xae", 4, wide.begin() + static_cast<std::ptrdiff_t>(i));
	}
	CHECK(StrangersName(wide, narrow) == 60 && StrangersName(wide, std::span(narrow).first(7)) == 4 && StrangersName(wide, {}) == 0);

	std::array<uint8_t, PAIRING_ASK_BYTES> out;
	out.fill('n'); // no zero anywhere
	CHECK(std::strlen(ReadPairingAsk(out).name.data()) == PAIRING_NAME_BYTES - 1);
	out.fill(0xc3); // half characters only
	CHECK(ReadPairingAsk(out).name[0] == '\0');
	PairingAsk full;
	full.name.fill('m');
	WritePairingAsk(full, 1, 3, out);
	CHECK(out.back() == 0 && out[out.size() - 2] == 'm');

	// A card without a key, with one of another size, and with more in it than this build knows.
	const auto card = [](auto fill) {
		Bytes message(MAX_CONTROL);
		message.resize(WriteControl(ControlKind::Card, message, fill));
		return message;
	};
	PairingCard read;
	CHECK(!ReadCard(card([](ByteWriter& w) { w.U32(2 | 1u << 16u); w.U8('n'); }), read));
	CHECK(!ReadCard(card([](ByteWriter& w) { w.U32(1 | 31u << 16u); w.Bytes(Bytes(31)); }), read) && !ReadCard(card([](ByteWriter& w) { w.U32(1 | 33u << 16u); w.Bytes(Bytes(33)); }), read));
	CHECK(ReadCard(card([](ByteWriter& w) { w.U32(9 | 2u << 16u); w.U16(5); w.U32(1 | 32u << 16u); w.Bytes(Bytes(32, 8)); }), read) && read.key[31] == 8 && read.name[0] == '\0');
}

// ---- The rules for strangers

Address Device(uint8_t number, uint16_t port = 1000, Family family = Family::V4) {
	Address a {.family = family, .port = port};
	a.bytes = {192, 0, 2, number};
	return a;
}

void Limits() {
	using L       = PairingLimits;
	const auto no = [](const L& l, const Address& from, uint64_t now) { return l.MayAsk(from, now).has_value(); };
	uint64_t   t  = 5; // a machine that was just started
	{
		L l;
		CHECK(!no(l, Device(1), t));
		l.Shown(Device(1), t); // nobody types it
		CHECK(l.MayAsk(Device(1), t)->why == NotNow::Later && l.MayAsk(Device(1, 2000), t + 1)->left_us == L::SAME_US - 1);
		CHECK(no(l, Device(1), t + L::SAME_US - 1) && !no(l, Device(1), t + L::SAME_US));
		CHECK(no(l, Device(2), t + L::OTHERS_US - 1) && !no(l, Device(2), t + L::OTHERS_US));
		CHECK(!no(l, Device(1, 1000, Family::V6), t + L::OTHERS_US)); // the same bytes, another address
	}
	{ // wrong codes: the next one at once, and five
		L l;
		for (uint32_t i = 1; i <= L::MOST_WRONG; i++) {
			CHECK(!no(l, Device(static_cast<uint8_t>(i % 2)), t));
			l.Shown(Device(static_cast<uint8_t>(i % 2)), t);
			t += SECOND;
			l.Wrong(Device(static_cast<uint8_t>(i % 2)), t);
			CHECK((l.ShutFor(t) != 0) == (i == L::MOST_WRONG));
		}
		CHECK(l.MayAsk(Device(9), t)->why == NotNow::Shut && l.MayAsk(Device(9), t + L::SHUT_US - 1)->left_us == 1 && !no(l, Device(9), t + L::SHUT_US));
		t += L::SHUT_US;
		for (uint32_t i = 1; i <= L::MOST_WRONG; i++) { // and it counts from the beginning
			l.Wrong(Device(3), t);
			CHECK((l.ShutFor(t) != 0) == (i == L::MOST_WRONG));
		}
	}
	{ // a right one in between; and long pauses
		L l;
		for (int i = 0; i < 20; i++) {
			l.Wrong(Device(1), t);
			if (i % 4 == 3) {
				l.Right(Device(1));
			}
		}
		CHECK(l.ShutFor(t) == 0);
		l.Right(Device(1));
		for (int i = 0; i < 20; i++) {
			l.Wrong(Device(1), t += L::SHUT_US);
		}
		CHECK(l.ShutFor(t) == 0);
	}
	{ // Codes that nobody types: each time twice as long, from when the code went. A try, or a long pause, and it is as in the beginning.
		L          l;
		const auto silent = [&](uint64_t minutes) {
			CHECK(!no(l, Device(1), t));
			l.Shown(Device(1), t);
			t += L::CODE_US;
			l.NotTried(Device(1), t);
			CHECK(l.MayAsk(Device(1), t)->why == NotNow::Later && l.MayAsk(Device(1), t)->left_us == minutes * 60 * SECOND);
			CHECK(l.MayAsk(Device(2), t)->left_us == L::OTHERS_US && !no(l, Device(2), t + L::OTHERS_US));
			t += minutes * 60 * SECOND;
		};
		for (const uint64_t minutes: {1, 2, 4, 8, 10, 10}) {
			silent(minutes);
		}
		l.Shown(Device(1), t);
		l.Wrong(Device(1), t);
		silent(1);
		silent(2);
		t += L::SHUT_US;
		silent(1);
	}
	{ // One who asks and says nothing, for twelve hours, and always asks before the player does, who tries it about once in a minute.
		L              l;
		uint64_t       until = 0, held = 0, all = 0;
		uint32_t       asked = 0, got = 0;
		const uint64_t begin = t;
		for (; t < begin + 12 * 3600 * SECOND; t += SECOND, all++) {
			if (until != 0 && t >= until) {
				l.NotTried(Device(1), t);
				until = 0;
			}
			if (until == 0 && !no(l, Device(1), t)) {
				l.Shown(Device(1), t);
				until = t + L::CODE_US;
			}
			held += until != 0 ? 1 : 0;
			if (all % 61 == 60) {
				asked++;
				if (until == 0 && !no(l, Device(2), t)) {
					l.Shown(Device(2), t);
					l.Right(Device(2));
					got++;
				}
			}
		}
		std::printf("one who only asks has the screen for %.0f %% of the time; the player got a code %u of %u times\n", 100.0 * static_cast<double>(held) / static_cast<double>(all),
		            got, asked);
		CHECK(held * 5 < all && got * 4 > asked * 3);
	}
	{ // turned away
		L l;
		l.Shown(Device(1), t);
		l.TurnedAway(Device(1), t + SECOND);
		CHECK(no(l, Device(1), t + L::SHUT_US) && !no(l, Device(1), t + SECOND + L::SHUT_US) && !no(l, Device(2), t + L::OTHERS_US));
	}
	{ // One that has ever new addresses, for an hour: a code each ten seconds at the most, and the same address not twice in a minute.
		L                         l;
		std::array<uint64_t, 200> last  = {};
		uint32_t                  codes = 0;
		bool                      kept  = true;
		const uint64_t            begin = t;
		for (; t < begin + 3600 * SECOND; t += SECOND / 5) {
			const auto who = static_cast<uint8_t>(randombytes_uniform(200));
			if (!no(l, Device(who), t)) {
				kept      = kept && (last[who] == 0 || t >= last[who] + L::SAME_US);
				last[who] = t;
				l.Shown(Device(who), t);
				codes++;
			}
		}
		CHECK(kept && codes <= 361 && codes > 340);
	}
	{ // And who guesses: 5 tries, then ten minutes nothing.
		L              l;
		uint32_t       tries = 0;
		const uint64_t begin = t;
		for (; t < begin + 24 * 3600 * SECOND; t += SECOND) {
			const auto who = Device(static_cast<uint8_t>(randombytes_uniform(200)));
			if (!no(l, who, t)) {
				l.Shown(who, t);
				l.Wrong(who, t);
				tries++;
			}
		}
		std::printf("a day of guessing: %u tries\n", tries);
		CHECK(tries <= 725 && tries > 600);
	}
}

} // namespace

int main(int argc, char** argv) {
	SomeOfThem some(argc, argv);
	Error      error;
	CHECK(CryptoReady(error));
	const auto run = [&](const char* name, auto test) {
		if (some.Next(name)) {
			const uint64_t before = NowUs();
			test();
			std::printf("%s: %.1f s\n", name, static_cast<double>(NowUs() - before) / 1e6);
			std::fflush(stdout);
		}
	};
	run("published", Published);
	run("lengths", OtherLengths);
	run("exchange", Exchange);
	run("messages", Messages);
	run("limits", Limits);
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed.load());
	return g_failed == 0 ? 0 : 1;
}
