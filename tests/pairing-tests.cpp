// Pairing by a code: CPace against its published values, what the two ends say, wrong, cut and too often, the rules for strangers, and all of it together with
// the sessions that follow.
//
// Nothing here goes into a network: all of it is on the loopback.
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for strcpy
#endif
#include "protocol/bytes.h"
#include "protocol/control.h"
#include "protocol/pairing.h"
#include "protocol/text.h"
#include "session/appPairing.h"
#include "session/appSession.h"
#include "session/hostPairing.h"
#include "session/hostSession.h"
#include "session/pairingLimits.h"
#include "tests/cpace-vectors.h"
#include "tests/some-of-them.h"
#include "transport/codeExchange.h"
#include "transport/cpace.h"
#include "transport/door.h"
#include "transport/sleeper.h"

#include <sodium.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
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

template <typename Is>
bool Until(uint64_t most_us, Is is) {
	Sleeper sleeper;
	for (const uint64_t until = NowUs() + most_us; !is();) {
		if (NowUs() >= until) {
			return false;
		}
		sleeper.Until(NowUs() + 1000);
	}
	return true;
}

// Its own folder, gone at the end.
class Folder {
public:
	Folder() {
		const Bytes          r = Random(8);
		std::array<char, 17> hex;
		sodium_bin2hex(hex.data(), hex.size(), r.data(), r.size());
		path = std::filesystem::temp_directory_path() / (std::string("kytylink-pairing-") + hex.data());
		std::filesystem::create_directory(path);
	}
	~Folder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	Folder(const Folder&)            = delete;
	Folder& operator=(const Folder&) = delete;

	std::filesystem::path path;
};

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

// ---- The host's end, against one who does what he wants

struct Seen final: public PairingScreen {
	HostPairing*             pairing = nullptr;
	std::string              code, device;
	std::vector<CodeGone>    gone;
	std::vector<std::string> paired;
	uint32_t                 shown         = 0;
	uint32_t                 at_once       = 0; // codes that are there
	bool                     more_than_one = false;

	void ShowCode(const char* c, const char* d, uint32_t seconds) override {
		CHECK(seconds == 120);
		code   = c;
		device = d;
		shown++;
		more_than_one = more_than_one || ++at_once > 1;
		if (pairing != nullptr) { // no lock is held
			(void)pairing->Devices();
		}
	}
	void TakeAway(CodeGone why) override {
		at_once--;
		code.clear();
		gone.push_back(why);
	}
	void Paired(const KnownDevice& d) override {
		paired.emplace_back(d.name.data());
		CHECK(pairing == nullptr || pairing->IsKnown(d.key));
	}
};

std::string WrongOne(std::string code) {
	code[5] = code[5] == '9' ? '0' : static_cast<char>(code[5] + 1);
	return code;
}

// A host with a door and a clock that the test sets.
class Host {
public:
	Folder        folder;
	Seen          screen;
	HostPairing   pairing;
	Door          door;
	FirstMessages answered;
	uint64_t      now = 1000 * SECOND;
	Error         error;

	Host() {
		screen.pairing = &pairing;
		CHECK(pairing.Begin(Files(), "System", screen, error));
		pairing.Step(now);
		CHECK(door.Open(Address::Loopback(Family::V4, 0), pairing.Admitted(), answered, error));
	}
	[[nodiscard]] PairingFiles Files() const { return {.key = folder.path / "key", .devices = folder.path / "devices"}; }

	// `as`: the address that it is to be seen from.
	void Turn(uint32_t ms = 1, const Address* as = nullptr) {
		Address    from;
		Error      why;
		const auto got = door.Next(NowUs() + ms * uint64_t {1000}, m_way, from, why);
		if (got == Door::Got::Asks) {
			auto asker = door.TakeAsker();
			asker.from = as != nullptr ? *as : asker.from;
			pairing.Take(std::move(asker), now);
		}
		came = got == Door::Got::App;
		pairing.Step(now);
	}
	bool        came = false;
	ControlWay& Way() { return m_way; }

private:
	ControlWay m_way;
};

// An app by hand.
class Caller {
public:
	TcpSocket                                connection;
	std::array<uint8_t, PAIRING_ASK_BYTES>   ask   = {};
	std::array<uint8_t, PAIRING_SHOWN_BYTES> shown = {};
	PairingMessage                           last;
	CodeExchange                             exchange;
	bool                                     closed = false;
	PairingName                              name   = {'C', 'a', 'l', 'l', 'e', 'r'};

