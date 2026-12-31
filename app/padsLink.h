#ifndef KYTYLINK_APP_PADSLINK_H_
#define KYTYLINK_APP_PADSLINK_H_

#include "protocol/padSound.h"
#include "protocol/pads.h"

#include <cstdint>
#include <span>

namespace KytyLink {

// What the pads give to the session and get from it. The session makes one, and it is there for as long as the app is. Only the pads' own thread calls it,
// each one or two milliseconds; no call waits.
//
// A pad's number is under MAX_PADS and the pads choose it. The session keeps what belongs to a pad only while it is described.
//
// In a test: MadeUpPadsLink (tests/made-up-parts.h) writes down what it is given and gives what the test puts in.
class PadsLink {
public:
	virtual ~PadsLink() = default;

	// Counts the connections, 0: there is none. When it is another one than at the last look, the host knows no pad: all are described again, each with a new
	// PadState, because presses are counted from there on.
	virtual uint32_t Connection() = 0;

	// To the host. Without a connection they do nothing.

	// When it is plugged in, and when something about it changes: `can` is what it can do now, this way and with what the player allows.
	virtual void Describe(const PadDescription& pad) = 0;
	virtual void Gone(uint8_t pad)                   = 0;
	// At each change, one PadState that lives as long as the pad (PadState::Set counts the presses). What begins or ends is on its way within a millisecond, what only flows within some more
	// (session/padPace.h), and the session repeats the newest by itself, so that a lost one is made up for.
	virtual void State(uint8_t pad, const PadState& state) = 0;
	// Whether the title listens now. Only then the microphone is open; its pieces have PAD_MICROPHONE_FORMAT or another one that PadSoundSender takes.
	virtual bool ListensTo(uint8_t pad)                                                              = 0;
	virtual void Heard(uint8_t pad, const SoundFormat& format, std::span<const uint8_t> piece) = 0;

	// From the host.

	// True: they are not the same as at the last call for this pad. They end by themselves when the host is silent for a second or the connection ends: then
	// they are PadEffects() once.
	virtual bool TakeEffects(uint8_t pad, PadEffects& effects) = 0;
	// Waveform or speaker. The next piece whose time has come, as PadSoundReceiver::Take has it: to be played at once, and what is not taken in time is
	// gone. False: nothing now.
	virtual bool TakeSound(uint8_t pad, PadSound what, uint64_t now_us, PadSoundPiece& piece) = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADSLINK_H_
