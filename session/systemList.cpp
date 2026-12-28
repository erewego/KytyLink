#include "session/systemList.h"

#include "protocol/text.h"
#include "session/calendar.h"

#include <algorithm>
#include <utility>

namespace KytyLink {

namespace {

std::span<const char> UpToZero(std::span<const char> text) {
	return text.first(static_cast<size_t>(std::find(text.begin(), text.end(), '\0') - text.begin()));
}

} // namespace

bool SystemList::Begin(const std::filesystem::path& folder, const FinderSettings* finding, Error& error) {
	End();
	if (!m_known.Load(folder, error)) {
		return false;
	}
	KnowThem();
	m_finds = finding != nullptr && m_finder.Begin(*finding, error);
	return finding == nullptr || m_finds;
}

void SystemList::End() {
	m_pairing.Stop();
	m_finder.End();
	m_typed.clear();
	m_found.clear();
	m_pairs.clear();
	m_finds = false;
}

// After each change of the list.
void SystemList::KnowThem() {
	Finder::Known known;
	m_marks.clear();
	for (const auto& k: m_known.All()) {
		m_marks.push_back({k.key, MarkOf(k.key)});
		known.emplace_back(m_marks.back().mark, m_known.PlaceOf(k.key));
	}
	m_finder.Know(std::move(known));
}

std::string SystemList::IdOf(const Marked& system) const {
	const auto at = std::find_if(m_typed.begin(), m_typed.end(), [&](const Typed& t) { return t.key && *t.key == system.key; });
	return at != m_typed.end() ? at->id : system.mark.data();
}

const SystemList::Marked* SystemList::FindKnown(const std::string& id) const {
	const auto at = std::find_if(m_marks.begin(), m_marks.end(), [&](const Marked& m) { return IdOf(m) == id; });
	return at != m_marks.end() ? &*at : nullptr;
}

SystemList::Typed* SystemList::FindTyped(const std::string& id) {
	const auto at = std::find_if(m_typed.begin(), m_typed.end(), [&](const Typed& t) { return t.id == id; });
	return at != m_typed.end() ? &*at : nullptr;
}

const FoundHost* SystemList::FindFound(std::string_view mark) const {
	const auto at = std::find_if(m_found.begin(), m_found.end(), [&](const FoundHost& f) { return mark == f.mark.data(); });
	return at != m_found.end() ? &*at : nullptr;
}

Address SystemList::PlaceOf(const std::string& id) const {
	const Marked* known = FindKnown(id);
	if (const FoundHost* here = FindFound(known != nullptr ? known->mark.data() : id); here != nullptr) {
		return here->at;
	}
	if (known != nullptr) {
		return m_known.PlaceOf(known->key);
	}
	const auto typed = std::find_if(m_typed.begin(), m_typed.end(), [&](const Typed& t) { return t.id == id; });
	return typed != m_typed.end() ? typed->at : Address {};
}

SystemList::Trouble SystemList::Follow(AppState& state) {
	Trouble    trouble;
	const auto pairing = m_pairing.Status();
	if (pairing.paired && !m_pairs.empty()) {
		Error         error;
		const Marked* before = FindKnown(m_pairs); // it may have another key now
		if (m_known.Add(pairing.host, UpToZero(pairing.name), pairing.at, WallSeconds(), before != nullptr ? &before->key : nullptr, error)) {
			// It keeps the id under which the player has picked it.
			std::erase_if(m_typed, [&](const Typed& t) { return t.id == m_pairs || (t.key && *t.key == pairing.host); });
			m_typed.push_back({.id = m_pairs, .at = pairing.at, .name = pairing.name.data(), .key = pairing.host});
			KnowThem();
		} else {
			trouble = {Problem::NotStarted, "Not stored"};
		}
		m_pairs.clear();
		m_pairing.Stop();
	} else if (pairing.problem != Problem::None) {
		trouble = {pairing.problem, pairing.note};
		m_pairing.Stop();
	}
	m_broken = m_broken || trouble.problem != Problem::None;
	if (!m_broken) { // else None would say that the code was right
		state.pairing     = pairing.step;
		state.wrong_codes = pairing.wrong_codes;
		state.locked_s    = pairing.step == PairingStep::TooManyTries ? pairing.wait_s : 0;
	}
	state.searching   = m_finder.Searching();
	m_found           = m_finder.Found();

	state.systems.clear();
	const uint64_t today = WallSeconds();
	const auto     place = [](const Address& at) { return at.family != Family::None ? std::string(ShortAddressText(at).data()) : std::string(); };
	for (const auto& k: m_marks) {
		const std::string id    = IdOf(k);
		Typed*            typed = FindTyped(id);
		bool              here  = FindFound(k.mark.data()) != nullptr;
		int               days  = DaysBetween(m_known.Find(k.key)->seen_s, today);
		if (days != 0 && DaysBetween(today, today) == 0 && (here || (state.link == LinkStep::Connected && state.system == id))) { // the list tells days: that is one write in each
			m_known.Seen(k.key, today);
			days = 0;
		}
		if (const Address refused = m_known.RefusedAt(k.key); refused.family != Family::None && here && !(FindFound(k.mark.data())->at == refused)) {
			m_known.Refused(k.key, {}); // that was not it
		}
		if (typed != nullptr) {
			typed->found = typed->found || here;
			here         = here || !typed->found;
		}
		state.systems.push_back({.id = id, .name = m_known.Find(k.key)->name.data(), .paired = true, .here = !m_finds || here, .used_by = {},
		                         .unpaired_there = m_known.RefusedAt(k.key).family != Family::None, .last_seen_days = days, .address = place(PlaceOf(id))});
	}
	for (const auto& t: m_typed) {
		if (!t.key) {
			state.systems.push_back({.id = t.id, .name = t.name, .paired = false, .here = true, .used_by = {}, .address = place(t.at)});
		}
	}
	for (const auto& f: m_found) {
		const bool known = std::any_of(m_marks.begin(), m_marks.end(), [&](const Marked& k) { return k.mark == f.mark; });
		const bool typed = std::any_of(m_typed.begin(), m_typed.end(), [&](const Typed& t) { return !t.key && t.at == f.at; });
		if (!known && !typed) {
			PairingName name;
			StrangersName(f.name, name); // the page on which the code is typed says it
			state.systems.push_back({.id = f.mark.data(), .name = name.data(), .paired = false, .here = true, .used_by = {}, .address = place(f.at)});
		}
	}
	return trouble;
}

std::string SystemList::FindAt(const Address& at) {
	for (const auto& k: m_marks) {
		if (const std::string id = IdOf(k); PlaceOf(id) == at) {
			return id;
		}
	}
	for (const auto& f: m_found) {
		if (f.at == at) {
			return f.mark.data();
		}
	}
	std::string id   = AddressText(at).data();
	Typed*      same = FindTyped(id);
	while (same != nullptr && same->key) { // a system that was paired there and is elsewhere now has that id
		id += '\'';
		same = FindTyped(id);
	}
	if (same != nullptr) {
		return id;
	}
	if (m_typed.size() == MOST_TYPED) {
		m_typed.erase(m_typed.begin() + (m_typed.front().id == m_pairs ? 1 : 0));
	}
	m_typed.push_back({.id = id, .at = at, .name = ShortAddressText(at).data(), .key = {}});
	return id;
}

void SystemList::AskForCode(const std::string& system) {
	m_pairs  = system;
	m_broken = false;
	m_pairing.Ask(PlaceOf(system), m_known.Own());
}

void SystemList::StopPairing() {
	m_pairs.clear();
	m_broken = false;
	m_pairing.Stop();
}

void SystemList::Unpair(const std::string& system) {
	const Marked* known = FindKnown(system);
	if (known == nullptr) {
		return;
	}
	const PublicKey key = known->key;
	const Address   at  = PlaceOf(system);
	if (at.family != Family::None && !(m_known.RefusedAt(key) == at)) { // else it has done so already
		m_pairing.SayUnpaired(at, m_known.Own(), key);
	}
	std::erase_if(m_typed, [&](const Typed& t) { return t.id == system || (t.key && *t.key == key); });
	m_known.Remove(key);
	KnowThem();
}

bool SystemList::WayTo(const std::string& system, Address& at, Introduction& by) const {
	const Marked* known = FindKnown(system);
	if (known == nullptr) {
		return false;
	}
	at = PlaceOf(system);
	by = {m_known.Own(), known->key};
	return true;
}

void SystemList::Worked(const std::string& system, const Address& at) {
	if (const Marked* known = FindKnown(system); known != nullptr) {
		m_known.IsAt(known->key, at);
		KnowThem();
	}
}

Problem SystemList::Refused(const std::string& system, const Address& at, Problem problem) {
	const Marked* known = FindKnown(system);
	if (known == nullptr) {
		return problem;
	}
	m_known.Refused(known->key, at);
	const FoundHost* it    = FindFound(known->mark.data());
	const bool       other = (it == nullptr || !(it->at == at)) && std::any_of(m_found.begin(), m_found.end(), [&](const FoundHost& f) { return f.at == at; });
	return problem == Problem::OtherKey && other ? Problem::OtherKey : Problem::Unpaired;
}

} // namespace KytyLink
