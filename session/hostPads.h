#ifndef KYTYLINK_SESSION_HOSTPADS_H_
#define KYTYLINK_SESSION_HOSTPADS_H_

#include "protocol/headsetState.h"
#include "protocol/padSound.h"
#include "protocol/pads.h"
#include "protocol/times.h"
#include "protocol/unread.h"
#include "session/line.h"
#include "session/mediaEnd.h"
#include "session/repeats.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// One of the app's pads as it is now.
struct HostPad {
	uint32_t       plugged   = 0; // another number than at the last look: another pad, whose presses are counted from 0 (PadState). 0: none is there
	uint32_t       described = 0; // another number: something in `about` is new
	PadDescription about;
	PadState       state; // everything is let go when nothing has come for a second
	uint32_t       heard_us  = 0; // when the app heard of the last press or move in it, by its clock; 0: it does not say

	// PadInput::Turned. What it grew by between two looks, divided by what state.motion->at_us grew by, is the mean rate of all that came between them; state.motion->gyro is the newest state's alone.
	// Begins at 0 with another `plugged`.
	std::array<double, 3> turned = {};
};

struct HostHeadset {
	HeadsetState state;           // number 0: none has come from this app
	uint64_t     age_us    = NEVER;
	uint32_t     recentred = 0;   // counts how often the player asked for it
};

// The app's pads and its headset. The first group is the emulator's, from any thread; none of it waits.
class HostPads {
public:
	// False: there is none with this number.
	bool Look(uint64_t now_us, uint8_t pad, HostPad& out);
	bool Look(uint64_t now_us, HostHeadset& out);
	// The player wants to look straight ahead from where the head is now, and has said so in the title. The app moves its seat there and says it: HostHeadset::recentred goes up, if it knows
	// where the head is. False: there is no app, or it has no headset, or cannot do that (an older one).
	bool Recentre();
	// The title has read the state that Look gave with this `heard_us`, or a newer one: for HostStatus::input. More often than once for each is of no use.
	void WasRead(uint64_t now_us, uint8_t pad, uint32_t heard_us);
	// The newest counts, and is held until the next. False: no such pad, or something in it that cannot be.
	bool SetEffects(uint64_t now_us, uint8_t pad, const PadEffects& effects);
	// Waveform or speaker, all pieces of a block at once. False: nothing went out, mostly because the pad does not say that it can (PadCan).
	bool SendSound(uint64_t now_us, uint8_t pad, PadSound what, const SoundFormat& format, std::span<const uint8_t> piece);
	// The microphone: whether the title wants to hear it, and the next piece whose time has come, copied into `room`.
	void Listen(uint8_t pad, bool listen);
	bool TakeMicrophone(uint64_t now_us, uint8_t pad, PadSoundPiece& piece, std::span<uint8_t> room);

	void Begin(MediaEnd& media, bool recentres = false); // AppCan::recentres
	void End();
	// The connection's thread.
	void ClocksAre(int64_t apart_us) { m_apart_us = apart_us; } // our clock less the app's
	// True: the message was for this object.
	bool Message(std::span<const uint8_t> message);
	void Send(uint64_t now_us, Line& line);
	// The datagrams' thread.
	void                   Receive(uint64_t now_us, const Opened& message);
	[[nodiscard]] uint64_t NextDue();
	void                   Repeat(uint64_t now_us);
	std::optional<Times>   TakeInput(); // since the last call: from the app hearing of a press or a move to WasRead

private:
	static constexpr int64_t NOT_KNOWN = INT64_MIN;

	struct Pad {
		Pad(uint8_t number, DatagramEnd& end)
		    : input(number), listener(number), waveform(PadSound::Waveform, number, end), speaker(PadSound::Speaker, number, end) {}

		bool                                        there     = false;
		uint32_t                                    plugged   = 0;
		uint32_t                                    described = 0;
		PadDescription                              about;
		PadInput                                    input;
		UnreadInput                                 unread;
		PadListener                                 listener;
		PadSoundSender                              waveform;
		PadSoundSender                              speaker;
		std::array<uint8_t, 256>                    effects       = {}; // as they go out
		size_t                                      effects_bytes = 0;
		uint32_t                                    nothing       = 0; // so often it was sent again that there are none
		Repeats                                     again;
	};

	[[nodiscard]] Pad* Find(uint8_t pad);
	void               SendEffects(uint8_t number, const Pad& pad);

	std::mutex                                 m_mutex;
	MediaEnd*                                  m_media = nullptr;
	std::array<std::unique_ptr<Pad>, MAX_PADS> m_pads; // stays until the end of the connection once it was there: a late state of it is still known as old
	std::optional<StateReceiver>               m_headset_states;
	HeadsetState                               m_headset;
	uint32_t                                   m_recentred = 0;
	bool                                       m_recentres = false; // the app does it when it is asked, and
	bool                                       m_recentre  = false; // it is to be asked
	uint32_t                                   m_plugged   = 0; // over all connections
	uint32_t                                   m_described = 0;
	std::atomic<int64_t>                       m_apart_us {NOT_KNOWN};
	TimesTaken                                 m_input;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTPADS_H_
