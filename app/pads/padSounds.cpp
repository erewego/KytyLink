#include "app/pads/padSounds.h"

#include "transport/sleeper.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_thread.h>

#include <algorithm>
#include <chrono>
#include <new>
#include <utility>

namespace KytyLink {

namespace {
constexpr size_t MICROPHONE_PIECE = size_t {PAD_MICROPHONE_FORMAT.frames} * PAD_MICROPHONE_FORMAT.channels * 2;
constexpr int    MOST_HEARD       = 8; // pieces that wait: nobody took them for so long, and they are old
constexpr auto   PLUGS            = std::chrono::milliseconds(250);
} // namespace

void PadSounds::EndStream::operator()(SDL_AudioStream* stream) const {
	SDL_DestroyAudioStream(stream);
}

bool PadSounds::Begin() {
	if (m_thread == nullptr && (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) != 0) {
		m_end    = false;
		m_look   = true;
		m_thread = SDL_CreateThread(Run, "pad sounds", this);
	}
	return m_thread != nullptr;
}

void PadSounds::End() {
	if (m_thread != nullptr) {
		{
			const std::lock_guard lock(m_mutex);
			m_end = true;
		}
		m_news.notify_all();
		SDL_WaitThread(std::exchange(m_thread, nullptr), nullptr);
	}
}

void PadSounds::Set(uint8_t number, const Wish& wish) {
	const std::lock_guard lock(m_mutex);
	auto&                 pad = m_pads[number];
	if (pad.wish == wish) {
		return;
	}
	if (pad.wish.pad != wish.pad) {
		pad.has = {};
		m_look  = true;
	}
	pad.wish  = wish;
	m_changed = true;
	m_news.notify_all();
}

void PadSounds::DevicesChanged() {
	const std::lock_guard lock(m_mutex);
	m_look = true;
	m_news.notify_all();
}

PadSounds::Has PadSounds::Of(uint8_t number) {
	const std::lock_guard lock(m_mutex);
	return m_pads[number].has;
}

void PadSounds::Play(uint8_t number, PadSound what, uint64_t now_us, const SoundFormat& format, std::span<const uint8_t> piece) {
	const std::lock_guard lock(m_mutex);
	if (auto* voice = m_pads[number].voice.get(); voice != nullptr) {
		(what == PadSound::Waveform ? voice->waveform : voice->speaker).Put(now_us, format, piece);
	}
}

void PadSounds::Silent(uint8_t number, PadSound what) {
	const std::lock_guard lock(m_mutex);
	if (auto* voice = m_pads[number].voice.get(); voice != nullptr) {
		(what == PadSound::Waveform ? voice->waveform : voice->speaker).Clear();
	}
}

bool PadSounds::Hear(uint8_t number, std::span<uint8_t> piece) {
	const std::lock_guard lock(m_mutex);
	SDL_AudioStream*      stream = m_pads[number].ear.stream.get();
	if (stream == nullptr || !m_pads[number].wish.listen || piece.size() < MICROPHONE_PIECE) {
		return false;
	}
	const int size = static_cast<int>(MICROPHONE_PIECE);
	while (SDL_GetAudioStreamAvailable(stream) > size * MOST_HEARD) {
		SDL_GetAudioStreamData(stream, piece.data(), size);
	}
	return SDL_GetAudioStreamAvailable(stream) >= size && SDL_GetAudioStreamData(stream, piece.data(), size) == size;
}

int PadSounds::Run(void* self) {
	static_cast<PadSounds*>(self)->Work();
	return 0;
}

void PadSounds::Work() {
	std::array<Wish, MAX_PADS> wishes;
	std::array<Wish, MAX_PADS> last;
	for (bool look = false;;) {
		{
			std::unique_lock lock(m_mutex);
			const auto       news = [&] { return m_end || m_changed || m_look; };
			const bool       open = std::ranges::any_of(m_pads, [](const Pad& p) { return p.voice != nullptr; });
			open ? static_cast<void>(m_news.wait_for(lock, PLUGS, news)) : m_news.wait(lock, news);
			if (m_end) {
				break;
			}
			m_changed = false;
			look      = std::exchange(m_look, false);
			for (size_t i = 0; i < m_pads.size(); i++) {
				wishes[i] = m_pads[i].wish;
			}
		}
		for (size_t i = 0; i < wishes.size(); i++) {
			if (last[i].pad != 0 && last[i].pad != wishes[i].pad) {
				m_places.Done(last[i].pad);
			}
		}
		last = wishes;
		if (look) {
			Find(wishes);
		}
		for (uint8_t i = 0; i < MAX_PADS; i++) {
			OpenAndClose(i, wishes[i]);
		}
	}
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		OpenAndClose(i, {});
		if (last[i].pad != 0) {
			m_places.Done(last[i].pad);
		}
	}
}

