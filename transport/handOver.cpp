#include "transport/handOver.h"

#include "protocol/bytes.h"
#include "protocol/entries.h"
#include "protocol/local.h"
#include "protocol/text.h"
#include "transport/localSocket.h"
#include "transport/record.h"

#include <algorithm>
#include <mutex>
#include <utility>

namespace KytyLink {

namespace {

enum class HandedItem : uint16_t { Layout = 1, Greeting = 2, From = 3, Hash = 4, Cipher = 5, Opens = 6, Seals = 7, Number = 8, Device = 9, Begun = 10, Name = 11, Count = 12 };

constexpr uint32_t STARRED = 1u << 1u | 1u << 2u | 1u << 3u | 1u << 4u | 1u << 5u | 1u << 6u | 1u << 7u | 1u << 8u | 1u << 12u; // without one of these it is none

constexpr size_t ALL_BYTES = CONTROL_HEAD_BYTES + 12 * 4 + 2 + MAX_CONTROL + 23 + Noise::HASH_BYTES + 1 + 2 * (KEY_BYTES + 8) + 8 + KEY_BYTES + HandOver::MOST_BEGUN + 64 + 4;
static_assert(ALL_BYTES <= HandOver::MOST_BYTES);

template <size_t N>
void Take(ByteReader& v, std::array<uint8_t, N>& to) {
	const auto bytes = v.Bytes(N);
	std::copy(bytes.begin(), bytes.end(), to.begin());
}

} // namespace

bool HandOver::IsHanded(std::span<const uint8_t> packet) {
	ByteReader r(packet);
	return r.U32() == CONTROL_MAGIC && r.U16() == static_cast<uint16_t>(LocalKind::Handed) && r.U16() == r.Left() && r.Ok();
}

bool HandOver::Give(int to, uint16_t layout, ControlWay& way, const Caller& caller, TcpSocket& kept, Error& error) {
	const WipesStack        wipes;
	SecretBytes<MOST_BYTES> packet;
	size_t                  size       = 0;
	TcpSocket               connection = std::move(way.m_connection);
	kept.Close();
	{
		const std::scoped_lock lock(way.m_sending, way.m_keys_mutex);
		const bool             stands = !way.m_over && !way.m_ended && way.m_own == Side::Host && connection.IsOpen();
		if (!stands) {
			error.Set("there is no connection to an app");
		} else if (layout != LAYOUT) {
			error.Set("the title reads another layout");
		} else if (caller.size == 0 || caller.size > caller.greeting.size() || caller.number == 0 || way.m_open || way.m_in_here > MOST_BEGUN) {
			error.Set("the app has said too much to be handed on, or nothing");
		} else {
			ByteWriter w(packet.bytes);
			w.U32(CONTROL_MAGIC);
			w.U16(static_cast<uint16_t>(LocalKind::Handed));
			w.U16(0);
			EntryWriter<HandedItem> e(w);
			e.Add(HandedItem::Layout).U16(LAYOUT);
			e.Add(HandedItem::Greeting).Bytes(std::span(caller.greeting).first(caller.size));
			e.Add(HandedItem::From).U8(caller.from.family == Family::V6 ? 6 : 4);
			w.U16(caller.from.port);
			w.U32(caller.from.scope);
			w.Bytes(caller.from.bytes);
			e.Add(HandedItem::Hash).Bytes(way.m_hash);
			e.Add(HandedItem::Cipher).U8(static_cast<uint8_t>(way.m_cipher));
			e.Add(HandedItem::Opens).Bytes(way.m_to_receive.m_k.bytes);
			w.U64(way.m_to_receive.m_n);
			e.Add(HandedItem::Seals).Bytes(way.m_to_send.m_k.bytes);
			w.U64(way.m_to_send.m_n);
			e.Add(HandedItem::Number).U64(way.m_number);
			if (way.m_device) {
				e.Add(HandedItem::Device).Bytes(way.m_device->bytes);
			}
			if (way.m_in_here != 0) {
				e.Add(HandedItem::Begun).Bytes(std::span(way.m_in).first(way.m_in_here));
			}
			if (const auto end = std::find(caller.name.begin(), caller.name.end(), '\0'); end != caller.name.begin()) {
				e.Add(HandedItem::Name).Bytes({reinterpret_cast<const uint8_t*>(caller.name.data()), static_cast<size_t>(end - caller.name.begin())});
			}
			e.Add(HandedItem::Count).U32(caller.number);
			e.End();
			w.SetU16(CONTROL_HEAD_BYTES - 2, w.Written() - CONTROL_HEAD_BYTES);
			size = w.Ok() ? w.Written() : 0;
		}
		way.m_over = true;
	}
	way.Forget(); // before the packet goes: from then on another program may use them
	if (size == 0) {
		return false;
	}
	if (!LocalSocket::Send(to, std::span<const uint8_t>(packet.bytes).first(size), connection.Descriptor())) {
		error.Set("the title takes nothing");
		return false;
	}
	kept = std::move(connection);
	return true;
}

bool HandOver::Take(std::span<uint8_t> packet, int socket, ControlWay& way, Caller& caller, Error& error) {
	const WipesStack     wipes;
	TcpSocket            connection;
	const bool           connected = connection.Take(socket);
	Noise::Hash          hash      = {};
	Key                  opens, seals;
	uint64_t             opened = 0, sealed = 0, number = 0;
	uint16_t             layout = 0;
	uint8_t              cipher = 0, family = 0;
	std::optional<PublicKey> device;
	std::array<uint8_t, MOST_BEGUN> begun = {};
	size_t                   begun_size = 0;
	uint32_t                 there      = 0;
	caller = {};
	way.m_over = true;
	way.m_connection.Close();
	way.Forget();
	const bool whole = IsHanded(packet) && ReadEntries<HandedItem>(packet.subspan(CONTROL_HEAD_BYTES), [&](HandedItem id, ByteReader& v) {
		there |= static_cast<uint32_t>(id) < 32 ? 1u << static_cast<uint32_t>(id) : 0;
		switch (id) {
			case HandedItem::Layout: layout = v.U16(); break;
			case HandedItem::Greeting:
				caller.size = std::min(v.Left(), caller.greeting.size());
				std::ranges::copy(v.Bytes(caller.size), caller.greeting.begin()); // (one that is larger is not read to its end, and refused)
				break;
			case HandedItem::From:
				family             = v.U8();
				caller.from.port   = v.U16();
				caller.from.scope  = v.U32();
				caller.from.family = family == 6 ? Family::V6 : Family::V4;
				KytyLink::Take(v, caller.from.bytes);
				break;
			case HandedItem::Hash: KytyLink::Take(v, hash); break;
			case HandedItem::Cipher: cipher = v.U8(); break;
			case HandedItem::Opens:
				KytyLink::Take(v, opens.bytes);
				opened = v.U64();
				break;
			case HandedItem::Seals:
				KytyLink::Take(v, seals.bytes);
				sealed = v.U64();
				break;
			case HandedItem::Number: number = v.U64(); break;
			case HandedItem::Device: KytyLink::Take(v, device.emplace().bytes); break;
			case HandedItem::Begun:
				begun_size = std::min(v.Left(), begun.size());
				std::ranges::copy(v.Bytes(begun_size), begun.begin());
				break;
			case HandedItem::Name: PlainText(v.Rest(), caller.name); break;
			case HandedItem::Count: caller.number = v.U32(); break;
			default: return false;
		}
		return true;
	});
	Wipe(packet);
	const size_t record = begun_size >= Record::SIZE_BYTES ? Record::SIZE_BYTES + ByteReader(begun).U16() : Record::MAX_BYTES; // that has begun
	const char*  wrong  = nullptr;
	if (whole && layout != LAYOUT) {
		wrong = "the service hands on in another layout";
	} else if (!whole || (there & STARRED) != STARRED || (family != 4 && family != 6) || caller.size == 0 || caller.number == 0 || begun_size > record || opens.bytes == Key {}.bytes ||
	           seals.bytes == Key {}.bytes) {
		wrong = "what the service hands on is not whole";
	} else if (!connected) {
		wrong = "what the service hands on is no connection";
	} else if (!CryptoReady(error) || (cipher != static_cast<uint8_t>(CipherKind::Aes256Gcm) && cipher != static_cast<uint8_t>(CipherKind::ChaCha20Poly1305)) || (CiphersHere() & cipher) == 0) {
		wrong = "what the service hands on is for a cipher that is not here";
	}
	if (wrong != nullptr) {
		error.Set(wrong);
		caller = {};
		return false;
	}
	way.m_connection = std::move(connection);
	way.m_own        = Side::Host;
	way.m_cipher     = static_cast<CipherKind>(cipher);
	way.m_hash       = hash;
	way.m_device     = device;
	way.m_was_cut    = false;
	way.m_to_receive.InitializeKey(opens);
	way.m_to_receive.SetNonce(opened);
	way.m_to_send.InitializeKey(seals);
	way.m_to_send.SetNonce(sealed);
	way.m_number  = number;
	way.m_in_here = begun_size;
	std::copy_n(begun.begin(), begun_size, way.m_in.begin());
	way.m_ended = false;
	way.m_over  = false;
	return true;
}

} // namespace KytyLink