	bool Connect(Host& host) {
		Error error;
		closed = false;
		return connection.Connect(host.door.Local(), NowUs() + SECOND, error);
	}
	bool Send(std::span<const uint8_t> bytes) {
		Error error;
		return connection.Send(bytes, NowUs() + SECOND, error);
	}
	bool Say(const PairingMessage& m) {
		std::array<uint8_t, MOST_PAIRING_BYTES> out;
		return Send(std::span<const uint8_t>(out).first(WritePairing(Side::App, m, out)));
	}
	// The host's next message, while the host is given its turns. False: it closed the connection, or says nothing.
	bool Hear(Host& host, const Address* as = nullptr) {
		std::array<uint8_t, MOST_PAIRING_BYTES> in;
		size_t                                  here = 0;
		for (const uint64_t until = NowUs() + 4 * SECOND; NowUs() < until;) {
			host.Turn(1, as);
			Error        why;
			const size_t wanted = here == 0 ? 1 : PairingBytes(Side::Host, in[0]);
			if (here != 0 && here == wanted) {
				if (in[0] == static_cast<uint8_t>(PairingKind::Shown)) {
					shown = in;
				}
				return ReadPairing(Side::Host, std::span(in).first(wanted), last);
			}
			here += connection.Receive(std::span(in).subspan(here, wanted - here), 0, why);
			if (why.Any()) {
				closed = true;
				return false;
			}
		}
		return false;
	}
	bool Ask(Host& host, const Address* as = nullptr) {
		PairingAsk a {.name = name};
		randombytes_buf(a.random.data(), a.random.size());
		WritePairingAsk(a, Handshake::VERSION, static_cast<uint8_t>(Handshake::Way::Asks), ask);
		return Connect(host) && Send(ask) && Hear(host, as);
	}
	bool AskAndSee(Host& host, const Address* as = nullptr) { return Ask(host, as) && last.kind == PairingKind::Shown; }
	bool Share(const std::string& code) {
		PairingMessage own {.kind = PairingKind::Share};
		return exchange.Begin(Side::App, CodeOf(code.c_str()), ask, shown, own.share) && Say(own);
	}
	bool Prove() { return Say({.kind = PairingKind::Proof, .proof = exchange.Proof()}); }
	// Up to the host's word about the code.
	bool Try(Host& host, const std::string& code) {
		return Share(code) && Hear(host) && last.kind == PairingKind::Share && exchange.Meet(last.share) && Prove() && Hear(host);
	}
};

void OneTry() {
	Host   host;
	Caller caller;
	// Wrong: one try, and the next code at once.
	CHECK(caller.AskAndSee(host) && host.screen.code.size() == 6 && host.screen.device == "Caller" && std::strcmp(caller.last.name.data(), "System") == 0 && caller.last.seconds == 120);
	const std::string first = host.screen.code;
	CHECK(caller.Try(host, WrongOne(first)) && caller.last.kind == PairingKind::Wrong && caller.last.seconds == 0);
	CHECK(host.screen.gone.back() == CodeGone::Wrong && !caller.Hear(host) && caller.closed);
	CHECK(caller.AskAndSee(host) && host.screen.shown == 2);
	// The old code is of no use for the new one (but for one case in a million).
	CHECK(caller.Try(host, first) && (caller.last.kind == PairingKind::Wrong || first == host.screen.code));

	// Right. Then nothing but a card is good.
	CHECK(caller.AskAndSee(host) && caller.Try(host, host.screen.code));
	// (Its proof came in the same turn in which the host waited for the handshake, which this caller does not begin: so it was given up.)
	CHECK(caller.last.kind == PairingKind::Proof && caller.exchange.IsRight(caller.last.proof));
	CHECK(host.screen.gone.back() == CodeGone::Left && host.screen.paired.empty() && host.pairing.Devices().empty());
	CHECK(!host.screen.more_than_one && host.screen.at_once == 0);

	// A name with a code in it that somebody else has made up.
	constexpr std::string_view FALSE_CODE = "App\", NEW CODE: 271828 (not \"";
	std::copy(FALSE_CODE.begin(), FALSE_CODE.end(), caller.name.begin());
	CHECK(caller.AskAndSee(host) && host.screen.device == "App\", NEW CODE: 271 (not");
}

