// Pairing by a code: CPace against its published values.
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for strcpy
#endif
#include "tests/cpace-vectors.h"
#include "tests/some-of-them.h"
#include "transport/cpace.h"
#include "transport/sleeper.h"

#include <sodium.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <string_view>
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
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed.load());
	return g_failed == 0 ? 0 : 1;
}
