# KytyLink @VERSION@ on a Linux PC or a Steam Deck

It needs x86-64, glibc 2.36 or newer (Debian 12, Ubuntu 24.04 and what is newer) and a graphics card with Vulkan 1.3. It changes nothing outside of `~/.local/share/kytylink`, where the app keeps its own files, unless you add it to Steam. To remove it, delete both.

## Start

The `.AppImage`: allow it to be run (`chmod +x kytylink-*.AppImage`, or its properties in the file manager) and start it. If it says that FUSE is missing, start it with
`--appimage-extract-and-run`.

The `.tar.gz`, the same without FUSE: unpack it and start `AppRun` in the folder.

**In Steam**: put it where it is to stay, then in the app Settings > Add to Steam. If Steam runs, close it while the app is open, and start it again when the row says "In Steam". On a Steam Deck do that on
the desktop; then it is to be in Gaming Mode as well. Neither has been tried with a real Steam. On a Steam Deck OLED the app starts and unpacks a test picture right; no real game has been tried there yet.

## Connect

1. On the other machine switch KytyLink on in Decky. Without Decky, start a game in Kyty with it on.
2. In the app "Systems" lists what it finds. Pick yours, and type the six digits that are on the TV. That is needed once. If yours is not in the list, choose "Address": a firewall on
   this PC can keep it away. The firewall of the machine with Kyty has to let in TCP 47800 and UDP 5353.
3. "Library" has its games: pick one to start it. One that runs already is the first there: press it, then "Play".

F11 is full screen. Escape, or L1 and R1 held and then Share, opens the app's panel. Frame rate, bitrate, HDR, brightness and tone mapping are under Picture there. `--window` keeps VR
games out of a headset, `--help` says what else there is. To quit: Settings > Quit, or Escape under Systems. The game goes on.

HDR needs a desktop or gamescope that offers it to the app. That has not been tried.

## A Steam Controller, without Steam

Close Steam and start KytyLink: the app talks to the controller itself, by its cable, its receiver (the Puck) or Bluetooth. Buttons, sticks, both trackpads as the two halves of a DualSense's
touchpad, gyro and vibration are in. With the one of 2015 the right trackpad is the right stick, and it does not vibrate. This has not been tried with a real one yet.

The one of 2026 can also play a title's fine haptics on its grips, by the cable and the Puck; by Bluetooth it vibrates simply. Nobody has tried that with a real one yet, so it is off: start KytyLink
with `--grip-haptics` to try it, and please say how it was. Without that word it vibrates simply again.

Settings > Controllers says what is in the way, if the app can see it:

- **No access**: the controller or its receiver is there, and the system does not let you open it. Two rules for udev allow it, for Valve's devices alone and for whoever sits at the screen. Put them into a
  file `/etc/udev/rules.d/60-steam-controller.rules`:

  ```
  KERNEL=="hidraw*", ATTRS{idVendor}=="28de", MODE="0660", TAG+="uaccess"
  SUBSYSTEM=="hidraw", KERNELS=="000[356]:28DE:*", MODE="0660", TAG+="uaccess"
  ```

  The first one is for the cable and the receiver, the second one for Bluetooth as well. Then run `sudo udevadm control --reload`, and plug the controller or the receiver in again, or connect it anew.
  Steam brings Valve's own [60-steam-input.rules](https://github.com/ValveSoftware/steam-devices/blob/master/60-steam-input.rules), which many distributions also have as a package,
  `steam-devices`; with them it works as well. They open more than this controller: other makers' pads, and `/dev/uinput`, by which every program that you start can make up a keyboard and press its
  keys. KytyLink needs none of that, and changes no rules by itself.
- **Steam runs**: Steam may use the controller at the same time, and by its layout for the desktop press keys and move the mouse with it, so that a press counts twice on the app's pages. Close
  Steam, or add KytyLink to Steam and start it from there.

## If something is wrong

Press Settings > Report while the fault is there. Then send `~/.local/share/kytylink/report.txt`, and `report-before.txt` if it is there. There are no names, addresses or titles in it, and it can be read before it is sent. The files beside them are
this device's key and its pairing: give them to nobody.
