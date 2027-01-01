#ifndef KYTYLINK_APP_UPDATE_UPDATEFILE_H_
#define KYTYLINK_APP_UPDATE_UPDATEFILE_H_

#include "app/update/release.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace KytyLink {

// What is kept beside the settings, in the file "update": when this app looked for a newer version last, and the text of the newest one that it has found, with its signature. That is looked at again each
// time it is read: who can write into this file can still offer nothing that we have not signed.
struct UpdateFile {
	static constexpr uint64_t DAY_S = 24 * 60 * 60;

	uint64_t                             looked_s = 0; // by the system's clock, seconds since 1970; 0: never
	uint64_t                             back_s   = 0; // the clock was seen to stand here, which is before that: it was set back since. 0: that is not so
	std::string                          text;         // empty: none
	std::array<uint8_t, SIGNATURE_BYTES> signature = {};
	bool                                 gone = false; // its package was not on the page any more

	// Nothing of it counts that is not as it has to be.
	static UpdateFile         Read(std::string_view bytes);
	[[nodiscard]] std::string Bytes() const;

	// A day has gone by since the last look. With a clock that was set back, one since that was seen: so it neither stops looking until the old time is there again, nor looks more often. True: the file has changed.
	bool               Follow(uint64_t now_s);
	[[nodiscard]] bool IsDue(uint64_t now_s) const;
	void               Looks(uint64_t now_s);

	[[nodiscard]] std::optional<Release> Found(std::span<const ReleaseKey> keys) const; // the highest one that was seen
	[[nodiscard]] std::optional<Release> Offered(std::span<const ReleaseKey> keys) const { return gone ? std::nullopt : Found(keys); }
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_UPDATEFILE_H_
