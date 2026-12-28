// Our build of libsodium: published test values, a changed byte is refused, and how fast packets of a picture go.
#include <sodium.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
static std::vector<unsigned char> Hex(const std::string& s) { std::vector<unsigned char> v; for (size_t i = 0; i < s.size(); i += 2) { v.push_back(static_cast<unsigned char>(std::stoi(s.substr(i, 2), nullptr, 16))); } return v; }
int main() {
	int bad = 0; const auto check = [&](bool ok, const char* w) { std::printf("%s: %s\n", ok ? "ok    " : "FAILED", w); bad += !ok; };
	check(sodium_init() >= 0, sodium_version_string());
	// AES-256-GCM, test case 16 of the GCM specification (McGrew, Viega)
	const auto k = Hex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308"), n = Hex("cafebabefacedbaddecaf888"), a = Hex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
	const auto p = Hex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
	const auto c = Hex("522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662"), t = Hex("76fc6ece0f4e1768cddf8853bb2d551b");
	std::vector<unsigned char> out(p.size() + 16), back(p.size()); unsigned long long len = 0; const bool aes = crypto_aead_aes256gcm_is_available() != 0; std::printf("AES-256-GCM in hardware: %d\n", aes);
	if (aes) { crypto_aead_aes256gcm_encrypt(out.data(), &len, p.data(), p.size(), a.data(), a.size(), nullptr, n.data(), k.data()); check(std::memcmp(out.data(), c.data(), c.size()) == 0 && std::memcmp(out.data() + c.size(), t.data(), 16) == 0, "AES-256-GCM as published");
		out[3] ^= 1; check(crypto_aead_aes256gcm_decrypt(back.data(), &len, nullptr, out.data(), out.size(), a.data(), a.size(), n.data(), k.data()) != 0, "a changed byte is refused"); }
	// ChaCha20-Poly1305, RFC 8439 2.8.2
	const auto ck = Hex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f"), cn = Hex("070000004041424344454647"), ca = Hex("50515253c0c1c2c3c4c5c6c7"), ct = Hex("1ae10b594f09e26a7e902ecbd0600691");
	const std::string text = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
	std::vector<unsigned char> co(text.size() + 16); crypto_aead_chacha20poly1305_ietf_encrypt(co.data(), &len, reinterpret_cast<const unsigned char*>(text.data()), text.size(), ca.data(), ca.size(), nullptr, cn.data(), ck.data());
	check(std::memcmp(co.data() + text.size(), ct.data(), 16) == 0, "ChaCha20-Poly1305 as published");
	unsigned char r1[32], r2[32]; randombytes_buf(r1, 32); randombytes_buf(r2, 32); check(std::memcmp(r1, r2, 32) != 0, "random bytes");
	std::vector<unsigned char> m(1408, 7), o(1424); unsigned char nn[12] = {};
	const auto speed = [&](const char* w, auto f) { const auto t0 = std::chrono::steady_clock::now(); constexpr int N = 400000; for (int i = 0; i < N; i++) { std::memcpy(nn, &i, 4); f(); } const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); const double mb = N * 1408e-6 / s; std::printf("%s: %.0f MB/s in packets of 1408; a race (75 MB/s) takes %.1f %% of a core\n", w, mb, 7500 / mb); };
	crypto_aead_aes256gcm_state st; if (aes) { crypto_aead_aes256gcm_beforenm(&st, k.data()); speed("AES-256-GCM", [&] { crypto_aead_aes256gcm_encrypt_afternm(o.data(), &len, m.data(), m.size(), nullptr, 0, nullptr, nn, &st); }); }
	speed("ChaCha20-Poly1305", [&] { crypto_aead_chacha20poly1305_ietf_encrypt(o.data(), &len, m.data(), m.size(), nullptr, 0, nullptr, nn, k.data()); });
	return bad;
}
