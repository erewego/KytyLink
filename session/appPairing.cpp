#include "session/appPairing.h"

#include "session/line.h"
#include "session/pairingLimits.h"
#include "transport/controlWay.h"
#include "transport/handshake.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <new>
#include <optional>
#include <sodium.h>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t CONNECT_US = 1000000; // a home network answers in much less
constexpr uint64_t ANSWER_US  = 4000000; // the host may be letting in another app
constexpr uint64_t SWAP_US    = 2000000; // for the handshake and the two cards
constexpr uint64_t HELLO_US   = 1000000; // of a host that is only told something
constexpr uint64_t LISTEN_US  = 20000;   // so late the thread sees what the window wants
constexpr uint64_t GOODBYE_US = 300000;
constexpr uint64_t SECOND_US  = 1000000;
constexpr uint16_t BUSY_S     = 10; // until it is asked again while another device's code is there

PairingName NameOf(const char* text) {
	PairingName name = {};
	SetText(name, text);
	return name;
}

} // namespace

AppPairing::AppPairing(const char* name): m_name(NameOf(name)) {}

AppPairing::~AppPairing() {
	Stop();
	{
		const std::lock_guard lock(m_mutex);
		m_over = true;
	}
	m_thread.Join();
}

template <typename Change>
bool AppPairing::Tell(const Target& target, Change change) {
	const std::lock_guard lock(m_mutex);
	if (!Is(target)) {
		return false;
	}
	change(m_status);
	return true;
}

// ---- The window's thread

void AppPairing::Ask(const Address& to, const DeviceKey& own) {
	bool start = false;
	{
		const std::lock_guard lock(m_mutex);
		m_target = {.number = ++m_number, .to = to, .own = own.Shown()};
		m_wanted = true;
		m_typed  = false;
		m_status = {};
		start    = !std::exchange(m_running, true);
	}
	m_changed.notify_all();
	if (start && !Start()) {
		const std::lock_guard lock(m_mutex);
		m_status = {.problem = Problem::NoMemory};
	}
}

void AppPairing::SayUnpaired(const Address& to, const DeviceKey& own, const PublicKey& host) {
	{
		const std::lock_guard lock(m_mutex);
		if (m_goodbyes.size() == MOST_GOODBYES) {
			return;
		}
		m_goodbyes.push_back({.to = to, .by = {own, host}});
		if (std::exchange(m_running, true)) {
			return;
		}
	}
	Start();
}

bool AppPairing::Start() {
	if (m_thread.Start<&AppPairing::Run>(*this, "link pairing")) { // the one before has left Run already
		return true;
	}
	const std::lock_guard lock(m_mutex);
	m_running = false;
	m_wanted  = false;
	m_goodbyes.clear();
	return false;
}

void AppPairing::Send(std::span<const char> code) {
	{
		const std::lock_guard lock(m_mutex);
		if ((!m_wanted && !m_running) || m_status.paired || m_status.problem != Problem::None || m_status.step == PairingStep::Checking ||
		    m_status.step == PairingStep::Wait || m_status.step == PairingStep::TooManyTries) {
			return;
		}
		m_typed       = ReadCode(code, m_code);
		m_status.step = m_typed ? PairingStep::Checking : PairingStep::WrongCode;
		m_status.wrong_codes += m_typed ? 0 : 1;
	}
	m_changed.notify_all();
}

void AppPairing::Stop() {
	{
		const std::lock_guard lock(m_mutex);
		m_number++;
		m_wanted = false;
		m_typed  = false;
		m_target = {};
		m_status = {};
		Wipe(m_code.bytes);
	}
	m_changed.notify_all();
}

AppPairingStatus AppPairing::Status() {
	const std::lock_guard lock(m_mutex);
	return m_status;
}

// ---- Its own thread

void AppPairing::Run() {
	for (;;) {
		Target                 target;
		std::optional<Goodbye> goodbye;
		{
			const std::lock_guard lock(m_mutex);
			if (!m_goodbyes.empty() && !m_over) {
				goodbye = m_goodbyes.front();
				m_goodbyes.erase(m_goodbyes.begin());
			} else if (std::exchange(m_wanted, false)) {
				target = m_target;
			} else {
				m_running = false;
				return;
			}
		}
		if (goodbye) {
			Say(*goodbye);
			continue;
		}
		m_tries = 0;
		while (Is(target) && Try(target) == End::AskAgain) {
		}
	}
}

