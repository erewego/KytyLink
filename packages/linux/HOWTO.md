# KytyLink @VERSION@ on a Linux PC or a Steam Deck

It needs x86-64, glibc 2.36 or newer (Debian 12, Ubuntu 24.04 and what is newer) and a graphics card with Vulkan 1.3. It changes nothing outside of `~/.local/share/kytylink`, where the app keeps its own files, unless you add it to Steam. To remove it, delete both.

## Start

The `.AppImage`: allow it to be run (`chmod +x kytylink-*.AppImage`, or its properties in the file manager) and start it. If it says that FUSE is missing, start it with
`--appimage-extract-and-run`.

The `.tar.gz`, the same without FUSE: unpack it and start `AppRun` in the folder.

**In Steam**: put it where it is to stay, then in the app Settings > Add to Steam. If Steam runs, close it while the app is open, and start it again when the row says "In Steam". On a Steam Deck do that on
the desktop; then it is to be in Gaming Mode as well. Neither has been tried with a real Steam, nor the app on a Steam Deck.

## Connect

1. On the other machine start a game in Kyty, with KytyLink switched on. Then in Kyty's menu: Settings, Console, KytyLink, **Pair device**.
2. In the app "Systems" lists what it finds. Pick yours, and type the six digits that are on the TV. That is needed once. If yours is not in the list, choose "Address": a firewall on
   this PC can keep it away. The firewall of the machine with Kyty has to let in TCP 47800 and UDP 5353.

F11 is full screen. Escape, or L1 and R1 held and then Share, opens the app's panel. Bitrate, HDR, brightness and tone mapping are under Picture there. `--window` keeps it out of a
headset, `--help` says what else there is. To quit: Settings > Quit, or Escape under Systems. The game goes on.

HDR needs a desktop or gamescope that offers it to the app. That has not been tried.

## If something is wrong

Press Settings > Report while the fault is there. Then send `~/.local/share/kytylink/report.txt`, and `report-before.txt` if it is there. There are no names, addresses or titles in it, and it can be read before it is sent. The files beside them are
this device's key and its pairing: give them to nobody.