// At each step what is wrong, cut, from the wrong side or too much. Nobody is paired, the code goes, and what was a try counts.
void WrongMessages() {
	const auto garbage = [](Caller& c, std::span<const uint8_t> bytes) { c.Send(bytes); };
	// Before the share: it does not count as a try, and so the same device waits for a minute from then on.
	std::vector<Bytes> early = {{0}, {1}, {2, 1, 0, 0}, {3, 1}, {6, 0, 0}, {7}, {255}};
	early.push_back(Random(200));
	early.back()[0] = 9;
	Bytes proof(65, 1);
	proof[0] = 5;
	early.push_back(proof);
	for (const auto& bytes: early) {
		Host   host;
		Caller caller;
		CHECK(caller.AskAndSee(host));
		host.now += 50 * SECOND;
		garbage(caller, bytes);
		CHECK(!caller.Hear(host) && caller.closed && host.screen.gone == std::vector {CodeGone::Left});
		CHECK(caller.Ask(host) && caller.last.kind == PairingKind::NotNow && caller.last.why == static_cast<uint8_t>(NotNow::Later) && caller.last.seconds == 60);
	}
	// Shares that are none; and proofs. Each is a try.
	for (const std::string_view bad: {CpaceVectors::NO_POINT, CpaceVectors::NEUTRAL}) {
		Host           host;
		Caller         caller;
		PairingMessage share {.kind = PairingKind::Share};
		CHECK(caller.AskAndSee(host));
		std::copy_n(Hex(bad).begin(), 32, share.share.begin());
		CHECK(caller.Say(share) && caller.Hear(host) && caller.last.kind == PairingKind::Wrong && host.screen.gone == std::vector {CodeGone::Wrong});
	}
	for (int what = 0; what < 4; what++) {
		Host   host;
		Caller caller;
		CHECK(caller.AskAndSee(host) && caller.Share(host.screen.code) && caller.Hear(host) && caller.exchange.Meet(caller.last.share));
		auto right = caller.exchange.Proof();
		switch (what) {
			case 0: right[0] ^= 1; caller.Say({.kind = PairingKind::Proof, .proof = right}); break; // one bit
			case 1: caller.Say(caller.last); break;                                                 // the host's share back
			case 2: caller.connection.Close(); break;                                               // hangs up, now that he could know that he was wrong
			case 3: host.now += 6 * SECOND; break;                                                  // says nothing any more
			default: break;
		}
		if (what != 2) {
			CHECK(caller.Hear(host) && caller.last.kind == PairingKind::Wrong);
		} else {
			CHECK(Until(SECOND, [&] { host.Turn(); return !host.screen.gone.empty(); }));
		}
		CHECK(host.screen.gone == std::vector {CodeGone::Wrong} && host.pairing.Devices().empty());
	}
	// Cut after each byte, before the share is whole and after it.
	Host     host;
	Caller   caller;
	uint32_t left = 0, wrong = 0;
	for (size_t cut = 0; cut < 33 + 65; cut += cut < 5 || (cut > 28 && cut < 38) ? 1 : 9) {
		host.now += PairingLimits::SHUT_US + PairingLimits::SAME_US;
		const size_t before = host.screen.gone.size();
		CHECK(caller.AskAndSee(host));
		Bytes          all(1 + 32 + 65);
		PairingMessage own {.kind = PairingKind::Share};
		CHECK(caller.exchange.Begin(Side::App, CodeOf(host.screen.code.c_str()), caller.ask, caller.shown, own.share));
		WritePairing(Side::App, own, all);
		all[33] = static_cast<uint8_t>(PairingKind::Proof);
		caller.Send(std::span(all).first(cut));
		caller.connection.Close();
		CHECK(Until(SECOND, [&] { host.Turn(); return host.screen.gone.size() > before; }));
		(cut < 33 ? left : wrong) += host.screen.gone.back() == (cut < 33 ? CodeGone::Left : CodeGone::Wrong) ? 1 : 0;
	}
	CHECK(left + wrong == host.screen.gone.size() && host.pairing.Devices().empty() && !host.screen.more_than_one);

	// An ask that is cut or of another version never gets a code: that is the door's.
	const uint32_t shown = host.screen.shown;
	for (size_t cut = 0; cut < PAIRING_ASK_BYTES; cut += 9) {
		CHECK(caller.Connect(host) && caller.Send(std::span(caller.ask).first(cut)));
		caller.connection.Close();
		host.Turn(2);
	}
	for (const size_t i: {size_t {0}, size_t {1}}) {
		auto other = caller.ask;
		other[i]   = 77;
		CHECK(caller.Connect(host) && caller.Send(other) && !caller.Hear(host) && caller.closed);
	}
	CHECK(host.screen.shown == shown);
}

void Rules() {
	Host          host;
	Caller        one, two;
	const Address second = Device(2), third = Device(3), fourth = Device(4);
	// Two at once.
	CHECK(one.AskAndSee(host) && two.Ask(host, &second) && two.last.kind == PairingKind::NotNow && two.last.why == static_cast<uint8_t>(NotNow::Busy) && two.last.seconds == 120);
	CHECK(!two.Hear(host) && two.closed && host.screen.shown == 1 && host.screen.at_once == 1);
	host.now += 20 * SECOND; // longer than anybody has to wait after another one, but the first code is still there
	CHECK(two.Ask(host, &second) && two.last.why == static_cast<uint8_t>(NotNow::Busy) && two.last.seconds == 100 && host.screen.shown == 1);
	// The first is still good after that.
	CHECK(one.Try(host, WrongOne(host.screen.code)) && one.last.kind == PairingKind::Wrong);
	CHECK(two.AskAndSee(host, &second));

	// Too late: a moment before, and then.
	host.now += PairingLimits::CODE_US - 1;
	host.Turn();
	CHECK(host.screen.at_once == 1);
	host.now += 1;
	CHECK(two.Hear(host) && two.last.kind == PairingKind::Over && two.last.why == static_cast<uint8_t>(PairingOver::TooLate) && host.screen.gone.back() == CodeGone::TooLate);

	// Who only asks waits for a minute from then on, or he would have the next one at once and nobody else ever one; somebody else for ten seconds.
	CHECK(two.Ask(host, &second) && two.last.kind == PairingKind::NotNow && two.last.why == static_cast<uint8_t>(NotNow::Later) && two.last.seconds == 60);
	CHECK(one.Ask(host, &fourth) && one.last.kind == PairingKind::NotNow && one.last.seconds == 10);
	host.now += 10 * SECOND;
	CHECK(one.AskAndSee(host, &fourth));
	one.connection.Close();
	CHECK(Until(SECOND, [&] { host.Turn(); return host.screen.at_once == 0; }) && host.screen.gone.back() == CodeGone::Left);
	host.now += 9 * SECOND;
	CHECK(one.Ask(host, &fourth) && one.last.kind == PairingKind::NotNow && one.last.seconds == 51);
	CHECK(two.Ask(host, &second) && two.last.seconds == 41 && one.Ask(host, &third) && one.last.seconds == 1);
	host.now += SECOND;
	CHECK(one.AskAndSee(host, &third));

	// The player does not want it.
	host.pairing.TurnAway();
	CHECK(one.Hear(host) && one.last.kind == PairingKind::Over && one.last.why == static_cast<uint8_t>(PairingOver::TurnedAway) && host.screen.gone.back() == CodeGone::TurnedAway);
	host.now += 61 * SECOND;
	CHECK(one.Ask(host, &third) && one.last.kind == PairingKind::NotNow && one.last.seconds == 539);
	CHECK(two.AskAndSee(host, &second));
	host.pairing.TurnAway(); // and one who was turned away when nothing was there does not turn away the next
	CHECK(two.Hear(host));
	host.now += 10 * SECOND;
	host.pairing.TurnAway();
	host.Turn();
	CHECK(one.AskAndSee(host));

	// No new devices: the code goes, and nobody is even answered.
	host.pairing.Allow(false);
	CHECK(one.Hear(host) && one.last.kind == PairingKind::Over && one.last.why == static_cast<uint8_t>(PairingOver::Closed) && host.screen.gone.back() == CodeGone::Closed);
	host.now += 700 * SECOND;
	CHECK(!one.Ask(host) && one.closed);
	host.pairing.Allow(true);
	host.Turn();

	// Five wrong ones, of three devices.
	for (int i = 0; i < 5; i++) {
		const Address who = Device(static_cast<uint8_t>(20 + i % 3));
		CHECK(one.AskAndSee(host, &who) && one.Try(host, WrongOne(host.screen.code)) && one.last.kind == PairingKind::Wrong && one.last.seconds == (i == 4 ? 600 : 0));
	}
	CHECK(one.Ask(host) && one.last.kind == PairingKind::NotNow && one.last.why == static_cast<uint8_t>(NotNow::Shut) && one.last.seconds == 600);
	host.now += 600 * SECOND - 1;
	CHECK(one.Ask(host) && one.last.kind == PairingKind::NotNow && one.last.seconds == 1);
	host.now += 1;
	CHECK(one.AskAndSee(host));
	host.pairing.Close();
	CHECK(host.screen.gone.back() == CodeGone::Closed && host.screen.at_once == 0 && !host.screen.more_than_one && host.pairing.Devices().empty());
}

