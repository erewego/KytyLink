#include "app/pads/gripSounds.h"

#include "transport/sleeper.h"

#include <SDL3/SDL_hidapi.h>
#include <SDL3/SDL_thread.h>

#include <algorithm>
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

} // namespace

std::unique_ptr<GripPort> SystemGripPorts::Open(const std::string& path) {
	SDL_hid_device*           device = path.empty() ? nullptr : SDL_hid_open_path(path.c_str());
	std::unique_ptr<GripPort> port(device != nullptr ? new (std::nothrow) HidPort(device) : nullptr);
	if (port == nullptr && device != nullptr) {
		SDL_hid_close(device);
	}
	return port;
}

void GripSounds::Set(uint8_t number, const Wish& wish) {
	Forget(false);
	Seat& seat = m_seats[number];
	if (seat.pad == wish.pad) {
		return;
	}
	Leave(seat);
	const auto format = TWICE && wish.pad != 0 ? GripFormatOf(wish.maker, wish.product, WINDOWS) : std::nullopt;
	if (!format) {
		seat.pad = wish.pad;
		return;
	}
	// One that shares its receiver with one that plays already vibrates as before, until its turn comes.
	seat.receiver = IsGripReceiver(wish.maker, wish.product);
	if (m_leaving.size() >= MOST_LEAVING || (seat.receiver && std::ranges::any_of(m_seats, [&](const Seat& s) { return s.hand != nullptr && s.receiver; }))) {
		return;
	}
	seat.pad = wish.pad;
	std::unique_ptr<Hand> hand(new (std::nothrow) Hand(m_ports, wish.path, *format));
	if (hand != nullptr) {
		hand->thread = SDL_CreateThread(Run, "grips", hand.get());
		seat.hand    = hand->thread != nullptr ? std::move(hand) : nullptr;
	}
}

bool GripSounds::Can(uint8_t number) const {
	const Hand* hand = m_seats[number].hand.get();
	return hand != nullptr && hand->open && !hand->failed;
}

bool GripSounds::Failed(uint8_t number) const {
	const Hand* hand = m_seats[number].hand.get();
	return hand != nullptr && hand->failed;
}

bool GripSounds::Plays(uint8_t number) const {
	const Hand* hand = m_seats[number].hand.get();
	return hand != nullptr && hand->stream.Plays();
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
	Forget(true);
}

void GripSounds::Leave(Seat& seat) {
	if (seat.hand != nullptr) {
		seat.hand->stream.End();
		Wake(*seat.hand, true);
		m_leaving.push_back(std::move(seat.hand));
	}
	seat.pad = 0;
}

void GripSounds::Forget(bool all) {
	std::erase_if(m_leaving, [&](const std::unique_ptr<Hand>& hand) {
		if (!all && !hand->done) {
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

int GripSounds::Run(void* hand) {
	Work(*static_cast<Hand*>(hand));
	static_cast<Hand*>(hand)->done = true;
	return 0;
}

void GripSounds::Work(Hand& hand) {
	const auto port = hand.ports.Open(hand.path);
	if (port == nullptr) {
		hand.failed = true;
		return;
	}
	hand.open = true;
	SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH); // (if the system lets it)
	Sleeper                                 sleeper;
	std::array<uint8_t, GripStream::REPORT> report;
	for (uint64_t now = NowUs();;) {
		uint64_t     at_us = 0;
		const size_t size  = hand.stream.Next(now, report, at_us);
		if (size != 0) {
			const bool well = port->Write(std::span<const uint8_t>(report).first(size));
			now             = NowUs();
			hand.stream.Wrote(now, well);
			continue;
		}
		hand.failed = hand.failed || hand.stream.IsBroken();
		if (at_us != GripStream::NEVER) {
			now = sleeper.Until(at_us);
			continue;
		}
		std::unique_lock lock(hand.mutex);
		if (hand.ends || hand.failed) {
			return;
		}
		hand.news.wait(lock, [&] { return hand.look; });
		hand.look = false;
		now       = NowUs();
	}
}

} // namespace KytyLink
