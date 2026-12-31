#include "session/padsEnd.h"

#include "transport/sleeper.h"

#include <algorithm>
#include <new>
#include <utility>

namespace KytyLink {

namespace {

// Strength and frequency, or the motors of a classic pad: the heavy one is on the left.
std::array<float, 2> StrengthOf(const PadEffects& e) {
	return {std::max(e.haptics[0].strength, static_cast<float>(e.low_motor) / 65535.0f), std::max(e.haptics[1].strength, static_cast<float>(e.high_motor) / 65535.0f)};
}

} // namespace

void PadsEnd::Begin(MediaEnd& media, uint32_t connection) {
	const std::lock_guard lock(m_mutex);
	m_media      = &media;
	m_connection = connection;
	m_recentre   = m_wants_recentre = false;
	m_best.reset();
}

void PadsEnd::End() {
	const std::lock_guard lock(m_mutex);
	m_connection = 0;
	m_media      = nullptr;
	for (auto& pad: m_pads) {
		pad.reset();
	}
}

PadsEnd::Pad* PadsEnd::Find(uint8_t pad) {
	return pad < MAX_PADS && m_pads[pad] != nullptr && m_pads[pad]->there ? m_pads[pad].get() : nullptr;
}

// ---- The pads' own thread

void PadsEnd::Describe(const PadDescription& about) {
	const std::lock_guard lock(m_mutex);
	if (m_media == nullptr || about.pad >= MAX_PADS) {
		return;
	}
	auto& pad = m_pads[about.pad];
	if (pad == nullptr) {
		pad.reset(new (std::nothrow) Pad(about.pad, m_media->Way()));
		if (pad == nullptr) {
			return;
		}
	}
	if (!pad->there) { // what is still on its way for the one before is not for this one
		pad->there       = true;
		pad->state_bytes = 0;
		pad->pace        = {};
		pad->moved       = {};
		pad->heard_us    = 0;
		pad->wanted      = {};
		pad->strongest   = {};
		pad->waveform    = PadSoundReceiver(PadSound::Waveform, about.pad, PAD_WAVEFORM_WAITS);
		pad->speaker     = PadSoundReceiver(PadSound::Speaker, about.pad, PAD_SPEAKER_WAITS);
		if (m_best) {
			pad->waveform.BestTrip(*m_best);
			pad->speaker.BestTrip(*m_best);
		}
	}
	pad->about     = about;
	pad->say_about = true;
	pad->microphone.Described(about);
}

void PadsEnd::Gone(uint8_t number) {
	const std::lock_guard lock(m_mutex);
	if (number < MAX_PADS) {
		m_given[number] = {};
	}
	if (Pad* pad = Find(number); pad != nullptr) {
		pad->there     = false;
		pad->say_gone  = pad->say_gone || pad->described;
		pad->say_about = false;
		pad->described = false;
		pad->again.Stop();
		pad->microphone.Gone(number);
	}
}

void PadsEnd::SendState(uint8_t number, const Pad& pad) {
	m_media->Leave([&](std::span<uint8_t> room) {
		return KytyLink::SendState(Channel::Input, PadKind(number), std::span(pad.state).first(pad.state_bytes), m_media->Way(), room);
	});
}

void PadsEnd::State(uint8_t number, const PadState& state) {
	const std::lock_guard lock(m_mutex);
	Pad*                  pad = Find(number);
	if (pad == nullptr) {
		return;
	}
	const uint64_t now = NowUs();
	if (IsMoved(pad->moved, state)) {
		pad->moved    = state;
		pad->heard_us = std::max(static_cast<uint32_t>(now), 1u);
	}
	if (std::array<uint8_t, 256> room; WritePadState(state, room) == 0) { // a sensor that says what cannot be: the next one will be right
		pad->state_bytes = 0;
		return;
	}
	if (pad->pace.Takes(now, state)) {
		SendNext(now, number, *pad, true);
	} else {
		SendWaiting(now);
	}
}

void PadsEnd::SendNext(uint64_t now_us, uint8_t number, Pad& pad, bool at_once) {
	pad.state_bytes = WritePadState(pad.pace.Next(at_once), pad.state, pad.heard_us);
	if (pad.state_bytes != 0) {
		SendState(number, pad);
		pad.again.Sent(now_us, pad.pace.AgainUs(now_us));
	}
}

// All that waits, if it is time.
void PadsEnd::SendWaiting(uint64_t now_us) {
	bool any = false;
	for (uint8_t i = 0; now_us >= m_waiting_due && i < MAX_PADS; i++) {
		if (Pad* pad = Find(i); pad != nullptr && pad->pace.Waits()) {
			SendNext(now_us, i, *pad, false);
			any = true;
		}
	}
	if (any) { // in step, however late this one was
		m_waiting_due = now_us - m_waiting_due < PadPace::EVERY_US ? m_waiting_due + PadPace::EVERY_US : now_us + PadPace::EVERY_US;
	}
}

bool PadsEnd::ListensTo(uint8_t number) {
	const std::lock_guard lock(m_mutex);
	const Pad*            pad = Find(number);
	return pad != nullptr && pad->microphone.On(NowUs());
}

void PadsEnd::Heard(uint8_t number, const SoundFormat& format, std::span<const uint8_t> piece) {
	const std::lock_guard lock(m_mutex);
	if (Pad* pad = Find(number); pad != nullptr) {
		m_media->Leave([&](std::span<uint8_t> room) { return pad->microphone.Send(NowUs(), format, piece, room); });
	}
}

bool PadsEnd::TakeEffects(uint8_t number, PadEffects& effects) {
	if (number >= MAX_PADS) {
		return false;
	}
	const std::lock_guard lock(m_mutex);
	const Pad*            pad = Find(number);
	const uint64_t        age = pad != nullptr ? pad->effects.Age(NowUs()) : NEVER;
	const PadEffects      now = age < Repeats::GONE_US ? pad->wanted : PadEffects {};
	if (now == m_given[number]) {
		return false;
	}
	effects = m_given[number] = now;
	return true;
}

bool PadsEnd::TakeSound(uint8_t number, PadSound what, uint64_t now_us, PadSoundPiece& piece) {
	const std::lock_guard lock(m_mutex);
	Pad*                  pad = Find(number);
	if (pad == nullptr || (what != PadSound::Waveform && what != PadSound::Speaker) ||
	    !(what == PadSound::Waveform ? pad->waveform : pad->speaker).Take(now_us, piece)) {
		return false;
	}
	std::copy(piece.bytes.begin(), piece.bytes.end(), m_playing.begin()); // the next one may arrive in its place
	piece.bytes = std::span(m_playing).first(piece.bytes.size());
	return true;
}

std::array<float, 2> PadsEnd::Strongest(uint8_t number) {
	const std::lock_guard lock(m_mutex);
	Pad*                  pad = Find(number);
	if (pad == nullptr) {
		return {};
	}
	const auto most = std::exchange(pad->strongest, {});
	if (pad->effects.Age(NowUs()) >= Repeats::GONE_US) {
		return {};
	}
	const auto now = StrengthOf(pad->wanted);
	return {std::max(most[0], now[0]), std::max(most[1], now[1])};
}

void PadsEnd::Headset(const HeadsetState& state) {
	const std::lock_guard    lock(m_mutex);
	std::array<uint8_t, 1024> bytes;
	const size_t             size = WriteHeadsetState(state, bytes);
	if (m_media != nullptr && size != 0) {
		m_media->Leave([&](std::span<uint8_t> room) {
			return KytyLink::SendState(Channel::Input, HEADSET_KIND, std::span<const uint8_t>(bytes).first(size), m_media->Way(), room);
		});
	}
}

// ---- The session's threads

bool PadsEnd::Message(uint64_t now_us, std::span<const uint8_t> message) {
	if (ReadRecentre(message)) {
		m_wants_recentre = true;
		return true;
	}
	MicrophoneAsk ask;
	if (!ReadMicrophoneAsk(message, ask)) {
		return false;
	}
	const std::lock_guard lock(m_mutex);
	if (Pad* pad = Find(ask.pad); pad != nullptr) {
		pad->microphone.Asked(now_us, ask);
	}
	return true;
}

void PadsEnd::Send(Line& line) {
	std::array<uint8_t, 512> message;
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		size_t size = 0;
		do { // the line may have to wait, and not with this lock
			{
				const std::lock_guard lock(m_mutex);
				Pad*                  pad = m_pads[i].get();
				size                      = 0;
				if (pad != nullptr && pad->say_gone) {
					pad->say_gone = false;
					size          = WritePadGone(i, message);
				} else if (pad != nullptr && pad->say_about) {
					pad->say_about = false;
					pad->described = true;
					size           = WritePadDescription(pad->about, message);
				}
			}
			if (size != 0) {
				line.Say(std::span<const uint8_t>(message).first(size));
			}
		} while (size != 0);
	}
	if (m_recentre.exchange(false)) {
		line.Say(std::span<const uint8_t>(message).first(WriteRecentre(message)));
	}
}

