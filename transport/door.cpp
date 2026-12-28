#include "transport/door.h"

#include "transport/sleeper.h"

#include <algorithm>
#include <utility>

namespace KytyLink {

FirstMessages::Mark FirstMessages::MarkOf(Throwaway key) {
	Mark mark;
	std::copy_n(key.begin(), mark.size(), mark.begin());
	return mark;
}

bool FirstMessages::Find(const Mark& mark) const {
	const auto end = m_marks.begin() + static_cast<std::ptrdiff_t>(std::min(m_count, REMEMBERED));
	return std::find(m_marks.begin(), end, mark) != end;
}

bool FirstMessages::Has(Throwaway key) const {
	const std::lock_guard lock(m_mutex);
	return Find(MarkOf(key));
}

bool FirstMessages::Add(Throwaway key) {
	const std::lock_guard lock(m_mutex);
	const auto            mark = MarkOf(key);
	if (Find(mark)) {
		return false;
	}
	m_marks[m_count++ % REMEMBERED] = mark;
	return true;
}

bool Door::Open(const Address& local, const Admits& admits, FirstMessages& answered, Error& error, CipherSet ciphers) {
	Close();
	m_admits   = admits;
	m_answered = &answered;
	m_ciphers  = ciphers;
	return CryptoReady(error) && m_listening.Listen(local, error);
}

void Door::Close() {
	m_listening.Close();
	m_next.Close();
	m_sent_away = 0;
	for (auto& guest: m_guests) {
		LetGo(guest);
	}
}

void Door::LetGo(Guest& guest, bool cut) {
	cut ? guest.connection.Cut() : guest.connection.Close();
	guest.handshake.Forget();
	guest.answered = false;
	guest.wanted   = Handshake::HEAD_BYTES;
	guest.here     = 0;
}

// A free one, or that of the one who is the next to go: of those from the same address, when there are enough of them.
Door::Guest& Door::PlaceFor(const Address& from) {
	const auto   same     = [&](const Guest& g) { return g.connection.IsOpen() && g.from.family == from.family && g.from.bytes == from.bytes; };
	const auto   here     = [&](auto which) { return static_cast<size_t>(std::count_if(m_guests.begin(), m_guests.end(), which)); };
	const bool   full     = here(same) >= MAX_OF_ONE_ADDRESS;
	const size_t answered = here([&](const Guest& g) { return g.answered && (!full || same(g)); });
	const bool   first    = answered * 2 > (full ? MAX_OF_ONE_ADDRESS : MAX_GUESTS); // one of these has to go
	const auto   stays    = [&](const Guest& g) { return std::pair(g.answered != first, g.until_us); }; // the greater, the longer
	Guest*       place    = nullptr;
	for (auto& guest: m_guests) {
		if (!guest.connection.IsOpen()) {
			if (!full) {
				return guest;
			}
		} else if ((!full || same(guest)) && (place == nullptr || stays(guest) < stays(*place))) {
			place = &guest;
		}
	}
	return *place; // there is one: either some are from the same address, or none was free
}

// All who are waiting outside, before anything is worked out for those at the door: it is quick, and the system has room for few. But nobody goes for another
// while something that he has said was not heard: then it stops there, and goes on after that. False: an error.
bool Door::LetCome(Error& error) {
	for (int i = 0; i < 64; i++) {
		if (!m_next.IsOpen() && !m_listening.Accept(0, m_next, m_next_from, error)) {
			return !error.Any();
		}
		Guest& place = PlaceFor(m_next_from);
		if (place.connection.IsOpen()) {
			if (System::WaitFor(place.connection.m_socket, false, 0)) {
				return true;
			}
			LetGo(place, true);
			m_sent_away++;
		}
		place.connection = std::move(m_next);
		place.from       = m_next_from;
		place.until_us   = NowUs() + GUEST_US;
	}
	return true;
}

Door::Got Door::Next(uint64_t until_us, ControlWay& way, Address& from, Error& error) {
	std::array<System::Socket, MAX_GUESTS + 1> sockets = {};
	std::array<bool, MAX_GUESTS + 1>           ready   = {};
	Error                                      ignored;
	if (!m_listening.IsOpen()) {
		error.Set("the door is shut");
		return Got::Nothing;
	}
	for (;;) {
		uint64_t wake = m_next.IsOpen() ? 0 : until_us;
		for (size_t i = 0; i < MAX_GUESTS; i++) {
			sockets[i] = m_guests[i].connection.m_socket; // none: nothing comes from there
			wake       = m_guests[i].connection.IsOpen() ? std::min(wake, m_guests[i].until_us) : wake;
		}
		sockets[MAX_GUESTS] = m_listening.m_socket;
		System::WaitForAny(sockets, ready, wake);
		if (Error why; (ready[MAX_GUESTS] || m_next.IsOpen()) && !LetCome(why)) {
			error = why;
			return Got::Nothing;
		}
		const uint64_t now = NowUs();
		for (size_t i = 0; i < MAX_GUESTS; i++) {
			auto& guest = m_guests[m_turn++ % MAX_GUESTS];
			if (!guest.connection.IsOpen()) {
				continue;
			}
			Error why;
			Step  step = Go(guest, why);
			const bool late = step == Step::Waits && now >= guest.until_us;
			if (late) {
				why.Set("it did not say in time who it is");
				step = Step::Out;
			}
			if (step == Step::Waits) {
				continue;
			}
			const Address who = guest.from;
			if (step == Step::In) {
				way.Start(std::move(guest.connection), Side::Host, guest.handshake);
			}
			if (step == Step::Asks) {
				m_asker.connection = std::move(guest.connection);
				m_asker.from       = who;
				std::copy_n(guest.in.begin(), m_asker.said.size(), m_asker.said.begin());
			}
			if (step == Step::Out && !late) { // the system cuts a connection that is closed with something unread
				std::array<uint8_t, 2048> rest;
				guest.connection.Receive(rest, 0, ignored);
			}
			LetGo(guest, late);
			if (step == Step::In) {
				from = who;
				return Got::App;
			}
			if (step == Step::Asks) {
				from = who;
				return Got::Asks;
			}
			m_sent_away++;
			if (now >= m_tell_us) {
				m_tell_us = now + TELL_US;
				from      = who;
				error     = why;
				return Got::Refused;
			}
		}
		if (now >= until_us) {
			return Got::Nothing;
		}
	}
}

// Reads what belongs to the handshake and not a byte more: what comes behind it is ControlWay's.
Door::Step Door::Go(Guest& guest, Error& error) {
	while (guest.here < guest.wanted) {
		Error        why;
		const size_t got = guest.connection.Receive(std::span(guest.in).subspan(guest.here, guest.wanted - guest.here), 0, why);
		if (got == 0) {
			if (why.Any()) {
				error.Set("it went away");
				return Step::Out;
			}
			return Step::Waits;
		}
		guest.here += got;
		if (!guest.answered && guest.here == Handshake::HEAD_BYTES) {
			guest.wanted = Handshake::AskedBytes(std::span(guest.in).first<Handshake::HEAD_BYTES>(), m_admits, error);
			if (guest.wanted == 0) {
				return Step::Out;
			}
		}
	}
	if (!guest.answered && static_cast<Handshake::Way>(guest.in[1]) == Handshake::Way::Asks) {
		return Step::Asks;
	}
	if (!guest.answered) {
		return Answer(guest, error);
	}
	Handshake::Here here = {};
	std::copy_n(guest.in.begin(), here.size(), here.begin());
	if (!guest.handshake.IsHere(here, error)) {
		return Step::Out;
	}
	// It may have been removed from the list since its first message.
	if (guest.handshake.By() == Handshake::Way::Paired && m_admits.devices->Find(guest.handshake.Other()) == nullptr) {
		error.Set("it is no longer paired with this host");
		return Step::Out;
	}
	return Step::In;
}

Door::Step Door::Answer(Guest& guest, Error& error) {
	const auto        asked     = std::span<const uint8_t>(guest.in).first(guest.wanted);
	const auto        throwaway = Handshake::Throwaway(asked);
	Handshake::Answer answer    = {};
	const bool        known     = m_answered->Has(throwaway); // before anything is worked out for it
	if (!known && !guest.handshake.Asked(asked, m_admits, m_ciphers, answer, error)) {
		return Step::Out;
	}
	if (known || !m_answered->Add(throwaway)) { // the second: at another door in the meantime
		error.Set("it says again what another one said before: a recording");
		return Step::Out;
	}
	Error why;
	if (!guest.connection.Send(answer, 0, why)) { // it always fits: nothing was sent to him before
		error.Set("it went away");
		return Step::Out;
	}
	if (guest.handshake.Cipher() == CipherKind::None) {
		error.Set("the two ends have no cipher in common");
		return Step::Out;
	}
	guest.answered = true;
	guest.wanted   = Record::HERE_BYTES;
	guest.here     = 0;
	return Step::Waits;
}

} // namespace KytyLink
