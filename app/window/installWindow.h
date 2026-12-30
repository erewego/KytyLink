#ifndef KYTYLINK_APP_WINDOW_INSTALLWINDOW_H_
#define KYTYLINK_APP_WINDOW_INSTALLWINDOW_H_

#include "app/window/options.h"

namespace KytyLink {

// What "--install" and "--remove" end with; CANCELLED: the player was asked whether to install it, and nothing was touched. What the player has to know is printed in every case, and packages/frame/install.sh shows it in another way when there was no window.
enum InstallResult : int { INSTALL_SEEN = 0, INSTALL_FAILED_SEEN = 1, INSTALL_NOT_SEEN = 3, INSTALL_FAILED_NOT_SEEN = 4, INSTALL_CANCELLED = 5 };

// In place of the app: its own small window, until it is closed.
int RunInstall(const Options& options);

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_INSTALLWINDOW_H_
