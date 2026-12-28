#ifndef KYTYLINK_TESTS_ACQUAINTANCE_H_
#define KYTYLINK_TESTS_ACQUAINTANCE_H_

#include "transport/controlWay.h"
#include "transport/devices.h"
#include "transport/handshake.h"
#include "transport/keys.h"

#include <array>
#include <cstdint>
#include <random>
#include <string_view>
#include <utility>

// What an app and a host know of each other before they meet: a secret, or each other's lasting key.
struct Acquaintance {
	KytyLink::Handshake::Way by = KytyLink::Handshake::Way::None; // the app's choice
	KytyLink::SessionSecret  secret;
	KytyLink::DeviceKey      host_key; // the host has these two
	KytyLink::KnownDevices   devices;
	KytyLink::DeviceKey      app_key; // and the app these
	KytyLink::PublicKey      host;

	static Acquaintance BySecret() {
		Acquaintance                             a;
		KytyLink::Error                          error;
		std::array<uint8_t, KytyLink::KEY_BYTES> bytes = {};
		std::random_device                       random;
		for (auto& b: bytes) {
			b = static_cast<uint8_t>(random());
		}
		a.by = a.secret.Set(bytes, error) ? KytyLink::Handshake::Way::Secret : KytyLink::Handshake::Way::None;
		return a;
	}
	static Acquaintance Paired() {
		constexpr std::string_view NAME = "a device";
		Acquaintance               a;
		KytyLink::Error            error;
		const bool ok = a.host_key.Make(error) && a.app_key.Make(error) && a.devices.Add(a.app_key.Shown(), NAME, 1, error);
		a.host        = a.host_key.Shown();
		a.by          = ok ? KytyLink::Handshake::Way::Paired : KytyLink::Handshake::Way::None;
		return a;
	}

	[[nodiscard]] KytyLink::Admits Admits() const {
		return by == KytyLink::Handshake::Way::Paired ? KytyLink::Admits {.own = &host_key, .devices = &devices} : KytyLink::Admits {.secret = &secret};
	}
	bool Begin(KytyLink::ControlWay& way, KytyLink::TcpSocket connection, KytyLink::CipherSet ciphers, uint64_t until_us, KytyLink::Error& error) const {
		return by == KytyLink::Handshake::Way::Paired ? way.Begin(std::move(connection), app_key, host, ciphers, until_us, error)
		                                              : way.Begin(std::move(connection), secret, ciphers, until_us, error);
	}
};

#endif // KYTYLINK_TESTS_ACQUAINTANCE_H_
