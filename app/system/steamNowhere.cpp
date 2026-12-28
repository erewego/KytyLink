#include "app/system/steamLibrary.h"

// A system without Steam.
namespace KytyLink {

SteamHere FindSteam(const std::filesystem::path& /*instead*/) {
	return {};
}

std::unique_ptr<SteamLibrary> MakeSteamLibrary(const SteamHere& /*here*/) {
	return nullptr;
}

} // namespace KytyLink