void PadsEnd::BestTrip(int64_t trip_us) {
	const std::lock_guard lock(m_mutex);
	m_best = trip_us;
	for (auto& pad: m_pads) {
		if (pad != nullptr) {
			pad->waveform.BestTrip(trip_us);
			pad->speaker.BestTrip(trip_us);
		}
	}
}

void PadsEnd::Receive(uint64_t now_us, const Opened& message) {
	const std::lock_guard    lock(m_mutex);
	std::span<const uint8_t> bytes;
	for (auto& pad: m_pads) { // each knows its own
		if (pad == nullptr || !pad->there) {
			continue;
		}
		if (message.header.channel == Channel::Effects) {
			PadEffects effects;
			if (pad->effects.Receive(now_us, message, bytes) && ReadPadEffects(bytes, effects)) {
				pad->wanted      = effects;
				const auto shake = StrengthOf(effects);
				pad->strongest   = {std::max(pad->strongest[0], shake[0]), std::max(pad->strongest[1], shake[1])};
			}
		} else {
			pad->waveform.Receive(now_us, message);
			pad->speaker.Receive(now_us, message);
		}
	}
}

uint64_t PadsEnd::NextDue() {
	const std::lock_guard lock(m_mutex);
	uint64_t              due = NEVER;
	for (const auto& pad: m_pads) {
		due = pad != nullptr ? std::min({due, pad->again.Due(), pad->there && pad->pace.Waits() ? m_waiting_due : NEVER}) : due;
	}
	return due;
}

void PadsEnd::Repeat(uint64_t now_us) {
	const std::lock_guard lock(m_mutex);
	SendWaiting(now_us);
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		if (Pad* pad = Find(i); pad != nullptr && now_us >= pad->again.Due()) {
			if (pad->state_bytes != 0) {
				SendState(i, *pad);
			}
			pad->again.Again(now_us);
		}
	}
}

} // namespace KytyLink
