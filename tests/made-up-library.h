#ifndef KYTYLINK_TESTS_MADE_UP_LIBRARY_H_
#define KYTYLINK_TESTS_MADE_UP_LIBRARY_H_

#include "session/hostPairing.h"
#include "session/line.h"
#include "session/linkService.h"
#include "transport/localSocket.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

// What an emulator would give the service, without one: a list, and pictures that are drawn when they are asked for.

inline KytyLink::TitleId IdOf(const std::string& text) {
	KytyLink::TitleId id = {};
	KytyLink::SetText(id, text.c_str());
	return id;
}

// A PNG that is not packed: as large as its pixels, so that there are large ones as well.
class Png {
public:
	Png(uint32_t width, uint32_t height, bool clear): m_row(size_t {width} * (clear ? 4 : 3) + 1), m_pixels(m_row * height), m_width(width), m_height(height), m_clear(clear) {}

	void Set(uint32_t x, uint32_t y, uint32_t rgba) {
		uint8_t* const at = m_pixels.data() + y * m_row + 1 + size_t {x} * (m_clear ? 4 : 3);
		for (int i = 0; i < (m_clear ? 4 : 3); i++) {
			at[i] = static_cast<uint8_t>(rgba >> (24 - 8 * i));
		}
	}
	[[nodiscard]] std::vector<uint8_t> File() const {
		std::vector<uint8_t> file = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
		std::vector<uint8_t> head, data = {0x78, 0x01};
		Number(head, m_width);
		Number(head, m_height);
		head.insert(head.end(), {8, static_cast<uint8_t>(m_clear ? 6 : 2), 0, 0, 0});
		Chunk(file, "IHDR", head);
		data.reserve(m_pixels.size() + m_pixels.size() / 1000 + 64);
		for (size_t at = 0; at < m_pixels.size();) { // blocks as they are
			const size_t size = std::min<size_t>(m_pixels.size() - at, 65535);
			const bool   last = at + size == m_pixels.size();
			data.insert(data.end(), {static_cast<uint8_t>(last ? 1 : 0), static_cast<uint8_t>(size), static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(~size), static_cast<uint8_t>(~size >> 8)});
			data.insert(data.end(), m_pixels.begin() + static_cast<std::ptrdiff_t>(at), m_pixels.begin() + static_cast<std::ptrdiff_t>(at + size));
			at += size;
		}
		uint32_t a = 1, b = 0; // Adler-32
		for (const uint8_t byte: m_pixels) {
			a = (a + byte) % 65521;
			b = (b + a) % 65521;
		}
		Number(data, b << 16 | a);
		Chunk(file, "IDAT", data);
		Chunk(file, "IEND", {});
		return file;
	}

private:
	static void Number(std::vector<uint8_t>& to, uint32_t v) { to.insert(to.end(), {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)}); }
	static void Chunk(std::vector<uint8_t>& to, const char* kind, const std::vector<uint8_t>& data) {
		static const auto TABLE = [] {
			std::array<uint32_t, 256> table = {};
			for (uint32_t i = 0; i < 256; i++) {
				uint32_t c = i;
				for (int k = 0; k < 8; k++) {
					c = (c & 1) != 0 ? 0xedb88320u ^ c >> 1 : c >> 1;
				}
				table[i] = c;
			}
			return table;
		}();
		Number(to, static_cast<uint32_t>(data.size()));
		const size_t from = to.size();
		to.insert(to.end(), kind, kind + 4);
		to.insert(to.end(), data.begin(), data.end());
		uint32_t crc = ~0u;
		for (size_t i = from; i < to.size(); i++) {
			crc = TABLE[(crc ^ to[i]) & 0xff] ^ crc >> 8;
		}
		Number(to, ~crc);
	}

	size_t               m_row;
	std::vector<uint8_t> m_pixels;
	uint32_t             m_width, m_height;
	bool                 m_clear;
};

// The list and the pictures; how a title starts and ends is for whoever takes this. A test may call its own from any thread.
class MadeUpTitles: public KytyLink::TitlesHere {
public:
	// `folder` is for the pictures. There is one at a time in it.
	MadeUpTitles(std::filesystem::path folder, size_t count): m_folder(std::move(folder)) {
		for (size_t i = 0; i < count; i++) {
			m_titles.push_back(Made(i));
		}
	}

	static KytyLink::TitleFacts Made(size_t i) {
		KytyLink::TitleFacts facts;
		std::array<char, 32> id = {}, name = {};
		std::snprintf(id.data(), id.size(), "MADE%05zu", i + 1);
		std::snprintf(name.data(), name.size(), "Made-up %zu", i + 1);
		KytyLink::SetText(facts.id, id.data());
		KytyLink::SetText(facts.name, name.data());
		facts.last_played_s = i % 3 == 0 ? 0 : 1790000000 - i * 86400;
		facts.vr            = i % 5 == 4;
		facts.art           = {i * 10 + 1, i * 10 + 2, i % 4 == 3 ? 0 : i * 10 + 3, i % 4 == 2 ? 0 : i * 10 + 4}; // some have no logo, some no picture of the start
		return facts;
	}

