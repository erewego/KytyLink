# KytyLink @VERSION@ on a Linux PC or a Steam Deck

It needs x86-64, glibc 2.36 or newer (Debian 12, Ubuntu 24.04 and what is newer) and a graphics card with Vulkan 1.3. It changes nothing outside of `~/.local/share/kytylink`, where the app keeps its own files, unless you add it to Steam. To remove it, delete both.

## Start

The `.AppImage`: allow it to be run (`chmod +x kytylink-*.AppImage`, or its properties in the file manager) and start it. If it says that FUSE is missing, start it with
`--appimage-extract-and-run`.

The `.tar.gz`, the same without FUSE: unpack it and start `AppRun` in the folder.

**In Steam**: put it where it is to stay, then in the app Settings > Add to Steam. If Steam runs, close it while the app is open. On a Steam Deck do that on the desktop; then it is also in Gaming Mode.

## Connect

1. On the machine with the game, in Kyty's menu: Settings, Console, KytyLink, **Pair device**.
2. In the app "Systems" lists what it finds. Pick yours, and type the six digits that are on the TV. That is needed once. If yours is not in the list, choose "Address".

F11 is full screen. Escape, or L1 and R1 held and then Share, opens the app's panel. `--window` keeps it out of a headset, `--help` says what else there is.

## If something is wrong

Send `~/.local/share/kytylink/report.txt`, and `report-before.txt` if it is there. There are no names, addresses or titles in it, and it can be read before it is sent. The files beside them are
this device's key and its pairing: give them to nobody.
