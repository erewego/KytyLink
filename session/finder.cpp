#include "session/finder.h"

#include "transport/sleeper.h"

#include <algorithm>
#include <chrono>
#include <sodium.h>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t FIRST_US     = 2000000; // between the first two questions
constexpr uint64_t MOST_US      = 30000000;
constexpr uint64_t MISSED_US    = 2000000; // after a question that one did not answer
constexpr uint64_t LISTEN_US    = 1500000; // after each question: who is there answers within a tenth of a second
constexpr uint64_t LOOK_US      = 100000;  // for End
constexpr uint32_t MOST_MISSED  = 3;
constexpr uint32_t SURE_ROUNDS  = 2; // so many questions, before "there is none" may be said
constexpr size_t   MOST_PLACES  = 16;
constexpr int      MOST_AT_ONCE = 64; // packets of one network, before the others have their turn

} // namespace

bool Finder::Begin(const FinderSettings& settings, Error& error) {
	End();
	if (!CryptoReady(error)) {
		return false;
	}
	m_settings  = settings;
	m_over      = false;
	m_searching = true;
	m_anew      = false;
	m_rests     = false;
	if (!m_thread.Start<&Finder::Run>(*this, "link finder")) {
		error.Set("the system has no thread for it");
		m_searching = false;
		return false;
	}
	return true;
}

void Finder::End() {
	{
		const std::lock_guard lock(m_mutex);
		m_over = true;
	}
	m_changed.notify_all();
	m_thread.Join();
	m_seen.clear();
	m_searching = false;
}

void Finder::Know(Known known) {
	const std::lock_guard lock(m_mutex);
	m_known = std::move(known);
}

void Finder::AskNow() {
	{
		const std::lock_guard lock(m_mutex);
		m_anew = true;
	}
	m_changed.notify_all();
}

void Finder::Rest(bool rests) {
	{
		const std::lock_guard lock(m_mutex);
		m_anew  = m_anew || (m_rests && !rests);
		m_rests = rests;
	}
	m_changed.notify_all();
}

std::vector<FoundHost> Finder::Found() const {
	const std::lock_guard  lock(m_mutex);
	std::vector<FoundHost> all;
	all.reserve(m_seen.size());
	for (const auto& s: m_seen) {
		all.push_back(s.host);
	}
	return all;
}

// ---- Its own thread

void Finder::Take(const HostSaid& said, const Address& from) {
	const std::lock_guard lock(m_mutex);
	FoundHost             host {.mark = said.mark, .name = said.name, .at = from, .version = said.version};
	host.at.port     = said.port;
	const auto known = [&](const HostMark& mark) { return std::find_if(m_known.begin(), m_known.end(), [&](const auto& k) { return k.first == mark; }); };
	const auto wants = known(host.mark);
	auto       at    = std::find_if(m_seen.begin(), m_seen.end(), [&](const Seen& s) { return s.host.mark == host.mark; });
	const auto there = std::count_if(m_seen.begin(), m_seen.end(), [&](const Seen& s) { return s.host.at.IsSameMachine(from) && known(s.host.mark) == m_known.end(); });
	const bool stays = at != m_seen.end() && at->host.at.IsSameMachine(from);
	if (!stays && wants == m_known.end() && there >= MOST_FOR_ONE) {
		return;
	}
	if (at == m_seen.end()) {
		if (m_seen.size() == MOST_HOSTS) {
			at = wants == m_known.end() ? at : std::find_if(m_seen.begin(), m_seen.end(), [&](const Seen& s) { return known(s.host.mark) == m_known.end(); });
			if (at == m_seen.end()) {
				return;
			}
			m_seen.erase(at);
		}
		m_seen.push_back({.host = host, .answered = m_round, .from_at = m_round});
		return;
	}
	// One that answers from several addresses stays at that which it had, for as long as it answers from there.
	const bool was_here = wants != m_known.end() && wants->second == host.at;
	at->answered        = m_round;
	if (host.at == at->host.at || was_here || at->from_at + 1 < m_round) {
		at->host    = host;
		at->from_at = m_round;
	}
}

