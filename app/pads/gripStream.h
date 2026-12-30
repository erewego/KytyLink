#ifndef KYTYLINK_APP_PADS_GRIPSTREAM_H_
#define KYTYLINK_APP_PADS_GRIPSTREAM_H_

#include "app/pads/pieceBuffer.h"
#include "protocol/agreement.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// The two grips of Valve's controller of 2026 play a sound of their own each, which goes to it in output reports: 0x86 switches that on and off, 0x88 has 31 samples for the left and 31 for
// the right one. All that is known of it here is what others have found out and published:
// - the two reports: LiveHaptics (https://github.com/FamBoy32-dev/steam-controller-live-haptics);
// - rates, level, how the controller's clock drifts, what silences it and what brings it back: measured by iafx, https://github.com/trzz1214/RenHDrum/issues/5;
// - put together in RenHDrum's research (docs/research/08-steam-controller-haptics.md there).
// The code is ours. Nobody here has had such a controller yet.
struct GripFormat {
	uint8_t  code = 0; // as 0x86 has it: 8 or 9, mu-law
	uint32_t rate = 0; // samples a second for each grip

	bool operator==(const GripFormat&) const = default;
};

// By the controller's USB numbers. None: it has no such grips, or nobody has measured what it takes in that way: the second kind of receiver (0x1305), and Bluetooth elsewhere than on Windows.
std::optional<GripFormat> GripFormatOf(uint16_t maker, uint16_t product, bool windows);
// All controllers of one receiver share 250 reports a second, and one of them needs 129.
bool IsGripReceiver(uint16_t maker, uint16_t product);
// Whether a device has reports of both numbers, by what it says of itself (its report descriptor; HID 1.11, 6.2.2).
bool KnowsGripReports(std::span<const uint8_t> descriptor);

uint8_t MuLaw(float x); // G.711; -1 to 1

// What one controller is to be sent, and when. Pieces come from the pads' thread, and one other thread writes: it asks for the next report, and is told how that went.
//
// Nothing is sent before there is something to feel. 100 ms after the last of it the sound is switched off again: so what waits in the controller, and with it the delay, cannot grow, and
// the controller is not left in that state, in which it was once seen to stay silent for good.
class GripStream {
public:
	static constexpr size_t   REPORT       = 64;
	static constexpr size_t   SAMPLES      = 31;
	static constexpr uint64_t TAIL_US      = 100000;
	static constexpr uint64_t AGAIN_US     = 3000000; // "on" once more while it plays: it is lost when the controller was off for a moment or the PC slept, and nothing says so
	static constexpr uint32_t LEAVE_OUT    = 25000;   // one of so many in a row is left out, or an engine that never stops comes 20 ms later every ten minutes
	static constexpr uint64_t REFUSED_US     = 8000;    // until the next try
	static constexpr uint64_t MOST_REFUSED_US = 1000000; // without one that it took: it is gone, or does not take them
	static constexpr uint64_t SLOW_US        = 250000;  // for one: the system waits for a controller that does not answer, on Windows a second, on Linux some
	static constexpr uint64_t NEVER        = UINT64_MAX;

	explicit GripStream(GripFormat format): m_format(format), m_period_ns(uint64_t {SAMPLES} * 1000000000 / format.rate) {}

	// The pads' thread. True: there is something to feel in it, so whoever writes should look now.
	bool               Put(uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece);
	void               Silent(); // at once, whatever still waits here
	[[nodiscard]] bool Plays(uint64_t now_us) const { return m_plays && !IsBroken(now_us); } // the sound is switched on: the controller's own vibration has to wait
	// It got too slow, also while a report has not come back yet; or it refuses them. Neither is taken back.
	[[nodiscard]] bool IsSlow(uint64_t now_us) const {
		const uint64_t at = m_given_at;
		return m_slow || (at != 0 && now_us > at + SLOW_US);
	}
	[[nodiscard]] bool IsBroken(uint64_t now_us) const { return m_refuses || IsSlow(now_us); }

	// The thread that writes. How long the report is, 0: there is none now, and `at_us` is when to ask again (NEVER: when Put says so).
	size_t Next(uint64_t now_us, std::array<uint8_t, REPORT>& report, uint64_t& at_us);
	void   Wrote(uint64_t now_us, bool well); // each that Next gave
	// The last thing: what Next gives from here on switches the sound off, if it is on, and then there is nothing more.
	void End();
	// Whether the controller is switched on as far as is known: also when "off" was refused.
	[[nodiscard]] bool IsThereOn() const { return m_there_on; }

	// Reports that switch it on or off, for whoever has nothing to play. `which`: there are SWITCHES of them.
	static constexpr size_t SWITCHES = 2;
	static size_t           SwitchReport(GripFormat format, bool on, size_t which, std::array<uint8_t, REPORT>& report);

private:
	// So that a sine feels as strong as on a DualSense: 5 dB less up to 500 Hz, and 20 dB less at 800. By feel, one person and one controller; nobody has measured what is between them or
	// above. And without what does not move: a constant offset is not felt, and would only keep a current in the grips.
	class Level {
	public:
		explicit Level(uint32_t rate);
		float Pass(float x);

	private:
		struct Shelf {
			float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
			float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
		};
		std::array<Shelf, 3> m_shelves;
		float                m_keeps; // of the filter against the offset
		float                m_x = 0, m_y = 0;
	};

	size_t Make(uint64_t now_us, std::array<uint8_t, REPORT>& report, uint64_t& at_us); // Next's
	void   Switch(bool on);
	size_t Command(std::array<uint8_t, REPORT>& report);
	bool   Sound(uint64_t now_us, std::array<uint8_t, REPORT>& report); // whether there is something to feel in it

	const GripFormat      m_format;
	const uint64_t        m_period_ns;
	PieceBuffer           m_pieces;
	std::atomic<bool>     m_plays   = false;
	std::atomic<uint64_t> m_given_at = 0; // the report that has not come back yet; 0: there is none
	std::atomic<bool>     m_slow     = false;
	std::atomic<bool>     m_refuses  = false;

	std::mutex m_mutex; // between Put, Silent and Next, for these
	uint64_t   m_felt_at = 0; // the last time that there was something to feel
	bool       m_wanted  = false; // it is to begin
	bool       m_on      = false; // it has, and is not over
	bool       m_ends    = false;

	// Of the thread that writes.
	uint8_t              m_commands  = 0; // still to be sent
	bool                 m_switch_on = false;
	bool                 m_command   = false; // the last one was no sound
	bool                 m_again     = false; // a report was refused
	bool                 m_there_on  = false;
	bool                 m_parts     = false; // it is broken, and "off" is tried for the last time
	uint64_t             m_switched_at = 0;
	uint64_t             m_try_at      = 0;
	uint64_t             m_refused_at  = 0; // the first one since it took one; 0: it took the last
	uint64_t             m_next_ns     = 0;
	uint32_t             m_in_a_row    = 0;
	std::array<Level, 2> m_levels {Level(m_format.rate), Level(m_format.rate)};
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_GRIPSTREAM_H_
