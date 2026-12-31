#include "session/hostPads.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace KytyLink {

namespace {

constexpr uint32_t MOST_NOTHING = 12; // that there are no effects is said so often, for a second: after that the app knows it by itself

} // namespace

void HostPads::Begin(MediaEnd& media, bool recentres) {
	const std::lock_guard lock(m_mutex);
	m_media     = &media;
	m_recentres = recentres;
	m_recentre  = false;
	m_apart_us = NOT_KNOWN;
	(void)m_input.Take();
	m_headset_states.emplace(Channel::Input, HEADSET_KIND);
	m_headset = {};
}

void HostPads::End() {
	const std::lock_guard lock(m_mutex);
	m_media     = nullptr;
	m_recentres = false;
	m_headset_states.reset();
	m_headset = {};
	for (auto& pad: m_pads) {
		pad.reset();
	}
}

HostPads::Pad* HostPads::Find(uint8_t pad) {
	return pad < MAX_PADS && m_pads[pad] != nullptr && m_pads[pad]->there ? m_pads[pad].get() : nullptr;
}

bool HostPads::Look(uint64_t now_us, uint8_t number, HostPad& out) {
	const std::lock_guard lock(m_mutex);
	const Pad*            pad = Find(number);
	out                       = {};
	if (pad == nullptr) {
		return false;
	}
	out.plugged   = pad->plugged;
	out.described = pad->described;
	out.about     = pad->about;
	out.state     = pad->input.State();
	out.turned    = pad->input.Turned();
	out.heard_us  = pad->input.HeardUs();
	if (const uint64_t age = pad->input.Age(now_us); age != NEVER && age > Repeats::GONE_US) {
		const PadState last = out.state;
		out.state           = {.presses = last.presses, .battery = last.battery};
		for (size_t i = 0; i < last.touches.size(); i++) {
			out.state.touches[i].count = last.touches[i].count;
		}
	}
	return true;
}

bool HostPads::Look(uint64_t now_us, HostHeadset& out) {
	const std::lock_guard lock(m_mutex);
	out = {.state = m_headset, .age_us = m_headset_states ? m_headset_states->Age(now_us) : NEVER, .recentred = m_recentred};
	return m_headset.number != 0;
}

bool HostPads::Recentre() {
	const std::lock_guard lock(m_mutex);
	m_recentre = m_recentres;
	return m_recentres;
}

void HostPads::WasRead(uint64_t now_us, uint8_t number, uint32_t heard_us) {
	const int64_t         apart = m_apart_us;
	const std::lock_guard lock(m_mutex);
	Pad*                  pad = Find(number);
	if (pad == nullptr || heard_us == 0) {
		return;
	}
	if (apart != NOT_KNOWN) {
		pad->unread.Read(now_us, apart, heard_us, m_input);
	}
}

std::optional<Times> HostPads::TakeInput() {
	const std::lock_guard lock(m_mutex);
	return m_input.Take();
}

void HostPads::SendEffects(uint8_t number, const Pad& pad) {
	m_media->Leave([&](std::span<uint8_t> room) {
		return SendState(Channel::Effects, PadKind(number), std::span(pad.effects).first(pad.effects_bytes), m_media->Way(), room);
	});
}

bool HostPads::SetEffects(uint64_t now_us, uint8_t number, const PadEffects& effects) {
	std::array<uint8_t, 256> bytes;
	const size_t             size = WritePadEffects(effects, bytes);
	const std::lock_guard    lock(m_mutex);
	Pad*                     pad = Find(number);
	if (pad == nullptr || size == 0) {
		return false;
	}
	if (size != pad->effects_bytes || std::memcmp(bytes.data(), pad->effects.data(), size) != 0) {
		std::memcpy(pad->effects.data(), bytes.data(), size);
		pad->effects_bytes = size;
		pad->nothing       = effects == PadEffects {} ? 1 : 0;
		SendEffects(number, *pad);
		pad->again.Sent(now_us);
	}
	return true;
}

bool HostPads::SendSound(uint64_t now_us, uint8_t number, PadSound what, const SoundFormat& format, std::span<const uint8_t> piece) {
	const std::lock_guard lock(m_mutex);
	Pad*                  pad = Find(number);
	if (pad == nullptr || (what != PadSound::Waveform && what != PadSound::Speaker)) {
		return false;
	}
	auto& sender = what == PadSound::Waveform ? pad->waveform : pad->speaker;
	return m_media->Leave([&](std::span<uint8_t> room) { return sender.Send(now_us, format, piece, room); });
}

