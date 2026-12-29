#include "session/titleAtService.h"

#include "session/bell.h"
#include "session/thread.h"
#include "transport/localSocket.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

constexpr uint64_t LOOKS_US   = 2000000;  // for a service while there is none
constexpr uint64_t AGAIN_US   = 250000;   // and for one that was there a moment ago: the system starts it again after a second
constexpr uint64_t WAITS_US   = 10000000; // TitleAtService::State::Waits
constexpr uint64_t WELCOME_US = 2000000;  // for its first word
constexpr uint64_t GOODBYE_US = 200000;   // for room for the last one, when the service does not come to read
constexpr size_t   MOST_DROPS = 64;       // as many as can be paired (KnownDevices::MAX)
constexpr int      AT_ONCE    = 64;       // packets, before something else has its turn

} // namespace

struct TitleAtService::Inside {
	AtServiceSettings settings;
	Thread            thread;
	Waker             wake;
	Bell              handed; // for Next
	std::atomic<bool> over {false};

	mutable std::mutex mutex; // for these
	State              state = State::Alone;
	bool               door  = false;
	TitleNow           now;
	uint32_t           taken = 0; // the number of a connection that the service is to hear of
	std::vector<PublicKey> left;  // and devices that have unpaired this system
	bool               asked = false;
	LibraryText        who   = {};
	struct Dropped {
		PublicKey device;
		uint64_t  order = 0;
	};
	std::array<Dropped, MOST_DROPS>   dropped; // the last ones
	uint64_t                          order = 0; // of what the service said
	SecretBytes<HandOver::MOST_BYTES> packet;    // the last connection that Next has not taken; `connection` is there with it
	size_t                            packet_size  = 0;
	uint64_t                          packet_order = 0;
	Descriptor                        connection;

	// The thread's, or that of the one who begins or ends it.
	LocalSocket             socket;
	bool                    was_there = false; // attached before
	uint64_t                look_at   = 0;
	uint64_t                alone_at  = 0; // Waits: until then
	std::optional<TitleNow> said;          // as the service has it
	std::array<uint8_t, HandOver::MOST_BYTES> in;

	void Run();
	bool Attach();
	bool Speak(); // false: not all of it has gone
	bool Hear(bool& news); // false: it is over
	void Take(std::span<uint8_t> what, Descriptor with, bool& news);
	void Gone(std::optional<bool> off);
	void Forget();
	bool Say(size_t size, std::span<const uint8_t> out) const { return size != 0 && socket.Send(out.first(size)); }
	void Tell() const {
		if (settings.tell != nullptr) {
			settings.tell(settings.tell_context);
		}
	}
};

// ---- The thread

void TitleAtService::Inside::Run() {
	while (!over) {
		const bool attached = said.has_value();
		bool       news     = false;
		uint64_t   due      = NEVER;
		if (!attached) { // (a socket that did not connect stays for the next try)
			const uint64_t at = NowUs();
			if (at >= look_at) {
				news = Attach();
			}
			if (const std::lock_guard lock(mutex); state == State::Waits && at >= alone_at) {
				state = State::Alone;
				news  = true;
			} else if (!news) {
				look_at = at >= look_at ? NowUs() + (state == State::Waits ? AGAIN_US : LOOKS_US) : look_at;
				due     = state == State::Waits ? std::min(look_at, alone_at) : look_at;
			}
		} else if (!Speak()) {
			due = NowUs() + AGAIN_US;
		}
		if (news) {
			Tell();
			continue;
		}
		std::array<System::Socket, 2> all      = {wake.Handle(), attached ? socket.Handle() : System::NO_SOCKET};
		std::array<bool, 2>           ready    = {};
		System::WaitForAny(all, ready, due);
		if (ready[0]) {
			wake.Quiet(); // before it is looked at, so that none is lost
		}
		if (ready[1]) {
			for (int i = 0; i < AT_ONCE && Hear(news); i++) {
			}
			if (news) {
				Tell();
			}
		}
	}
}

