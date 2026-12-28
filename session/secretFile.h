#ifndef KYTYLINK_SESSION_SECRETFILE_H_
#define KYTYLINK_SESSION_SECRETFILE_H_

#include "transport/error.h"
#include "transport/keys.h"

#include <filesystem>

namespace KytyLink {

// The secret of a session from a file with 64 hexadecimal digits, as "two-ends secret FILE" writes it. For as long as there is no pairing. False on
// Linux also when others on the machine could read it.
bool ReadSecretFile(const std::filesystem::path& file, SessionSecret& secret, Error& error);

} // namespace KytyLink

#endif // KYTYLINK_SESSION_SECRETFILE_H_
