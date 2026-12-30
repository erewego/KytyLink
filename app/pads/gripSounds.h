#ifndef KYTYLINK_APP_PADS_GRIPSOUNDS_H_
#define KYTYLINK_APP_PADS_GRIPSOUNDS_H_

#include "app/pads/gripStream.h"
#include "protocol/pads.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct SDL_Thread;

namespace KytyLink {

// Why a controller's grips do not play, though they should.
enum class GripFault : uint8_t {
	None,
	NotOpened, // the system did not open it a second time
	NotIt,     // what was opened is another device, or one that does not know these reports
	Refused    // it did not take them
};

struct GripPlace {
	std::string path; // SDL_GetGamepadPath's
	uint16_t    maker   = 0;
	uint16_t    product = 0;
};

// A way to one controller's reports, beside SDL's own. One thread.
class GripPort {
public:
	virtual ~GripPort() = default;

	virtual bool Write(std::span<const uint8_t> report) = 0; // until the controller has it
};

// Opens them. In a test another one.
class GripPorts {
public:
	virtual ~GripPorts() = default;

	// Null: it cannot, and `why` says it. Nothing was sent then. Any thread.
	virtual std::unique_ptr<GripPort> Open(const GripPlace& place, GripFault& why) = 0;
};

class SystemGripPorts final: public GripPorts {
public:
	std::unique_ptr<GripPort> Open(const GripPlace& place, GripFault& why) override;
};

// The waveforms that Valve's controllers of 2026 play with their grips (GripStream says more). Each has a thread of its own, because a report takes up to some milliseconds until it is gone,
// and it has to come with an even pace. All calls come back at once, but for End. The pads' thread, and no other.
class GripSounds {
public:
	struct Wish {
		uint32_t    pad     = 0; // SDL_JoystickID, 0: none has this number. SDL gives none a second time
		uint16_t    maker   = 0;
		uint16_t    product = 0;
		const char* path    = ""; // for the time of the call
	};

	explicit GripSounds(GripPorts& ports): m_ports(ports) {}
	~GripSounds() { End(); }

	void                    Set(uint8_t number, const Wish& wish);
	[[nodiscard]] bool      Can(uint8_t number) const; // it plays a waveform. False also when that did not work, until the pad comes anew
	[[nodiscard]] GripFault Failed(uint8_t number) const;
	[[nodiscard]] bool      Plays(uint8_t number) const; // now
	void                    Play(uint8_t number, uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece);
	void                    Silent(uint8_t number);
	void                    End(); // each is switched off before it

private:
	struct Hand {
		Hand(GripPorts& from, GripPlace at, GripFormat format): ports(from), place(std::move(at)), stream(format) {}

		GripPorts&              ports;
		const GripPlace         place;
		GripStream              stream;
		std::atomic<bool>       open   = false;
		std::atomic<GripFault>  failed = GripFault::None;
		std::atomic<bool>       done   = false;
		std::mutex              mutex; // for these
		std::condition_variable news;
		bool                    look = false;
		bool                    ends = false;
		SDL_Thread*             thread = nullptr;
	};
	struct Seat {
		uint32_t              pad      = 0; // that this was asked for
		bool                  receiver = false;
		std::unique_ptr<Hand> hand;
	};
	static constexpr size_t MOST_LEAVING = 8; // those that hang in the system's hands, for whatever reason: no more are begun then

	static int  Run(void* hand);
	static void Work(Hand& hand);
	static void Wake(Hand& hand, bool ends);
	void        Leave(Seat& seat);
	void        Forget(bool all); // those that are done

	GripPorts&                         m_ports;
	std::array<Seat, MAX_PADS>         m_seats;
	std::vector<std::unique_ptr<Hand>> m_leaving;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_GRIPSOUNDS_H_
