#ifndef KYTYLINK_TESTS_MADE_UP_NETWORK_H_
#define KYTYLINK_TESTS_MADE_UP_NETWORK_H_

#include "protocol/clock.h"
#include "protocol/datagram.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <queue>
#include <span>
#include <vector>

// One direction of a network, in simulated time: a limited rate with a queue in front, a delay, unrest, loss singly and in
// runs, disorder, doubling and clumps. The same seed gives the same network on every compiler.
class Dice {
public:
	explicit Dice(uint64_t seed): m_state(seed) {}
	uint64_t Next() {
		uint64_t z = (m_state += 0x9e3779b97f4a7c15ull);
		z          = (z ^ (z >> 30u)) * 0xbf58476d1ce4e5b9ull;
		z          = (z ^ (z >> 27u)) * 0x94d049bb133111ebull;
		return z ^ (z >> 31u);
	}
	uint32_t Below(uint32_t n) { return n == 0 ? 0 : static_cast<uint32_t>(Next() % n); }
	bool     Happens(double share) { return static_cast<double>(Next() >> 11u) / 9007199254740992.0 < share; }

private:
	uint64_t m_state;
};

struct NetworkSettings {
	double   mbit        = 0;       // 0: no limit
	size_t   queue_bytes = 1000000; // what does not fit is lost
	uint32_t delay_us    = 1500;
	uint32_t unrest_us   = 0;   // up to so much more, order kept
	double   lost_single = 0;   // share of datagrams
	double   lost_runs   = 0;   // share lost in runs
	uint32_t run         = 30;  // their mean length; half to one and a half times that
	double   disorder    = 0;   // share that comes up to disorder_us later than its place
	uint32_t disorder_us = 0;
	double   doubled     = 0;
	uint32_t longer_us   = 0;   // the way is so much longer for longer_ms of each second, from 5 ms after its beginning on
	uint32_t longer_ms   = 0;
	uint32_t clump_us    = 0;   // what comes is handed over only every so often, as a radio that sleeps in between does
};

class MadeUpNetwork {
public:
	static constexpr size_t WIRE_BYTES = 28; // IPv4 and UDP around each datagram

	MadeUpNetwork(const NetworkSettings& settings, uint64_t seed): settings(settings), m_dice(seed) {}

	NetworkSettings settings;
	bool            dark = false; // everything is lost

	uint64_t sent = 0, lost = 0, overflowed = 0;

	void Send(uint64_t now_us, std::span<const uint8_t> datagram) {
		sent++;
		const uint64_t now_ns = now_us * 1000;
		if (m_run == 0 && settings.lost_runs > 0 && m_dice.Happens(settings.lost_runs / (settings.run * (1 - settings.lost_runs)))) {
			m_run = settings.run / 2 + m_dice.Below(settings.run + 1);
		}
		const bool in_run = m_run != 0;
		m_run -= in_run ? 1 : 0;
		uint64_t out_ns = now_ns;
		if (settings.mbit > 0) {
			const double   ns_per_byte = 8000.0 / settings.mbit;
			const uint64_t start       = std::max(now_ns, m_free_ns);
			if (static_cast<double>(start - now_ns) / ns_per_byte > static_cast<double>(settings.queue_bytes)) {
				overflowed++;
				lost++;
				return;
			}
			m_free_ns = start + static_cast<uint64_t>(static_cast<double>(datagram.size() + WIRE_BYTES) * ns_per_byte);
			out_ns    = m_free_ns;
		}
		if (dark || in_run || m_dice.Happens(settings.lost_single)) { // in the air: it took its time all the same
			lost++;
			return;
		}
		const uint32_t longer = (now_us + 995000) % 1000000 < settings.longer_ms * uint64_t {1000} ? settings.longer_us : 0;
		uint64_t at_ns = std::max(m_last_ns, out_ns + (settings.delay_us + longer + static_cast<uint64_t>(m_dice.Below(settings.unrest_us + 1))) * 1000);
		m_last_ns      = at_ns;
		if (settings.clump_us != 0) {
			const uint64_t clump_ns = settings.clump_us * uint64_t {1000};
			at_ns                   = (at_ns + clump_ns - 1) / clump_ns * clump_ns;
		}
		if (m_dice.Happens(settings.disorder)) {
			at_ns += static_cast<uint64_t>(m_dice.Below(settings.disorder_us + 1)) * 1000;
		}
		Put(at_ns, datagram);
		if (m_dice.Happens(settings.doubled)) {
			Put(at_ns + static_cast<uint64_t>(m_dice.Below(2000)) * 1000, datagram);
		}
	}

	[[nodiscard]] uint64_t NextAt() const { return m_way.empty() ? KytyLink::NEVER : (m_way.top().at_ns + 999) / 1000; }

	// The next one that is there by now. Empty: none.
	std::span<uint8_t> Arrive(uint64_t now_us, std::array<uint8_t, KytyLink::MAX_DATAGRAM>& into) {
		if (NextAt() > now_us) {
			return {};
		}
		const uint32_t place = m_way.top().place;
		m_way.pop();
		const auto& one = m_store[place];
		std::memcpy(into.data(), one.bytes.data(), one.size);
		m_free.push_back(place);
		return std::span<uint8_t>(into).first(one.size);
	}

private:
	struct Stored {
		size_t                                      size = 0;
		std::array<uint8_t, KytyLink::MAX_DATAGRAM> bytes;
	};
	struct OnTheWay {
		uint64_t at_ns;
		uint64_t order;
		uint32_t place;
		bool     operator<(const OnTheWay& b) const { return at_ns != b.at_ns ? at_ns > b.at_ns : order > b.order; }
	};

	void Put(uint64_t at_ns, std::span<const uint8_t> datagram) {
		uint32_t place = 0;
		if (m_free.empty()) {
			place = static_cast<uint32_t>(m_store.size());
			m_store.emplace_back();
		} else {
			place = m_free.back();
			m_free.pop_back();
		}
		m_store[place].size = datagram.size();
		std::memcpy(m_store[place].bytes.data(), datagram.data(), datagram.size());
		m_way.push({at_ns, m_order++, place});
	}

	Dice                          m_dice;
	std::priority_queue<OnTheWay> m_way;
	std::vector<Stored>           m_store;
	std::vector<uint32_t>         m_free;
	uint64_t                      m_free_ns = 0;
	uint64_t                      m_last_ns = 0;
	uint64_t                      m_order   = 0;
	uint32_t                      m_run     = 0;
};

#endif // KYTYLINK_TESTS_MADE_UP_NETWORK_H_
