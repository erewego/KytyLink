#ifndef KYTYLINK_TESTS_MADE_UP_RELEASES_H_
#define KYTYLINK_TESTS_MADE_UP_RELEASES_H_

#include "app/update/fetcher.h"
#include "app/update/place.h"
#include "app/update/release.h"
#include "tools/releaseSigning.h"

#include <sodium.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

// Releases that there never were, signed with keys that are made for this one run, and somebody who gives them out without any network.
namespace MadeUp {

using namespace KytyLink;

inline std::span<const uint8_t> BytesOf(const std::string& text) {
	return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

inline std::string HashOf(const std::string& bytes) {
	PackageHash hash;
	crypto_hash_sha256(hash.data(), reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
	std::string text;
	for (const uint8_t byte: hash) {
		text += "0123456789abcdef"[byte >> 4u];
		text += "0123456789abcdef"[byte & 15u];
	}
	return text;
}

constexpr const char* WORDS[] = {"windows", "linux", "frame", "quest"};

inline std::string LineOf(PackageFor system, const std::string& version, const std::string& package) {
	return "package " + std::string(WORDS[static_cast<size_t>(system)]) + " " + PackageName(system, *ReadVersion(version)) + " " + std::to_string(package.size()) + " " + HashOf(package) + "\n";
}

// The same package for each system.
inline std::string TextOf(const std::string& version, const std::string& package) {
	std::string text = "kytylink-release 1\nversion " + version + "\n";
	for (const auto system: {PackageFor::Windows, PackageFor::Linux, PackageFor::Frame, PackageFor::Quest}) {
		text += LineOf(system, version, package);
	}
	return text;
}

struct Signer {
	ReleaseSeed seed;

	Signer() { randombytes_buf(seed.bytes.data(), seed.bytes.size()); }
	[[nodiscard]] ReleaseKey  Shown() const { return KeyOfSeed(seed); }
	[[nodiscard]] std::string Sign(const std::string& text) const {
		const auto signature = SignRelease(text, seed);
		return {signature.begin(), signature.end()};
	}
};

// The page of releases.
struct Page {
	std::mutex                         mutex;
	std::map<std::string, std::string> files; // by the whole address
	std::vector<std::string>           asked;
	bool                               away    = false; // no network
	size_t                             cut     = 0;     // not 0: so many bytes of a package come, and then it breaks off
	std::atomic<bool>                  stands  = false; // packages and texts stop on their way
	std::function<void()>              between; // called before each piece

	void Put(const Signer& by, const std::string& version, const std::string& package) { PutText(TextOf(version, package), by, version, package); }
	void PutText(const std::string& text, const Signer& by, const std::string& version, const std::string& package) {
		const std::scoped_lock lock(mutex);
		files["r/latest/download/kytylink-release.txt"] = text;
		files["r/latest/download/kytylink-release.sig"] = by.Sign(text);
		for (const auto system: {PackageFor::Windows, PackageFor::Linux, PackageFor::Frame, PackageFor::Quest}) {
			files["r/download/v" + version + "/" + PackageName(system, *ReadVersion(version))] = package;
		}
	}
	size_t Asked() {
		const std::scoped_lock lock(mutex);
		return asked.size();
	}
};

class PageFetcher final: public Fetcher {
public:
	explicit PageFetcher(Page& page): m_page(page) {}

	Got Get(const std::string& address, uint64_t most, const Take& take, const std::atomic<bool>& stop) override {
		std::string file;
		size_t      cut = 0;
		{
			const std::scoped_lock lock(m_page.mutex);
			m_page.asked.push_back(address);
			const auto at = m_page.files.find(address);
			if (m_page.away) {
				return Got::NoConnection;
			}
			if (at == m_page.files.end()) {
				return Got::NotThere;
			}
			file = at->second;
			cut  = address.find("/latest/") == std::string::npos ? m_page.cut : 0;
		}
		uint64_t all = 0;
		for (size_t at = 0; at < file.size();) {
			while (m_page.stands && !stop) {
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
			}
			m_page.between ? m_page.between() : void();
			if (stop) {
				return Got::Stopped;
			}
			if (cut != 0 && at >= cut) {
				return Got::NoConnection;
			}
			const size_t piece = std::min<size_t>(file.size() - at, 1000);
			all += piece;
			if (all > most) {
				return Got::TooLarge;
			}
			if (!take(BytesOf(file).subspan(at, piece))) {
				return Got::NotTaken;
			}
			at += piece;
		}
		return Got::All;
	}

private:
	Page& m_page;
};

// A place that is only written down.
class NotedPlace final: public UpdatePlace {
public:
	struct Notes {
		std::atomic<int> begun = 0, swapped = 0, dropped = 0;
		std::string      package;
		UpdateFault      begin = UpdateFault::None, take = UpdateFault::None, unpack = UpdateFault::None, swap = UpdateFault::None;
		bool             installs = true;
		std::atomic<bool> unpacks_long = false;
	};
	explicit NotedPlace(Notes& notes): m_notes(notes) {}
	[[nodiscard]] PackageFor For() const override { return PackageFor::Linux; }
	[[nodiscard]] bool       Installs() const override { return m_notes.installs; }
	UpdateFault              Begin(const ReleasePackage&) override {
        m_notes.begun++;
        m_notes.package.clear();
        return m_notes.begin;
	}
	UpdateFault Take(std::span<const uint8_t> piece) override {
		m_notes.package.append(piece.begin(), piece.end());
		return m_notes.take;
	}
	UpdateFault Unpack(const AppVersion&, const std::atomic<bool>& stop) override {
		while (m_notes.unpacks_long && !stop) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return stop ? UpdateFault::NotInstalled : m_notes.unpack;
	}
	UpdateFault Swap(const AppVersion&, const std::atomic<bool>&) override {
		m_notes.swapped += m_notes.swap == UpdateFault::None ? 1 : 0;
		return m_notes.swap;
	}
	void                   Drop() override { m_notes.dropped++; }
	[[nodiscard]] std::filesystem::path Program() const override { return "the new one"; }

private:
	Notes& m_notes;
};

} // namespace MadeUp

#endif // KYTYLINK_TESTS_MADE_UP_RELEASES_H_
