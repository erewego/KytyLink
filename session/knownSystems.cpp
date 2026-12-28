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
constexpr size_t      MOST_LINE   = KEY_BYTES * 2 + 1 + 80 + 1; // AddressText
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
	while (!text.empty()) { // "KEY ADDRESS". What is wrong is as if it were not there
		const std::string line(text.substr(0, text.find('\n')));
		text.remove_prefix(std::min(line.size() + 1, text.size()));
		PublicKey system;
		Address   at;
		if (line.size() > HEX_DIGITS + 1 && line[HEX_DIGITS] == ' ' && ReadKey(std::span(line).first(HEX_DIGITS), system) && Find(system) != nullptr &&
		    ReadAddress(line.c_str() + HEX_DIGITS + 1, at)) {
			for (auto& p: m_places) {
				if (p.at.family == Family::None || p.system == system) {
					p = {system, at};
					break;
				}
			}
		}
	}
	return true;
}

void KnownSystems::StorePlaces() const {
	std::string text;
	for (const auto& p: m_places) {
		if (p.at.family != Family::None) {
			text += std::string(TextOf(p.system).data()) + ' ' + AddressText(p.at).data() + '\n';
		}
	}
	Error ignored; // the next start has to look for them
	WriteOwnFile(m_folder / PLACES_FILE, {reinterpret_cast<const uint8_t*>(text.data()), text.size()}, true, ignored);
}

Address KnownSystems::PlaceOf(const PublicKey& system) const {
	const auto at = std::find_if(m_places.begin(), m_places.end(), [&](const Place& p) { return p.at.family != Family::None && p.system == system; });
	return at != m_places.end() ? at->at : Address {};
}

bool KnownSystems::Add(const PublicKey& system, std::span<const char> name, const Address& at, uint64_t paired_s, Error& error) {
	KnownDevices next = m_systems;
	if (!next.Add(system, name, paired_s, error) || !next.Store(m_folder / SYSTEMS_FILE, error)) {
		return false;
	}
	m_systems = next;
	IsAt(system, at);
	return true;
}

void KnownSystems::Remove(const PublicKey& system) {
	Error ignored; // (then it is there again after the next start, and can be removed again)
	if (!m_systems.Remove(system)) {
		return;
	}
	m_systems.Store(m_folder / SYSTEMS_FILE, ignored);
	for (auto& p: m_places) {
		p = p.system == system ? Place {} : p;
	}
	StorePlaces();
}

void KnownSystems::Seen(const PublicKey& system, uint64_t seen_s) {
	Error ignored; // then the file has an older time
	if (m_systems.Seen(system, seen_s)) {
		m_systems.Store(m_folder / SYSTEMS_FILE, ignored);
	}
}

void KnownSystems::IsAt(const PublicKey& system, const Address& at) {
	if (Find(system) == nullptr || PlaceOf(system) == at) {
		return;
	}
	Place* place = nullptr;
	for (auto& p: m_places) {
		const bool same = p.at.family != Family::None && p.system == system;
		place           = same || (place == nullptr && p.at.family == Family::None) ? &p : place;
		if (same) {
			break;
		}
	}
	if (place != nullptr) { // there are as many as systems
		*place = {system, at};
		StorePlaces();
	}
}

} // namespace KytyLink
