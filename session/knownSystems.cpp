#include "session/knownSystems.h"

#include "transport/ownFile.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace KytyLink {

namespace {

constexpr const char* KEY_FILE    = "key";
constexpr const char* SYSTEMS_FILE  = "systems";
constexpr const char* PLACES_FILE = "places";
constexpr size_t      MOST_LINE   = KEY_BYTES * 2 + 2 * (1 + 80) + 1; // AddressText
constexpr size_t      HEX_DIGITS  = KEY_BYTES * 2;

} // namespace

bool KnownSystems::Load(const std::filesystem::path& folder, Error& error) {
	*this             = {};
	m_folder          = folder;
	const FileIs key  = m_own.Load(folder / KEY_FILE, error);
	const bool   made = key == FileIs::NotThere && m_own.Make(error) && m_own.Store(folder / KEY_FILE, error);
	if ((key != FileIs::Read && !made) || m_systems.Load(folder / SYSTEMS_FILE, error) == FileIs::Unusable) {
		m_own = {};
		return false;
	}
	std::vector<uint8_t> bytes(KnownDevices::MAX * MOST_LINE);
	size_t               size = 0;
	Error                ignored;
	if (ReadOwnFile(folder / PLACES_FILE, bytes, size, ignored) != FileIs::Read) {
		return true;
	}
	std::string_view text(reinterpret_cast<const char*>(bytes.data()), size);
	while (!text.empty()) { // "KEY ADDRESS", and "KEY ADDRESS ADDRESS" with the one where it refused. What is wrong is as if it were not there
		const std::string line(text.substr(0, text.find('\n')));
		text.remove_prefix(std::min(line.size() + 1, text.size()));
		PublicKey system;
		Address   at, refused;
		if (line.size() <= HEX_DIGITS + 1 || line[HEX_DIGITS] != ' ' || !ReadKey(std::span(line).first(HEX_DIGITS), system) || Find(system) == nullptr) {
			continue;
		}
		const std::string where = line.substr(HEX_DIGITS + 1);
		const size_t      space = where.find(' ');
		if (ReadAddress(where.substr(0, space).c_str(), at) && (space == std::string::npos || ReadAddress(where.c_str() + space + 1, refused))) {
			*FindPlace(system) = {system, at, refused};
		}
	}
	return true;
}

void KnownSystems::StorePlaces() const {
	std::string text;
	for (const auto& p: m_places) {
		if (p.at.family != Family::None) {
			text += std::string(TextOf(p.system).data()) + ' ' + AddressText(p.at).data();
			text += p.refused.family != Family::None ? std::string(" ") + AddressText(p.refused).data() + '\n' : "\n";
		}
	}
	Error ignored; // the next start has to look for them
	WriteOwnFile(m_folder / PLACES_FILE, {reinterpret_cast<const uint8_t*>(text.data()), text.size()}, true, ignored);
}

Address KnownSystems::PlaceOf(const PublicKey& system) const {
	const auto at = std::find_if(m_places.begin(), m_places.end(), [&](const Place& p) { return p.at.family != Family::None && p.system == system; });
	return at != m_places.end() ? at->at : Address {};
}

Address KnownSystems::RefusedAt(const PublicKey& system) const {
	const auto at = std::find_if(m_places.begin(), m_places.end(), [&](const Place& p) { return p.at.family != Family::None && p.system == system; });
	return at != m_places.end() ? at->refused : Address {};
}

// Its own, or a free one. There are as many as systems, so for one that is known there is always one.
KnownSystems::Place* KnownSystems::FindPlace(const PublicKey& system) {
	Place* free = nullptr;
	for (auto& p: m_places) {
		if (p.at.family == Family::None) {
			free = free == nullptr ? &p : free;
		} else if (p.system == system) {
			return &p;
		}
	}
	return free;
}

bool KnownSystems::Add(const PublicKey& system, std::span<const char> name, const Address& at, uint64_t paired_s, const PublicKey* instead, Error& error) {
	KnownDevices next = m_systems;
	const bool   other = instead != nullptr && !(*instead == system) && next.Remove(*instead);
	if (!next.Add(system, name, paired_s, error) || !next.Store(m_folder / SYSTEMS_FILE, error)) {
		return false;
	}
	m_systems = next;
	if (other) {
		FreePlace(*instead);
	}
	IsAt(system, at);
	return true;
}

void KnownSystems::Remove(const PublicKey& system) {
	Error ignored; // (then it is there again after the next start, and can be removed again)
	if (!m_systems.Remove(system)) {
		return;
	}
	m_systems.Store(m_folder / SYSTEMS_FILE, ignored);
	FreePlace(system);
	StorePlaces();
}

void KnownSystems::FreePlace(const PublicKey& system) {
	for (auto& p: m_places) {
		p = p.system == system ? Place {} : p;
	}
}

void KnownSystems::Seen(const PublicKey& system, uint64_t seen_s) {
	Error ignored; // then the file has an older time
	if (m_systems.Seen(system, seen_s)) {
		m_systems.Store(m_folder / SYSTEMS_FILE, ignored);
	}
}

void KnownSystems::IsAt(const PublicKey& system, const Address& at) {
	if (Find(system) != nullptr && (!(PlaceOf(system) == at) || RefusedAt(system).family != Family::None)) {
		*FindPlace(system) = {system, at, {}};
		StorePlaces();
	}
}

void KnownSystems::Refused(const PublicKey& system, const Address& at) {
	if (Find(system) == nullptr || RefusedAt(system) == at) {
		return;
	}
	const Address last = PlaceOf(system);
	*FindPlace(system) = {system, last.family != Family::None ? last : at, at}; // (one with neither is a free place)
	StorePlaces();
}

} // namespace KytyLink