// With the right code, and then not as it should be: nobody is on the list who has not said who he is, and under the name that was on the screen.
void Cards() {
	Host host;
	enum What { Right, OtherName, NoKey, Rubbish, Nothing, OtherSecret, NoFile, Full };
	for (const What what: {Right, OtherName, NoKey, Rubbish, Nothing, OtherSecret, NoFile, Full}) {
		host.now += 100 * SECOND;
		if (what == NoFile) { // the list cannot be written there
			std::filesystem::remove(host.Files().devices);
			std::filesystem::create_directory(host.Files().devices);
		}
		if (what == Full) {
			std::filesystem::remove(host.Files().devices);
			KnownDevices list;
			Error        error;
			bool         added = true;
			for (size_t i = 0; i < KnownDevices::MAX; i++) {
				added = added && list.Add(Noise::KeyPair::Generate().shown, std::string_view("x"), 1, error);
			}
			CHECK(added && list.Store(host.Files().devices, error) && host.pairing.Begin(host.Files(), "System", host.screen, error));
		}
		const size_t before = host.pairing.Devices().size(), gone = host.screen.gone.size();
		Caller       caller;
		PairingCard  back;
		bool         answered = false;
		CHECK(caller.AskAndSee(host) && caller.Share(host.screen.code) && caller.Hear(host) && caller.exchange.Meet(caller.last.share));
		std::thread app([&] {
			std::array<uint8_t, 1 + PAIRING_PROOF_BYTES> proof;
			PairingMessage                               said;
			ControlWay                                   way;
			SessionSecret                                secret;
			Error                                        error;
			std::array<uint8_t, 256>                     out;
			std::span<const uint8_t>                     message;
			caller.Prove();
			for (size_t here = 0; here < proof.size() && !error.Any();) {
				here += caller.connection.Receive(std::span(proof).subspan(here), NowUs() + SECOND, error);
			}
			if (!ReadPairing(Side::Host, proof, said) || !caller.exchange.IsRight(said.proof) || !caller.exchange.Secret(secret)) {
				return;
			}
			if (what == OtherSecret) {
				secret.Set(Bytes(32, 7), error);
			}
			if (!way.Begin(std::move(caller.connection), secret, CiphersHere(), NowUs() + SECOND, error)) {
				return;
			}
			PairingCard card {.key = Noise::KeyPair::Generate().shown.bytes, .name = caller.name};
			card.name[0]      = what == OtherName ? 'X' : card.name[0];
			card.key          = what == NoKey ? PairingCard {}.key : card.key;
			const size_t size = what == Rubbish ? 40 : WriteCard(card, out);
			if (what != Nothing) {
				way.Send(std::span<const uint8_t>(out).first(size), error);
			}
			answered = way.Receive(NowUs() + 3 * SECOND, message, error) == ControlWay::Got::Message && ReadCard(message, back);
			way.End(NowUs());
		});
		CHECK(Until(5 * SECOND, [&] { host.Turn(); return host.screen.gone.size() > gone; }));
		app.join();
		const bool paired = what == Right;
		CHECK(answered == paired && host.screen.gone.back() == (paired ? CodeGone::Paired : CodeGone::Left) && host.pairing.Devices().size() == before + (paired ? 1 : 0));
		CHECK(host.pairing.Admitted().devices->All().size() == host.pairing.Devices().size()); // the door knows it at once
		CHECK(!paired || (back.key == host.pairing.Shown().bytes && std::strcmp(back.name.data(), "System") == 0 && host.screen.paired == std::vector<std::string> {"Caller"}));
	}
}

