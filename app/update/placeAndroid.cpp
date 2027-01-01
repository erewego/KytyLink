// A Quest installs nothing that comes from an app without a permission of its own and a question of the system's: there this app only says that there is a newer one.
#include "app/update/place.h"

namespace KytyLink {

namespace {
class OnlySays final: public UpdatePlace {
public:
	[[nodiscard]] PackageFor For() const override { return PackageFor::Quest; }
};
} // namespace

std::unique_ptr<UpdatePlace> FindUpdatePlace(const std::filesystem::path& /*own*/) {
	return std::make_unique<OnlySays>();
}

bool StartInstead(const std::filesystem::path& /*program*/, int /*argc*/, char** /*argv*/) {
	return false;
}

} // namespace KytyLink
