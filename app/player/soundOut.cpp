#include "app/player/loudspeakers.h"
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
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

constexpr int      FIRST_RATE = 48000;
constexpr uint64_t LOOK_US    = 500000; // from one look at the output to the next

class SoundOutSdl final: public PlayerSound {
public:
	explicit SoundOutSdl(SoundOutputs outputs): m_outputs(outputs) {}
	~SoundOutSdl() override { End(); }

	bool Begin(PlayerFeed& feed, Error& error) override {
		End();
		m_feed  = &feed;
		m_store = std::make_unique<SoundStore>();
		m_comes = 2;
		m_rests = false;
		m_again = false;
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
		m_rests = rests;
		m_again = false;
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
	// Each output is asked while it is closed: the others now and then, and the one in use before it is opened (Loudspeakers has the reason). Then most changes from one to another, which SDL makes by
	// itself, need no opening anew. While a title comes in two channels there never is one: an output that is in use as soon as it is there counts as two then, until the sound begins again.
	uint8_t Speakers(uint64_t now_us) override {
		if (m_feed == nullptr || m_rests || (m_stream == nullptr && !m_again)) {
			return m_speakers.Now();
		}
		if (now_us >= m_look_at) {
			m_look_at = now_us + LOOK_US;
			if (m_stream == nullptr) { // it was closed to be opened anew, and there was none any more
				m_again = !Open();
			} else {
				// (for a moment another number comes than it was opened with, and an output that SDL goes to just then it opens with that)
				if (const SoundOutput now = Usual(); now.channels == m_comes) {
					m_speakers.Open(now, now.channels);
				} else {
					m_speakers.Open(now, m_opened);
				}
				const auto others = Others();
				for (const auto& one: others) {
					m_speakers.Closed(one);
				}
				m_speakers.Only(others);
			}
		}
		if (m_stream != nullptr && m_opened != Wants()) {
			Close();
			m_again = !Open();
		}
		return m_speakers.Now();
	}
	void                       Silent(bool silent) override { m_silent = silent; }
	[[nodiscard]] SoundFigures Figures() const override {
		const std::lock_guard lock(m_mutex);
		return m_figures;
	}

private:
	[[nodiscard]] int Wants() const { return m_comes > 2 ? m_speakers.Now() : 2; } // for two channels two, however many it has: what the system does with these is its own
	static SoundOutput About(SDL_AudioDeviceID which) {
		SDL_AudioSpec     spec {};
		const char* const name = SDL_GetAudioDeviceName(which);
		return {name != nullptr ? name : "", SDL_GetAudioDeviceFormat(which, &spec, nullptr) ? spec.channels : 2};
	}
	[[nodiscard]] SoundOutput Usual() const {
		if (m_outputs.usual != nullptr) {
			return m_outputs.usual(m_stream != nullptr ? m_opened : 0);
		}
		return About(m_stream != nullptr ? SDL_GetAudioStreamDevice(m_stream) : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
	}
	[[nodiscard]] std::vector<SoundOutput> Others() const {
		if (m_outputs.others != nullptr) {
			return m_outputs.others();
		}
		std::vector<SoundOutput> others;
		int                      count = 0;
		SDL_AudioDeviceID* const all   = SDL_GetAudioPlaybackDevices(&count);
		for (int i = 0; i < count; i++) {
			if (auto one = About(all[i]); one.name != m_speakers.Name()) {
				others.push_back(std::move(one));
			}
		}
		SDL_free(all);
		return others;
	}
	bool Open() {
		const SoundOutput now = Usual();
		m_speakers.Closed(now);
		m_speakers.Open(now, now.channels); // (its name alone)
		m_opened   = Wants();
		m_rate     = FIRST_RATE;
		m_channels = m_opened;
		// 10 ms at once: SDL's own choice is twice as much. Only for this one, the pads open theirs in their own way.
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "480");
		const SDL_AudioSpec spec {SDL_AUDIO_F32, m_opened, FIRST_RATE};
		m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Wanted, this); // when the usual output becomes another one it follows
		SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES);
		if (m_stream != nullptr && !SDL_ResumeAudioStreamDevice(m_stream)) {
			Close();
		}
		return m_stream != nullptr;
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
		const int channels = static_cast<int>(m_store->Channels());
		m_comes            = channels;
		if (m_store->Rate() != 0 && (static_cast<int>(m_store->Rate()) != m_rate || channels != m_channels)) {
			// (SDL makes what fits the output of it: until that is open for as many, and when the title still comes for the one before)
			const SDL_AudioSpec spec {SDL_AUDIO_F32, channels, static_cast<int>(m_store->Rate())};
			if (!SDL_SetAudioStreamFormat(stream, &spec, nullptr)) {
				return; // (as what it is now it would be noise)
			}
			more_bytes = more_bytes / m_channels * channels;
			m_rate     = spec.freq;
			m_channels = channels;
		}
		m_store->Silent(m_silent);
		std::array<float, 512> some;
		const size_t           each = static_cast<size_t>(channels);
		for (size_t left = static_cast<size_t>(std::max(more_bytes, 0)) / sizeof(float) / each * each; left != 0;) {
			const auto part = std::span(some).first(std::min(left, some.size() / each * each));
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
		             .loud       = m_store->Loud(),
		             .channels   = m_store->Channels()};
	}

	PlayerFeed*               m_feed   = nullptr;
	SDL_AudioStream*          m_stream = nullptr;
	std::unique_ptr<SoundStore> m_store;
	int                       m_rate = 0; // that the stream is told
	int                       m_channels = 2; // the same
	std::atomic<int>          m_comes = 2; // channels of what comes, for the window's thread
	// The window's thread:
	SoundOutputs              m_outputs;
	bool                      m_rests   = false;
	bool                      m_again   = false; // it is to be opened as soon as there is one
	int                       m_opened  = 2;     // channels that the output was asked for
	uint64_t                  m_look_at = 0;
	Loudspeakers              m_speakers;
	std::atomic<bool>         m_silent = false;
	mutable std::mutex        m_mutex; // for the figures alone
	SoundFigures              m_figures;
};

} // namespace

std::unique_ptr<PlayerSound> MakeSound(SoundOutputs outputs) {
	return std::make_unique<SoundOutSdl>(outputs);
}

} // namespace KytyLink
