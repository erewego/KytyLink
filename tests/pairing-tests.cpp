// Pairing by a code: CPace against its published values, what the two ends say, wrong, cut and too often, the rules for strangers, and all of it together with
// the sessions that follow. And how a host is found: the packets, also ten thousands of damaged ones, and both ends on this machine alone.
//
// Nothing here goes into a network: all of it is on the loopback.
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for strcpy
#endif
#include "protocol/bytes.h"
#include "protocol/control.h"
#include "protocol/greeting.h"
#include "protocol/multicastDns.h"
#include "protocol/pairing.h"
#include "protocol/text.h"
#include "session/announcer.h"
#include "session/appPairing.h"
#include "session/appSession.h"
#include "session/calendar.h"
#include "session/systemList.h"
#include "session/finder.h"
#include "session/hostPairing.h"
#include "session/hostSession.h"
#include "session/line.h"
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
#include <ctime>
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
	using L                   = PairingLimits;
	const auto         no     = [](const L& l, const Address& from, uint64_t now) { return l.MayAsk(from, now).has_value(); };
	constexpr uint64_t MINUTE = 60 * SECOND;
	uint64_t           t      = 5; // a machine that was just started
	{
		L l;
		CHECK(!no(l, Device(1), t));
		l.Shown(Device(1), t); // nobody types it
		CHECK(l.MayAsk(Device(1), t)->why == NotNow::Later && l.MayAsk(Device(1, 2000), t + 1)->left_us == L::SAME_US - 1);
		CHECK(no(l, Device(1), t + L::SAME_US - 1) && !no(l, Device(1), t + L::SAME_US));
		CHECK(no(l, Device(2), t + L::OTHERS_US - 1) && !no(l, Device(2), t + L::OTHERS_US));
		CHECK(!no(l, Device(1, 1000, Family::V6), t + L::OTHERS_US)); // the same bytes, another address
	}
	{ // wrong codes: the next one at once, and after five none, for this one alone
		L          l;
		const auto five = [&](const char* what, uint64_t minutes) { // and it counts from the beginning
			for (uint32_t i = 1; i <= L::MOST_WRONG; i++) {
				Check(l.Wrong(Device(3), t) == (i == L::MOST_WRONG ? minutes * MINUTE : 0), what, __LINE__);
			}
			CHECK(l.MayAsk(Device(3, 2000), t)->why == NotNow::Shut && l.MayAsk(Device(3), t + minutes * MINUTE - 1)->left_us == 1);
			t += minutes * MINUTE;
		};
		for (uint32_t i = 1; i <= L::MOST_WRONG; i++) {
			CHECK(!no(l, Device(3), t));
			l.Shown(Device(3), t);
			t += SECOND;
			CHECK((l.Wrong(Device(3), t) != 0) == (i == L::MOST_WRONG));
		}
		CHECK(l.MayAsk(Device(3), t)->why == NotNow::Shut && l.MayAsk(Device(3), t)->left_us == MINUTE);
		for (const uint8_t other: {4, 5, 6}) { // at the same moment
			CHECK(!no(l, Device(other), t));
		}
		CHECK(l.Wrong(Device(4), t) == 0 && !no(l, Device(4), t) && no(l, Device(3), t)); // and what one types does not count for another one
		l.Right(Device(5));
		CHECK(no(l, Device(3), t + MINUTE - 1) && !no(l, Device(3), t + MINUTE));
		t += MINUTE;
		for (const uint64_t minutes: {2, 4, 8, 10, 10}) {
			five("each time twice as long, up to ten minutes", minutes);
		}
		t += L::CALM_US - 10 * MINUTE - 1;
		five("less than an hour after the last wrong one it goes on", 10);
		t += L::CALM_US - 10 * MINUTE;
		five("an hour without a wrong one", 1);
		five("again", 2);
		l.Right(Device(1));
		five("another one's right one", 4);
		l.Right(Device(3));
		five("a right one", 1);
	}
	{ // a right one in between; and long pauses
		L        l;
		uint64_t locked = 0;
		for (int i = 0; i < 20; i++) {
			locked += l.Wrong(Device(1), t);
			if (i % 4 == 3) {
				l.Right(Device(1));
			}
		}
		for (int i = 0; i < 20; i++) {
			locked += l.Wrong(Device(1), t += L::SHUT_US);
		}
		CHECK(locked == 0);
	}
	{ // many wrong ones, of ever new devices: slow for all, and locked for nobody
		L          l;
		const auto wrong = [&](uint32_t i) {
			const auto who = Device(static_cast<uint8_t>(i));
			CHECK(!no(l, who, t));
			l.Shown(who, t);
			CHECK(l.Wrong(who, t) == 0);
		};
		for (uint32_t i = 1; i <= L::MANY_WRONG; i++) {
			CHECK(!l.IsSlow(t));
			wrong(i);
		}
		CHECK(l.IsSlow(t) && l.MayAsk(Device(100), t)->why == NotNow::Later && l.MayAsk(Device(100), t)->left_us == L::SLOW_US);
		CHECK(no(l, Device(100), t + L::SLOW_US - 1) && !no(l, Device(100), t + L::SLOW_US));
		t += L::SLOW_US;
		l.Shown(Device(100), t);
		l.Right(Device(100)); // that may be the player's own, and the stranger is still there
		CHECK(l.IsSlow(t) && no(l, Device(101), t));
		t += L::SLOW_US;
		wrong(101);
		t += L::CALM_US - 1;
		CHECK(l.IsSlow(t) && !l.IsSlow(t + 1));
		t += 1;
		for (uint32_t i = 1; i < L::MANY_WRONG; i++) { // it counts from the beginning
			wrong(i);
		}
		CHECK(!l.IsSlow(t) && !no(l, Device(100), t));
		t += L::CALM_US;
		wrong(1);
		CHECK(!l.IsSlow(t));
	}
	{ // Codes that nobody types: each time twice as long, from when the code went. A try, or a long pause, and it is as in the beginning.
		L          l;
		const auto silent = [&](uint64_t seconds) {
			CHECK(!no(l, Device(1), t));
			l.Shown(Device(1), t);
			t += L::CODE_US;
			l.NotTried(Device(1), t);
			CHECK(l.MayAsk(Device(1), t)->why == NotNow::Later && l.MayAsk(Device(1), t)->left_us == seconds * SECOND);
			CHECK(l.MayAsk(Device(2), t)->left_us == L::OTHERS_US && !no(l, Device(2), t + L::OTHERS_US));
			t += seconds * SECOND;
		};
		for (const uint64_t seconds: {10, 60, 120, 240, 480, 600, 600}) {
			silent(seconds);
		}
		l.Shown(Device(1), t);
		l.Wrong(Device(1), t);
		silent(10);
		silent(60);
		t += L::SHUT_US;
		silent(10);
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
		CHECK(no(l, Device(1), t + L::SHUT_US) && !no(l, Device(1), t + SECOND + L::SHUT_US));
		// The same machine by another address, or anybody else: not at once.
		CHECK(no(l, Device(1, 1000, Family::V6), t + L::OTHERS_US) && !no(l, Device(2), t + SECOND + L::OTHERS_US));
		t += 60 * SECOND; // also when the code was there for longer than that
		l.Shown(Device(4), t);
		l.TurnedAway(Device(4), t + 30 * SECOND);
		CHECK(l.MayAsk(Device(5), t + 30 * SECOND)->left_us == L::OTHERS_US);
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
}

// More devices than are remembered. One that is locked, or was turned away, stays so until its time is over, whatever a stranger does with a thousand addresses.
void ManyDevices() {
	using L = PairingLimits;
	uint64_t t = SECOND;
	for (const uint32_t wrong_of_ten: {0u, 5u, 10u}) {
		L                          l;
		std::vector<uint64_t>      until(1000);
		uint32_t                   codes = 0, locks = 0;
		bool                       kept  = true;
		const uint64_t             begin = t;
		const auto device = [](uint32_t i) { return Address {.family = Family::V6, .port = 1, .bytes = {0xfd, static_cast<uint8_t>(i >> 8u), static_cast<uint8_t>(i)}}; };
		for (; t < begin + 6 * 3600 * SECOND; t += SECOND) {
			for (uint32_t n = 0; n < 8; n++) {
				const uint32_t who = randombytes_uniform(4) == 0 ? randombytes_uniform(1000) : randombytes_uniform(6); // some are at it all the time
				if (l.MayAsk(device(who), t)) {
					continue;
				}
				kept = kept && t >= until[who];
				l.Shown(device(who), t);
				codes++;
				if (randombytes_uniform(10) < wrong_of_ten) {
					const uint64_t shut = l.Wrong(device(who), t);
					until[who]          = t + shut;
					locks += shut != 0 ? 1 : 0;
				} else if (randombytes_uniform(3) == 0) {
					l.TurnedAway(device(who), t);
					until[who] = t + L::SHUT_US;
				} else {
					l.NotTried(device(who), t);
				}
				break;
			}
		}
		std::printf("a thousand addresses, %u of 10 codes wrong: %u codes in six hours, %u locks\n", wrong_of_ten, codes, locks);
		CHECK(kept && codes > 200);
	}
}

// A day with one who guesses from so many addresses, asks each second and always before the player does. The player comes at any time, asks when he is told to, has typed
// his code after five seconds, and comes again a quarter of an hour later, but not so late that the day ends while he waits.
struct ADay {
	uint32_t tries = 0, wanted = 0, got = 0;
	uint64_t longest_s = 0; // that the player waited for a code, also if he waits still
	uint64_t held_s = 0, held_first_s = 0; // the stranger's codes were on the screen, in all and in the first ten minutes
};