// Looks once. True: the service has this title.
bool TitleAtService::Inside::Attach() {
	std::array<uint8_t, MAX_CONTROL> out;
	Error                            ignored;
	KytyLink::Attach                 attach = settings.attach;
	attach.handed                           = HandOver::LAYOUT;
	attach.goes_on                          = attach.goes_on || was_there;
	if (!socket.Connect(settings.socket, ignored)) {
		return false;
	}
	if (!Say(WriteAttach(attach, out), out)) {
		socket.Close();
		return false;
	}
	for (const uint64_t until = NowUs() + WELCOME_US; !over && NowUs() < until;) {
		std::array<System::Socket, 2> all   = {wake.Handle(), socket.Handle()};
		std::array<bool, 2>           ready = {};
		System::WaitForAny(all, ready, until);
		if (ready[0]) {
			wake.Quiet();
		}
		Descriptor with;
		size_t     size = 0;
		Welcome    welcome;
		const auto got = ready[1] ? socket.Receive(in, size, with) : LocalSocket::Got::Nothing;
		if (got == LocalSocket::Got::Over) { // another title is attached, or it ends just now
			break;
		}
		if (got == LocalSocket::Got::Packet && ReadWelcome(std::span<const uint8_t>(in).first(size), welcome)) {
			const std::lock_guard lock(mutex);
			state     = State::Attached;
			door      = welcome.door;
			was_there = true;
			said      = TitleNow {}; // which is what it takes for granted
			return true;
		}
	}
	socket.Close();
	return false;
}

// What is new since the last time. What does not go, because the service does not come to read, stays for the next time.
bool TitleAtService::Inside::Speak() {
	std::array<uint8_t, MAX_CONTROL> out;
	TitleNow                         as_is;
	uint32_t                         number = 0;
	std::vector<PublicKey>           gone;
	{
		const std::lock_guard lock(mutex);
		as_is  = now;
		number = std::exchange(taken, 0);
		gone.swap(left);
	}
	std::erase_if(gone, [&](const PublicKey& device) { return Say(WriteLocalDevice(LocalKind::Left, {.key = device.bytes}, out), out); });
	if (number != 0 && Say(WriteTaken({.number = number}, out), out)) {
		number = 0;
	}
	if (as_is != *said && Say(WriteTitleNow(as_is, out), out)) {
		said = as_is;
	}
	if (gone.empty() && number == 0) {
		return as_is == *said;
	}
	const std::lock_guard lock(mutex);
	left.insert(left.end(), gone.begin(), gone.end());
	taken = taken == 0 ? number : taken;
	return false;
}

bool TitleAtService::Inside::Hear(bool& news) {
	Descriptor with;
	size_t     size = 0;
	const auto got  = socket.Receive(in, size, with);
	if (got == LocalSocket::Got::Packet) {
		Take(std::span(in).first(size), std::move(with), news);
	} else if (got == LocalSocket::Got::Over) {
		Gone(std::nullopt);
		news = true;
	}
	return got == LocalSocket::Got::Packet && said;
}

void TitleAtService::Inside::Take(std::span<uint8_t> what, Descriptor with, bool& news) {
	LocalKind kind = LocalKind {0};
	if (HandOver::IsHanded(what)) {
		{
			const std::lock_guard lock(mutex);
			std::copy(what.begin(), what.end(), packet.bytes.begin()); // one that nobody has taken by now was ended by the service
			packet_size  = what.size();
			packet_order = ++order;
			connection   = std::move(with);
		}
		Wipe(what);
		handed.Ring();
		return;
	}
	if (!ReadLocalKind(what, kind)) {
		return;
	}
	switch (kind) {
		case LocalKind::Welcome:
			if (Welcome welcome; ReadWelcome(what, welcome)) {
				const std::lock_guard lock(mutex);
				news = news || door != welcome.door;
				door = welcome.door;
			}
			break;
		case LocalKind::EndTitle:
			if (EndTitle end; ReadEndTitle(what, end)) {
				const std::lock_guard lock(mutex);
				asked = true;
				who   = end.who;
				news  = true;
			}
			break;
		case LocalKind::Drop:
			if (LocalDevice device; ReadLocalDevice(what, LocalKind::Drop, device)) {
				const std::lock_guard lock(mutex);
				auto& place = *std::min_element(dropped.begin(), dropped.end(), [](const Dropped& a, const Dropped& b) { return a.order < b.order; });
				place       = {.device = {.bytes = device.key}, .order = ++order};
			}
			break;
		case LocalKind::Leaving:
			if (Leaving leaving; ReadLeaving(what, leaving)) {
				Gone(leaving.off);
				news = true;
			}
			break;
		default: break;
	}
}

// `off`: what its last word was, if there was one.
void TitleAtService::Inside::Gone(std::optional<bool> off) {
	const bool     switched_off = off.value_or(false);
	const uint64_t at           = NowUs();
	socket.Close();
	said.reset();
	look_at  = at + (switched_off ? LOOKS_US : AGAIN_US);
	alone_at = at + WAITS_US;
	const std::lock_guard lock(mutex);
	state = switched_off ? State::Off : State::Waits;
	door  = false;
	if (switched_off) { // nobody comes in any more, nor who was on his way
		Forget();
	}
}

// With `mutex`.
void TitleAtService::Inside::Forget() {
	Wipe(packet.bytes);
	packet_size = 0;
	connection.Close();
}

// ---- Any thread