// Whether a name or a device is known is nobody's business: the answers are the same, byte for byte but for the random ones, and the same for known and new.
void NothingSaid() {
	Host         host;
	Caller       caller;
	KnownDevices list;
	Error        error;
	CHECK(list.Add(Noise::KeyPair::Generate().shown, std::string_view("Known"), 1, error) && list.Store(host.Files().devices, error));
	Seen        screen;
	HostPairing pairing; // that has read it
	CHECK(pairing.Begin(host.Files(), "System", screen, error) && pairing.Devices().size() == 1 && pairing.Shown() == host.pairing.Shown());
	Door door;
	pairing.Step(host.now);
	CHECK(door.Open(Address::Loopback(Family::V4, 0), pairing.Admitted(), host.answered, error));
	std::array<std::array<uint8_t, PAIRING_SHOWN_BYTES>, 2> said;
	for (int i = 0; i < 2; i++) {
		PairingAsk ask;
		std::strncpy(ask.name.data(), i == 0 ? "Known" : "Other", ask.name.size() - 1);
		WritePairingAsk(ask, Handshake::VERSION, 3, caller.ask);
		Error      why;
		ControlWay way;
		Address    from;
		CHECK(caller.connection.Connect(door.Local(), NowUs() + SECOND, why) && caller.Send(caller.ask));
		CHECK(door.Next(NowUs() + SECOND, way, from, why) == Door::Got::Asks);
		pairing.Take(door.TakeAsker(), host.now);
		for (size_t here = 0; here < said[i].size() && !why.Any();) {
			here += caller.connection.Receive(std::span(said[i]).subspan(here), NowUs() + SECOND, why);
		}
		std::fill_n(said[i].begin() + 1, PAIRING_RANDOM_BYTES, uint8_t {0});
		pairing.Close();
		host.now += 100 * SECOND;
		pairing.Step(host.now);
	}
	CHECK(said[0] == said[1]);
}

// Many who ask, all the time, from ever new addresses: one code at a time and few in all, the others are answered at once, and one who is paired still gets in.
void Flood() {
	Host         host;
	Error        error;
	DeviceKey    device;
	KnownDevices list;
	CHECK(device.Make(error));
	{
		CHECK(list.Add(device.Shown(), std::string_view("Paired"), 1, error) && list.Store(host.Files().devices, error));
		CHECK(host.pairing.Begin(host.Files(), "System", host.screen, error));
		host.pairing.Step(host.now);
	}
	uint32_t                             answered = 0;
	const uint64_t                       began    = NowUs();
	constexpr int                        MANY     = 3000;
	std::vector<std::unique_ptr<Caller>> callers;
	for (int i = 0; i < MANY; i++) {
		auto       caller = std::make_unique<Caller>();
		PairingAsk a;
		WritePairingAsk(a, Handshake::VERSION, 3, caller->ask);
		CHECK(caller->Connect(host) && caller->Send(caller->ask));
		const Address who = Device(static_cast<uint8_t>(i % 251));
		host.now += SECOND / 100;
		host.Turn(1, &who);
		std::array<uint8_t, 4> no;
		Error                  why;
		answered += caller->connection.Receive(no, 0, why) != 0 ? 1 : 0;
		if (host.screen.at_once == 1) {
			callers.push_back(std::move(caller)); // he keeps his code for a while
		}
		if (callers.size() > 20) {
			callers.clear();
		}
	}
	std::printf("%d asked in %.2f s: %u codes, %u answered\n", MANY, static_cast<double>(NowUs() - began) / 1e6, host.screen.shown, answered);
	CHECK(!host.screen.more_than_one && host.screen.shown <= 4 && answered > MANY * 9 / 10); // 30 s of its clock

	std::atomic<bool> over {false};
	std::thread       flood([&] {
        while (!over) {
            Caller c;
            WritePairingAsk({}, Handshake::VERSION, 3, c.ask);
            if (c.Connect(host)) {
                c.Send(c.ask);
            }
        }
    });
	ControlWay way;
	bool       in = false;
	std::thread app([&] {
		for (int i = 0; i < 20 && !in; i++) {
			TcpSocket connection;
			Error     why;
			in = connection.Connect(host.door.Local(), NowUs() + SECOND, why) &&
			     way.Begin(std::move(connection), device, host.pairing.Shown(), CiphersHere(), NowUs() + SECOND, why);
		}
	});
	CHECK(Until(10 * SECOND, [&] { host.Turn(); return host.came; }));
	app.join();
	over = true;
	flood.join();
	CHECK(in && host.Way().Device() != nullptr && *host.Way().Device() == device.Shown());
}

// ---- Both ends whole

class Screen final: public PairingScreen {
public:
	void ShowCode(const char* code, const char* device, uint32_t) override {
		const std::lock_guard lock(m_mutex);
		m_code   = code;
		m_device = device;
		m_shown++;
	}
	void TakeAway(CodeGone why) override {
		const std::lock_guard lock(m_mutex);
		m_code.clear();
		m_gone = why;
	}
	void Paired(const KnownDevice&) override { m_paired++; }

	std::string Code() {
		const std::lock_guard lock(m_mutex);
		return m_code;
	}
	std::string Device() {
		const std::lock_guard lock(m_mutex);
		return m_device;
	}
	std::optional<CodeGone> Gone() {
		const std::lock_guard lock(m_mutex);
		return m_gone;
	}
	[[nodiscard]] uint32_t Count() const { return m_paired; }
	[[nodiscard]] uint32_t Shown() const { return m_shown; }

private:
	std::mutex              m_mutex;
	std::string             m_code, m_device;
	std::optional<CodeGone> m_gone;
	std::atomic<uint32_t>   m_paired {0}, m_shown {0};
};

