#include "app/pads/clickTicks.h"

#include "app/pads/whichPads.h"
#include "protocol/pads.h"
#include "transport/sleeper.h"

#include <SDL3/SDL_hidapi.h>
#include <SDL3/SDL_thread.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

constexpr uint16_t CABLE = 0x1302, RECEIVER = 0x1304;
constexpr uint8_t  COMMAND = 0x82, LEFT = 1, RIGHT = 2, TICK = 1; // the report, its sides, and what is asked for
constexpr float    SOFTER_DB = 6;                                 // when it is let go

constexpr size_t   MOST_WAITING = 8;      // more clicks than that at once are none of a hand's
constexpr uint64_t LATE_US      = 100000; // one that is felt so long after the click belongs to nothing
constexpr uint64_t END_US       = 500000;

} // namespace

// The thread's and ours: whoever is left last takes it away.
struct ClickTicks::Work {
	struct One {
		uint8_t                     number = 0;
		uint32_t                    pad    = 0; // 0: this number's is to be closed
		GripPlace                   place;
		std::array<uint8_t, REPORT> report = {};
		uint64_t                    at_us  = 0;
	};
	struct Open {
		uint32_t                  pad = 0;
		std::unique_ptr<GripPort> port; // null: it could not be opened
	};

	std::shared_ptr<GripPorts> ports;
	std::array<Open, MAX_PADS> open; // the thread's
	std::mutex                 mutex; // for the rest
	std::condition_variable    news;
	std::vector<One>           waiting;
	bool                       ends = false;
	bool                       done = false;
	bool                       left = false; // nobody waits for it any more, and SDL may be gone
};

bool ClickTicks::Can(uint16_t maker, uint16_t product) {
#ifdef __ANDROID__ // a second time could take the controller away from SDL (GripSounds)
	static_cast<void>(maker), static_cast<void>(product);
	return false;
#else
	return maker == VALVE && (product == CABLE || product == RECEIVER);
#endif
}

std::array<uint8_t, ClickTicks::REPORT> ClickTicks::Report(bool right, bool down, uint32_t percent) {
	const float gain = 20 * std::log10(static_cast<float>(std::max(percent, 1u)) / 100) - (down ? 0 : SOFTER_DB);
	return {COMMAND, right ? RIGHT : LEFT, TICK, static_cast<uint8_t>(static_cast<int8_t>(std::lround(std::clamp(gain, -24.0f, 6.0f))))};
}

void ClickTicks::Tick(uint8_t number, uint32_t pad, const GripPlace& place, const std::array<uint8_t, REPORT>& report) {
	if (m_thread == nullptr) {
		m_work        = std::make_shared<Work>();
		m_work->ports = m_ports;
		auto* its     = new (std::nothrow) std::shared_ptr<Work>(m_work);
		m_thread      = its != nullptr ? SDL_CreateThread(Run, "clicks", its) : nullptr;
		if (m_thread == nullptr) {
			delete its;
			return;
		}
	}
	Give(number, pad, place, report);
}

void ClickTicks::Gone(uint8_t number) {
	if (m_thread != nullptr) {
		Give(number, 0, {}, {});
	}
}

void ClickTicks::Give(uint8_t number, uint32_t pad, const GripPlace& place, const std::array<uint8_t, REPORT>& report) {
	{
		const std::lock_guard lock(m_work->mutex);
		if (pad == 0) { // nothing of it is sent any more
			std::erase_if(m_work->waiting, [&](const Work::One& one) { return one.number == number; });
		} else if (m_work->waiting.size() >= MOST_WAITING) {
			return;
		}
		m_work->waiting.push_back({number, pad, place, report, NowUs()});
	}
	m_work->news.notify_all();
}

void ClickTicks::End() {
	if (m_thread == nullptr) {
		return;
	}
	std::unique_lock lock(m_work->mutex);
	m_work->ends = true;
	m_work->news.notify_all();
	if (m_work->news.wait_for(lock, std::chrono::microseconds(END_US), [&] { return m_work->done; })) {
		lock.unlock();
		SDL_WaitThread(m_thread, nullptr);
	} else { // the program is to end, and not to wait for a controller that does not answer (as GripSounds)
		m_work->left = true;
		lock.unlock();
		SDL_hid_init();
		SDL_DetachThread(m_thread);
	}
	m_thread = nullptr;
	m_work.reset();
}

int ClickTicks::Run(void* self) {
	auto* const                 its  = static_cast<std::shared_ptr<Work>*>(self);
	const std::shared_ptr<Work> work = std::move(*its);
	delete its;
	std::unique_lock lock(work->mutex);
	while (true) {
		work->news.wait(lock, [&] { return work->ends || !work->waiting.empty(); });
		if (work->ends) {
			break;
		}
		const Work::One one = std::move(work->waiting.front());
		work->waiting.erase(work->waiting.begin());
		lock.unlock();
		Work::Open& open = work->open[one.number];
		if (open.pad != one.pad) {
			open = {.pad = one.pad, .port = nullptr};
			if (one.pad != 0) {
				GripFault why = GripFault::None;
				open.port     = work->ports->Open(one.place, why);
			}
		}
		if (open.port != nullptr && NowUs() <= one.at_us + LATE_US) {
			open.port->Write(one.report); // (one that it does not take is not felt, and no more)
		}
		lock.lock();
	}
	for (Work::Open& open: work->open) {
		work->left ? static_cast<void>(open.port.release()) : open.port.reset(); // (not even closed: that would be a call to SDL)
	}
	work->done = true;
	work->news.notify_all();
	return 0;
}

} // namespace KytyLink
