#include "session/hostPairing.h"

#include "protocol/text.h"
#include "session/calendar.h"
#include "session/line.h"
#include "transport/controlWay.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <memory>
#include <new>
#include <sodium.h>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t PROOF_US   = 5000000; // from an app's share to its proof
constexpr uint64_t SWAP_US    = 2000000; // for the handshake and the two cards
constexpr uint64_t GOODBYE_US = 300000;
constexpr uint64_t SAVE_US    = 5000000; // until a file that could not be written is tried again: on Windows, while somebody reads it
constexpr uint64_t SECOND_US  = 1000000;

uint16_t Seconds(uint64_t us) {
	return static_cast<uint16_t>(std::min<uint64_t>((us + SECOND_US - 1) / SECOND_US, UINT16_MAX));
}

} // namespace

bool HostPairing::Begin(const PairingFiles& files, const char* name, PairingScreen& screen, Error& error) {
	const FileIs key = m_key.Load(files.key, error);
	if (key == FileIs::Unusable || (key == FileIs::NotThere && !(m_key.Make(error) && m_key.Store(files.key, error)))) {
		m_key = {};
		return false;
	}
	const std::lock_guard lock(m_mutex);
	if (m_devices.Load(files.devices, error) == FileIs::Unusable) {
		m_key = {};
		return false;
	}
	SetText(m_name, name);
	m_files  = files;
	m_screen = &screen;
	m_changes++;
	return true;
}

void HostPairing::GoOnFrom(uint32_t wrong_codes) {
	m_limits.GoOnFrom(wrong_codes);
	m_forgive = false;
	m_shut    = m_limits.AreTooMany();
}

// ---- Any thread

std::vector<PairedDevice> HostPairing::Devices() const {
	const std::lock_guard     lock(m_mutex);
	std::vector<PairedDevice> all;
	all.reserve(m_devices.All().size());
	for (const auto& device: m_devices.All()) {
		all.push_back({device, std::find(m_connected.begin(), m_connected.end(), device.key) != m_connected.end()});
	}
	return all;
}

bool HostPairing::IsKnown(const PublicKey& device) const {
	const std::lock_guard lock(m_mutex);
	return m_devices.Find(device) != nullptr;
}

// With m_file_mutex.
bool HostPairing::Store(const KnownDevices& devices, Error& error) {
	if (!devices.Store(m_files.devices, error)) {
		return false;
	}
	m_still_in_file = false; // whoever was taken off is not in `devices` either
	return true;
}

bool HostPairing::Remove(const PublicKey& device, Error& error) {
	const std::lock_guard file(m_file_mutex);
	KnownDevices          left;
	{
		const std::lock_guard lock(m_mutex);
		if (!m_devices.Remove(device)) {
			return false;
		}
		left = m_devices;
		m_changes++;
	}
	if (!Store(left, error)) {
		m_still_in_file = true;
		m_unsaved       = true; // Step tries it again
		return false;
	}
	return true;
}

void HostPairing::Left(const PublicKey& device) {
	{
		const std::lock_guard lock(m_mutex);
		if (const KnownDevice* known = m_devices.Find(device); known != nullptr) {
			m_left.push_back(*known);
			m_has_left = true;
		}
	}
	Error ignored; // (Remove)
	Remove(device, ignored);
}

void HostPairing::IsThere(const PublicKey& device, bool connected) {
	const std::lock_guard lock(m_mutex);
	if (const auto one = std::find(m_connected.begin(), m_connected.end(), device); connected) {
		m_connected.push_back(device);
	} else if (one != m_connected.end()) {
		m_connected.erase(one);
	}
	if (m_devices.Seen(device, WallSeconds())) { // else it was removed meanwhile
		m_unsaved = true;
	}
}

// ---- The door's thread

void HostPairing::Look() {
	m_asks = m_allowed && !m_shut && m_screen != nullptr;
	if (const uint32_t changes = m_changes; changes != m_seen) {
		const std::lock_guard lock(m_mutex);
		m_at_door = m_devices;
		m_seen    = changes;
	}
}

bool HostPairing::Save() {
	if (!m_unsaved.exchange(false)) {
		return true;
	}
	const std::lock_guard file(m_file_mutex);
	KnownDevices          all;
	{
		const std::lock_guard lock(m_mutex);
		all = m_devices;
	}
	Error ignored; // (IsRemovalSaved; else the file only has an older time until then)
	if (!Store(all, ignored)) {
		m_unsaved = true;
	}
	return !m_unsaved;
}

