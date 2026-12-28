#include "session/announcer.h"

#include "protocol/clock.h"
#include "session/line.h"
#include "transport/codeExchange.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <sodium.h>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t LOOK_US      = 15000000; // at the networks
constexpr uint64_t WAIT_US      = 250000;   // for End
constexpr uint64_t SECOND_US    = 1000000;
constexpr int      MOST_FOR_ONE = 5;        // answers in a second to one address
constexpr size_t   MOST_PLACES  = 16;
constexpr int      MOST_AT_ONCE = 64; // packets of one network, before the others have their turn

// RFC 6762, 6: so that not all answer at once.
uint64_t SoonUs() {
	return 20000 + randombytes_uniform(100000);
}

} // namespace

bool Announcer::Begin(const AnnouncerSettings& settings, Error& error) {
	End();
	if (settings.port == 0 || !CryptoReady(error)) {
		error.Set("there is no door to tell of");
		return false;
	}
	m_settings  = settings;
	m_said      = {.name = settings.name, .port = settings.port};
	m_said.mark = MarkOf(settings.key);
	m_over      = false;
	m_asked = m_answered = m_networks = 0;
	if (settings.only.family != Family::None && !m_only.OpenAt(settings.only, error)) {
		return false;
	}
	m_local = m_only.Local();
	if (!m_thread.Start<&Announcer::Run>(*this, "link announcer")) {
		error.Set("the system has no thread for it");
		return false;
	}
	return true;
}

void Announcer::End() {
	m_over = true;
	m_thread.Join();
	m_only.Close();
}

// The networks as they are now. Where something changed it begins anew: a socket of a card that was away hears nothing any more.
void Announcer::Look(uint64_t now_us) {
	if (m_settings.only.family != Family::None) {
		if (m_places.empty()) {
			auto& place   = m_places.emplace_back();
			place.network = {.index = 0, .loopback = true, .own = {{m_settings.only, 0}}};
			place.socket  = std::move(m_only);
			place.due     = NEVER;
		}
		return;
	}
	auto       now  = Networks(m_settings.loopback);
	const auto door = [&](const Address& a) { return std::any_of(m_settings.doors.begin(), m_settings.doors.end(), [&](const Address& d) { return d.IsSameMachine(a); }); };
	if (m_settings.doors != decltype(m_settings.doors) {}) { // who is in none of these networks would be sent to an address where nobody listens
		for (auto& network: now) {
			std::erase_if(network.own, [&](const auto& own) { return !door(own.address); });
		}
		std::erase_if(now, [](const auto& network) { return network.own.empty(); });
	}
	if (now == m_seen && !m_missing) {
		return;
	}
	std::vector<Place> places;
	m_missing = false;
	for (const auto& network: now) {
		for (const Family family: {Family::V4, Family::V6}) {
			if (!network.Has(family) || places.size() == MOST_PLACES) {
				continue;
			}
			const auto same = std::find_if(m_places.begin(), m_places.end(), [&](const Place& p) { return p.socket.IsOpen() && p.network == network && p.socket.Local().family == family; });
			if (same != m_places.end()) {
				places.push_back(std::move(*same));
				continue;
			}
			Place place {.network = network, .socket = {}, .records = DnsAsked::Pointer, .due = now_us + SoonUs(), .said = 0};
			Error ignored; // (it is tried again)
			if (place.socket.OpenToAnswer(network, GroupSocket::FindingGroup(family, m_settings.group_port), ignored)) {
				places.push_back(std::move(place)); // and says there that it has come
			} else {
				m_missing = true;
			}
		}
	}
	m_places   = std::move(places);
	m_seen     = std::move(now);
	m_networks = static_cast<uint32_t>(m_places.size());
}

void Announcer::Answer(Place& place, DnsTo to, const DnsAsked& asked, const Address* one) {
	std::array<uint8_t, MOST_DNS_BYTES>   out;
	std::array<DnsPlace, MOST_DNS_PLACES> places;
	size_t                                count = 0;
	for (const auto& own: place.network.own) {
		if (count < places.size()) {
			places[count++] = {own.address.bytes, own.address.family == Family::V6};
		}
	}
	const size_t size   = WriteAnswer(to, asked, m_said, std::span<const DnsPlace>(places).first(count), out);
	const auto   packet = std::span<const uint8_t>(out).first(size);
	if (size != 0 && (one != nullptr ? place.socket.SendTo(packet, *one) : place.socket.SendToGroup(packet))) {
		m_answered++;
	}
}

void Announcer::Take(Place& place, uint64_t now_us) {
	std::array<uint8_t, MOST_DNS_BYTES> in;
	for (int i = 0; i < MOST_AT_ONCE; i++) {
		Address      from;
		const size_t size = place.socket.Receive(in, from);
		if (size == 0) {
			return;
		}
		const auto asked = ReadQuestion(std::span<const uint8_t>(in).first(size), m_said.mark);
		if (asked.records == 0 || !place.network.IsIn(from)) {
			continue;
		}
		m_asked++;
		if (from.port == m_settings.group_port) { // it hears the group. Once in a second is enough for all who do
			place.records |= asked.records;
			place.due = std::min(place.due, std::max(now_us + SoonUs(), place.said + SECOND_US));
			continue;
		}
		if (now_us >= m_second + SECOND_US) {
			m_second      = now_us;
			m_this_second = 0;
		}
		const auto answered = std::span(m_answered_to).first(m_this_second);
		const auto had      = std::count_if(answered.begin(), answered.end(), [&](const Address& a) { return a.IsSameMachine(from); });
		if (m_this_second < m_answered_to.size() && had < MOST_FOR_ONE) {
			m_answered_to[m_this_second++] = from;
			Answer(place, DnsTo::One, asked, &from); // (at once: the answer goes to one alone, and a firewall may not wait long for it)
		}
	}
}

void Announcer::Run() {
	Sleeper  sleeper;
	uint64_t look_at = 0;
	while (!m_over) {
		uint64_t now = NowUs();
		if (now >= look_at) {
			Look(now);
			look_at = now + LOOK_US;
		}
		uint64_t                                until = std::min(now + WAIT_US, look_at);
		std::array<System::Socket, MOST_PLACES> sockets;
		std::array<bool, MOST_PLACES>           ready = {};
		const size_t                            count = m_places.size();
		for (size_t i = 0; i < count; i++) {
			sockets[i] = m_places[i].socket.Raw();
			until      = std::min(until, m_places[i].due);
		}
		if (count == 0) {
			sleeper.Until(until);
			continue;
		}
		System::WaitForAny(std::span(sockets).first(count), std::span(ready).first(count), until);
		now = NowUs();
		for (size_t i = 0; i < count; i++) {
			auto& place = m_places[i];
			if (ready[i]) {
				Take(place, now);
			}
			if (now >= place.due) {
				Answer(place, DnsTo::All, {.records = std::exchange(place.records, uint8_t {0}), .id = 0, .question = {}}, nullptr);
				// The first word is said twice (8.3): it may be lost.
				place.records = place.said == 0 ? DnsAsked::Pointer : 0;
				place.due     = place.said == 0 ? now + SECOND_US : NEVER;
				place.said    = now;
			}
		}
	}
	for (auto& place: m_places) {
		if (m_settings.only.family == Family::None) {
			Answer(place, DnsTo::Bye, {}, nullptr);
		}
	}
	m_places.clear();
	m_seen.clear();
	m_networks = 0;
}

} // namespace KytyLink