// Asks once and listens for a while.
void Finder::Round() {
	struct Place {
		Network     network;
		GroupSocket socket;
	};
	std::vector<Place>                  places;
	std::array<uint8_t, MOST_DNS_BYTES> packet;
	Error                               ignored;
	const auto                          id       = static_cast<uint16_t>(randombytes_uniform(65536));
	const size_t                        size     = WriteQuestion(id, packet);
	const auto                          question = std::span<const uint8_t>(packet).first(size);
	const bool                          one      = m_settings.only.family != Family::None;
	if (one) {
		auto& place = places.emplace_back();
		if (!place.socket.OpenAt(Address::Loopback(m_settings.only.family, 0), ignored) || !place.socket.SendTo(question, m_settings.only)) {
			return;
		}
	} else {
		for (auto& network: Networks(m_settings.loopback)) {
			for (const Family family: {Family::V4, Family::V6}) {
				Place place {.network = network, .socket = {}};
				if (places.size() < MOST_PLACES && network.Has(family) &&
				    place.socket.OpenToAsk(network, GroupSocket::FindingGroup(family, m_settings.group_port), ignored) && place.socket.SendToGroup(question)) {
					places.push_back(std::move(place));
				}
			}
		}
	}
	std::array<System::Socket, MOST_PLACES> sockets;
	std::array<bool, MOST_PLACES>           ready = {};
	for (size_t i = 0; i < places.size(); i++) {
		sockets[i] = places[i].socket.Raw();
	}
	for (const uint64_t until = NowUs() + LISTEN_US; !m_over && !places.empty() && NowUs() < until;) {
		if (!System::WaitForAny(std::span(sockets).first(places.size()), std::span(ready).first(places.size()), std::min(until, NowUs() + LOOK_US))) {
			continue;
		}
		for (size_t i = 0; i < places.size(); i++) {
			Address  from;
			HostSaid said;
			for (int n = 0; ready[i] && n < MOST_AT_ONCE; n++) {
				const size_t got = places[i].socket.Receive(packet, from);
				if (got == 0) {
					break;
				}
				const bool right = one ? from == m_settings.only : from.port == m_settings.group_port && places[i].network.IsIn(from); // RFC 6762, 6 and 11
				if (right && ReadAnswer(std::span<const uint8_t>(packet).first(got), id, said)) {
					Take(said, from);
				}
			}
		}
	}
}

// After a round. True: one of those that were there did not answer.
bool Finder::Count() {
	const std::lock_guard lock(m_mutex);
	const bool            missed = std::any_of(m_seen.begin(), m_seen.end(), [&](const Seen& s) { return s.answered != m_round; });
	std::erase_if(m_seen, [&](const Seen& s) { return s.answered + MOST_MISSED <= m_round; });
	return missed;
}

void Finder::Run() {
	uint64_t pause = FIRST_US;
	uint32_t round = 0; // since it was asked to begin
	while (!m_over) {
		{
			std::unique_lock lock(m_mutex);
			m_changed.wait(lock, [&] { return m_over || !m_rests; });
			if (m_over) {
				break;
			}
			if (std::exchange(m_anew, false)) {
				pause       = FIRST_US;
				round       = 0;
				m_searching = true;
			}
			m_round++;
		}
		const uint64_t began = NowUs();
		Round();
		const bool missed   = Count();
		m_searching         = ++round < SURE_ROUNDS;
		const uint64_t next = began + (missed ? MISSED_US : pause);
		pause               = missed ? pause : std::min(pause * 2, MOST_US);
		std::unique_lock lock(m_mutex);
		const uint64_t   now = NowUs();
		m_changed.wait_for(lock, std::chrono::microseconds(next - std::min(now, next)), [&] { return m_over || m_anew; });
	}
}

} // namespace KytyLink