// Its few bytes always have room in the system: nobody says more than some hundred before the handshake.
void HostPairing::Say(TcpSocket& to, const PairingMessage& message) {
	std::array<uint8_t, MOST_PAIRING_BYTES> out;
	Error                                   ignored; // who is gone will not be missed: the next look at the connection says so
	to.Send(std::span<const uint8_t>(out).first(WritePairing(Side::Host, message, out)), 0, ignored);
}

void HostPairing::Take(Door::Asker asker, uint64_t now_us) {
	Look();
	if (!m_asks) { // since a moment ago: no answer, as from a door that knows it
		return;
	}
	const bool there = m_at != At::Nothing;
	if (const auto no = m_limits.MayAsk(asker.from, now_us); no || there) {
		const bool busy = there && !(no && no->why == NotNow::Shut); // (one that is locked hears that, for no code to come is his)
		Say(asker.connection, {.kind    = PairingKind::NotNow,
		                       .seconds = Seconds(busy ? m_until - std::min(now_us, m_until) : no->left_us),
		                       .why     = static_cast<uint8_t>(busy ? NotNow::Busy : no->why)});
		return;
	}
	PairingMessage shown {.kind = PairingKind::Shown, .name = m_name, .seconds = Seconds(PairingLimits::CODE_US)};
	randombytes_buf(shown.random.data(), shown.random.size());
	WritePairing(Side::Host, shown, m_shown);
	m_connection = std::move(asker.connection);
	m_from       = asker.from;
	m_ask        = asker.said;
	m_code       = MakeCode();
	m_here       = 0;
	m_until      = now_us + PairingLimits::CODE_US;
	m_at         = At::Code;
	m_turn_away  = false;
	m_limits.Shown(m_from, now_us);
	PairingName device;
	StrangersName(ReadPairingAsk(m_ask).name, device);
	m_screen->ShowCode(reinterpret_cast<const char*>(m_code.bytes.data()), device.data(), Seconds(PairingLimits::CODE_US));
	Say(m_connection, shown); // (now that it is there, or the player would look for it)
	if (!m_allowed) {         // it was closed in this moment, and nobody has seen the code
		Close();
	}
}

void HostPairing::End(CodeGone why) {
	Wipe(m_code.bytes);
	m_exchange.Forget();
	m_connection.Close();
	m_at = At::Nothing;
	m_screen->TakeAway(why);
}

void HostPairing::Wrong(uint64_t now_us) {
	if (m_forgive.exchange(false)) {
		m_limits.Forgive();
	}
	const uint64_t wait_us = m_limits.Wrong(m_from, now_us);
	const bool     shut    = m_limits.AreTooMany();
	if (shut) {
		m_shut = true;
		m_asks = false; // from this moment on
	}
	m_screen->WrongCodes(m_limits.InARow()); // (first, or a program that ends just now would have forgotten what the device knows)
	Say(m_connection, {.kind = PairingKind::Wrong, .seconds = Seconds(wait_us)});
	End(CodeGone::Wrong);
	if (shut) {
		m_screen->Shut();
	}
}

void HostPairing::Close() {
	if (m_at != At::Nothing) {
		Say(m_connection, {.kind = PairingKind::Over, .why = static_cast<uint8_t>(PairingOver::Closed)});
		End(CodeGone::Closed);
	}
	m_asks = false;
}

void HostPairing::Step(uint64_t now_us) {
	Look();
	if (now_us >= m_save_at && !Save()) {
		m_save_at = now_us + SAVE_US;
	}
	if (m_has_left.exchange(false)) {
		std::vector<KnownDevice> left;
		{
			const std::lock_guard lock(m_mutex);
			left.swap(m_left);
		}
		for (const auto& device: left) {
			m_screen->Unpaired(device);
		}
	}
	const bool turned_away = m_turn_away.exchange(false);
	if (m_at == At::Nothing) {
		return;
	}
	if (m_at == At::Code) { // else it is a matter of a moment, and one who had the right code is not to be told otherwise
		const auto over = turned_away ? PairingOver::TurnedAway : !m_asks ? PairingOver::Closed : PairingOver::TooLate;
		if (turned_away) {
			m_limits.TurnedAway(m_from, now_us);
		} else if (m_asks && now_us >= m_until) {
			m_limits.NotTried(m_from, now_us);
		}
		if (turned_away || !m_asks || now_us >= m_until) {
			Say(m_connection, {.kind = PairingKind::Over, .why = static_cast<uint8_t>(over)});
			End(turned_away ? CodeGone::TurnedAway : !m_asks ? CodeGone::Closed : CodeGone::TooLate);
			return;
		}
	} else if (now_us >= m_until) {
		Wrong(now_us);
		return;
	}
	Hear(now_us);
}

