#ifndef KYTYLINK_TESTS_RELAY_H_
#define KYTYLINK_TESTS_RELAY_H_

#include "protocol/datagram.h"
#include "transport/datagramBatch.h"
#include "transport/sleeper.h"
#include "transport/system.h"
#include "transport/udpSocket.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <thread>
#include <utility>
#include <vector>

// A network between the two ends that can be made bad. To the app it is the host at 127.0.0.2, to the host it is an app at 127.0.0.3; the host
// takes its datagrams at the number that this one has found free for itself. That says nothing of the host's address: at 127.0.0.1 each app on this machine has a port that the system chose, those of the
// tests beside this one too, and one of them may have that number. So the host is at Host(), where nobody is by himself. IPv4 only: IPv6 has one address for a machine itself.
class Relay {
public:
	// Any thread, at any time.
	std::atomic<uint32_t> lose {0};      // of 1000 datagrams so many are lost
	std::atomic<uint32_t> lose_run {1};  // so many in a row
	std::atomic<uint32_t> delay_us {0};  // each way, of datagrams
	std::atomic<uint32_t> uneven_us {0}; // and up to so much more, so that they overtake each other
	std::atomic<uint32_t> mbit {0};      // a second, so much passes to the app, and what waits longer than QUEUE_US for its turn is lost; 0: all of it
	std::atomic<size_t>   narrow {KytyLink::MAX_DATAGRAM}; // larger datagrams do not pass, as with a VPN in between
	std::atomic<bool>     no_datagrams {false}; // a firewall
	std::atomic<bool>     cut {false};          // nothing passes, and nobody is told: the cable is pulled

	~Relay() {
		m_over = true;
		if (m_thread.joinable()) {
			m_thread.join();
		}
		KytyLink::System::CloseSocket(m_door);
	}

	bool Listen(KytyLink::Error& error) {
		KytyLink::UdpSettings settings;
		settings.local = At(2, 0);
		m_door         = KytyLink::System::OpenSocket(true, KytyLink::Family::V4, error);
		if (!KytyLink::System::Bind(m_door, At(2, 0), error) || !KytyLink::System::BeginListening(m_door) || !m_datagrams.Open(settings, error)) {
			return false;
		}
		m_datagram_port = m_datagrams.Local().port;
		return true;
	}
	// Where the host listens for its app: an address of its own.
	static KytyLink::Address Host() { return At(4, 0); }
	[[nodiscard]] KytyLink::Address Door() const { return KytyLink::System::LocalAddress(m_door); }
	[[nodiscard]] uint16_t          DatagramPort() const { return m_datagram_port; }

	void Begin(const KytyLink::Address& host) {
		m_host   = host;
		m_thread = std::thread([this] { Run(); });
	}
	// All that is connected now is dead from here on, and neither end is told. What comes after it is not.
	void Vanish() { m_vanish = true; }

	[[nodiscard]] uint64_t Lost() const { return m_lost; }
	[[nodiscard]] uint64_t Passed() const { return m_passed; }
	// What the app has sent since the last call, by channel and kind, which stand in front of what is encrypted. That some of it was lost makes no difference.
	std::map<std::pair<KytyLink::Channel, uint8_t>, uint32_t> TakeFromApp() {
		const std::lock_guard lock(m_from_app_mutex);
		return std::exchange(m_from_app, {});
	}
	// So long has a datagram waited for this one's thread at most: what is left of that at the ends no reckoning takes away.
	[[nodiscard]] uint64_t LateUs() const { return m_late_us; }

private:
	static constexpr uint64_t QUEUE_US = 30000;

	struct Way { // one direction of a connection
		std::vector<uint8_t> waiting;
	};
	struct Pair {
		KytyLink::System::Socket app  = KytyLink::System::NO_SOCKET;
		KytyLink::System::Socket host = KytyLink::System::NO_SOCKET;
		Way                      to_host, to_app;
		bool                     dead = false;
	};
	struct Flow { // the datagrams of one app
		KytyLink::Address   app;
		KytyLink::UdpSocket host;
		bool                dead = false;
	};
	struct Datagram {
		Flow*                flow;
		bool                 to_host;
		std::vector<uint8_t> bytes;
	};