ADay Guesses(uint32_t addresses, uint32_t holds_s, bool types, bool player, uint32_t patience = UINT32_MAX) {
	constexpr uint64_t DAY = 24 * 3600, NOBODY = UINT64_MAX;
	const auto         stranger = [](uint64_t i) { return Address {.family = Family::V6, .port = 1, .bytes = {0xfd, static_cast<uint8_t>(i >> 8u), static_cast<uint8_t>(i)}}; };
	PairingLimits      l;
	ADay               day;
	uint64_t           holder = NOBODY, until = 0, after = 0; // who has the code on the screen; the stranger makes a pause
	uint64_t           came = 600 + randombytes_uniform(600), asks = came;
	uint32_t           shuts = 0, next = 0;
	for (uint64_t s = 1; s < DAY; s++) {
		const uint64_t t     = s * SECOND;
		const auto     tries = [&](uint64_t who) {
			day.tries++;
			after = l.Wrong(stranger(who), t) != 0 && ++shuts % patience == 0 ? s + 3600 : after;
		};
		if (holder != NOBODY && s >= until) {
			if (holder == addresses) {
				l.Right(Device(1));
				came = asks = s + 900 < DAY - 1200 ? s + 900 : DAY;
			} else if (types) {
				tries(holder);
			} else {
				l.NotTried(stranger(holder), t);
			}
			holder = NOBODY;
		}
		for (uint32_t n = 0; n < std::min(addresses, 64u) && s >= after && holder == NOBODY; n++) {
			const uint32_t who = (next + n) % addresses;
			while (holder == NOBODY && s >= after && !l.MayAsk(stranger(who), t)) {
				l.Shown(stranger(who), t);
				next = who + 1;
				if (holds_s == 0) { // and he goes on in the same second
					tries(who);
				} else {
					holder = who;
					until  = s + holds_s;
				}
			}
		}
		day.held_s += holder != NOBODY && holder != addresses ? 1 : 0;
		day.held_first_s = s <= 600 ? day.held_s : day.held_first_s;
		if (player && s >= asks && holder != addresses) {
			const auto no = l.MayAsk(Device(1), t);
			day.wanted += asks == came ? 1 : 0;
			day.longest_s = std::max(day.longest_s, s - came);
			if (holder != NOBODY) {
				asks = s + 10; // the app, at Busy
			} else if (no) {
				asks = s + std::max<uint64_t>((no->left_us + SECOND - 1) / SECOND, 1);
			} else {
				l.Shown(Device(1), t);
				holder = addresses;
				until  = s + 5;
				day.got++;
			}
		}
	}
	return day;
}

