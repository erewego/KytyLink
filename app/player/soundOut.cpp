#include "app/player/player.h"
#include "app/player/soundStore.h"
#include "transport/sleeper.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_hints.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <span>

namespace KytyLink {

namespace {

constexpr int FIRST_RATE = 48000;

class SoundOutSdl final: public PlayerSound {
public:
	~SoundOutSdl() override { End(); }

	bool Begin(PlayerFeed& feed, Error& error) override {
		End();
		m_feed  = &feed;
		m_store = std::make_unique<SoundStore>();
		if (!Open()) {
			std::array<char, 150> text;
			std::snprintf(text.data(), text.size(), "No sound here: %s", SDL_GetError());
			error.Set(text.data());
			End();
			return false;
		}
		return true;
	}
	bool Rest(bool rests) override {
		if (rests) {
			Close();
		}
		return rests || m_feed == nullptr || m_stream != nullptr || Open();
	}
	void End() override {
		Close();
		m_store.reset();
		m_feed = nullptr;
	}
	void                       Silent(bool silent) override { m_silent = silent; }
	[[nodiscard]] SoundFigures Figures() const override {
		const std::lock_guard lock(m_mutex);
		return m_figures;
	}

private:
	bool Open() {
		m_rate = FIRST_RATE;
		// 10 ms at once: SDL's own choice is twice as much. Only for this one, the pads open theirs in their own way.
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "480");
		const SDL_AudioSpec spec {SDL_AUDIO_F32, 2, FIRST_RATE};
		m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Wanted, this); // when the usual output becomes another one it follows
		SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES);
		return m_stream != nullptr && SDL_ResumeAudioStreamDevice(m_stream);
	}
	void Close() {
		if (m_stream != nullptr) {
			SDL_DestroyAudioStream(m_stream); // after it Wanted is not called any more
			m_stream = nullptr;
		}
	}
	// In SDL's thread, which holds the stream's lock.
	static void SDLCALL Wanted(void* self, SDL_AudioStream* stream, int more_bytes, int /*all_bytes*/) {
		static_cast<SoundOutSdl*>(self)->Give(stream, more_bytes);
	}
	void Give(SDL_AudioStream* stream, int more_bytes) {
		const uint64_t now = NowUs();
		SoundToPlay    piece;
		while (m_feed->TakeSound(now, piece)) {
			m_store->Put(piece.format, piece.missing, piece.bytes);
		}
		if (m_store->Rate() != 0 && static_cast<int>(m_store->Rate()) != m_rate) {
			const SDL_AudioSpec spec {SDL_AUDIO_F32, 2, static_cast<int>(m_store->Rate())};
			if (SDL_SetAudioStreamFormat(stream, &spec, nullptr)) {
				m_rate = spec.freq;
			}
		}
		m_store->Silent(m_silent);
		std::array<float, 512> some;
		for (size_t left = static_cast<size_t>(std::max(more_bytes, 0)) / sizeof(float) / 2 * 2; left != 0;) {
			const auto part = std::span(some).first(std::min(left, some.size()));
			m_store->Take(part);
			SDL_PutAudioStreamData(stream, part.data(), static_cast<int>(part.size_bytes()));
			left -= part.size();
		}
		const std::lock_guard lock(m_mutex);
		m_figures = {.rate       = m_store->Rate(),
		             .waiting_ms = m_store->WaitingMs(),
		             .pieces     = m_store->Pieces(),
		             .missing    = m_store->Missing(),
		             .dry        = m_store->Dry(),
		             .cut        = m_store->Cut(),
		             .loud       = m_store->Loud()};
	}

	PlayerFeed*               m_feed   = nullptr;
	SDL_AudioStream*          m_stream = nullptr;
	std::unique_ptr<SoundStore> m_store;
	int                       m_rate = 0; // that the stream is told
	std::atomic<bool>         m_silent = false;
	mutable std::mutex        m_mutex; // for the figures alone
	SoundFigures              m_figures;
};

} // namespace

std::unique_ptr<PlayerSound> MakeSound() {
	return std::make_unique<SoundOutSdl>();
}

} // namespace KytyLink
