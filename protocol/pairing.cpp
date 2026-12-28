#include "protocol/pairing.h"

#include "protocol/bytes.h"
#include "protocol/control.h"
#include "protocol/entries.h"
#include "protocol/text.h"

#include <algorithm>

namespace KytyLink {

namespace {

enum class CardEntry : uint16_t { Key = 1, Name = 2 };

std::span<const uint8_t> UpToZero(std::span<const uint8_t> text) {
	return text.first(static_cast<size_t>(std::find(text.begin(), text.end(), uint8_t {0}) - text.begin()));
}

std::span<const uint8_t> BytesOf(const PairingName& name) {
	return {reinterpret_cast<const uint8_t*>(name.data()), name.size()};
}

void WriteName(ByteWriter& w, const PairingName& name) {
	const auto text = UpToZero(BytesOf(name).first(PAIRING_NAME_BYTES - 1));
	w.Bytes(text);
	for (size_t i = text.size(); i < PAIRING_NAME_BYTES; i++) {
		w.U8(0);
	}
}

void ReadName(ByteReader& r, PairingName& name) {
	PlainText(UpToZero(r.Bytes(PAIRING_NAME_BYTES)), name);
}

template <size_t N>
void Copy(std::span<const uint8_t> from, std::array<uint8_t, N>& to) {
	if (from.size() == N) { // else the reader says that it was cut
		std::copy(from.begin(), from.end(), to.begin());
	}
}

bool IsWhy(PairingKind kind, uint8_t why) {
	const auto last = kind == PairingKind::NotNow ? static_cast<uint8_t>(NotNow::Shut) : static_cast<uint8_t>(PairingOver::Closed);
	return why >= 1 && why <= last;
}

} // namespace

size_t PairingBytes(Side from, uint8_t kind) {
	const bool host = from == Side::Host;
	switch (static_cast<PairingKind>(kind)) {
		case PairingKind::Shown: return host ? PAIRING_SHOWN_BYTES : 0;
		case PairingKind::NotNow: return host ? 4 : 0;
		case PairingKind::Over: return host ? 2 : 0;
		case PairingKind::Share: return 1 + PAIRING_SHARE_BYTES;
		case PairingKind::Proof: return 1 + PAIRING_PROOF_BYTES;
		case PairingKind::Wrong: return host ? 3 : 0;
	}
	return 0;
}

void WritePairingAsk(const PairingAsk& ask, uint8_t version, uint8_t way, std::span<uint8_t, PAIRING_ASK_BYTES> out) {
	ByteWriter w(out);
	w.U8(version);
	w.U8(way);
	w.Bytes(ask.random);
	WriteName(w, ask.name);
}

PairingAsk ReadPairingAsk(std::span<const uint8_t, PAIRING_ASK_BYTES> in) {
	ByteReader r(in);
	PairingAsk ask;
	r.U16();
	Copy(r.Bytes(PAIRING_RANDOM_BYTES), ask.random);
	ReadName(r, ask.name);
	return ask;
}

size_t WritePairing(Side from, const PairingMessage& message, std::span<uint8_t> out) {
	const auto   kind = static_cast<uint8_t>(message.kind);
	const size_t size = PairingBytes(from, kind);
	ByteWriter   w(out);
	w.U8(kind);
	switch (message.kind) {
		case PairingKind::Shown:
			w.Bytes(message.random);
			w.U16(message.seconds);
			WriteName(w, message.name);
			break;
		case PairingKind::NotNow:
			w.U8(message.why);
			w.U16(message.seconds);
			break;
		case PairingKind::Over: w.U8(message.why); break;
		case PairingKind::Share: w.Bytes(message.share); break;
		case PairingKind::Proof: w.Bytes(message.proof); break;
		case PairingKind::Wrong: w.U16(message.seconds); break;
	}
	return size != 0 && w.Ok() && w.Written() == size ? size : 0;
}

bool ReadPairing(Side from, std::span<const uint8_t> in, PairingMessage& message) {
	message = {};
	if (in.empty() || in.size() != PairingBytes(from, in[0])) {
		return false;
	}
	ByteReader     r(in);
	PairingMessage read;
	read.kind = static_cast<PairingKind>(r.U8());
	switch (read.kind) {
		case PairingKind::Shown:
			Copy(r.Bytes(PAIRING_RANDOM_BYTES), read.random);
			read.seconds = r.U16();
			ReadName(r, read.name);
			break;
		case PairingKind::NotNow:
			read.why     = r.U8();
			read.seconds = r.U16();
			break;
		case PairingKind::Over: read.why = r.U8(); break;
		case PairingKind::Share: Copy(r.Bytes(PAIRING_SHARE_BYTES), read.share); break;
		case PairingKind::Proof: Copy(r.Bytes(PAIRING_PROOF_BYTES), read.proof); break;
		case PairingKind::Wrong: read.seconds = r.U16(); break;
	}
	const bool has_why = read.kind == PairingKind::NotNow || read.kind == PairingKind::Over;
	if (!r.Ok() || r.Left() != 0 || (has_why && !IsWhy(read.kind, read.why))) {
		return false;
	}
	message = read;
	return true;
}

size_t WriteCard(const PairingCard& card, std::span<uint8_t> out) {
	return WriteControl(ControlKind::Card, out, [&](ByteWriter& w) {
		EntryWriter<CardEntry> entries(w);
		entries.Add(CardEntry::Key).Bytes(card.key);
		entries.Add(CardEntry::Name).Bytes(UpToZero(BytesOf(card.name)));
		entries.End();
	});
}

bool ReadCard(std::span<const uint8_t> message, PairingCard& card) {
	std::span<const uint8_t> entries;
	PairingCard              read;
	bool                     has_key = false;
	card                             = {};
	if (!ReadControl(message, ControlKind::Card, entries) || !ReadEntries<CardEntry>(entries, [&](CardEntry id, ByteReader& value) {
		    switch (id) {
			    case CardEntry::Key:
				    Copy(value.Bytes(PAIRING_KEY_BYTES), read.key);
				    has_key = true;
				    return true;
			    case CardEntry::Name: PlainText(value.Rest(), read.name); return true;
		    }
		    return false;
	    }) || !has_key) {
		return false;
	}
	card = read;
	return true;
}

} // namespace KytyLink