TitleAtService::TitleAtService(): m_inside(std::make_unique<Inside>()) {}

TitleAtService::~TitleAtService() {
	auto& in = *m_inside;
	in.over  = true;
	in.wake.Ring();
	in.thread.Join();
}

bool TitleAtService::Begin(const AtServiceSettings& settings, Error& error) {
	auto& in = *m_inside;
	if (in.thread.IsThere() || !IsTitleId(settings.attach.title) || !in.wake.Is()) {
		error.Set(in.thread.IsThere() ? "it has begun already" : in.wake.Is() ? "the title has no id" : "the system has too many files open");
		return false;
	}
	in.settings  = settings;
	in.over      = false;
	in.was_there = false;
	in.said.reset();
	{
		const std::lock_guard lock(in.mutex);
		in.state = State::Alone;
		in.door  = false;
		in.asked = false;
		in.taken = 0;
		in.left.clear();
		in.dropped = {};
		in.Forget();
	}
	in.look_at = NowUs() + (in.Attach() ? 0 : LOOKS_US);
	if (!in.thread.Start<&Inside::Run>(in, "link service")) {
		error.Set("the system has no thread for it");
		in.socket.Close();
		in.said.reset();
		const std::lock_guard lock(in.mutex);
		in.state = State::Alone;
		return false;
	}
	return true;
}

void TitleAtService::End(const Ending& how) {
	auto& in = *m_inside;
	if (!in.thread.IsThere()) {
		return;
	}
	in.over = true;
	in.wake.Ring();
	in.thread.Join();
	if (in.said) {
		std::array<uint8_t, MAX_CONTROL> out;
		in.Speak();
		const size_t size = WriteEnding(how, out);
		for (const uint64_t until = NowUs() + GOODBYE_US; !in.Say(size, out) && System::WaitFor(in.socket.Handle(), true, until) && NowUs() < until;) {
		}
	}
	in.socket.Close();
	in.said.reset();
	const std::lock_guard lock(in.mutex);
	in.state = State::Alone;
	in.door  = false;
	in.Forget();
}

TitleAtService::State TitleAtService::Now() const {
	const std::lock_guard lock(m_inside->mutex);
	return m_inside->state;
}

bool TitleAtService::HasDoor() const {
	const std::lock_guard lock(m_inside->mutex);
	return m_inside->state == State::Attached && m_inside->door;
}

bool TitleAtService::Asked(LibraryText& who) {
	const std::lock_guard lock(m_inside->mutex);
	if (!std::exchange(m_inside->asked, false)) {
		return false;
	}
	who = m_inside->who;
	return true;
}

void TitleAtService::Say(const TitleNow& now) {
	{
		const std::lock_guard lock(m_inside->mutex);
		TitleNow              next = now;
		next.app                   = m_inside->now.app;
		next.device                = m_inside->now.device;
		if (next == m_inside->now) {
			return;
		}
		m_inside->now = next;
	}
	m_inside->wake.Ring();
}

// ---- HostSession's

void TitleAtService::Sees(bool app, const PublicKey* device) {
	{
		const std::lock_guard lock(m_inside->mutex);
		m_inside->now.app    = app;
		m_inside->now.device = app && device != nullptr ? std::optional(device->bytes) : std::nullopt;
	}
	m_inside->wake.Ring();
}

bool TitleAtService::Next(uint64_t until_us, ControlWay& way, HandOver::Caller& caller) {
	auto& in = *m_inside;
	do {
		const std::lock_guard lock(in.mutex);
		if (in.packet_size == 0) {
			continue;
		}
		Error      error;
		const bool taken = HandOver::Take(std::span(in.packet.bytes).first(std::exchange(in.packet_size, 0)), in.connection.Release(), way, caller, error);
		if (!taken) { // the service ends it, for it hears no Taken
			continue;
		}
		if (const PublicKey* device = way.Device(); device != nullptr) {
			for (auto& one: in.dropped) { // it was paired again
				one = one.order < in.packet_order && one.device == *device ? Inside::Dropped {} : one;
			}
		}
		in.taken = caller.number;
		in.wake.Ring();
		return true;
	} while (in.handed.Wait(until_us));
	return false;
}

bool TitleAtService::IsDropped(const PublicKey& device) const {
	const std::lock_guard lock(m_inside->mutex);
	return std::any_of(m_inside->dropped.begin(), m_inside->dropped.end(), [&](const Inside::Dropped& d) { return d.order != 0 && d.device == device; });
}

void TitleAtService::Left(const PublicKey& device) {
	{
		const std::lock_guard lock(m_inside->mutex);
		m_inside->left.push_back(device);
	}
	m_inside->wake.Ring();
}

} // namespace KytyLink