void AppPairing::Say(const Goodbye& goodbye) {
	TcpSocket                   connection;
	Error                       ignored;
	const std::unique_ptr<Line> line(new (std::nothrow) Line);
	if (line != nullptr && connection.Connect(goodbye.to, NowUs() + CONNECT_US, ignored) && line->Begin(std::move(connection), goodbye.by, NowUs() + HELLO_US, ignored)) {
		line->Finish(Closing(CloseReason::Unpaired));
	}
}

AppPairing::End AppPairing::Fail(const Target& target, Problem problem, const char* note) {
	Tell(target, [&](AppPairingStatus& s) { s = {.wrong_codes = s.wrong_codes, .problem = problem, .note = note}; });
	return End::Over;
}

// The host locks a device after MOST_WRONG codes, and once is enough here. One that does not may be somebody in between (appPairing.h): then it is over.
AppPairing::End AppPairing::WrongCode(const Target& target, uint32_t shut_s) {
	Tell(target, [&](AppPairingStatus& s) {
		s       = {.step = shut_s != 0 ? PairingStep::TooManyTries : PairingStep::WrongCode, .wrong_codes = s.wrong_codes + 1, .wait_s = shut_s};
		m_typed = false;
	});
	if (m_tries > PairingLimits::MOST_WRONG || (m_tries == PairingLimits::MOST_WRONG && shut_s == 0)) {
		return Fail(target, Problem::NotStarted, "Wrong code");
	}
	return shut_s != 0 ? Wait(target, PairingStep::TooManyTries, shut_s) : End::AskAgain;
}

// The host has said that it is not the time yet. As long as the player waits for it, it is asked again.
AppPairing::End AppPairing::Wait(const Target& target, PairingStep step, uint32_t seconds) {
	if (!Tell(target, [&](AppPairingStatus& s) {
		    s.step   = step;
		    s.wait_s = seconds;
		    m_typed  = false;
	    })) {
		return End::Over;
	}
	std::unique_lock lock(m_mutex);
	m_changed.wait_for(lock, std::chrono::seconds(std::max(seconds, 1u)), [&] { return !Is(target); });
	return Is(target) ? End::AskAgain : End::Over; // (the step stays until the host has another word)
}

// The next message, and what it was in m_last. False: none until then, or one that cannot be, or the connection is over, or the window wants something else.
bool AppPairing::Hear(const Target& target, TcpSocket& connection, uint64_t until_us, PairingMessage& message) {
	size_t here = 0;
	while (Is(target)) {
		Error        why;
		const size_t wanted = here == 0 ? 1 : PairingBytes(Side::Host, m_in[0]);
		if (here != 0 && here == wanted) {
			std::copy(m_in.begin(), m_in.end(), m_last.begin());
			return ReadPairing(Side::Host, std::span(m_in).first(wanted), message);
		}
		const size_t got = wanted == 0 ? 0 : connection.Receive(std::span(m_in).subspan(here, wanted - here), std::min(until_us, NowUs() + LISTEN_US), why);
		here += got;
		if (wanted == 0 || why.Any() || (got == 0 && NowUs() >= until_us)) {
			break;
		}
	}
	return false;
}

// What the player has typed, if he has by then.
bool AppPairing::Take(const Target& target, Code& code, uint64_t until_us) {
	const uint64_t   now = NowUs();
	std::unique_lock lock(m_mutex);
	m_changed.wait_for(lock, std::chrono::microseconds(until_us - std::min(now, until_us)), [&] { return m_typed || !Is(target); });
	if (!Is(target) || !std::exchange(m_typed, false)) {
		return false;
	}
	code = m_code;
	Wipe(m_code.bytes);
	return true;
}