void HostPairing::Hear(uint64_t now_us) {
	while (m_at != At::Nothing) {
		Error          why;
		PairingMessage message;
		const size_t   wanted = m_here == 0 ? 1 : PairingBytes(Side::App, m_in[0]);
		if (m_here != 0 && m_here == wanted) {
			m_here = 0;
			if (ReadPairing(Side::App, std::span(m_in).first(wanted), message)) {
				Hear(message, now_us);
			} else {
				Broken(now_us);
			}
			continue;
		}
		const size_t got = wanted == 0 ? 0 : m_connection.Receive(std::span(m_in).subspan(m_here, wanted - m_here), 0, why);
		if (wanted == 0 || why.Any()) {
			Broken(now_us);
		} else if (got == 0) {
			return;
		}
		m_here += got;
	}
}

// It is gone, or says what cannot be. In the middle of a try that counts as a wrong code: else a stranger would hang up when he sees that he was wrong.
void HostPairing::Broken(uint64_t now_us) {
	if (m_at != At::Code) {
		Wrong(now_us);
		return;
	}
	m_limits.NotTried(m_from, now_us);
	End(CodeGone::Left);
}

// From its share on the code is spent, whatever comes. Before the proof the app is told nothing about it.
void HostPairing::Hear(const PairingMessage& message, uint64_t now_us) {
	if (m_at == At::Code && message.kind == PairingKind::Share) {
		PairingMessage own {.kind = PairingKind::Share};
		m_at          = At::Proof;
		m_until       = now_us + PROOF_US;
		const bool ok = m_exchange.Begin(Side::Host, m_code, m_ask, m_shown, own.share) && m_exchange.Meet(message.share);
		Wipe(m_code.bytes);
		ok ? Say(m_connection, own) : Wrong(now_us);
	} else if (m_at == At::Proof && message.kind == PairingKind::Proof && m_exchange.IsRight(message.proof)) {
		KnownDevice device;
		const bool  were_wrong = m_limits.InARow() != 0;
		m_limits.Right(m_from);
		Say(m_connection, {.kind = PairingKind::Proof, .proof = m_exchange.Proof()});
		const CodeGone how = Swap(device);
		Look(); // it may be at the door before the next Step
		End(how);
		if (were_wrong) {
			m_screen->WrongCodes(0);
		}
		if (how == CodeGone::Paired) {
			m_screen->Paired(device);
		}
	} else {
		Broken(now_us);
	}
}

// With one that had the right code, so it is worth waiting for.
CodeGone HostPairing::Swap(KnownDevice& device) {
	const uint64_t                    until = NowUs() + SWAP_US;
	const std::unique_ptr<ControlWay> way(new (std::nothrow) ControlWay);
	std::array<uint8_t, 256>          out;
	std::span<const uint8_t>          message;
	SessionSecret                     secret;
	PairingCard                       theirs;
	Error                             ignored;
	if (way == nullptr || !m_exchange.Secret(secret) || !way->Answer(std::move(m_connection), secret, until, ignored) ||
	    way->Receive(until, message, ignored) != ControlWay::Got::Message || !ReadCard(message, theirs) ||
	    theirs.name != ReadPairingAsk(m_ask).name) { // on the list is the name that asked
		return CodeGone::Left;
	}
	if (const CodeGone how = Keep(theirs, device, ignored); how != CodeGone::Paired) {
		return how;
	}
	const size_t size = WriteCard({.key = m_key.Shown().bytes, .name = m_name}, out);
	way->Send(std::span<const uint8_t>(out).first(size), ignored);
	way->End(NowUs() + GOODBYE_US);
	return CodeGone::Paired;
}

// Whole or not at all: a device that is only in the memory would be a stranger after the next start.
CodeGone HostPairing::Keep(const PairingCard& card, KnownDevice& device, Error& error) {
	const PublicKey       key {.bytes = card.key};
	const std::lock_guard file(m_file_mutex);
	KnownDevices          next;
	{
		const std::lock_guard lock(m_mutex);
		next = m_devices;
	}
	if (!next.Add(key, std::span(card.name).first(static_cast<size_t>(std::find(card.name.begin(), card.name.end(), '\0') - card.name.begin())), WallSeconds(), error)) {
		return CodeGone::Left; // no key, or the list is full
	}
	if (!Store(next, error)) {
		return CodeGone::NotSaved;
	}
	device = *next.Find(key);
	const std::lock_guard lock(m_mutex);
	m_devices = next;
	m_changes++;
	return CodeGone::Paired;
}

} // namespace KytyLink
