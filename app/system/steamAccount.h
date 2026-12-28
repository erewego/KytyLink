#ifndef KYTYLINK_APP_SYSTEM_STEAMACCOUNT_H_
#define KYTYLINK_APP_SYSTEM_STEAMACCOUNT_H_

#include <filesystem>
#include <string>
#include <string_view>

namespace KytyLink {

// The name of the folder in userdata that belongs to the account that signed in last, from the text of config/loginusers.vdf. Empty: it does not say.
std::string SteamAccountOf(std::string_view login_users);
// The same without that file: the folder that was changed last.
std::string NewestSteamAccount(const std::filesystem::path& userdata);

} // namespace KytyLink

#endif // KYTYLINK_APP_SYSTEM_STEAMACCOUNT_H_