AppPairing::End AppPairing::Try(const Target& target) {
	TcpSocket                                connection;
	Error                                    error;
	PairingAsk                               ask {.name = m_name};
	std::array<uint8_t, PAIRING_ASK_BYTES>   asked = {};
	std::array<uint8_t, PAIRING_SHOWN_BYTES> shown = {};
	std::array<uint8_t, MOST_PAIRING_BYTES>  out;
	PairingMessage                           message;
	if (!connection.Connect(target.to, NowUs() + CONNECT_US, error)) {
		return Fail(target, connection.WasCut() ? Problem::Busy : Problem::NotFound);
	}
	randombytes_buf(ask.random.data(), ask.random.size());
	WritePairingAsk(ask, Handshake::VERSION, static_cast<uint8_t>(Handshake::Way::Asks), asked);
	if (!connection.Send(asked, NowUs() + ANSWER_US, error) || !Hear(target, connection, NowUs() + ANSWER_US, message)) {
		// Who does not know this way hangs up without a word.
		return Fail(target, connection.WasCut() ? Problem::Busy : Problem::NotStarted, connection.WasCut() ? "" : "New devices blocked in Kyty");
	}
	if (message.kind == PairingKind::NotNow) {
		const auto why = static_cast<NotNow>(message.why);
		const uint32_t seconds = why == NotNow::Busy ? std::min(message.seconds, BUSY_S) : message.seconds; // (that code may go long before its time)
		return Wait(target, why == NotNow::Shut ? PairingStep::TooManyTries : PairingStep::Wait, seconds);
	}
	if (message.kind != PairingKind::Shown) {
		return Fail(target, Problem::NotStarted, "Other version");
	}
	shown                  = m_last;
	const PairingName host = message.name;
	const uint64_t    good = NowUs() + message.seconds * SECOND_US;
	Tell(target, [&](AppPairingStatus& s) {
		s.code_shown = true;
		s.name       = host;
		if (s.step == PairingStep::Wait || s.step == PairingStep::TooManyTries) {
			s.step   = PairingStep::None;
			s.wait_s = 0;
		}
	});

	// Until the player has typed it. When the host takes it away before that, whatever he types is a wrong code, and he sees the next one on the screen.
	Code code;
	bool gone = false;
	while (!Take(target, code, NowUs() + LISTEN_US)) {
		if (!Is(target)) {
			return End::Over;
		}
		if (gone) {
			continue;
		}
		if (NowUs() >= good || connection.HasMore()) {
			const bool said = NowUs() < good && Hear(target, connection, NowUs() + ANSWER_US, message);
			if (said && message.kind == PairingKind::Over && static_cast<PairingOver>(message.why) != PairingOver::TooLate) {
				return Fail(target, Problem::NotStarted, static_cast<PairingOver>(message.why) == PairingOver::TurnedAway ? "Turned away" : "New devices blocked in Kyty");
			}
			if (!said && NowUs() < good) {
				return Fail(target, Problem::NotFound);
			}
			gone = true;
			connection.Close();
			Tell(target, [](AppPairingStatus& s) { s.code_shown = false; });
		}
	}
	if (gone) {
		return WrongCode(target, 0);
	}

	CodeExchange   exchange;
	PairingMessage own {.kind = PairingKind::Share};
	const auto     say   = [&] { return connection.Send(std::span<const uint8_t>(out).first(WritePairing(Side::App, own, out)), NowUs() + ANSWER_US, error); };
	const uint64_t until = NowUs() + ANSWER_US;
	m_tries++;
	if (!exchange.Begin(Side::App, code, asked, shown, own.share) || !say() || !Hear(target, connection, until, message)) {
		return Fail(target, Problem::NotFound);
	}
	if (message.kind == PairingKind::Over) { // in the same moment
		return WrongCode(target, 0);
	}
	if (message.kind == PairingKind::Share && exchange.Meet(message.share)) {
		own = {.kind = PairingKind::Proof, .proof = exchange.Proof()};
		if (!say() || !Hear(target, connection, until, message)) {
			return Fail(target, Problem::NotFound);
		}
		if (message.kind == PairingKind::Proof && exchange.IsRight(message.proof)) {
			return Swap(target, connection, exchange, host, NowUs() + SWAP_US);
		}
	}
	return WrongCode(target, message.kind == PairingKind::Wrong ? message.seconds : 0);
}

// Now it is the right host. In what both know now each says who it is for ever.
AppPairing::End AppPairing::Swap(const Target& target, TcpSocket& connection, CodeExchange& exchange, const PairingName& host, uint64_t until_us) {
	const std::unique_ptr<ControlWay> way(new (std::nothrow) ControlWay);
	std::array<uint8_t, 256>          out;
	std::span<const uint8_t>          message;
	SessionSecret                     secret;
	PairingCard                       theirs;
	Error                             error;
	if (way == nullptr) {
		return Fail(target, Problem::NoMemory);
	}
	const size_t size = WriteCard({.key = target.own.bytes, .name = m_name}, out);
	if (!exchange.Secret(secret) || !way->Begin(std::move(connection), secret, CiphersHere(), until_us, error) ||
	    !way->Send(std::span<const uint8_t>(out).first(size), error) || way->Receive(until_us, message, error) != ControlWay::Got::Message ||
	    !ReadCard(message, theirs) || theirs.name != host) {
		return Fail(target, Problem::NotStarted, "Not stored");
	}
	way->End(NowUs() + GOODBYE_US);
	Tell(target, [&](AppPairingStatus& s) { s = {.wrong_codes = s.wrong_codes, .paired = true, .host = {theirs.key}, .name = theirs.name, .at = target.to}; });
	return End::Over;
}

} // namespace KytyLink
