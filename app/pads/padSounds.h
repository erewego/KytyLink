#ifndef KYTYLINK_APP_PADS_PADSOUNDS_H_
#define KYTYLINK_APP_PADS_PADSOUNDS_H_

#include "app/pads/pieceBuffer.h"
#include "app/pads/soundPlaces.h"
#include "protocol/padSound.h"

#include <array>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>

struct SDL_AudioStream;
struct SDL_Thread;

namespace KytyLink {

// The sound devices of the DualSenses that are on a cable: the waveform and the speaker go out by one with four channels, the microphone comes in by
// another. To find and to open them takes the system up to some tenths of a second, so that is done in a thread of its own, and all calls here come
// back at once.
//
// By Bluetooth a pad is no sound device. It takes both in reports of its own (0x36, with the waveform at 3000 samples a second and the speaker coded
// as Opus), which SDL does not write and we do not either yet. What does will stand beside Voice, and Has will say so.
class PadSounds {
public:
	struct Wish {
		uint32_t pad    = 0;     // SDL_JoystickID of a DualSense on a cable, 0: none has this number
		bool     play   = false; // its device is to be open
		bool     listen = false; // its microphone is

		bool operator==(const Wish&) const = default;
	};
	struct Has {
		bool sound      = false; // it can play
		bool microphone = false;
		bool headphones = false; // known only while its sound is open
	};

	explicit PadSounds(SoundPlaces& places): m_places(places) {}
	~PadSounds() { End(); }

	bool Begin(); // SDL's sound has to be there. False: no pad will play any
	void End();

	// The pads' thread:
	void              Set(uint8_t number, const Wish& wish);
	void              DevicesChanged(); // one came or went
	[[nodiscard]] Has Of(uint8_t number);
	void              Play(uint8_t number, PadSound what, uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece);
	void              Silent(uint8_t number, PadSound what);
	// The next piece of PAD_MICROPHONE_FORMAT. False: there is none yet.
	bool Hear(uint8_t number, std::span<uint8_t> piece);

private:
	struct EndStream {
		void operator()(SDL_AudioStream* stream) const; // and its device
	};
	using Stream = std::unique_ptr<SDL_AudioStream, EndStream>;
	struct Voice {
		static constexpr size_t FRAMES = 1024; // at once

		PieceBuffer waveform;
		PieceBuffer speaker;
		// Of SDL's thread alone:
		std::array<float, FRAMES * 2>                  two;
		std::array<float, FRAMES * PAD_SOUND_CHANNELS> four;

		uint32_t device = 0;
		Stream   stream; // the last: it uses the others until it ends
	};
	struct Ear {
		Stream   stream;
		uint32_t device = 0;
	};
	struct Pad {
		Wish                   wish;
		Has                    has;
		uint32_t               refused      = 0; // a device that could not be opened, until the devices change
		uint32_t               refused_mic  = 0;
		std::unique_ptr<Voice> voice;
		Ear                    ear;
	};
	struct Found {
		std::array<uint32_t, MAX_PADS> sound = {}; // the device for each number, 0: none
		std::array<uint32_t, MAX_PADS> microphone = {};
	};

	static int                    Run(void* self);
	static void                   Ask(void* voice, SDL_AudioStream* stream, int more, int total);
	static std::unique_ptr<Voice> OpenVoice(uint32_t device);
	static Stream                 OpenMicrophone(uint32_t device);
	void                          Work();
	void                          Find(const std::array<Wish, MAX_PADS>& wishes);
	void                          OpenAndClose(uint8_t number, const Wish& wish);

	SoundPlaces&              m_places;
	SDL_Thread*               m_thread = nullptr;
	Found                     m_found; // the thread's own
	std::mutex                m_mutex; // for all that follows. Not held while something is opened or closed
	std::condition_variable   m_news;
	bool                      m_end     = false;
	bool                      m_changed = false; // a wish
	bool                      m_look    = false; // for devices
	std::array<Pad, MAX_PADS> m_pads;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_PADSOUNDS_H_
