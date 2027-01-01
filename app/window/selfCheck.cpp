#include "app/window/selfCheck.h"

#include "transport/keys.h"

#include <cstdio>

namespace KytyLink {

int SelfCheck() {
	if (Error error; !CryptoReady(error)) {
		std::fprintf(stderr, "%s\n", error.Text());
		return 1;
	}
	return std::printf("KytyLink %s\n", KYTYLINK_VERSION) > 0 && std::fflush(stdout) == 0 ? 0 : 1;
}

} // namespace KytyLink