void PadSounds::Find(const std::array<Wish, MAX_PADS>& wishes) {
	std::array<SoundDevice, SoundPlaces::MOST> devices;
	std::array<BoxId, MAX_PADS>                boxes;
	size_t                                     pads = 0;
	const std::span<const SoundDevice>         all  = std::span(devices).first(m_places.Devices(devices));
	for (const Wish& wish: wishes) {
		if (wish.pad != 0) {
			boxes[pads++] = m_places.BoxOf(wish.pad);
		}
	}
	size_t which = 0;
	for (size_t i = 0; i < wishes.size(); i++) {
		const bool there    = wishes[i].pad != 0;
		m_found.sound[i]      = there ? DeviceOf(which, std::span(boxes).first(pads), all, false) : 0;
		m_found.microphone[i] = there ? DeviceOf(which, std::span(boxes).first(pads), all, true) : 0;
		which += there ? 1 : 0;
	}
	const std::lock_guard lock(m_mutex);
	for (Pad& pad: m_pads) {
		pad.refused     = 0;
		pad.refused_mic = 0;
	}
}

// Only this thread changes `voice` and `ear`, so it may look at them without the lock.
void PadSounds::OpenAndClose(uint8_t number, const Wish& wish) {
	Pad&                   pad        = m_pads[number];
	const uint32_t         sound      = wish.pad != 0 && m_found.sound[number] != pad.refused ? m_found.sound[number] : 0;
	const uint32_t         microphone = wish.pad != 0 && m_found.microphone[number] != pad.refused_mic ? m_found.microphone[number] : 0;
	std::unique_ptr<Voice> voice;
	Ear                    ear;
	const bool             change_voice = (pad.voice != nullptr ? pad.voice->device : 0) != (wish.play ? sound : 0);
	const bool             change_ear   = pad.ear.device != (wish.listen ? microphone : 0);
	if (change_voice && wish.play && sound != 0) {
		voice       = OpenVoice(sound);
		pad.refused = voice == nullptr ? sound : 0;
	}
	if (change_ear && wish.listen && microphone != 0) {
		ear.stream      = OpenMicrophone(microphone);
		ear.device      = ear.stream != nullptr ? microphone : 0;
		pad.refused_mic = ear.stream == nullptr ? microphone : 0;
	}
	const bool            plugged = (change_voice ? voice != nullptr : pad.voice != nullptr) && m_places.HasHeadphones(wish.pad);
	const std::lock_guard lock(m_mutex);
	if (change_voice) {
		pad.voice.swap(voice);
	}
	if (change_ear) {
		std::swap(pad.ear, ear);
	}
	if (pad.wish.pad == wish.pad) { // (or it is another one by now, and what is known is of the last)
		pad.has = {.sound = sound != 0 && pad.refused == 0, .microphone = microphone != 0 && pad.refused_mic == 0, .headphones = plugged};
	}
}

std::unique_ptr<PadSounds::Voice> PadSounds::OpenVoice(uint32_t device) {
	std::unique_ptr<Voice> voice(new (std::nothrow) Voice);
	const SDL_AudioSpec    spec {SDL_AUDIO_F32, PAD_SOUND_CHANNELS, 48000};
	if (voice != nullptr) {
		voice->device = device;
		voice->stream.reset(SDL_OpenAudioDeviceStream(device, &spec, Ask, voice.get()));
		if (voice->stream == nullptr || !SDL_ResumeAudioStreamDevice(voice->stream.get())) {
			voice.reset();
		}
	}
	return voice;
}

PadSounds::Stream PadSounds::OpenMicrophone(uint32_t device) {
	const SDL_AudioSpec spec {SDL_AUDIO_S16LE, PAD_MICROPHONE_FORMAT.channels, static_cast<int>(PAD_MICROPHONE_FORMAT.rate)};
	Stream              stream(SDL_OpenAudioDeviceStream(device, &spec, nullptr, nullptr));
	if (stream != nullptr && !SDL_ResumeAudioStreamDevice(stream.get())) {
		stream.reset();
	}
	return stream;
}

// SDL's thread for the device.
void PadSounds::Ask(void* voice, SDL_AudioStream* stream, int more, int /*total*/) {
	auto&          from = *static_cast<Voice*>(voice);
	const uint64_t now  = NowUs();
	for (size_t left = static_cast<size_t>(std::max(more, 0)) / (PAD_SOUND_CHANNELS * sizeof(float)); left != 0;) {
		const size_t frames = std::min(left, Voice::FRAMES);
		for (const size_t first: {size_t {0}, size_t {2}}) {
			(first == 0 ? from.speaker : from.waveform).Take(now, std::span(from.two).first(frames * 2));
			for (size_t i = 0; i < frames; i++) {
				from.four[i * PAD_SOUND_CHANNELS + first]     = from.two[i * 2];
				from.four[i * PAD_SOUND_CHANNELS + first + 1] = from.two[i * 2 + 1];
			}
		}
		SDL_PutAudioStreamData(stream, from.four.data(), static_cast<int>(frames * PAD_SOUND_CHANNELS * sizeof(float)));
		left -= frames;
	}
}

} // namespace KytyLink