	static KytyLink::Address At(uint8_t last, uint16_t port) {
		auto a     = KytyLink::Address::Loopback(KytyLink::Family::V4, port);
		a.bytes[3] = last;
		return a;
	}

	// False: this direction is over, and all of it has passed.
	static bool Pump(KytyLink::System::Socket from, KytyLink::System::Socket to, Way& way) {
		namespace System = KytyLink::System;
		std::array<uint8_t, 65536> some;
		if (way.waiting.size() < 1u << 20u) {
			const auto got = System::Receive(from, some);
			if (got == 0 || (got < 0 && !System::WouldWait(System::LastCode()))) {
				if (way.waiting.empty()) {
					return false;
				}
			} else if (got > 0) {
				way.waiting.insert(way.waiting.end(), some.begin(), some.begin() + got);
			}
		}
		if (!way.waiting.empty()) {
			const auto sent = System::Send(to, way.waiting);
			if (sent < 0 && !System::WouldWait(System::LastCode())) {
				return false;
			}
			way.waiting.erase(way.waiting.begin(), way.waiting.begin() + std::max<ptrdiff_t>(sent, 0));
		}
		return true;
	}

	void Accept() {
		namespace System = KytyLink::System;
		KytyLink::Error   ignored;
		KytyLink::Address from;
		Pair              pair;
		if (!System::WaitFor(m_door, false, 0)) {
			return;
		}
		pair.app = System::Accept(m_door, from);
		if (pair.app == System::NO_SOCKET) {
			return;
		}
		pair.host = System::OpenSocket(true, KytyLink::Family::V4, ignored);
		System::SetUpConnection(pair.app);
		if (System::Bind(pair.host, At(3, 0), ignored)) {
			const int code = System::Connect(pair.host, m_host);
			if (code == 0 || (System::WouldWait(code) && System::WaitFor(pair.host, true, KytyLink::NowUs() + 1000000) && System::PendingCode(pair.host) == 0)) {
				System::SetUpConnection(pair.host);
				m_pairs.push_back(std::move(pair));
				return;
			}
		}
		System::CloseSocket(pair.host);
		System::CloseSocket(pair.app);
	}

	// When this machine had the datagram. This thread may have got round to it a good while later, on a busy machine or beside other tests: that is no property of the network that it plays, so all
	// that depends on time is reckoned from then on, and what should have gone out meanwhile goes out at once.
	uint64_t CameAt(uint64_t now, size_t i) {
		const uint64_t came = m_in.Came(i);
		const uint64_t late = came != 0 ? now - std::min(came, now) : 0;
		m_late_us           = std::max(m_late_us.load(), late);
		return now - late;
	}

	void Take(uint64_t came, Flow* flow, bool to_host, std::span<const uint8_t> bytes) {
		if (cut || no_datagrams || flow->dead || bytes.size() > narrow) {
			return;
		}
		if (m_run == 0 && m_random() % 1000 < lose / std::max(lose_run.load(), 1u)) {
			m_run = lose_run;
		}
		if (m_run != 0) {
			m_run--;
			m_lost++;
			return;
		}
		uint64_t out = came;
		if (const uint32_t most = mbit; most != 0 && !to_host) {
			m_free_ns = std::max(m_free_ns, came * 1000);
			if (m_free_ns > (came + QUEUE_US) * 1000) {
				m_lost++;
				return;
			}
			m_free_ns += bytes.size() * 8000 / most;
			out = m_free_ns / 1000;
		}
		m_passed++;
		const uint64_t due = out + delay_us + (uneven_us != 0 ? m_random() % uneven_us : 0);
		m_on_way.emplace(due, Datagram {flow, to_host, {bytes.begin(), bytes.end()}});
	}