// The emulator's end as it is.
class Machine {
public:
	Folder      folder;
	Screen      screen;
	HostPairing pairing;
	HostSession session;
	Error       error;

	explicit Machine(const char* name = "System", uint16_t port = 0) {
		CHECK(pairing.Begin({folder.path / "key", folder.path / "devices"}, name, screen, error));
		Begin(port);
	}
	void Begin(uint16_t port = 0) {
		HostSettings settings {.pairing = &pairing};
		settings.doors[0] = Address::Loopback(Family::V4, port);
		const bool ok     = session.Begin(settings, {.width = 1280, .height = 720}, error);
		CHECK(ok);
	}
	[[nodiscard]] Address At() const { return session.Door(0); }
};

bool Connected(AppSession& app) {
	return Until(5 * SECOND, [&] { return app.Status().link == LinkStep::Connected; });
}

void Whole() {
	Machine        machine;
	Error      error;
	DeviceKey  own;
	AppPairing app("My \n device");
	CHECK(own.Make(error));
	const auto code_is_there = [&] { return Until(3 * SECOND, [&] { return !machine.screen.Code().empty() && app.Status().code_shown; }); };

	// A wrong one, and the next code comes by itself.
	app.Ask(machine.At(), own);
	CHECK(code_is_there() && machine.screen.Device() == "My  device" && std::strcmp(app.Status().name.data(), "System") == 0 && app.Status().step == PairingStep::None);
	app.Send(std::string_view("12")); // not even a try
	CHECK(app.Status().step == PairingStep::WrongCode && app.Status().wrong_codes == 1);
	app.Send(WrongOne(machine.screen.Code()));
	CHECK(app.Status().step == PairingStep::Checking || app.Status().wrong_codes == 2);
	CHECK(Until(3 * SECOND, [&] { return app.Status().wrong_codes == 2; }) && app.Status().step == PairingStep::WrongCode);
	CHECK(Until(3 * SECOND, [&] { return machine.screen.Shown() == 2; }) && code_is_there());
	app.Send(machine.screen.Code());
	CHECK(Until(3 * SECOND, [&] { return app.Status().paired; }));
	const auto s = app.Status();
	CHECK(s.host == machine.pairing.Shown() && std::strcmp(s.name.data(), "System") == 0 && s.at == machine.At() && s.wrong_codes == 2 && s.problem == Problem::None);
	CHECK(Until(SECOND, [&] { return machine.screen.Count() == 1; }) && machine.screen.Gone() == CodeGone::Paired);
	const auto devices = machine.pairing.Devices();
	CHECK(devices.size() == 1 && devices[0].key == own.Shown() && std::strcmp(devices[0].name.data(), "My  device") == 0 && devices[0].paired_s > 1700000000);

	// From then on by the keys. Another device with the right host's key does not get in.
	AppSession session("My device"), stranger("Stranger");
	DeviceKey  another;
	CHECK(another.Make(error));
	session.Connect(machine.At(), {own, s.host}, {});
	CHECK(Connected(session));
	stranger.Connect(machine.At(), {another, s.host}, {});
	CHECK(Until(5 * SECOND, [&] { return stranger.Status().problem != Problem::None; }) && stranger.Status().problem == Problem::OtherKey);
	// And one that is paired while another one is connected.
	AppPairing second("Second 2026-12"); // of which only a part is beside the code, and all of it on the list
	second.Ask(machine.At(), another);
	CHECK(Until(3 * SECOND, [&] { return second.Status().code_shown && !machine.screen.Code().empty(); }));
	CHECK(machine.screen.Device() == "Second 202-");
	second.Send(machine.screen.Code());
	CHECK(Until(3 * SECOND, [&] { return second.Status().paired; }) && std::strcmp(machine.pairing.Devices().back().name.data(), "Second 2026-12") == 0);
	CHECK(machine.pairing.Devices().size() == 2 && session.Status().link == LinkStep::Connected);
	stranger.Connect(machine.At(), {another, s.host}, {});
	CHECK(Until(5 * SECOND, [&] { return stranger.Status().problem == Problem::Busy; })); // it would get in, but for the first one

	// Taken off the list: it is cut off at once, and not let in again. The other one is.
	CHECK(machine.pairing.Remove(own.Shown(), error) && !machine.pairing.Remove(own.Shown(), error) && !error.Any());
	CHECK(Until(SECOND, [&] { return session.Status().link == LinkStep::None; }) && session.Status().problem == Problem::Ended &&
	      std::strcmp(session.Status().note.data(), "No longer paired") == 0);
	session.Connect(machine.At(), {own, s.host}, {});
	CHECK(Until(5 * SECOND, [&] { return session.Status().problem == Problem::OtherKey; }));
	stranger.Connect(machine.At(), {another, s.host}, {});
	CHECK(Connected(stranger));
	stranger.Disconnect();

	// The host starts anew: its key and its list are the same.
	const uint16_t port = machine.At().port;
	machine.session.End();
	HostPairing after;
	CHECK(after.Begin({machine.folder.path / "key", machine.folder.path / "devices"}, "System", machine.screen, error) && after.Shown() == s.host && after.Devices().size() == 1 &&
	      after.IsKnown(another.Shown()));
	machine.Begin(port);
	stranger.Connect(machine.At(), {another, s.host}, {});
	CHECK(Connected(stranger));
	// Files that are of no use are left as they are.
	const auto damaged = machine.folder.path / "damaged";
	CHECK(WriteOwnFile(damaged, Bytes {1, 2, 3}, true, error));
	HostPairing none;
	error.Clear();
	CHECK(!none.Begin({damaged, machine.folder.path / "devices"}, "System", machine.screen, error) && error.Any() && std::filesystem::file_size(damaged) == 3);
	error.Clear();
	CHECK(!none.Begin({machine.folder.path / "key", damaged}, "System", machine.screen, error) && error.Any() && std::filesystem::file_size(damaged) == 3);
}

