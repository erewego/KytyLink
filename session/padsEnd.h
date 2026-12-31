#ifndef KYTYLINK_SESSION_PADSEND_H_
#define KYTYLINK_SESSION_PADSEND_H_

#include "app/padsLink.h"
#include "protocol/headsetState.h"
#include "session/line.h"
#include "session/mediaEnd.h"
#include "session/padPace.h"
#include "session/repeats.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

namespace KytyLink {

// The app's pads, over all connections. Between Begin and End there is one.
class PadsEnd final: public PadsLink {
public:
	uint32_t Connection() override { return m_connection; }
	void     Describe(const PadDescription& pad) override;
	void     Gone(uint8_t pad) override;
	void     State(uint8_t pad, const PadState& state) override;
	bool     ListensTo(uint8_t pad) override;
	void     Heard(uint8_t pad, const SoundFormat& format, std::span<const uint8_t> piece) override;
	bool     TakeEffects(uint8_t pad, PadEffects& effects) override;
	bool     TakeSound(uint8_t pad, PadSound what, uint64_t now_us, PadSoundPiece& piece) override;

	// How strong each side of a pad was to shake at most since the last call, 0 to 1: for one that is looked after only once a picture, when a knock may be
	// over already. Any thread.
	std::array<float, 2> Strongest(uint8_t pad);
	// Of a headset, for each picture it shows. Any thread.
	void Headset(const HeadsetState& state);
	void Recentre() { m_recentre = true; }
	bool TakeWantsRecentre() { return m_wants_recentre.exchange(false); }

	// The connection's thread.
	void Begin(MediaEnd& media, uint32_t connection);
	void End();
	bool Message(uint64_t now_us, std::span<const uint8_t> message); // true: it was for this object
	// What the host does not know yet.
	void Send(Line& line);
	void BestTrip(int64_t trip_us);
	// The datagrams' thread.
	void                   Receive(uint64_t now_us, const Opened& message);
	[[nodiscard]] uint64_t NextDue();
	void                   Repeat(uint64_t now_us);

private:
	struct Pad {
		Pad(uint8_t number, DatagramEnd& end)
		    : effects(Channel::Effects, PadKind(number)), waveform(PadSound::Waveform, number, PAD_WAVEFORM_WAITS),
		      speaker(PadSound::Speaker, number, PAD_SPEAKER_WAITS), microphone(number, end) {}

		bool                     there       = false;
		bool                     described   = false; // the host knows it
		bool                     say_gone    = false; // of the one that had this number before, first
		bool                     say_about   = false;
		PadDescription           about;
		PadPace                  pace;
		std::array<uint8_t, 256> state       = {}; // as it goes out
		size_t                   state_bytes = 0;
		PadState                 moved;         // what the player did last
		uint32_t                 heard_us    = 0; // and when we heard of it
		Repeats                  again;
		StateReceiver            effects;
		PadEffects               wanted; // by the host
		std::array<float, 2>     strongest = {}; // since Strongest was called
		PadSoundReceiver         waveform;
		PadSoundReceiver         speaker;
		PadMicrophone            microphone;
	};

	[[nodiscard]] Pad* Find(uint8_t pad);
	void               SendState(uint8_t number, const Pad& pad);
	void               SendNext(uint64_t now_us, uint8_t number, Pad& pad, bool at_once);
	void               SendWaiting(uint64_t now_us);

	std::atomic<uint32_t>                      m_connection {0};
	std::atomic<bool>                          m_recentre {false};
	std::atomic<bool>                          m_wants_recentre {false}; // the host's
	std::mutex                                 m_mutex;
	MediaEnd*                                  m_media = nullptr;
	std::optional<int64_t>                     m_best;
	std::array<std::unique_ptr<Pad>, MAX_PADS> m_pads;
	uint64_t                                   m_waiting_due = 0; // before that nothing goes out that only flows (PadPace): one clock for all, so that they go together
	std::array<PadEffects, MAX_PADS>           m_given; // to the pads, last. Of connections they know nothing
	std::array<uint8_t, MAX_PAD_SOUND_BYTES>   m_playing = {};
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_PADSEND_H_
