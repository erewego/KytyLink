#include "app/pads/gripSounds.h"

#include "app/pads/steamPads.h"
#include "transport/sleeper.h"

#include <SDL3/SDL_hidapi.h>
#include <SDL3/SDL_thread.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <new>
#include <utility>

namespace KytyLink {

namespace {

#ifdef _WIN32
constexpr bool WINDOWS = true;
#else
constexpr bool WINDOWS = false;
#endif
// On Android a USB device is opened by asking the player and is claimed by whoever does it: a second time could take the controller away from SDL.
#ifdef __ANDROID__
constexpr bool TWICE = false;
#else
constexpr bool TWICE = true;
#endif

class HidPort final: public GripPort {
public:
	explicit HidPort(SDL_hid_device* device): m_device(device) {}
	~HidPort() override { SDL_hid_close(m_device); }

	bool Write(std::span<const uint8_t> report) override { return SDL_hid_write(m_device, report.data(), report.size()) >= 0; }

private:
	SDL_hid_device* m_device;
};

// Between SDL's look at the system and ours the path can have become another device's, and of one controller there are several, keyboard and mouse among them. So nothing is sent before this.
bool IsIt(SDL_hid_device* device, const GripPlace& place) {
	const SDL_hid_device_info* is = SDL_hid_get_device_info(device);
	std::array<uint8_t, 4096>  descriptor; // (none is longer)
	const int                  size = SDL_hid_get_report_descriptor(device, descriptor.data(), descriptor.size());
	return is != nullptr && is->vendor_id == place.maker && is->product_id == place.product && size > 0 &&
	       KnowsGripReports(std::span<const uint8_t>(descriptor).first(std::min(static_cast<size_t>(size), descriptor.size())));
}

} // namespace

std::unique_ptr<GripPort> SystemGripPorts::Open(const GripPlace& place, GripFault& why) {
	SDL_hid_device* device = place.path.empty() ? nullptr : SDL_hid_open_path(place.path.c_str());
	why                    = device == nullptr ? GripFault::NotOpened : IsIt(device, place) ? GripFault::None : GripFault::NotIt;
	std::unique_ptr<GripPort> port(why == GripFault::None ? new (std::nothrow) HidPort(device) : nullptr);
	if (port == nullptr && device != nullptr) {
		SDL_hid_close(device);
	}
	return port;
}

std::string SystemGripPorts::ReceiverOf(const std::string& path) {
	return SteamReceiverOf(path);
}

void GripSounds::Set(uint8_t number, const Wish& wish) {
	Forget();
	Seat& seat = m_seats[number];
	if (seat.pad == wish.pad && seat.plays == wish.plays) {
		return;
	}
	if (seat.pad == wish.pad && seat.hand != nullptr && !seat.hand->plays && !seat.hand->done) { // it is being switched off, and may play after that
		return;
	}
	Leave(seat);
	const auto format = TWICE && wish.pad != 0 ? GripFormatOf(wish.maker, wish.product, WINDOWS) : std::nullopt;
	if (!format || (!wish.plays && !m_mark->IsLeftOn())) {
		seat.pad   = wish.pad;
		seat.plays = wish.plays;
		return;
	}
	if (seat.looked != wish.pad) {
		seat.looked   = wish.pad;
		seat.shares   = IsGripReceiver(wish.maker, wish.product);
		seat.receiver = seat.shares ? m_ports->ReceiverOf(wish.path) : std::string();
	}
	if (m_leaving.size() >= MOST_LEAVING || MustWait(seat)) { // (asked again with the next call)
		return;
	}
	seat.pad   = wish.pad;
	seat.plays = wish.plays;
	std::unique_ptr<Hand> hand(new (std::nothrow) Hand(m_ports, m_mark, {wish.path, wish.maker, wish.product}, *format, wish.plays));
	if (hand != nullptr) {
		hand->thread = SDL_CreateThread(Run, "grips", hand.get());
		seat.hand    = hand->thread != nullptr ? std::move(hand) : nullptr;
	}
}

// One that shares its receiver with one that plays already vibrates simply, until its turn comes. Where the system does not say which receiver it is, it may be the same.
bool GripSounds::MustWait(const Seat& seat) const {
	return seat.shares && std::ranges::any_of(m_seats, [&](const Seat& s) {
		return s.hand != nullptr && s.shares && !s.hand->done && FaultOf(*s.hand) == GripFault::None && (s.receiver == seat.receiver || s.receiver.empty() || seat.receiver.empty());
	});
}

GripFault GripSounds::FaultOf(const Hand& hand) {
	const GripFault failed = hand.failed;
	return failed == GripFault::None && hand.stream.IsSlow(NowUs()) ? GripFault::Slow : failed;
}

bool GripSounds::Can(uint8_t number) const {
	const Hand* hand = m_seats[number].hand.get();
	return hand != nullptr && hand->open && Failed(number) == GripFault::None;
}

GripFault GripSounds::Failed(uint8_t number) const {
	const Hand* hand = m_seats[number].hand.get();
	return hand != nullptr && hand->plays ? FaultOf(*hand) : GripFault::None;
}

bool GripSounds::Plays(uint8_t number) const {
	const Hand* hand = m_seats[number].hand.get();
	return hand != nullptr && hand->stream.Plays(NowUs());
}

void GripSounds::Play(uint8_t number, uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece) {
	if (Hand* hand = m_seats[number].hand.get(); hand != nullptr && hand->stream.Put(now_us, format, piece)) {
		Wake(*hand, false);
	}
}

void GripSounds::Silent(uint8_t number) {
	if (Hand* hand = m_seats[number].hand.get(); hand != nullptr) {
		hand->stream.Silent();
	}
}

void GripSounds::End() {
	for (Seat& seat: m_seats) {
		Leave(seat);
	}
	const uint64_t until = NowUs() + END_US;
	for (std::unique_ptr<Hand>& hand: m_leaving) {
		std::unique_lock lock(hand->mutex);
		const uint64_t   now = NowUs();
		if (hand->news.wait_for(lock, std::chrono::microseconds(until > now ? until - now : 0), [&] { return hand->done.load(); })) {
			lock.unlock();
			SDL_WaitThread(hand->thread, nullptr);
		} else { // the program is to end, and not to wait for a controller that does not answer
			hand->left = true;
			lock.unlock();
			SDL_hid_init(); // one more that nobody takes back: the system's part of it stays for the call that is still in there
			SDL_DetachThread(hand->thread);
			static_cast<void>(hand.release()); // it is the thread's now, for good: what is in it is SDL's in part, and SDL may be gone when the call comes back
		}
	}
	m_leaving.clear();
	m_mark->End();
}

void GripSounds::Leave(Seat& seat) {
	if (seat.hand != nullptr) {
		seat.hand->stream.End();
		Wake(*seat.hand, true);
		m_leaving.push_back(std::move(seat.hand));
	}
	seat.pad   = 0;
	seat.plays = false;
}

void GripSounds::Forget() {
	std::erase_if(m_leaving, [](const std::unique_ptr<Hand>& hand) {
		if (!hand->done) {
			return false;
		}
		SDL_WaitThread(hand->thread, nullptr);
		return true;
	});
}

void GripSounds::Wake(Hand& hand, bool ends) {
	{
		const std::lock_guard lock(hand.mutex);
		hand.look = true;
		hand.ends = hand.ends || ends;
	}
	hand.news.notify_all();
}

int GripSounds::Run(void* self) {
	Hand&                     hand = *static_cast<Hand*>(self);
	std::unique_ptr<GripPort> port = Work(hand);
	const std::lock_guard     lock(hand.mutex);
	if (hand.left) {
		static_cast<void>(port.release()); // not even closed: that would be a call to SDL. The system does it when the program is over
	} else if (hand.marked) {
		hand.stream.IsThereOn() ? hand.mark->Lost() : hand.mark->Off();
	}
	port.reset();
	hand.done = true;
	hand.news.notify_all();
	return 0;
}

// One was left switched on, and it may be this.
void GripSounds::Cure(Hand& hand, GripPort& port) {
	std::array<uint8_t, GripStream::REPORT> report;
	bool                                    well = true;
	for (size_t i = 0; i < GripStream::SWITCHES && well && !hand.left; i++) {
		const size_t size = GripStream::SwitchReport(hand.format, false, i, report);
		well              = port.Write(std::span<const uint8_t>(report).first(size));
	}
	if (well && !hand.left) {
		hand.mark->Cured();
	}
}

std::unique_ptr<GripPort> GripSounds::Work(Hand& hand) {
	GripFault why  = GripFault::None;
	auto      port = hand.ports->Open(hand.place, why);
	if (port == nullptr || hand.left) {
		hand.failed = why == GripFault::None ? GripFault::NotOpened : why;
		return port;
	}
	if (hand.mark->IsLeftOn()) {
		Cure(hand, *port);
	}
	if (!hand.plays || hand.left) {
		return port;
	}
	hand.open = true;
	SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH); // (if the system lets it)
	Sleeper                                 sleeper;
	std::array<uint8_t, GripStream::REPORT> report;
	for (uint64_t now = NowUs();;) {
		uint64_t     at_us = 0;
		const size_t size  = hand.stream.Next(now, report, at_us);
		if (size != 0) {
			if (!hand.marked && hand.stream.IsThereOn()) {
				hand.marked = true;
				hand.mark->On();
			}
			const bool well = port->Write(std::span<const uint8_t>(report).first(size));
			if (hand.left) {
				return port;
			}
			now = NowUs();
			hand.stream.Wrote(now, well);
			continue;
		}
		if (hand.stream.IsBroken(now)) {
			hand.failed = hand.stream.IsSlow(now) ? GripFault::Slow : GripFault::Refused;
		}
		if (at_us != GripStream::NEVER) {
			now = sleeper.Until(at_us);
			continue;
		}
		std::unique_lock lock(hand.mutex);
		if (hand.ends || hand.failed != GripFault::None) {
			return port;
		}
		hand.news.wait(lock, [&] { return hand.look; });
		hand.look = false;
		now       = NowUs();
	}
}

} // namespace KytyLink