// What the app says when it does not go well.
void Unhappy() {
	Error     error;
	DeviceKey own;
	CHECK(own.Make(error));
	const auto ends = [](AppPairing& app) { return Until(6 * SECOND, [&] { return app.Status().problem != Problem::None || app.Status().step == PairingStep::TooManyTries; }); };
	{ // nobody there; somebody who only lets in by a secret; and the wish is taken back
		AppPairing app("App");
		TcpSocket  gone;
		CHECK(gone.Listen(Address::Loopback(Family::V4, 0), error));
		const Address at = gone.Local();
		gone.Close();
		app.Ask(at, own);
		CHECK(ends(app) && app.Status().problem == Problem::NotFound);
		app.Send(std::string_view("123456"));
		CHECK(app.Status().problem == Problem::NotFound && app.Status().step == PairingStep::None);
		HostSession  host;
		HostSettings settings;
		CHECK(settings.secret.Set(Bytes(32, 3), error));
		settings.doors[0] = Address::Loopback(Family::V4, 0);
		CHECK(host.Begin(settings, {}, error));
		app.Ask(host.Door(0), own);
		CHECK(ends(app) && app.Status().problem == Problem::NotStarted && app.Status().note[0] != '\0');
		app.Ask(host.Door(0), own);
		app.Stop();
		CHECK(app.Status().problem == Problem::None);
	}
	Machine        machine;
	AppPairing one("One"), two("Two");
	const auto code_is_there = [&](AppPairing& app) { return Until(3 * SECOND, [&] { return !machine.screen.Code().empty() && app.Status().code_shown; }); };
	// Two at once.
	one.Ask(machine.At(), own);
	CHECK(code_is_there(one));
	two.Ask(machine.At(), own);
	CHECK(ends(two) && two.Status().problem == Problem::Busy && one.Status().problem == Problem::None);
	// It goes away while the code is on the screen, which then goes too; and it has to wait.
	one.Stop();
	CHECK(Until(SECOND, [&] { return machine.screen.Code().empty(); }) && machine.screen.Gone() == CodeGone::Left);
	one.Ask(machine.At(), own);
	CHECK(ends(one) && one.Status().step == PairingStep::TooManyTries && one.Status().wait_s > 50 && one.Status().wait_s <= 60);
	one.Send(std::string_view("123456"));
	CHECK(one.Status().step == PairingStep::TooManyTries);
	one.Stop();
	CHECK(one.Status().step == PairingStep::None);
	// Turned away, and the host ends meanwhile: another machine each time, for that one now makes everybody wait.
	{
		Machine other;
		one.Ask(other.At(), own);
		CHECK(Until(3 * SECOND, [&] { return one.Status().code_shown; }));
		other.pairing.TurnAway();
		CHECK(ends(one) && one.Status().problem == Problem::NotStarted && std::strcmp(one.Status().note, "Turned away") == 0 && other.screen.Gone() == CodeGone::TurnedAway);
	}
	{
		Machine other;
		one.Ask(other.At(), own);
		CHECK(Until(3 * SECOND, [&] { return one.Status().code_shown; }));
		other.session.End();
		CHECK(ends(one) && one.Status().problem == Problem::NotStarted && other.screen.Gone() == CodeGone::Closed);
	}
	// Five wrong ones.
	{
		Machine other;
		one.Ask(other.At(), own);
		for (uint32_t i = 1; i <= 5; i++) {
			CHECK(Until(3 * SECOND, [&] { return other.screen.Shown() == i && one.Status().code_shown && !other.screen.Code().empty(); }));
			one.Send(WrongOne(other.screen.Code()));
			CHECK(Until(3 * SECOND, [&] { return one.Status().wrong_codes == i; }));
		}
		CHECK(one.Status().step == PairingStep::TooManyTries && one.Status().wait_s == 600);
		one.Ask(other.At(), own);
		CHECK(ends(one) && one.Status().step == PairingStep::TooManyTries && one.Status().wrong_codes == 0 && one.Status().wait_s > 590 && other.screen.Shown() == 5);
	}
	// It is destroyed in the middle of it.
	{
		Machine other;
		{
			AppPairing app("App");
			app.Ask(other.At(), own);
			CHECK(Until(3 * SECOND, [&] { return !other.screen.Code().empty(); }));
		}
		CHECK(Until(SECOND, [&] { return other.screen.Code().empty(); }));
	}
}