void Days() {
	for (const uint32_t addresses: {1u, 6u, 1000u}) {
		for (const uint32_t patience: {UINT32_MAX, 1u, 2u, 4u}) {
			const auto alone = Guesses(addresses, 0, true, false, patience);
			std::printf("a day of guessing from %u addresses, with a pause after %d locks: %u tries\n", addresses, static_cast<int>(patience), alone.tries);
			CHECK(alone.tries <= 1460 && (patience != UINT32_MAX || alone.tries > (addresses == 1 ? 400u : 700u)));
		}
		for (const auto& [what, holds_s, types]: {std::tuple {"guesses at once", 0u, true}, {"guesses at the last moment", 119u, true}, {"only asks", 120u, false}}) {
			const auto day = Guesses(addresses, holds_s, types, true);
			std::printf("one with %u addresses who %s, and the player: %u tries, on the screen for %llu of the first 600 s and %.0f %% of the day; the player got %u of %u codes, and waited %llu s at most\n",
			            addresses, what, day.tries, static_cast<unsigned long long>(day.held_first_s), 100.0 * static_cast<double>(day.held_s) / (24 * 3600), day.got, day.wanted,
			            static_cast<unsigned long long>(day.longest_s));
			CHECK(day.tries <= 1460);
			if (addresses == 1) { // he is locked, or has to wait, for longer each time, and that lets the player in
				CHECK(day.got == day.wanted && day.longest_s <= 1200);
			}
		}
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
	bool                     closes        = false; // the player closes it while a code comes

	void ShowCode(const char* c, const char* d, uint32_t seconds) override {
		CHECK(seconds == 120);
		code   = c;
		device = d;
		shown++;
		more_than_one = more_than_one || ++at_once > 1;
		if (pairing != nullptr) { // no lock is held
			(void)pairing->Devices();
			if (closes) {
				pairing->Allow(false);
			}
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
	void Unpaired(const KnownDevice&) override {}
	void Shut() override { shut++; }
	void WrongCodes(uint32_t in_a_row) override {
		wrong      = in_a_row;
		wrong_told = wrong_told && (in_a_row == 0 || at_once == 1); // before the device hears it, whose code is still there
	}
	uint32_t shut = 0, wrong = 0;
	bool     wrong_told = true;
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
	// Before the share: it does not count as a try, and so the same device waits for ten seconds from then on.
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
		CHECK(caller.Ask(host) && caller.last.kind == PairingKind::NotNow && caller.last.why == static_cast<uint8_t>(NotNow::Later) && caller.last.seconds == 10);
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

	// Who only asks waits for ten seconds from then on, as anybody else, or he would have the next one at once and nobody else ever one.
	CHECK(two.Ask(host, &second) && two.last.kind == PairingKind::NotNow && two.last.why == static_cast<uint8_t>(NotNow::Later) && two.last.seconds == 10);
	CHECK(one.Ask(host, &fourth) && one.last.kind == PairingKind::NotNow && one.last.seconds == 10);
	host.now += 10 * SECOND;
	CHECK(one.AskAndSee(host, &fourth));
	one.connection.Close();
	CHECK(Until(SECOND, [&] { host.Turn(); return host.screen.at_once == 0; }) && host.screen.gone.back() == CodeGone::Left);
	host.now += 9 * SECOND;
	CHECK(one.Ask(host, &fourth) && one.last.kind == PairingKind::NotNow && one.last.seconds == 1);
	CHECK(two.Ask(host, &second) && two.last.seconds == 1 && one.Ask(host, &third) && one.last.seconds == 1);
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
	// The same in the moment in which a code comes: it is gone with the call that brought it, also when new ones are let in again before the next step.
	const uint32_t before = host.screen.shown;
	host.screen.closes    = true;
	CHECK(one.AskAndSee(host) && host.screen.shown == before + 1 && host.screen.at_once == 0 && host.screen.gone.back() == CodeGone::Closed);
	host.screen.closes = false;
	host.pairing.Allow(true);
	CHECK(one.Hear(host) && one.last.kind == PairingKind::Over && one.last.why == static_cast<uint8_t>(PairingOver::Closed) && host.screen.at_once == 0);
	host.now += 700 * SECOND;

	// Five wrong ones: it is locked, also while another one's code is there, and that one is not.
	const Address guesser = Device(20);
	for (int i = 0; i < 5; i++) {
		CHECK(one.AskAndSee(host, &guesser) && one.Try(host, WrongOne(host.screen.code)) && one.last.kind == PairingKind::Wrong && one.last.seconds == (i == 4 ? 60 : 0));
	}
	const auto locked_for = [&](uint16_t seconds) {
		return one.Ask(host, &guesser) && one.last.kind == PairingKind::NotNow && one.last.why == static_cast<uint8_t>(NotNow::Shut) && one.last.seconds == seconds;
	};
	CHECK(locked_for(60) && two.AskAndSee(host, &second) && locked_for(60));
	CHECK(two.Try(host, WrongOne(host.screen.code)) && two.last.kind == PairingKind::Wrong && two.last.seconds == 0 && two.AskAndSee(host, &second));
	CHECK(two.Try(host, host.screen.code) && two.last.kind == PairingKind::Proof);
	host.pairing.Allow(false); // no way out of it
	host.Turn();
	host.pairing.Allow(true);
	host.Turn();
	host.now += 60 * SECOND - 1;
	CHECK(locked_for(1));
	host.now += 1;
	CHECK(one.AskAndSee(host, &guesser));
	host.pairing.TurnAway();
	CHECK(one.Hear(host) && one.last.kind == PairingKind::Over);
	host.now += 10 * SECOND;

	// Twenty in all, of five more devices: the next code is a minute after the last one, whoever asks.
	for (uint8_t i = 0; i < 13; i++) { // (with the one at the beginning, five, and one)
		const Address who = Device(static_cast<uint8_t>(30 + i % 5));
		CHECK(one.AskAndSee(host, &who) && one.Try(host, WrongOne(host.screen.code)) && one.last.kind == PairingKind::Wrong && one.last.seconds == 0);
	}
	const auto later = [&](Caller& c, const Address& who, uint16_t seconds) {
		return c.Ask(host, &who) && c.last.kind == PairingKind::NotNow && c.last.why == static_cast<uint8_t>(NotNow::Later) && c.last.seconds == seconds;
	};
	CHECK(later(two, second, 60) && later(one, third, 60));
	host.now += 60 * SECOND;
	CHECK(two.AskAndSee(host, &second));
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
		CHECK(answered == paired && host.screen.gone.back() == (paired ? CodeGone::Paired : what == NoFile ? CodeGone::NotSaved : CodeGone::Left) && host.pairing.Devices().size() == before + (paired ? 1 : 0));
		CHECK(host.pairing.Admitted().devices->All().size() == host.pairing.Devices().size()); // the door knows it at once
		CHECK(!paired || (back.key == host.pairing.Shown().bytes && std::strcmp(back.name.data(), "System") == 0 && host.screen.paired == std::vector<std::string> {"Caller"}));
	}
}

// A hundred wrong codes, whoever types them and however slowly: then nobody gets one any more, until the player allows it again. A right one in between, and it begins anew.
void TooManyWrong() {
	Host       host;
	Caller     caller;
	uint8_t    who = 0;
	const auto tries = [&](bool right) {
		const Address as = Device(++who);
		host.now += 700 * SECOND; // nobody is locked any more, and it is not slow
		return caller.AskAndSee(host, &as) && caller.Try(host, right ? host.screen.code : WrongOne(host.screen.code)) && caller.last.kind == (right ? PairingKind::Proof : PairingKind::Wrong);
	};
	const auto wrong = [&](uint32_t count) {
		uint32_t were = 0;
		for (uint32_t i = 0; i < count; i++) {
			were += tries(false) ? 1 : 0;
		}
		return were == count;
	};
	const auto asks = [&] {
		const Address as = Device(++who);
		host.now += 700 * SECOND;
		return caller.AskAndSee(host, &as);
	};
	constexpr uint32_t MOST = PairingLimits::TOO_MANY_WRONG;
	CHECK(MOST == 100 && wrong(MOST - 1) && tries(true) && wrong(MOST - 1) && !host.pairing.IsShut() && host.screen.shut == 0);
	CHECK(wrong(1) && host.pairing.IsShut() && host.screen.shut == 1 && host.screen.gone.back() == CodeGone::Wrong);
	CHECK(!asks() && caller.closed);
	host.pairing.Allow(true); // which is not the player's word
	host.pairing.Step(host.now);
	CHECK(!asks() && caller.closed);
	host.pairing.AllowAgain();
	host.pairing.Step(host.now);
	CHECK(!host.pairing.IsShut() && wrong(MOST - 1) && !host.pairing.IsShut() && wrong(1) && host.pairing.IsShut() && host.screen.shut == 2);

	// It goes on from one start of the program to the next, by the number that this one was told.
	const auto starts_anew = [&](uint32_t from) {
		host.pairing.GoOnFrom(from);
		host.pairing.Step(host.now);
	};
	CHECK(host.screen.wrong == MOST);
	starts_anew(MOST);
	CHECK(host.pairing.IsShut() && !asks() && host.screen.shut == 2);
	starts_anew(4000000000u);
	CHECK(host.pairing.IsShut());
	starts_anew(MOST - 2);
	CHECK(!host.pairing.IsShut() && wrong(1) && host.screen.wrong == MOST - 1 && !host.pairing.IsShut());
	starts_anew(host.screen.wrong);
	CHECK(wrong(1) && host.pairing.IsShut() && host.screen.shut == 3 && host.screen.wrong == MOST);
	host.pairing.AllowAgain();
	host.pairing.Step(host.now);
	CHECK(wrong(2) && host.screen.wrong == 2 && tries(true) && Until(3 * SECOND, [&] { host.Turn(); return host.screen.wrong == 0; }) && host.screen.wrong_told);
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
	void Unpaired(const KnownDevice& device) override {
		const std::lock_guard lock(m_mutex);
		m_unpaired = device.name.data();
	}

	std::string Code() {
		const std::lock_guard lock(m_mutex);
		return m_code;
	}
	std::string Unpaired() {
		const std::lock_guard lock(m_mutex);
		return m_unpaired;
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
	std::string             m_code, m_device, m_unpaired;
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
	// With another key and nobody on its list, where it was.
	void SetUpAnew() {
		const uint16_t port = At().port;
		session.End();
		CHECK(pairing.Begin({folder.path / "new-key", folder.path / "new-devices"}, "Set up anew", screen, error));
		Begin(port);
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
	CHECK(devices[0].seen_s == devices[0].paired_s && !devices[0].connected);

	// From then on by the keys. Another device with the right host's key does not get in.
	AppSession session("My device"), stranger("Stranger");
	DeviceKey  another;
	CHECK(another.Make(error));
	session.Connect(machine.At(), {own, s.host}, {});
	CHECK(Connected(session));
	CHECK(Until(SECOND, [&] { return machine.pairing.Devices()[0].connected; }));
	CHECK(Until(SECOND, [&] { return machine.session.Status().connection != 0; }) && machine.session.Status().device == own.Shown());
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
	CHECK(machine.pairing.Devices()[0].connected && !machine.pairing.Devices()[1].connected);
	stranger.Connect(machine.At(), {another, s.host}, {});
	CHECK(Until(5 * SECOND, [&] { return stranger.Status().problem == Problem::Busy; })); // it would get in, but for the first one

	// Taken off the list: it is cut off at once, and not let in again. The other one is.
	CHECK(machine.pairing.Remove(own.Shown(), error) && !machine.pairing.Remove(own.Shown(), error) && !error.Any());
	CHECK(Until(SECOND, [&] { return session.Status().link == LinkStep::None; }) && session.Status().problem == Problem::Unpaired &&
	      session.Status().note[0] == '\0');
	session.Connect(machine.At(), {own, s.host}, {});
	CHECK(Until(5 * SECOND, [&] { return session.Status().problem == Problem::OtherKey; }));
	stranger.Connect(machine.At(), {another, s.host}, {});
	CHECK(Connected(stranger));
	// When it was there last is kept, also in the file: from when it goes.
	const auto last = [&] { return machine.pairing.Devices()[0]; };
	const auto then = last().paired_s;
	CHECK(Until(SECOND, [&] { return last().connected; }) && Until(3 * SECOND, [&] { return WallSeconds() > then + 1; }));
	stranger.Disconnect();
	CHECK(Until(2 * SECOND, [&] { return !last().connected; }) && last().seen_s > then + 1 && last().paired_s == then);
	CHECK(!machine.session.Status().device);
	const auto stored = [&](const std::filesystem::path& file) {
		KnownDevices all;
		return all.Load(file, error) == FileIs::Read && all.All().size() == 1 && all.All()[0].seen_s == last().seen_s;
	};
	Sleeper().Until(NowUs() + SECOND / 2); // (one who reads it all the time keeps it from being written on Windows)
	CHECK(stored(machine.folder.path / "devices"));
	// A file that cannot be written now is written later.
	const auto list = machine.folder.path / "devices", aside = machine.folder.path / "aside";
	std::filesystem::rename(list, aside);
	std::filesystem::create_directory(list);
	std::filesystem::create_directory(list / "full");
	machine.pairing.Came(another.Shown());
	Sleeper().Until(NowUs() + SECOND / 2);
	std::filesystem::remove_all(list);
	machine.pairing.Went(another.Shown());
	CHECK(!last().connected && Until(8 * SECOND, [&] { return Sleeper().Until(NowUs() + SECOND / 4), stored(list); }));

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

// When the emulator is told that a device has come or gone, the list says it already.
void ToldOfTheList() {
	struct Emulator {
		Folder                folder;
		Screen                screen;
		HostPairing           pairing;
		HostSession           session;
		std::atomic<uint32_t> right {0}, wrong {0};

		static void Told(void* self, HostNews what) {
			auto& e = *static_cast<Emulator*>(self);
			if (what == HostNews::App) {
				const auto status = e.session.Status();
				(status.device.has_value() == (status.connection != 0) && e.pairing.Devices()[0].connected == (status.connection != 0) ? e.right : e.wrong)++;
			}
		}
	} emulator;
	Error     error;
	DeviceKey own;
	CHECK(own.Make(error));
	{
		KnownDevices known;
		CHECK(known.Add(own.Shown(), std::string_view("App"), 1, error) && known.Store(emulator.folder.path / "devices", error));
	}
	CHECK(emulator.pairing.Begin({emulator.folder.path / "key", emulator.folder.path / "devices"}, "System", emulator.screen, error));
	HostSettings settings {.pairing = &emulator.pairing, .tell = Emulator::Told, .tell_context = &emulator};
	settings.doors[0] = Address::Loopback(Family::V4, 0);
	CHECK(emulator.session.Begin(settings, {.width = 1280, .height = 720}, error));
	AppSession app("App");
	for (uint32_t i = 1; i <= 3; i++) {
		app.Connect(emulator.session.Door(0), {own, emulator.pairing.Shown()}, {});
		CHECK(Connected(app) && Until(SECOND, [&] { return emulator.right == 2 * i - 1; }));
		app.Disconnect();
		CHECK(Until(2 * SECOND, [&] { return emulator.right == 2 * i; }) && emulator.wrong == 0);
	}
}

// A device that is unpaired stays so, also when the file cannot be written in that moment.
void UnpairedLater() {
	Machine   machine;
	Error     error;
	DeviceKey one, two;
	const auto list = machine.folder.path / "devices";
	CHECK(one.Make(error) && two.Make(error));
	for (const auto* key: {&one, &two}) {
		AppPairing app("App");
		const auto codes = machine.screen.Shown();
		app.Ask(machine.At(), *key);
		CHECK(Until(3 * SECOND, [&] { return machine.screen.Shown() == codes + 1 && app.Status().code_shown; }));
		app.Send(machine.screen.Code());
		CHECK(Until(3 * SECOND, [&] { return app.Status().paired; }));
	}
	const auto stored = [&] {
		KnownDevices all;
		Error        ignored;
		return all.Load(list, ignored) == FileIs::Read ? static_cast<int>(all.All().size()) : -1;
	};
	CHECK(stored() == 2);
	std::filesystem::rename(list, machine.folder.path / "aside");
	std::filesystem::create_directory(list);
	std::filesystem::create_directory(list / "full");
	CHECK(machine.pairing.IsRemovalSaved());
	CHECK(!machine.pairing.Remove(one.Shown(), error) && error.Any() && !machine.pairing.IsKnown(one.Shown()));
	CHECK(!machine.pairing.IsRemovalSaved());
	Sleeper().Until(NowUs() + SECOND / 2);
	CHECK(!machine.pairing.IsRemovalSaved()); // (Step has tried it meanwhile)
	std::filesystem::remove_all(list);
	std::filesystem::rename(machine.folder.path / "aside", list); // as it was, with both
	CHECK(Until(8 * SECOND, [&] { return Sleeper().Until(NowUs() + SECOND / 4), stored() == 1; }));
	CHECK(Until(SECOND, [&] { return machine.pairing.IsRemovalSaved(); }));
	CHECK(machine.pairing.Remove(two.Shown(), error) && machine.pairing.IsRemovalSaved() && stored() == 0);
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
	CHECK(Until(3 * SECOND, [&] { return two.Status().step == PairingStep::Wait; }) && two.Status().wait_s == 10 && one.Status().problem == Problem::None);
	// It goes away while the code is on the screen, which then goes too; and it has to wait.
	one.Stop();
	CHECK(Until(SECOND, [&] { return machine.screen.Code().empty(); }) && machine.screen.Gone() == CodeGone::Left);
	one.Ask(machine.At(), own);
	CHECK(Until(3 * SECOND, [&] { return one.Status().step == PairingStep::Wait; }) && one.Status().wait_s > 5 && one.Status().wait_s <= 10);
	one.Send(std::string_view("123456"));
	CHECK(one.Status().step == PairingStep::Wait && one.Status().problem == Problem::None);
	one.Stop();
	CHECK(one.Status().step == PairingStep::None);
	two.Stop();
	{ // The first is paired, and the other one has its code by itself.
		Machine other;
		one.Ask(other.At(), own);
		CHECK(Until(3 * SECOND, [&] { return one.Status().code_shown; }));
		two.Ask(other.At(), own);
		CHECK(Until(3 * SECOND, [&] { return two.Status().step == PairingStep::Wait; }));
		one.Send(other.screen.Code());
		CHECK(Until(3 * SECOND, [&] { return one.Status().paired; }) && two.Status().step == PairingStep::Wait);
		CHECK(Until(12 * SECOND, [&] { return two.Status().code_shown; }) && two.Status().step == PairingStep::None && two.Status().wait_s == 0 && other.screen.Shown() == 2);
		two.Stop();
	}
	// Turned away, and the host ends meanwhile: another machine each time, for that one now makes everybody wait.
	{
		Machine other;
		one.Ask(other.At(), own);
		CHECK(Until(3 * SECOND, [&] { return one.Status().code_shown; }));
		other.pairing.TurnAway();
		CHECK(ends(one) && one.Status().problem == Problem::NotStarted && std::strcmp(one.Status().note, "Turned away") == 0);
		CHECK(Until(SECOND, [&] { return other.screen.Gone() == CodeGone::TurnedAway; })); // the app hears it first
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
		CHECK(one.Status().step == PairingStep::TooManyTries && one.Status().wait_s == 60);
		one.Ask(other.At(), own);
		CHECK(ends(one) && one.Status().step == PairingStep::TooManyTries && one.Status().wrong_codes == 0 && one.Status().wait_s > 50 && other.screen.Shown() == 5);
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
// type it again and again, with a guess of his own each time: after five it is over, or after six if he says that this device was locked.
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
	const auto code = [&](uint32_t i, uint16_t shut_s) {
		CHECK(listening.Accept(NowUs() + 2 * SECOND, to_app, from, error) && hear(ask) && say(said) && Until(SECOND, [&] { return app.Status().code_shown; }));
		app.Send(std::string_view("123456"));
		CHECK(hear(share) && ReadPairing(Side::App, share, theirs) && exchange.Begin(Side::Host, CodeOf("123457"), ask, shown, own_share.share) && exchange.Meet(theirs.share));
		CHECK(say(own_share) && hear(proof) && say(i == 1 ? PairingMessage {.kind = PairingKind::Proof, .proof = exchange.Proof()} : PairingMessage {.kind = PairingKind::Wrong, .seconds = shut_s}));
		CHECK(Until(2 * SECOND, [&] { return app.Status().wrong_codes == i; }) && !app.Status().paired);
	};
	const auto is_over = [&](uint32_t codes) {
		CHECK(Until(SECOND, [&] { return app.Status().problem == Problem::NotStarted; }) && std::strcmp(app.Status().note, "Wrong code") == 0);
		CHECK(!listening.Accept(NowUs() + 3 * SECOND / 2, to_app, from, error));
		error.Clear();
		app.Send(std::string_view("123456"));
		CHECK(app.Status().problem == Problem::NotStarted && app.Status().wrong_codes == codes);
	};
	for (uint32_t i = 1; i <= 5; i++) {
		code(i, 0);
		CHECK(i == 5 || (app.Status().step == PairingStep::WrongCode && app.Status().wait_s == 0));
	}
	is_over(5);
	app.Ask(listening.Local(), own); // the player wants it again, and it counts from the beginning
	for (uint32_t i = 2; i <= 6; i++) {
		code(i - 1, i == 6 ? 1 : 0);
	}
	CHECK(app.Status().step == PairingStep::TooManyTries && app.Status().wait_s == 1); // and when that is over it asks by itself, once
	code(6, 1);
	is_over(6);
	app.Ask(listening.Local(), own);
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

// ---- When it was

uint64_t LocalTime(int day, int hour, int minute) { // of a year in which the clocks change here, if they do
	std::tm t {};
	t.tm_year  = 125;
	t.tm_mday  = day; // mktime makes a month of it
	t.tm_hour  = hour;
	t.tm_min   = minute;
	t.tm_isdst = -1;
	return static_cast<uint64_t>(std::mktime(&t));
}

void Calendar() {
	bool ok = true;
	for (int day = 1; day <= 365; day++) {
		const uint64_t noon = LocalTime(day, 12, 0);
		ok = ok && DaysBetween(noon, noon) == 0 && DaysBetween(LocalTime(day, 0, 1), LocalTime(day, 23, 59)) == 0 && DaysBetween(LocalTime(day, 23, 59), LocalTime(day + 1, 0, 1)) == 1 &&
		     DaysBetween(LocalTime(1, 12, 0), noon) == day - 1;
	}
	CHECK(ok);
	CHECK(DaysBetween(LocalTime(5, 23, 0), LocalTime(5, 1, 0)) == 0); // set back a little
	CHECK(DaysBetween(LocalTime(6, 1, 0), LocalTime(5, 23, 0)) == -1 && DaysBetween(0, LocalTime(5, 1, 0)) == -1 && DaysBetween(UINT64_MAX, LocalTime(5, 1, 0)) == -1);
	CHECK(WallSeconds() > 1735689600);
	// A clock that was wrong then, or is now: 1970, and the year of a firmware.
	for (const uint64_t wrong: {uint64_t {5}, uint64_t {86400 * 3}, uint64_t {1577836800}, uint64_t {1733011199}}) {
		CHECK(DaysBetween(wrong, LocalTime(5, 1, 0)) == -1 && DaysBetween(wrong, wrong) == -1);
	}
}

// ---- The app's list of hosts

const SystemInfo* Find(const AppState& state, const std::string& id) {
	const auto at = std::ranges::find(state.systems, id, &SystemInfo::id);
	return at != state.systems.end() ? &*at : nullptr;
}

void TheList() {
	Machine            machine("Living room"), wrong("Bedroom");
	Folder         folder;
	AppState       state;
	Error          error;
	Address        at;
	Introduction   by;
	SystemList::Trouble trouble;
	const auto follow = [&](SystemList& list) -> const AppState& {
		if (auto t = list.Follow(state); t.problem != Problem::None) {
			trouble = t;
		}
		return state;
	};
	std::string id;
	{
		SystemList list("App");
		CHECK(list.Begin(folder.path, nullptr, error) && follow(list).systems.empty() && !state.searching);
		id = list.FindAt(machine.At());
		CHECK(list.FindAt(machine.At()) == id && follow(list).systems.size() == 1 && !state.systems[0].paired && state.systems[0].here && !list.WayTo(id, at, by));

		// The code of another machine, on another screen.
		const std::string other = list.FindAt(wrong.At());
		DeviceKey         key;
		AppPairing        somebody("Somebody");
		CHECK(key.Make(error));
		somebody.Ask(wrong.At(), key);
		list.AskForCode(id);
		CHECK(Until(3 * SECOND, [&] { return !machine.screen.Code().empty() && !wrong.screen.Code().empty(); }));
		uint32_t shown = 0; // before the code that is to be there now
		if (wrong.screen.Code() != machine.screen.Code()) {
			shown = 1;
			list.SendCode(wrong.screen.Code());
			CHECK(Until(3 * SECOND, [&] { return follow(list).pairing == PairingStep::WrongCode; }) && state.wrong_codes == 1 && !Find(state, id)->paired);
		}
		CHECK(!wrong.screen.Code().empty() && wrong.screen.Shown() == 1); // that one has not noticed anything
		CHECK(Until(3 * SECOND, [&] { return machine.screen.Shown() == shown + 1 && !machine.screen.Code().empty(); }));
		list.SendCode(machine.screen.Code());
		CHECK(Until(3 * SECOND, [&] { return Find(follow(list), id) != nullptr && Find(state, id)->paired; }) && state.pairing == PairingStep::None);
		CHECK(Find(state, id)->address == AddressText(machine.At()).data() && Find(state, other)->address == AddressText(wrong.At()).data()); // for two of one name
		CHECK(Find(state, id)->name == "Living room" && state.systems.size() == 2 && list.FindAt(machine.At()) == id && trouble.problem == Problem::None);
		CHECK(list.WayTo(id, at, by) && at == machine.At() && by.host == machine.pairing.Shown() && !list.WayTo(other, at, by));

		// A system that nobody can reach: said once.
		list.AskForCode(list.FindAt(Address::Loopback(Family::V4, 1)));
		CHECK(Until(3 * SECOND, [&] { return follow(list), trouble.problem != Problem::None; }) && trouble.problem == Problem::NotFound);
		trouble = {};
		follow(list);
		CHECK(trouble.problem == Problem::None && state.pairing == PairingStep::None);

		// It goes away while a code is looked at: that must not look as if the code had been right.
		TcpSocket listening, to_app;
		Address   from;
		CHECK(listening.Listen(Address::Loopback(Family::V4, 0), error));
		list.AskForCode(list.FindAt(listening.Local()));
		CHECK(listening.Accept(NowUs() + SECOND, to_app, from, error));
		std::array<uint8_t, MOST_PAIRING_BYTES> out;
		CHECK(to_app.Send(std::span<const uint8_t>(out).first(WritePairing(Side::Host, {.kind = PairingKind::Shown, .seconds = 120}, out)), NowUs() + SECOND, error));
		list.SendCode("123456");
		CHECK(follow(list).pairing == PairingStep::Checking);
		uint8_t one = 0;
		while (to_app.Receive(std::span(&one, 1), NowUs() + SECOND, error) != 0) { // its share came, and nothing more
		}
		to_app.Close();
		CHECK(Until(3 * SECOND, [&] { return follow(list), trouble.problem == Problem::NotFound; }) && state.pairing == PairingStep::Checking);
		CHECK(follow(list).pairing == PairingStep::Checking);
		list.StopPairing();
		CHECK(follow(list).pairing == PairingStep::None);
		trouble = {};
	}
	{ // The next start. The connection stands by the keys; then the address changes.
		SystemList list("App");
		CHECK(list.Begin(folder.path, nullptr, error) && follow(list).systems.size() == 1 && state.systems[0].paired && state.systems[0].name == "Living room" && state.systems[0].here);
		id = state.systems[0].id;
		CHECK(id == MarkOf(machine.pairing.Shown()).data() && list.WayTo(id, at, by) && at == machine.At());
		AppSession session("App");
		session.Connect(at, by, {});
		CHECK(Connected(session));
		session.Disconnect();
		machine.session.End();
		machine.Begin();
		CHECK(list.WayTo(id, at, by) && !(at == machine.At()));
		list.Worked(id, machine.At());
		CHECK(list.WayTo(id, at, by) && at == machine.At());
		// It was there last some days ago; then it is connected, and that is kept.
		KnownSystems known;
		const auto   key = machine.pairing.Shown();
		CHECK(known.Load(folder.path, error) && follow(list).systems[0].last_seen_days == 0);
		known.Seen(key, LocalTime(1, 12, 0));
		CHECK(list.Begin(folder.path, nullptr, error) && follow(list).systems[0].last_seen_days == DaysBetween(LocalTime(1, 12, 0), WallSeconds()) && state.systems[0].last_seen_days > 300);
		state.system = id;
		state.link   = LinkStep::Connected;
		CHECK(follow(list).systems[0].last_seen_days == 0 && known.Load(folder.path, error) && DaysBetween(known.Find(key)->seen_s, WallSeconds()) == 0);
		state.system.clear();
		state.link = LinkStep::None;

		// It does not let this device in any more. That is kept, and the old pairing with it, until the two are connected again.
		CHECK(!follow(list).systems[0].unpaired_there && list.Refused("nobody", at, Problem::OtherKey) == Problem::OtherKey);
		CHECK(list.Refused(id, at, Problem::OtherKey) == Problem::Unpaired && follow(list).systems[0].unpaired_there && state.systems[0].paired && list.WayTo(id, at, by));
		CHECK(list.Begin(folder.path, nullptr, error) && follow(list).systems[0].unpaired_there);
		list.Worked(id, at);
		CHECK(!follow(list).systems[0].unpaired_there && list.Refused(id, at, Problem::Unpaired) == Problem::Unpaired && follow(list).systems[0].unpaired_there);

		// Paired again, under the same id. Until the code was right all is as before.
		const auto pair_again = [&] {
			const auto codes = machine.screen.Shown();
			list.AskForCode(id);
			CHECK(Until(3 * SECOND, [&] { return machine.screen.Shown() == codes + 1 && !machine.screen.Code().empty(); }) && follow(list).systems.size() == 1 && state.systems[0].paired);
			list.SendCode(WrongOne(machine.screen.Code()));
			CHECK(Until(3 * SECOND, [&] { return follow(list).pairing == PairingStep::WrongCode; }) && state.systems[0].unpaired_there && list.WayTo(id, at, by));
			CHECK(Until(3 * SECOND, [&] { return machine.screen.Shown() == codes + 2 && !machine.screen.Code().empty(); }));
			list.SendCode(machine.screen.Code());
			CHECK(Until(3 * SECOND, [&] { return !follow(list).systems[0].unpaired_there; }) && state.pairing == PairingStep::None);
			CHECK(state.systems.size() == 1 && state.systems[0].id == id && state.systems[0].paired && machine.pairing.Devices().size() == 1);
		};
		pair_again(); // the same key
		// The system was set up anew: another key takes the place of the old one.
		const auto old = machine.pairing.Shown();
		machine.SetUpAnew();
		list.Worked(id, machine.At());
		list.Refused(id, machine.At(), Problem::OtherKey);
		pair_again();
		CHECK(list.WayTo(id, at, by) && by.host == machine.pairing.Shown() && !(by.host == old) && known.Load(folder.path, error) && known.All().size() == 1);
	}
	id = MarkOf(machine.pairing.Shown()).data(); // of the new key, after the next start
	{
		SystemList list("App");
		CHECK(list.Begin(folder.path, nullptr, error) && list.WayTo(id, at, by) && at == machine.At());
		// Unpaired here while it is connected, also by another device: the host is told, its list is empty then, and the connection is cut off.
		AppSession session("App");
		session.Connect(at, by, {});
		CHECK(Connected(session) && machine.pairing.Devices().size() == 1 && machine.screen.Unpaired().empty());
		list.Unpair(id);
		CHECK(follow(list).systems.empty() && !list.WayTo(id, at, by));
		CHECK(Until(2 * SECOND, [&] { return machine.screen.Unpaired() == "App"; }) && machine.pairing.Devices().empty());
		CHECK(Until(2 * SECOND, [&] { return session.Status().problem == Problem::Unpaired; }));

		// And paired again at once: what is said of the old pairing does not end the new one.
		const std::string again = list.FindAt(machine.At());
		const auto        pair  = [&] {
			const auto codes = machine.screen.Shown();
			list.AskForCode(again);
			CHECK(Until(3 * SECOND, [&] { return machine.screen.Shown() == codes + 1 && !machine.screen.Code().empty(); }));
			list.SendCode(machine.screen.Code());
			CHECK(Until(3 * SECOND, [&] { return follow(list).systems.size() == 1 && state.systems[0].paired; }) && machine.pairing.Devices().size() == 1);
		};
		pair();
		list.Unpair(again);
		CHECK(list.FindAt(machine.At()) == again && follow(list).systems.size() == 1);
		pair();
		CHECK(list.WayTo(again, at, by));
		session.Connect(at, by, {});
		CHECK(Connected(session));

		// The host ends first and is not there: nothing to wait for here, and it has to be removed there.
		const uint16_t port = machine.At().port;
		machine.session.End();
		const uint64_t before = NowUs();
		list.Unpair(again);
		CHECK(NowUs() - before < SECOND / 2);
		list.End();
		machine.Begin(port);
		CHECK(machine.pairing.Devices().size() == 1);
		// When it says so as the last word of a connection it counts as well, but only from the device itself.
		TcpSocket connection;
		Line      line;
		CHECK(connection.Connect(at, NowUs() + SECOND, error) && line.Begin(std::move(connection), by, NowUs() + SECOND, error));
		std::array<uint8_t, MAX_CONTROL> out;
		AppCan                           can;
		can.width    = 1280;
		can.height   = 720;
		can.rate     = 60000;
		can.pieces   = 100;
		can.pyrowave = true;
		can.sdr      = true;
		CHECK(line.Say(std::span<const uint8_t>(out).first(WriteAppGreeting(can, out))));
		line.Finish(Closing(CloseReason::Unpaired));
		CHECK(Until(3 * SECOND, [&] { return machine.pairing.Devices().empty(); }));
	}
	SystemList list("App");
	CHECK(list.Begin(folder.path, nullptr, error) && follow(list).systems.empty());
	for (int i = 0; i < 40; i++) {
		list.FindAt(Device(static_cast<uint8_t>(i)));
	}
	CHECK(follow(list).systems.size() == 16);
	// A file of places that is damaged costs only the places.
	CHECK(WriteOwnFile(folder.path / "places", Random(5000), true, error) && list.Begin(folder.path, nullptr, error));
	CHECK(WriteOwnFile(folder.path / "key", Random(50), true, error) && !list.Begin(folder.path, nullptr, error));
}

// ---- Finding: the packets

const HostSaid SAID = [] {
	HostSaid s {.port = 47800};
	std::strcpy(s.mark.data(), "0123456789abcdef");
	std::strcpy(s.name.data(), "Living room \xf0\x9f\x8e\xae");
	return s;
}();

Bytes Question(uint16_t id = 7) {
	Bytes q(MOST_DNS_BYTES);
	q.resize(WriteQuestion(id, q));
	return q;
}

Bytes Answer(DnsTo to, std::span<const uint8_t> question, const HostSaid& said, size_t places = 2) {
	std::array<DnsPlace, 12> all;
	for (size_t i = 0; i < all.size(); i++) {
		all[i] = {{192, 0, 2, static_cast<uint8_t>(i)}, i % 2 == 1};
	}
	Bytes a(MOST_DNS_BYTES);
	a.resize(WriteAnswer(to, ReadQuestion(question, said.mark), said, std::span(all).first(places), a));
	return a;
}

// A question by hand: names with points, "@N" is a reference to that place in the packet.
Bytes Ask(std::initializer_list<std::pair<const char*, uint16_t>> questions, uint16_t flags = 0, uint16_t in = 1) {
	Bytes q = {0, 9, static_cast<uint8_t>(flags >> 8), static_cast<uint8_t>(flags), 0, static_cast<uint8_t>(questions.size()), 0, 0, 0, 0, 0, 0};
	for (const auto& [name, type]: questions) {
		std::string_view left = name;
		bool             ref  = false;
		while (!left.empty() && !ref) {
			const auto part = left.substr(0, left.find('.'));
			left.remove_prefix(std::min(part.size() + 1, left.size()));
			if (part[0] == '@') {
				q.push_back(0xc0);
				q.push_back(static_cast<uint8_t>(std::stoi(std::string(part.substr(1)))));
				ref = true;
			} else {
				q.push_back(static_cast<uint8_t>(part.size()));
				q.insert(q.end(), part.begin(), part.end());
			}
		}
		if (!ref) {
			q.push_back(0);
		}
		for (const uint16_t v: {type, in}) {
			q.push_back(static_cast<uint8_t>(v >> 8));
			q.push_back(static_cast<uint8_t>(v));
		}
	}
	return q;
}

void Packets() {
	using D                        = DnsAsked;
	constexpr const char* SERVICE  = "_kytylink._tcp.local";
	constexpr const char* INSTANCE = "kytylink-0123456789abcdef._kytylink._tcp.local";
	constexpr const char* MACHINE  = "kytylink-0123456789abcdef.local";
	const auto            wants    = [](const Bytes& q) { return int {ReadQuestion(q, SAID.mark).records}; };
	CHECK(wants(Question()) == D::Pointer && ReadQuestion(Question(77), SAID.mark).id == 77 && Question() == [] {
		auto q = Ask({{"_kytylink._tcp.local", 12}});
		q[1]   = 7;
		return q;
	}());
	CHECK(wants(Ask({{SERVICE, 12}}, 0, 0x8001)) == D::Pointer && wants(Ask({{SERVICE, 255}}, 0, 255)) == D::Pointer && wants(Ask({{"_KytyLink._TCP.LOCAL", 12}})) == D::Pointer);
	CHECK(wants(Ask({{INSTANCE, 33}})) == D::Service && wants(Ask({{INSTANCE, 16}})) == D::Text && wants(Ask({{INSTANCE, 255}})) == (D::Service | D::Text));
	CHECK(wants(Ask({{MACHINE, 1}})) == D::Place4 && wants(Ask({{MACHINE, 28}})) == D::Place6 && wants(Ask({{"_services._dns-sd._udp.local", 12}})) == D::Kinds);
	CHECK(wants(Ask({{"_http._tcp.local", 12}, {SERVICE, 12}, {MACHINE, 1}})) == (D::Pointer | D::Place4));
	CHECK(wants(Ask({{SERVICE, 12}, {"kytylink-0123456789abcdef.@12", 33}})) == (D::Pointer | D::Service));
	// Not ours.
	CHECK(wants(Ask({{SERVICE, 1}})) == 0 && wants(Ask({{SERVICE, 12}}, 0, 3)) == 0 && wants(Ask({{SERVICE, 12}}, 0x8000)) == 0 && wants(Ask({{SERVICE, 12}}, 0x2800)) == 0);
	CHECK(wants(Ask({{"kytylink-0123456789abcdee.local", 1}})) == 0 && wants(Ask({{"_kytylink._tcp.locals", 12}})) == 0 && wants(Ask({{"_kytylink._tcp", 12}})) == 0 && wants({}) == 0);

	// To one, to all.
	HostSaid    back;
	const Bytes one = Answer(DnsTo::One, Question(7), SAID);
	CHECK(one.size() > 100 && one.size() <= 512 && ReadAnswer(one, 7, back) && back.mark == SAID.mark && back.name == SAID.name && back.port == 47800 && back.version == 1);
	CHECK(!ReadAnswer(one, 8, back) && back.port == 0 && !ReadAnswer(Question(7), 7, back));
	CHECK(std::equal(one.begin() + 12, one.begin() + 38, Question().begin() + 12)); // the question again
	const Bytes all = Answer(DnsTo::All, Question(7), SAID);
	CHECK(all[0] == 0 && all[1] == 0 && all[5] == 0 && ReadAnswer(all, 0, back) && back.name == SAID.name);
	CHECK(!ReadAnswer(Answer(DnsTo::Bye, Question(7), SAID), 0, back) && !Answer(DnsTo::Bye, Question(7), SAID).empty());
	CHECK(Answer(DnsTo::One, Question(7), SAID, 12).size() == Answer(DnsTo::One, Question(7), SAID, MOST_DNS_PLACES).size());
	CHECK(Answer(DnsTo::One, Ask({{MACHINE, 28}}), SAID, 1).empty());                                // it has none of that kind
	CHECK(Answer(DnsTo::One, Ask({{"_http._tcp.local", 12}, {"_kytylink.@18", 12}}), SAID).empty()); // the question could not be repeated as it stands

	// What the asker knows is not said again, but if it is soon over.
	for (const uint32_t ttl: {4500u, 2249u}) {
		Bytes known        = Question();
		known[7]           = 1;
		const Bytes record = {0xc0, 12, 0, 12, 0, 1, 0, 0, static_cast<uint8_t>(ttl >> 8), static_cast<uint8_t>(ttl), 0, 28, 25};
		known.insert(known.end(), record.begin(), record.end());
		const auto label = BytesOf("kytylink-0123456789abcdef");
		known.insert(known.end(), label.begin(), label.end());
		known.push_back(0xc0);
		known.push_back(12);
		CHECK(wants(known) == (ttl == 4500 ? 0 : D::Pointer));
	}

	// Names of all kinds go through whole or as plain text.
	for (const std::string& name: {std::string(), std::string(63, 'x'), std::string("a=b; \"c\""), std::string("\x01\xff\x1b]0;x\x07", 8)}) {
		HostSaid odd = SAID;
		odd.name     = {};
		std::copy(name.begin(), name.end(), odd.name.begin());
		CHECK(ReadAnswer(Answer(DnsTo::One, Question(7), odd, 8), 7, back) && Answer(DnsTo::One, Question(7), odd, 8).size() <= 512);
		CHECK(name[0] == '\x01' ? std::strcmp(back.name.data(), "]0;x") == 0 : name == back.name.data());
	}
	// What a host cannot be.
	HostSaid bad = SAID;
	bad.port     = 0;
	CHECK(Answer(DnsTo::One, Question(7), bad).empty());
	bad         = SAID;
	bad.mark[3] = 'X';
	CHECK(Answer(DnsTo::One, Question(7), bad).empty());
	const auto changed = [&](const char* from, const char* to) {
		Bytes      a  = one;
		const auto at = std::search(a.begin(), a.end(), from, from + std::strlen(from));
		CHECK(at != a.end());
		std::copy(to, to + std::strlen(to), at);
		return a;
	};
	CHECK(!ReadAnswer(changed("id=0123", "id=0124"), 7, back)); // its mark is not that of its names
	CHECK(!ReadAnswer(changed("id=0123", "id=012G"), 7, back) && !ReadAnswer(changed("id=0123", "ix=0123"), 7, back));
	CHECK(!ReadAnswer(changed("v=1", "v=x"), 7, back) && !ReadAnswer(changed("v=1", "w=1"), 7, back));
	CHECK(ReadAnswer(changed("v=1", "V=2"), 7, back) && back.version == 2);

	// No circles: a name that refers to itself, to one behind it, and each to the one before, two hundred times.
	CHECK(wants(Ask({{"@12", 12}})) == 0 && wants(Ask({{"a.@12", 12}})) == 0 && wants(Ask({{"@20", 12}})) == 0);
	Bytes chain = Ask({{"local", 12}});
	for (int i = 0; i < 200; i++) {
		const size_t to = i == 0 ? 12 : chain.size() - 6;
		for (const uint8_t b: {static_cast<uint8_t>(0xc0 | to >> 8), static_cast<uint8_t>(to), uint8_t {0}, uint8_t {12}, uint8_t {0}, uint8_t {1}}) {
			chain.push_back(b);
		}
	}
	chain[5] = 201;
	CHECK(wants(chain) == 0);
}

// Who is in the same network, and so may be answered and believed.
void Neighbours() {
	const auto v4 = [](uint8_t a, uint8_t b, uint8_t c, uint8_t d) { return Address {.family = Family::V4, .bytes = {a, b, c, d}}; };
	const auto v6 = [](uint8_t a, uint8_t b, uint8_t c, uint8_t last, uint32_t scope) {
		Address x {.family = Family::V6, .scope = scope};
		x.bytes        = {a, b, c};
		x.bytes.back() = last;
		return x;
	};
	const Network one {.index = 2, .own = {{v4(192, 0, 2, 7), 23}, {v6(0xfe, 0x80, 0, 1, 2), 64}, {v6(0x20, 0x01, 0x0d, 1, 0), 64}}};
	CHECK(one.Has(Family::V4) && one.Has(Family::V6) && !Network {}.Has(Family::V4));
	CHECK(one.IsIn(v4(192, 0, 2, 200)) && one.IsIn(v4(192, 0, 3, 200)) && !one.IsIn(v4(192, 0, 4, 200)) && !one.IsIn(v4(10, 0, 2, 7)));
	CHECK(one.IsIn(v6(0xfe, 0x80, 0, 9, 2)) && !one.IsIn(v6(0xfe, 0x80, 0, 9, 3))); // the same address behind another card is somebody else
	CHECK(one.IsIn(v6(0x20, 0x01, 0x0d, 9, 0)) && !one.IsIn(v6(0x20, 0x01, 0x0e, 9, 0)) && !one.IsIn({}));
	// Those of this machine as they are: each has an address, a number of its own, and none is the loopback; asked for that, there is nothing else.
	const auto all = Networks(false), loopback = Networks(true);
	for (const auto& n: all) {
		CHECK(!n.own.empty() && !n.loopback && n.index != 0 && std::ranges::count(all, n.index, &Network::index) == 1);
		CHECK(std::ranges::all_of(n.own, [&](const Network::Own& o) { return o.bits != 0 && n.IsIn(o.address); }));
	}
	CHECK(loopback.size() == 1 && loopback[0].loopback && loopback[0].IsIn(Address::Loopback(Family::V4, 0)));
}

void Damaged() {
	const std::vector<Bytes> seeds = {Question(7), Answer(DnsTo::One, Question(7), SAID, 8), Answer(DnsTo::All, Question(7), SAID, 8), Answer(DnsTo::Bye, Question(7), SAID),
	                                  Ask({{"_kytylink._tcp.local", 12}, {"kytylink-0123456789abcdef.@12", 33}, {"_services._dns-sd._udp.local", 255}})};
	uint32_t                 asked = 0, answers = 0;
	bool                     right   = true;
	constexpr uint32_t       MANY    = 200000;
	const uint64_t           began   = NowUs();
	uint64_t                 longest = 0;
	for (uint32_t i = 0; i < MANY; i++) {
		Bytes p = seeds[randombytes_uniform(static_cast<uint32_t>(seeds.size()))];
		switch (i % 8) {
			case 0: p.resize(randombytes_uniform(static_cast<uint32_t>(p.size()) + 1)); break;
			case 1: p = Random(randombytes_uniform(1500)); break;
			case 2: // many records said to be there
				p[4 + 2 * randombytes_uniform(4)] = 0xff;
				break;
			case 3: { // a part of another one in it
				const Bytes& other = seeds[randombytes_uniform(static_cast<uint32_t>(seeds.size()))];
				const size_t from = randombytes_uniform(static_cast<uint32_t>(other.size())), size = randombytes_uniform(static_cast<uint32_t>(other.size() - from) + 1);
				p.insert(p.begin() + randombytes_uniform(static_cast<uint32_t>(p.size())), other.begin() + static_cast<std::ptrdiff_t>(from),
				         other.begin() + static_cast<std::ptrdiff_t>(from + size));
				break;
			}
			case 4: // references everywhere
				for (size_t k = 12; k + 1 < p.size(); k += 2) {
					p[k]     = 0xc0;
					p[k + 1] = static_cast<uint8_t>(k - 2 * randombytes_uniform(3));
				}
				break;
			default:
				for (uint32_t k = 0; k <= randombytes_uniform(4); k++) {
					p[randombytes_uniform(static_cast<uint32_t>(p.size()))] = static_cast<uint8_t>(randombytes_uniform(256));
				}
		}
		p.shrink_to_fit(); // so that one byte behind it is seen
		const uint64_t before = NowUs();
		HostSaid       said;
		const auto     q = ReadQuestion(p, SAID.mark);
		asked += q.records != 0 ? 1 : 0;
		if (q.records != 0) {
			std::array<uint8_t, MOST_DNS_BYTES> out;
			right = right && WriteAnswer(DnsTo::One, q, SAID, {}, out) <= out.size();
		}
		if (ReadAnswer(p, 7, said)) {
			answers++;
			right = right && said.port != 0 && said.name.back() == '\0' && std::strlen(said.mark.data()) == 16;
		}
		longest = std::max(longest, NowUs() - before);
	}
	std::printf("%u damaged packets in %.2f s, the longest took %llu us; %u were still questions, %u answers\n", MANY, static_cast<double>(NowUs() - began) / 1e6,
	            static_cast<unsigned long long>(longest), asked, answers);
	CHECK(right && asked > 1000 && answers > 1000);

	// The same for the messages of pairing, from both sides.
	for (uint32_t i = 0; i < 50000; i++) {
		Bytes p = Random(randombytes_uniform(120));
		if (!p.empty()) {
			p[0] = static_cast<uint8_t>(randombytes_uniform(8));
		}
		PairingMessage m;
		for (const Side side: {Side::Host, Side::App}) {
			right = right && ReadPairing(side, p, m) == (!p.empty() && p.size() == PairingBytes(side, p[0]) && !(p[0] == 2 && (p[1] < 1 || p[1] > 3)) && !(p[0] == 3 && (p[1] < 1 || p[1] > 3)));
			right = right && m.name.back() == '\0';
		}
		PairingCard              card;
		std::array<uint8_t, 256> out;
		const size_t             size                         = WriteCard({.key = {5}, .name = {'n'}}, out);
		out[randombytes_uniform(static_cast<uint32_t>(size))] = static_cast<uint8_t>(randombytes_uniform(256));
		(void)ReadCard(std::span<const uint8_t>(out).first(size), card);
	}
	CHECK(right);
}

// ---- Finding: both ends

HostSaid FoundAs(const char* name) {
	HostSaid s = SAID;
	std::memset(s.name.data(), 0, s.name.size());
	std::strcpy(s.name.data(), name);
	return s;
}

std::string Marks(const std::vector<FoundHost>& all) {
	std::vector<std::string> names;
	for (const auto& f: all) {
		names.emplace_back(f.name.data());
	}
	std::sort(names.begin(), names.end());
	std::string text;
	for (const auto& n: names) {
		text += n + ";";
	}
	return text;
}

// Without a group, on any system.
void FindingOne() {
	const PublicKey   key = Noise::KeyPair::Generate().shown;
	AnnouncerSettings settings {.key = key, .port = 47801, .only = Address::Loopback(Family::V4, 0)};
	std::strcpy(settings.name.data(), "System");
	Announcer announcer;
	Error     error;
	CHECK(announcer.Begin(settings, error));
	Finder         finder;
	FinderSettings to {.only = announcer.Local()};
	const uint64_t began = NowUs();
	CHECK(finder.Begin(to, error) && finder.Searching() && Until(2 * SECOND, [&] { return finder.Found().size() == 1; }));
	std::printf("found after %.1f ms\n", static_cast<double>(NowUs() - began) / 1000);
	const auto found = finder.Found()[0];
	Address    door  = announcer.Local();
	door.port        = 47801;
	CHECK(found.mark == MarkOf(key) && std::strcmp(found.name.data(), "System") == 0 && found.at == door && found.version == Handshake::VERSION);
	CHECK(Until(5 * SECOND, [&] { return !finder.Searching(); }));
	// While the app is put away it asks nobody, also when it is asked to, and forgets nobody. Then it asks at once.
	finder.Rest(true);
	Until(1700000, [] { return false; }); // the round that is on its way
	const auto quiet = announcer.All().asked;
	finder.AskNow();
	Until(3 * SECOND, [] { return false; });
	CHECK(announcer.All().asked == quiet && finder.Found().size() == 1);
	finder.Rest(false);
	CHECK(Until(SECOND, [&] { return announcer.All().asked > quiet; }) && Until(5 * SECOND, [&] { return !finder.Searching(); }));
	// It goes away, which shows after three questions without an answer; and it comes back.
	announcer.End();
	finder.AskNow();
	CHECK(finder.Found().size() == 1);
	const uint64_t away = NowUs();
	CHECK(Until(15 * SECOND, [&] { return finder.Found().empty(); }));
	std::printf("gone after %.1f s\n", static_cast<double>(NowUs() - away) / 1e6);
	settings.only = to.only;
	CHECK(announcer.Begin(settings, error));
	finder.AskNow();
	CHECK(Until(3 * SECOND, [&] { return finder.Found().size() == 1; }));

	// A flood of questions: it answers some, and stays.
	GroupSocket flood;
	CHECK(flood.OpenAt(Address::Loopback(Family::V4, 0), error));
	const Bytes q      = Question(1);
	const auto  before = announcer.All();
	for (int i = 0; i < 20000; i++) {
		flood.SendTo(q, to.only);
		flood.SendTo(std::span(q).first(static_cast<size_t>(i) % q.size()), to.only);
	}
	Until(300000, [] { return false; });
	const auto after = announcer.All();
	std::printf("20000 questions: %u heard, %u answered\n", after.asked - before.asked, after.answered - before.answered);
	CHECK(after.asked > before.asked && after.answered - before.answered <= 200);
	Until(1100000, [] { return false; });
	finder.AskNow();
	Until(200000, [] { return false; });
	CHECK(finder.Found().size() == 1);
	finder.End();

	// One machine asks without end: another one still has its answers.
	GroupSocket other;
	Address     second_machine = Address::Loopback(Family::V4, 0);
	second_machine.bytes[3]    = 2;
	CHECK(other.OpenAt(second_machine, error));
	std::atomic<bool> over {false};
	std::thread       without_end([&] {
        for (uint32_t i = 1; !over; i++) {
            other.SendTo(q, to.only);
            if (i % 4 == 0) {
                Sleeper().Until(NowUs() + 1000);
            }
        }
    });
	int              got = 0;
	Bytes            in(MOST_DNS_BYTES);
	Address          from;
	while (flood.Receive(in, from) != 0) { // of before
	}
	for (int i = 0; i < 10; i++) {
		flood.SendTo(q, to.only);
		got += Until(250000, [&] { return flood.Receive(in, from) != 0; }) ? 1 : 0;
		Until(250000, [] { return false; });
	}
	over = true;
	without_end.join();
	std::printf("%d of 10 questions answered beside one who asks without end\n", got);
	CHECK(got >= 9);
}

// Somebody who answers whatever he likes.
void FindingLiars() {
	GroupSocket liar;
	Error       error;
	CHECK(liar.OpenAt(Address::Loopback(Family::V4, 0), error));
	Finder     finder;
	const auto known = SAID.mark;
	finder.Know({{known, Address::Loopback(Family::V4, 5)}});
	CHECK(finder.Begin({.only = liar.Local()}, error));
	std::atomic<bool> over {false};
	std::thread       lies([&] {
		Bytes   in(MOST_DNS_BYTES);
		Address from;
		while (!over) {
			const size_t got = liar.Receive(in, from);
			if (got == 0) {
				Sleeper().Until(NowUs() + 1000);
				continue;
			}
			const Bytes q(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(got));
			for (int i = 0; i < 100; i++) { // rubbish, wrong numbers, and more hosts than one machine has
				HostSaid many = FoundAs("many");
				std::snprintf(many.mark.data(), many.mark.size(), "%016x", i);
				Bytes a = Answer(DnsTo::One, q, many);
				liar.SendTo(a, from);
				a[1] ^= 1;
				liar.SendTo(a, from);
				liar.SendTo(Random(100), from);
				if (i % 16 == 15) { // so that the system does not throw them away
					Sleeper().Until(NowUs() + 1000);
				}
			}
			HostSaid last = SAID; // one that the app knows, after all of them
			last.port     = 5;
			liar.SendTo(Answer(DnsTo::One, q, last), from);
		}
	});
	CHECK(Until(3 * SECOND, [&] {
		const auto f = finder.Found();
		return std::any_of(f.begin(), f.end(), [&](const FoundHost& h) { return h.mark == known; });
	}));
	CHECK(finder.Found().size() == 5);
	over = true;
	lies.join();
}

#ifdef __linux__
// Liars at addresses of their own, all of them faster than the host.
void FindingBesideLiars() {
	constexpr uint16_t PORT = 15354;
	enum What { Noise, Marks, Machines };
	for (const What what: {Noise, Marks, Machines}) {
		Error       error;
		GroupSocket hears, host;
		Address     at = Address::Loopback(Family::V4, PORT);
		CHECK(hears.OpenToAnswer(Networks(true).at(0), GroupSocket::FindingGroup(Family::V4, PORT), error) && host.OpenAt(at, error));
		std::vector<GroupSocket> liars(what == Machines ? 40 : 1);
		for (size_t i = 0; i < liars.size(); i++) {
			at.bytes[3] = static_cast<uint8_t>(60 + i);
			CHECK(liars[i].OpenAt(at, error));
		}
		Finder     finder;
		const auto is_there = [&] {
			const auto f = finder.Found();
			return std::any_of(f.begin(), f.end(), [&](const FoundHost& h) { return h.mark == SAID.mark; });
		};
		std::atomic<bool> over {false};
		std::thread       answers([&] {
            Bytes   in(MOST_DNS_BYTES);
            Address from;
            while (!over) {
                const size_t got = hears.Receive(in, from);
                if (got == 0) {
                    Sleeper().Until(NowUs() + 1000);
                    continue;
                }
                const Bytes q(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(got));
                for (int i = 0; i < (what == Noise ? 600 : what == Marks ? 64 : 40); i++) {
                    HostSaid many = FoundAs("many");
                    std::snprintf(many.mark.data(), many.mark.size(), "%016x", i);
                    liars[static_cast<size_t>(i) % liars.size()].SendTo(what == Noise ? Bytes {'x'} : Answer(DnsTo::One, q, many), from);
                    if (i % 50 == 49) { // so that the system does not throw them away
                        Sleeper().Until(NowUs() + 1000);
                    }
                }
                Sleeper().Until(NowUs() + 20000);
                host.SendTo(Answer(DnsTo::One, q, SAID), from);
            }
        });
		if (what == Machines) { // more than there is room for: only one that is known already is sure to have a place
			finder.Know({{SAID.mark, Address::Loopback(Family::V4, SAID.port)}});
		}
		CHECK(finder.Begin({.group_port = PORT, .loopback = true}, error) && Until(SECOND, is_there));
		CHECK(finder.Found().size() == (what == Noise ? 1 : what == Marks ? 5 : 32));
		over = true;
		answers.join();
	}
}

// A host whose doors are at some addresses only, on a machine that has more of them.
void FindingTheDoor() {
	constexpr uint16_t PORT = 15354;
	Error              error;
	const auto         places = [&](std::array<Address, 2> doors, size_t networks) {
		AnnouncerSettings settings {.key = Noise::KeyPair::Generate().shown, .port = 1001, .doors = doors, .group_port = PORT, .loopback = true};
		Announcer         announcer;
		Finder            finder;
		std::strcpy(settings.name.data(), "One");
		CHECK(announcer.Begin(settings, error));
		CHECK(networks == 0 ? !Until(SECOND / 4, [&] { return announcer.All().networks != 0; }) : Until(SECOND, [&] { return announcer.All().networks == networks; }));
		CHECK(finder.Begin({.group_port = PORT, .loopback = true}, error));
		return Until(networks == 0 ? SECOND / 2 : 3 * SECOND, [&] { return finder.Found().size() == 1; }) ? finder.Found()[0].at.family : Family::None;
	};
	const auto v4 = Address::Loopback(Family::V4, 1001), v6 = Address::Loopback(Family::V6, 1001);
	Address    away;
	CHECK(ReadAddress("192.0.2.7:1001", away));
	CHECK(places({v4}, 1) == Family::V4);
	CHECK(places({Address {}, v6}, 1) != Family::V4); // (not every system has a group of IPv6 on its loopback)
	CHECK(places({v4, v6}, 2) != Family::None && places({}, 2) != Family::None && places({away}, 0) == Family::None);
}

// With the group, on the loopback: several hosts on one machine, IPv4 and IPv6, beside a program that has the port already.
void FindingInGroup() {
	constexpr uint16_t PORT = 15353;
	Error              error;
	// What a daemon for the whole machine does: the port with all addresses.
	const auto beside = System::OpenSocket(false, Family::V4, error);
	Address    all {.family = Family::V4, .port = PORT};
	CHECK(System::SetOption(beside, 1 /*SOL_SOCKET*/, 2 /*SO_REUSEADDR*/, 1) && System::Bind(beside, all, error));

	Announcer  one, two;
	const auto begin = [&](Announcer& a, const char* name, uint16_t port) {
		AnnouncerSettings settings {.key = Noise::KeyPair::Generate().shown, .port = port, .group_port = PORT, .loopback = true};
		std::strcpy(settings.name.data(), name);
		CHECK(a.Begin(settings, error));
	};
	begin(one, "One", 1001);
	begin(two, "Two", 1002);
	CHECK(Until(SECOND, [&] { return one.All().networks == 2 && two.All().networks == 2; }));
	Finder finder;
	CHECK(finder.Begin({.group_port = PORT, .loopback = true}, error) && Until(2 * SECOND, [&] { return Marks(finder.Found()) == "One;Two;"; }));
	for (const auto& f: finder.Found()) {
		CHECK(f.at.port == (f.name[0] == 'O' ? 1001 : 1002) && f.at.bytes == Address::Loopback(f.at.family, 0).bytes);
	}
	// What is sent to that machine alone is still the other program's.
	GroupSocket asker;
	Address     from, to = Address::Loopback(Family::V4, PORT);
	Bytes       in(MOST_DNS_BYTES);
	CHECK(asker.OpenAt(Address::Loopback(Family::V4, 0), error) && asker.SendTo(Question(5), to) && System::WaitFor(beside, false, NowUs() + SECOND));
	uint32_t alone = 0;
	for (ptrdiff_t got = 0; (got = System::Receive(beside, in)) > 0;) {
		alone += got == static_cast<ptrdiff_t>(Question(5).size()) && in[1] == 5 ? 1 : 0;
	}
	CHECK(alone == 1);

	// One that hears the group: the answer goes to all, once in a second however often he asks, and says that it goes.
	Network     loopback = Networks(true).at(0);
	GroupSocket hears;
	const auto  group = GroupSocket::FindingGroup(Family::V4, PORT);
	CHECK(hears.OpenToAnswer(loopback, group, error));
	two.End();
	Until(1500000, [] { return false; });
	while (hears.Receive(in, from) != 0) {
	}
	uint32_t   answers = 0, byes = 0;
	const auto count = [&](uint64_t us) {
		Until(us, [&] {
			for (size_t got = 0; (got = hears.Receive(in, from)) != 0;) {
				HostSaid   said;
				const auto packet = std::span<const uint8_t>(in).first(got);
				answers += ReadAnswer(packet, 0, said) && from.port == PORT ? 1 : 0;
				byes += got > 12 && (packet[2] & 0x80) != 0 && !ReadAnswer(packet, 0, said) ? 1 : 0;
			}
			return false;
		});
	};
	for (int i = 0; i < 20; i++) {
		hears.SendToGroup(Question(0));
		count(100000);
	}
	std::printf("asked 20 times in two seconds with the group listening: %u answers\n", answers);
	CHECK(answers >= 2 && answers <= 3 && byes == 0);
	one.End();
	count(100000);
	CHECK(byes == 1);
	auto socket = beside;
	System::CloseSocket(socket);
}
#endif

// The app's list with a host that is found: paired, connected, moved to another address, gone.
void FindingWhole() {
	Machine           machine("Found system");
	AnnouncerSettings settings {.key = machine.pairing.Shown(), .port = machine.At().port, .only = Address::Loopback(Family::V4, 0)};
	std::strcpy(settings.name.data(), "Found system 271828"); // as a stranger's
	Announcer announcer;
	Folder    folder;
	Error     error;
	AppState  state;
	CHECK(announcer.Begin(settings, error));
	const FinderSettings finding {.only = announcer.Local()};
	const std::string    id = MarkOf(machine.pairing.Shown()).data();
	SystemList           list("App");
	CHECK(list.Begin(folder.path, &finding, error));
	list.Follow(state);
	CHECK(state.searching && Until(2 * SECOND, [&] { return list.Follow(state), state.systems.size() == 1; }));
	CHECK(state.systems[0].id == id && state.systems[0].name == "Found system 271" && !state.systems[0].paired && state.systems[0].here);
	CHECK(state.systems[0].address == AddressText(machine.At()).data());
	CHECK(list.FindAt(machine.At()) == id); // the same one, typed
	list.AskForCode(id);
	CHECK(Until(3 * SECOND, [&] { return !machine.screen.Code().empty(); }));
	list.SendCode(machine.screen.Code());
	CHECK(Until(3 * SECOND, [&] { return list.Follow(state), state.systems[0].paired; }) && state.systems.size() == 1 && state.systems[0].id == id && state.systems[0].name == "Found system");

	// It does not let this device in: it is the one that was paired, so it has unpaired this device.
	CHECK(list.Refused(id, machine.At(), Problem::OtherKey) == Problem::Unpaired && (list.Follow(state), state.systems[0].unpaired_there));

	// Another port, as if it had another address: the next answer says so, and the connection goes there by itself. Who refused at the old one was not it.
	announcer.End();
	machine.session.End();
	machine.Begin();
	settings.port = machine.At().port;
	settings.only = finding.only;
	CHECK(announcer.Begin(settings, error));
	list.AskNow();
	Address      at;
	Introduction by;
	CHECK(Until(8 * SECOND, [&] { return list.Follow(state), list.WayTo(id, at, by) && at == machine.At(); }));
	CHECK((list.Follow(state), !state.systems[0].unpaired_there));
	AppSession session("App");
	session.Connect(at, by, {});
	CHECK(Connected(session));
	list.Worked(id, at);

	announcer.End();
	list.AskNow();
	// It stays for some seconds, so that a lost packet does not move the list, and then it was there today.
	const uint64_t asked = NowUs();
	CHECK(Until(15 * SECOND, [&] { return list.Follow(state), !state.systems[0].here; }) && state.systems[0].paired && list.WayTo(id, at, by) && at.port != 0);
	CHECK(NowUs() - asked > 3 * SECOND && state.systems[0].last_seen_days == 0);

	// Another one is where it was, and that one says so: then it is not said that this device was unpaired.
	settings.key = Noise::KeyPair::Generate().shown;
	CHECK(announcer.Begin(settings, error));
	list.AskNow();
	CHECK(Until(8 * SECOND, [&] { return list.Follow(state), state.systems.size() == 2; }) && !state.systems[1].paired && state.systems[1].address == state.systems[0].address);
	CHECK(list.Refused(id, machine.At(), Problem::OtherKey) == Problem::OtherKey && (list.Follow(state), state.systems[0].unpaired_there && state.systems[0].paired));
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
	run("many devices", ManyDevices);
	run("days", Days);
	run("one try", OneTry);
	run("wrong", WrongMessages);
	run("rules", Rules);
	run("cards", Cards);
	run("too many wrong", TooManyWrong);
	run("nothing said", NothingSaid);
	run("flood", Flood);
	run("whole", Whole);
	run("told", ToldOfTheList);
	run("unpaired later", UnpairedLater);
	run("unhappy", Unhappy);
	run("not the host", NotTheHost);
	run("in between", InBetween);
	run("calendar", Calendar);
	run("list", TheList);
	run("packets", Packets);
	run("neighbours", Neighbours);
	run("damaged", Damaged);
	run("finding", FindingOne);
	run("liars", FindingLiars);
#ifdef __linux__
	run("beside liars", FindingBesideLiars);
	run("group", FindingInGroup);
	run("door", FindingTheDoor);
#endif
	run("found", FindingWhole);
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed.load());
	return g_failed == 0 ? 0 : 1;
}
