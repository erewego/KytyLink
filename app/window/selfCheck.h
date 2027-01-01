#ifndef KYTYLINK_APP_WINDOW_SELFCHECK_H_
#define KYTYLINK_APP_WINDOW_SELFCHECK_H_

namespace KytyLink {

// "--self-check", which the version before asks a new one before that takes its place (app/update/place.h): that it gets here says that the system has loaded the program and its libraries. It says its version, and
// returns what the program ends with. No window, no network, and no file of the player's is read, written or locked.
int SelfCheck();

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_SELFCHECK_H_