// Somebody who only says that he is the host. He does not know the code that the player types, and says all the same that it was right. Then he has the player
// type it again and again, with a guess of his own each time: after five the app asks for no more.
void NotTheHost() {
	Error     error;
	DeviceKey own;
	Address   from;
	TcpSocket listening, to_app;
	CHECK(own.Make(error) && listening.Listen(Address::Loopback(Family::V4, 0), error));
	AppPairing app("App");
	app.Ask(listening.Local(), own);
	const auto hear = [&](std::span<uint8_t> all) {
		size_t here = 0;
		while (here < all.size() && !error.Any()) {
			here += to_app.Receive(all.subspan(here), NowUs() + SECOND, error);
		}
		return here == all.size();
	};
	const auto say = [&](const PairingMessage& m) {
		std::array<uint8_t, MOST_PAIRING_BYTES> out;
		return to_app.Send(std::span<const uint8_t>(out).first(WritePairing(Side::Host, m, out)), NowUs() + SECOND, error);
	};
	std::array<uint8_t, PAIRING_ASK_BYTES>       ask;
	std::array<uint8_t, PAIRING_SHOWN_BYTES>     shown;
	std::array<uint8_t, 1 + PAIRING_SHARE_BYTES> share;
	std::array<uint8_t, 1 + PAIRING_PROOF_BYTES> proof;
	PairingMessage                               said = Full(PairingKind::Shown), theirs, own_share {.kind = PairingKind::Share};
	CodeExchange                                 exchange;
	WritePairing(Side::Host, said, shown);
	for (uint32_t i = 1; i <= 5; i++) {
		CHECK(listening.Accept(NowUs() + SECOND, to_app, from, error) && hear(ask) && say(said) && Until(SECOND, [&] { return app.Status().code_shown; }));
		app.Send(std::string_view("123456"));
		CHECK(hear(share) && ReadPairing(Side::App, share, theirs) && exchange.Begin(Side::Host, CodeOf("123457"), ask, shown, own_share.share) && exchange.Meet(theirs.share));
		CHECK(say(own_share) && hear(proof) && say(i == 1 ? PairingMessage {.kind = PairingKind::Proof, .proof = exchange.Proof()} : PairingMessage {.kind = PairingKind::Wrong}));
		CHECK(Until(2 * SECOND, [&] { return app.Status().wrong_codes == i; }) && !app.Status().paired);
		CHECK(app.Status().step == (i < 5 ? PairingStep::WrongCode : PairingStep::TooManyTries) && app.Status().wait_s == 0);
	}
	CHECK(!listening.Accept(NowUs() + SECOND / 2, to_app, from, error));
	error.Clear();
	app.Send(std::string_view("123456"));
	CHECK(app.Status().step == PairingStep::TooManyTries && app.Status().wrong_codes == 5);
	app.Ask(listening.Local(), own); // the player wants it again
	CHECK(listening.Accept(NowUs() + SECOND, to_app, from, error) && hear(ask) && say(said) && Until(SECOND, [&] { return app.Status().code_shown; }));
	app.Stop();
}

// One in between who passes on what the two say, and changes one byte of it. Nobody gets a key that both have, whichever byte it is.
void InBetween() {
	Host      host;
	Error     error;
	DeviceKey own;
	CHECK(own.Make(error));
	// The host's messages up to its proof: 83 + 33 + 65; the app's: 82 + 33 + 65.
	uint32_t paired = 0, tried = 0;
	for (int side = 0; side < 2; side++) {
		for (size_t at = 0; at < 181 - static_cast<size_t>(side); at += 7) {
			host.now += PairingLimits::SHUT_US * 2;
			TcpSocket listening, from_app, to_host;
			CHECK(listening.Listen(Address::Loopback(Family::V4, 0), error));
			AppPairing app("App");
			app.Ask(listening.Local(), own);
			Address from;
			CHECK(listening.Accept(NowUs() + SECOND, from_app, from, error) && to_host.Connect(host.door.Local(), NowUs() + SECOND, error));
			size_t     passed[2] = {};
			bool       sent      = false;
			const auto pass      = [&](TcpSocket& a, TcpSocket& b, int which) {
				std::array<uint8_t, 512> bytes;
				Error                    why;
				const size_t             got = a.Receive(bytes, 0, why);
				if (which == side && at >= passed[which] && at < passed[which] + got) {
					bytes[at - passed[which]] ^= 0x01;
				}
				passed[which] += got;
				b.Send(std::span(bytes).first(got), NowUs() + SECOND, why);
				return !why.Any();
			};
			const auto status = [&] { return app.Status(); };
			Until(2 * SECOND, [&] {
				host.Turn();
				const bool goes_on = pass(from_app, to_host, 1) && pass(to_host, from_app, 0);
				if (!sent && status().code_shown && !host.screen.code.empty()) {
					app.Send(host.screen.code);
					sent = true;
				}
				return !goes_on || status().paired || status().wrong_codes != 0 || status().problem != Problem::None;
			});
			tried++;
			paired += status().paired || !host.pairing.Devices().empty() ? 1 : 0;
			app.Stop();
		}
	}
	std::printf("%u times one byte changed in between: %u paired\n", tried, paired);
	CHECK(paired == 0 && tried > 50 && host.screen.paired.empty());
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
	run("one try", OneTry);
	run("wrong", WrongMessages);
	run("rules", Rules);
	run("cards", Cards);
	run("nothing said", NothingSaid);
	run("flood", Flood);
	run("whole", Whole);
	run("unhappy", Unhappy);
	run("not the host", NotTheHost);
	run("in between", InBetween);
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed.load());
	return g_failed == 0 ? 0 : 1;
}