	template <typename Do>
	void Change(Do change) {
		const std::lock_guard lock(m_mutex);
		change(m_titles);
		m_revision++;
	}

	uint64_t Revision() override {
		const std::lock_guard lock(m_mutex);
		return m_revision;
	}
	bool Titles(std::vector<KytyLink::TitleFacts>& titles) override {
		const std::lock_guard lock(m_mutex);
		titles = m_titles;
		return true;
	}

	// Its own colours, with stripes that are the finer the larger the picture.
	KytyLink::ArtLack Art(const KytyLink::TitleId& title, KytyLink::ArtKind kind, KytyLink::ArtSize size, bool /*jpeg*/, bool title_runs, ArtCopy& copy) override {
		const bool        icon  = kind == KytyLink::ArtKind::Icon, logo = kind == KytyLink::ArtKind::Logo, large = size == KytyLink::ArtSize::Large;
		const std::string which = std::string(title.data()) + "-" + std::to_string(static_cast<int>(kind)) + (large ? "-large" : "-small");
		const std::lock_guard lock(m_mutex);
		if (title_runs && !m_kept.contains(which)) {
			return KytyLink::ArtLack::ArtLater;
		}
		const auto facts = std::find_if(m_titles.begin(), m_titles.end(), [&](const auto& t) { return t.id == title; });
		if (facts == m_titles.end()) {
			return KytyLink::ArtLack::NoArt;
		}
		copy.width  = icon ? (large ? 512 : 256) : (large ? 1920 : 1280);
		copy.height = icon ? copy.width : copy.width * 9 / 16; // (the logo's too: it is a layer, as the title has it)
		copy.stamp  = facts->art[static_cast<size_t>(kind) - 1];
		Png        png(copy.width, copy.height, logo);
		const auto colour = static_cast<uint32_t>(copy.stamp * 0x9e3779b1u) | 0x20202000u;
		for (uint32_t y = 0; y < copy.height; y++) {
			for (uint32_t x = 0; x < copy.width; x++) {
				const bool stripe = (x + y) / 16 % 4 == 0;
				const bool letter = x > copy.width / 8 && x < copy.width / 2 && y > copy.height * 2 / 3 && y < copy.height * 5 / 6;
				png.Set(x, y, logo ? (letter ? 0xffffffffu : 0) : (stripe ? colour : (colour >> 1u & 0x7f7f7f00u)) | 0xffu);
			}
		}
		const auto bytes = png.File();
		std::error_code ignored;
		std::filesystem::remove(m_last, ignored); // the service has it open since the call before, if it wanted it
		m_last = m_folder / (which + "-" + std::to_string(copy.stamp) + ".png");
		std::ofstream(m_last, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		copy.file = m_last;
		m_kept.insert(which);
		drawn++;
		return KytyLink::ArtLack::Comes;
	}
	bool MayStart(const KytyLink::PublicKey& /*device*/) override { return true; }
	void Log(const char* line) override {
		std::printf("%s\n", line);
		std::fflush(stdout);
	}

	std::atomic<uint32_t> drawn {0};

private:
	std::filesystem::path             m_folder, m_last;
	std::mutex                        m_mutex;
	std::vector<KytyLink::TitleFacts> m_titles;
	std::set<std::string>             m_kept;
	uint64_t                          m_revision = 1;
};

// The folder of the pairing: who has its lock has the files, and with them the door (docs/SERVICE.md, "Who has the door").
class OwnFolder {
public:
	bool Take(const std::filesystem::path& folder, const char* name, KytyLink::PairingScreen& screen, KytyLink::Error& error) {
		if (m_pairing != nullptr) {
			return true;
		}
		auto pairing = std::make_unique<KytyLink::HostPairing>();
		if (!m_lock.Take(folder, error) || !pairing->Begin({.key = folder / "host-key", .devices = folder / "devices"}, name, screen, error)) {
			m_lock.Release();
			return false;
		}
		const std::lock_guard lock(mutex);
		m_pairing = std::move(pairing);
		return true;
	}
	void Leave() {
		{
			const std::lock_guard lock(mutex);
			m_pairing.reset();
		}
		m_lock.Release();
	}
	[[nodiscard]] KytyLink::HostPairing* Pairing() const { return m_pairing.get(); }

	std::mutex mutex; // for another thread than the one that calls Take and Leave, while it uses Pairing

private:
	KytyLink::OwnLock                      m_lock;
	std::unique_ptr<KytyLink::HostPairing> m_pairing;
};

#endif // KYTYLINK_TESTS_MADE_UP_LIBRARY_H_