void HostPads::Listen(uint8_t number, bool listen) {
	const std::lock_guard lock(m_mutex);
	if (Pad* pad = Find(number); pad != nullptr) {
		pad->listener.Listen(listen);
	}
}

bool HostPads::TakeMicrophone(uint64_t now_us, uint8_t number, PadSoundPiece& piece, std::span<uint8_t> room) {
	const std::lock_guard lock(m_mutex);
	Pad*                  pad = Find(number);
	if (pad == nullptr || !pad->listener.Take(now_us, piece) || piece.bytes.size() > room.size()) {
		piece = {};
		return false;
	}
	std::copy(piece.bytes.begin(), piece.bytes.end(), room.begin());
	piece.bytes = room.first(piece.bytes.size());
	return true;
}

bool HostPads::Message(std::span<const uint8_t> message) {
	PadDescription        about;
	uint8_t               gone = 0;
	const std::lock_guard lock(m_mutex);
	if (ReadPadDescription(message, about)) {
		auto& pad = m_pads[about.pad];
		if (pad == nullptr) {
			pad.reset(new (std::nothrow) Pad(about.pad, m_media->Way()));
			if (pad == nullptr) { // the title does without this pad
				return true;
			}
		}
		if (!pad->there) {
			pad->there         = true;
			pad->plugged       = ++m_plugged;
			pad->effects_bytes = 0;
			pad->unread        = {};
			pad->again.Stop();
			pad->listener.Listen(false); // that was meant for the one before
		}
		pad->described = ++m_described;
		pad->about     = about;
		pad->input.Described();
		pad->listener.Described(about);
		pad->waveform.Described(about);
		pad->speaker.Described(about);
		return true;
	}
	if (ReadPadGone(message, gone)) {
		if (Pad* pad = Find(gone); pad != nullptr) {
			pad->there = false;
			pad->again.Stop();
			pad->input.Gone();
			pad->listener.Gone(gone);
			pad->waveform.Gone(gone);
			pad->speaker.Gone(gone);
		}
		return true;
	}
	if (ReadRecentre(message)) {
		m_recentred++;
		return true;
	}
	return false;
}

void HostPads::Send(uint64_t now_us, Line& line) {
	std::array<uint8_t, 64> message;
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		size_t size = 0;
		do { // the line may have to wait, and not with this lock
			{
				const std::lock_guard lock(m_mutex);
				size = m_pads[i] != nullptr ? m_pads[i]->listener.Next(now_us, message) : 0;
			}
			if (size != 0) {
				line.Say(std::span<const uint8_t>(message).first(size));
			}
		} while (size != 0);
	}
	bool recentre = false;
	{
		const std::lock_guard lock(m_mutex);
		recentre = std::exchange(m_recentre, false);
	}
	if (recentre) {
		line.Say(std::span<const uint8_t>(message).first(WriteRecentre(message)));
	}
}

void HostPads::Receive(uint64_t now_us, const Opened& message) {
	const std::lock_guard    lock(m_mutex);
	std::span<const uint8_t> bytes;
	HeadsetState             state;
	if (message.header.channel == Channel::Input && message.header.kind == HEADSET_KIND) {
		if (m_headset_states && m_headset_states->Receive(now_us, message, bytes) && ReadHeadsetState(bytes, state)) {
			m_headset = state;
		}
		return;
	}
	for (auto& pad: m_pads) { // each knows its own
		if (pad == nullptr) {
			continue;
		}
		if (message.header.channel == Channel::Input) {
			const uint32_t before = pad->input.HeardUs();
			if (pad->input.Receive(now_us, message) && pad->input.HeardUs() != 0 && pad->input.HeardUs() != before) {
				pad->unread.Add(pad->input.HeardUs());
			}
		} else {
			pad->listener.Receive(now_us, message);
		}
	}
}

uint64_t HostPads::NextDue() {
	const std::lock_guard lock(m_mutex);
	uint64_t              due = NEVER;
	for (const auto& pad: m_pads) {
		due = pad != nullptr ? std::min(due, pad->again.Due()) : due;
	}
	return due;
}

void HostPads::Repeat(uint64_t now_us) {
	const std::lock_guard lock(m_mutex);
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		Pad* pad = Find(i);
		if (pad == nullptr || now_us < pad->again.Due()) {
			continue;
		}
		SendEffects(i, *pad);
		pad->again.Again(now_us);
		if (pad->nothing != 0 && ++pad->nothing > MOST_NOTHING) {
			pad->again.Stop();
		}
	}
}

} // namespace KytyLink