	void Datagrams(uint64_t now) {
		KytyLink::Error ignored;
		do {
			m_datagrams.Receive(m_in, ignored);
			for (size_t i = 0; i < m_in.Count(); i++) {
				Flow* flow = nullptr;
				for (auto& f: m_flows) {
					flow = f->app == m_in.From(i) ? f.get() : flow;
				}
				if (flow == nullptr) {
					auto                  f = std::make_unique<Flow>();
					KytyLink::UdpSettings settings;
					settings.local = At(3, m_in.From(i).port);
					f->app         = m_in.From(i);
					auto host      = m_host;
					host.port      = m_datagram_port;
					if (!f->host.Open(settings, ignored) || !f->host.Connect(host, ignored)) {
						continue;
					}
					flow = m_flows.emplace_back(std::move(f)).get();
				}
				if (m_in[i].size() > 6) {
					const std::lock_guard lock(m_from_app_mutex);
					m_from_app[{static_cast<KytyLink::Channel>(m_in[i][5]), m_in[i][6]}]++;
				}
				Take(CameAt(now, i), flow, true, m_in[i]);
			}
		} while (m_in.Full());
		for (auto& f: m_flows) {
			do {
				f->host.Receive(m_in, ignored);
				for (size_t i = 0; i < m_in.Count(); i++) {
					Take(CameAt(now, i), f.get(), false, m_in[i]);
				}
			} while (m_in.Full());
		}
		while (!m_on_way.empty() && m_on_way.begin()->first <= now) {
			const auto& d = m_on_way.begin()->second;
			m_out.Clear();
			std::copy(d.bytes.begin(), d.bytes.end(), m_out.Next().begin());
			m_out.Add(d.bytes.size());
			if (d.to_host) {
				d.flow->host.Send(m_out, ignored);
			} else {
				m_datagrams.SendTo(&d.flow->app, m_out, ignored);
			}
			m_on_way.erase(m_on_way.begin());
		}
	}

	void Run() {
		namespace System = KytyLink::System;
		KytyLink::Sleeper sleeper;
		while (!m_over) {
			const uint64_t now = sleeper.Until(KytyLink::NowUs() + 200);
			if (m_vanish.exchange(false)) {
				for (auto& p: m_pairs) {
					p.dead = true;
				}
				for (auto& f: m_flows) {
					f->dead = true;
				}
			}
			if (cut) {
				continue;
			}
			Accept();
			for (auto p = m_pairs.begin(); p != m_pairs.end();) {
				if (!p->dead && (!Pump(p->app, p->host, p->to_host) || !Pump(p->host, p->app, p->to_app))) {
					System::CloseSocket(p->app);
					System::CloseSocket(p->host);
					p = m_pairs.erase(p);
				} else {
					++p;
				}
			}
			Datagrams(now);
		}
		for (auto& p: m_pairs) {
			System::CloseSocket(p.app);
			System::CloseSocket(p.host);
		}
	}
	KytyLink::System::Socket           m_door = KytyLink::System::NO_SOCKET;
	KytyLink::UdpSocket                m_datagrams;
	uint16_t                           m_datagram_port = 0;
	KytyLink::Address                  m_host;
	std::thread                        m_thread;
	std::atomic<bool>                  m_over {false};
	std::atomic<bool>                  m_vanish {false};
	std::atomic<uint64_t>              m_lost {0};
	std::atomic<uint64_t>              m_passed {0};
	std::atomic<uint64_t>              m_late_us {0};
	std::list<Pair>                    m_pairs;
	std::vector<std::unique_ptr<Flow>> m_flows;
	std::multimap<uint64_t, Datagram>  m_on_way;
	std::minstd_rand                   m_random;
	uint32_t                           m_run = 0;
	uint64_t                           m_free_ns = 0; // from then on the next one may go out
	std::mutex                         m_from_app_mutex;
	std::map<std::pair<KytyLink::Channel, uint8_t>, uint32_t> m_from_app;
	KytyLink::DatagramBatch            m_in;
	KytyLink::DatagramBatch            m_out;
};

#endif // KYTYLINK_TESTS_RELAY_H_
