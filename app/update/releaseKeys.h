#ifndef KYTYLINK_APP_UPDATE_RELEASEKEYS_H_
#define KYTYLINK_APP_UPDATE_RELEASEKEYS_H_

#include <algorithm>
#include <array>
#include <string_view>

namespace KytyLink {

// Whose signature makes a release one of KytyLink's: Ed25519, each the 64 digits that "release_key make" says (tools/release-key.cpp). A text that any of them has signed counts. As long as both are
// empty nobody can have signed anything: then the app never asks the internet for a newer version, and its settings show nothing of it.
//
// The first one signs. The second one is for the day when that is lost or in wrong hands: docs/SECURITY.md, "The keys of the releases", says what is done then. Only these public halves are in here.
inline constexpr std::array<std::string_view, 2> RELEASE_KEYS = {
	"2b29afd11ac9e7aa1edaaa09e737f0f8bbd1355b22d8092cf4fe92593ab8e36b", // signs the releases
	"41f14a63f467db0fe2133dc714f565ff4914fa51964ae4599deb35cf25745c39", // lies somewhere else, and signs when the first one cannot any more
};

static_assert(std::ranges::all_of(RELEASE_KEYS, [](std::string_view key) { return key.empty() || (key.size() == 64 && key.find_first_not_of("0123456789abcdef") == std::string_view::npos); }), "a key has 64 digits, 0 to 9 and a to f");

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_RELEASEKEYS_H_
