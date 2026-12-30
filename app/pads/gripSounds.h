#ifndef KYTYLINK_APP_PADS_GRIPSOUNDS_H_
#define KYTYLINK_APP_PADS_GRIPSOUNDS_H_

#include "app/pads/gripMark.h"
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
#include <utility>
#include <vector>

struct SDL_Thread;

namespace KytyLink {

// Why a controller's grips do not play, though they should.
enum class GripFault : uint8_t {
	None,
	NotOpened, // the system did not open it a second time
	NotIt,     // what was opened is another device, or one that does not know these reports
	Refused,   // it did not take them for a second
	Slow       // one took it longer than a title can wait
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
	// SteamReceiverOf. The pads' thread, once for each controller that has come by one.
	virtual std::string ReceiverOf(const std::string& path) = 0;
};

class SystemGripPorts final: public GripPorts {
public:
	std::unique_ptr<GripPort> Open(const GripPlace& place, GripFault& why) override;
	std::string               ReceiverOf(const std::string& path) override;
};

// The waveforms that Valve's controllers of 2026 play with their grips (GripStream says more). Each has a thread of its own, because a report takes up to some milliseconds until it is gone,
// and it has to come with an even pace. All calls come back at once, and End soon, whatever the controller does. The pads' thread, and no other.
class GripSounds {
public:
	struct Wish {
		uint32_t    pad     = 0; // SDL_JoystickID, 0: none has this number. SDL gives none a second time
		uint16_t    maker   = 0;
		uint16_t    product = 0;
		const char* path    = ""; // for the time of the call
		bool        plays   = false; // else it is only switched off, if one was left on (GripMark)
	};

	explicit GripSounds(std::shared_ptr<GripPorts> ports, std::shared_ptr<GripMark> mark = std::make_shared<GripMark>()): m_ports(std::move(ports)), m_mark(std::move(mark)) {}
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
		Hand(std::shared_ptr<GripPorts> from, std::shared_ptr<GripMark> its, GripPlace at, GripFormat as, bool does)
		    : ports(std::move(from)), mark(std::move(its)), place(std::move(at)), format(as), plays(does), stream(as) {}

		const std::shared_ptr<GripPorts> ports;
		const std::shared_ptr<GripMark>  mark;
		const GripPlace                  place;
		const GripFormat                 format;
		const bool                       plays;
		bool                             marked = false; // GripMark::On was said. The thread's
		GripStream                       stream;
		std::atomic<bool>                open   = false;
		std::atomic<GripFault>           failed = GripFault::None;
		std::atomic<bool>                done   = false; // (this and the next one change with the mutex)
		std::atomic<bool>                left   = false; // nobody waits for it any more, and SDL may be gone
		std::mutex                       mutex; // for these
		std::condition_variable          news;
		bool                             look = false;
		bool                             ends = false;
		SDL_Thread*                      thread = nullptr;
	};
	struct Seat {
		uint32_t              pad    = 0; // that this was asked for,
		bool                  plays  = false; // and as what
		uint32_t              looked = 0; // that the next two are of
		bool                  shares = false; // it comes by a receiver,
		std::string           receiver;       // this one; empty: not known which
		std::unique_ptr<Hand> hand;
	};
	static constexpr size_t   MOST_LEAVING = 8; // those that hang in the system's hands, for whatever reason: no more are begun then
	static constexpr uint64_t END_US       = 500000; // for all together. To switch one off takes some milliseconds

	static int                       Run(void* self);
	static std::unique_ptr<GripPort> Work(Hand& hand); // gives back what is to be closed
	static void                      Cure(Hand& hand, GripPort& port);
	static void                      Wake(Hand& hand, bool ends);
	static GripFault                 FaultOf(const Hand& hand);
	[[nodiscard]] bool               MustWait(const Seat& seat) const; // another one has its receiver
	void                             Leave(Seat& seat);
	void                             Forget(); // those that are done

	std::shared_ptr<GripPorts>         m_ports;
	std::shared_ptr<GripMark>          m_mark;
	std::array<Seat, MAX_PADS>         m_seats;
	std::vector<std::unique_ptr<Hand>> m_leaving;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_GRIPSOUNDS_H_
