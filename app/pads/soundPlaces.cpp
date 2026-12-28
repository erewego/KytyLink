#include "app/pads/soundPlaces.h"

#include "app/pads/dualSense.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_hidapi.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>

namespace KytyLink {

namespace {

bool IsKnown(const BoxId& box) {
	return box != BoxId {};
}

} // namespace

uint32_t DeviceOf(size_t pad, std::span<const BoxId> pads, std::span<const SoundDevice> devices, bool recording) {
	uint32_t same = 0, like = 0;
	size_t   sames = 0, likes = 0, strangers = 0;
	for (const SoundDevice& d: devices) {
		if (d.recording != recording || (!recording && d.channels != PAD_SOUND_CHANNELS)) {
			continue;
		}
		if (IsKnown(pads[pad]) && d.box == pads[pad]) {
			same = d.id;
			sames++;
		}
		if (d.like_pad) {
			like = d.id;
			likes++;
			strangers += IsKnown(pads[pad]) && IsKnown(d.box) ? 1 : 0;
		}
	}
	if (sames != 0) {
		return sames == 1 ? same : 0;
	}
	return pads.size() == 1 && likes == 1 && strangers == 0 ? like : 0;
}

size_t SystemSoundPlaces::Devices(std::span<SoundDevice> into) {
	size_t count = 0;
	for (const bool recording: {false, true}) {
		int                n   = 0;
		SDL_AudioDeviceID* all = recording ? SDL_GetAudioRecordingDevices(&n) : SDL_GetAudioPlaybackDevices(&n);
		for (int i = 0; all != nullptr && i < n && count < into.size(); i++) {
			SDL_AudioSpec spec = {};
			const char*   name = SDL_GetAudioDeviceName(all[i]);
			if (name == nullptr || !SDL_GetAudioDeviceFormat(all[i], &spec, nullptr)) {
				continue; // it is just going
			}
			into[count++] = {.id        = all[i],
			                 .recording = recording,
			                 .channels  = spec.channels,
			                 .like_pad  = SDL_strcasestr(name, "DualSense") != nullptr || SDL_strstr(name, "Wireless Controller") != nullptr};
		}
		SDL_free(all);
	}
	SystemBoxesOfDevices(into.first(count));
	return count;
}

BoxId SystemSoundPlaces::BoxOf(uint32_t pad) {
	const char* path = SDL_GetJoystickPathForID(pad);
	return path != nullptr ? SystemBoxOfPad(path) : BoxId {};
}

// SDL reads the plugs and does not tell. The pad's reports go to everyone who has it open, so they are read once more here, and nothing is written.
bool SystemSoundPlaces::HasHeadphones(uint32_t pad) {
	auto ear = std::ranges::find(m_ears, pad, &Ear::pad);
	if (ear == m_ears.end()) {
		ear              = std::ranges::find(m_ears, 0u, &Ear::pad);
		const char* path = SDL_GetJoystickPathForID(pad);
		if (ear == m_ears.end() || path == nullptr) {
			return false;
		}
		*ear = {.pad = pad, .device = SDL_hid_open_path(path)}; // without one: it is not asked again and again
	}
	std::array<uint8_t, 128> report;
	for (int left = 256; ear->device != nullptr && left > 0; left--) {
		const int size = SDL_hid_read_timeout(static_cast<SDL_hid_device*>(ear->device), report.data(), report.size(), 0);
		if (size <= 0) {
			break;
		}
		ear->has = KytyLink::HasHeadphones(std::span<const uint8_t>(report).first(static_cast<size_t>(size))).value_or(ear->has);
	}
	return ear->has;
}

void SystemSoundPlaces::Done(uint32_t pad) {
	if (const auto ear = std::ranges::find(m_ears, pad, &Ear::pad); pad != 0 && ear != m_ears.end()) {
		if (ear->device != nullptr) {
			SDL_hid_close(static_cast<SDL_hid_device*>(ear->device));
		}
		*ear = {};
	}
}

SystemSoundPlaces::~SystemSoundPlaces() {
	for (const Ear& ear: std::array(m_ears)) {
		Done(ear.pad);
	}
}

} // namespace KytyLink
