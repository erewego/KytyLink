<p align="center"><img src="app/icon/kytylink.svg" width="112" alt=""></p>

# KytyLink

KytyLink shows a PS5 game that runs in the emulator Kyty on another device in your home network, and plays it from there. That device is a PC with Windows or Linux, or a VR headset:
at the PC through SteamVR, or a Steam Frame or Quest 3 by itself.

| | |
|---|---|
| ![The list of systems in the app](docs/pictures/systems.png) | ![Typing the code from the TV](docs/pictures/code.png) |
| ![The panel with the state of the connection](docs/pictures/panel.png) | ![The same page in a headset, worked with a controller's ray](docs/pictures/headset.png) |

The names and numbers in the pictures are made up.

## What works, and what nobody has tried

This is the first version. Much of it was only tried with a made-up game and with both ends on one machine.

| Where the app runs | Tried | Not tried yet |
|---|---|---|
| Windows PC, window | made-up game, hidden, by its tests: picture, sound, menu, pairing, up to 3840x2160 with 60 pictures a second. @OPEN: a real game in the window on a PC: yes or no@ | two machines, Wi-Fi, a PC without Visual Studio, cards that are not from NVIDIA |
| Linux PC, window | made-up game, hidden, by its tests; the package starts on Debian 12, Ubuntu 24.04 and Arch as far as it goes without a graphics card | on a desktop |
| A screen with HDR | the tests, on a Windows PC whose screen was not in HDR: the numbers that go to the screen | looking at one; Linux, a Steam Deck OLED |
| Steam Deck | - | all of it |
| SteamVR, on Windows or Linux | with a made-up headset | a real headset |
| Steam Frame | only how fast it unpacks pictures: fast enough for both eyes at 60 a second | the app in it |
| Meta Quest 3 and 3S | the package is built | all of it |
| BC-250 | **does not work**: its graphics chip unpacks the pictures wrongly. It is fine as the machine that Kyty runs on | other AMD cards |

- Kyty's end was measured on a BC-250, with one game, in one run: 1920x1080 at 45 pictures a second took 93 Mbit/s and 1.2 ms of the graphics chip for each picture. The game made about
  1 % fewer pictures.
- A VR game was received at about 60 pictures a second, by a test program on the same machine.
- Controllers were tried as virtual ones, not yet with one in the hand.

**What it does not do**
- HDR in a headset: such games are shown in SDR there.
- Two apps at a time: one is connected, and others see "Busy".
- Play over the internet: it is for the network at home.
- Start games: start one in Kyty first. The app's library shows only the one that runs.

## What you need

- **Kyty with KytyLink in it**, version @OPEN: the first Kyty version with KytyLink@ or newer, on the machine that runs the game. There, in the Decky plugin's side panel, switch **KytyLink** on and
  start the game again. Without Decky, start the game with `KYTY_KYTYLINK=1`.
- On the device with the app: a graphics card with Vulkan 1.3.
- A network that carries the picture ([below](#network)).

Someone who does not switch it on has nothing of it: no open port, and nothing that runs.

## Install

The files are on the [page of releases](https://github.com/erewego/KytyLink/releases). `SHA256SUMS` has their checksums.

**Windows 10 and 11** (`windows.zip`): unpack the folder and start `kytylink.exe`. Windows may warn, because the program is not signed. If it asks about the network, allow private networks.

**Linux, x86-64** (`linux-x86_64.AppImage`): `chmod +x` it and start it. It needs glibc 2.36 or newer: Debian 12, Ubuntu 24.04 and what is newer. Without FUSE, start it with
`--appimage-extract-and-run`. On a Steam Deck do this on the desktop, then choose Settings, Add to Steam and close Steam.

**Steam Frame** (`frame.tar.gz`): copy it into the headset with `scp`, unpack it, and add `kytylink.sh` to Steam. [Step by step](packages/frame/HOWTO.md)

**Meta Quest 3 and 3S** (`quest.apk`): switch on developer mode, then `adb install kytylink-*-quest.apk`. [Step by step](packages/quest/HOWTO.md)

**SteamVR**: install it as for a window. Start SteamVR, then KytyLink, and it shows itself in the headset. `--window` keeps it in the window.

**In Steam's library**: Settings, Add to Steam puts KytyLink there with its name, icon and pictures. While Steam runs, that waits until you close it. On a Steam Frame it asks Steam to
take KytyLink as it runs; that has not been tried there yet.

**The pictures alone** are in [packages/steam-art](packages/steam-art), and in the folders for Windows and the Steam Frame: right-click KytyLink in the library, Manage, Set custom artwork
(`library.png`); on its page, right-click the background (`hero.png`) and then the name (`logo.png`). `header.png` is for the wide tile.

## Pair

Once for each device:

1. In Kyty's menu: Settings, Console, KytyLink, **Pair device**. For two minutes new devices may ask.
2. In the app, pick the machine under **Systems**. If it is not there, choose **Address** and type its address.
3. Type the six digits that are on the TV.

From then on the device gets in by itself. Either end can unpair: with the cross in the app's list, or in Kyty's **Linked devices**.

## Play

F11 is full screen. Escape, or L1 and R1 held and then Share, opens the app's panel: the state of the connection, and the way to the settings.

**Controllers**: one at the device with the app is one of Kyty's, with its own kind, buttons, touchpad and gyro. Vibration, light and trigger effects come back to it, and on a DualSense
also its fine haptics and its speaker, where the system lets the app do that. "Xbox pad" in the settings takes the controller as Steam Input gives it.

**Picture**, in the panel over the running game and in the settings: **Bitrate** is a ceiling for the pictures. **HDR** is on by itself when the game and the screen have it. When an HDR game is shown
in SDR, **Brightness** makes it brighter or darker, and **Tone mapping** says what becomes of all that is brighter than the screen: Natural is like Kyty on an SDR TV, Highlights keeps more of
what is in bright places, Contrast is stronger. What you set is kept on this device.

While an HDR game is seen in HDR on a Windows PC, the game is told how bright that PC's screen goes, in place of what was adjusted for the TV. A game that asks only when it starts knows it
from then on only if the app was already connected.

**Keyboard and mouse** are a controller too: W A S D and the mouse are the sticks, the mouse's buttons R2 and L2, Space, C, R and F are Cross, Circle, Square and Triangle.

**In a headset** the ray of either controller works the pages. While a game runs, both grips and Menu open the panel. On controllers with a single menu button, that button with the left stick
pressed is the PS button, with the right stick pressed Share. A game that is not in VR hangs before you as a screen.

## Network

- **Home network only.** Kyty listens at its addresses in the home network and at no other. Do not open the ports to the internet.
- **Always encrypted**, with no switch to turn that off. [Who can connect, and what others can see](docs/SECURITY.md)
- **Ports** at the machine with Kyty: TCP 47800 for the connection, UDP 5353 for being found, and a UDP port for the pictures that is open only while an app is connected. If that machine has a
  firewall, let in the first two.
- **Cable, or Wi-Fi 6** with the machine with Kyty on the cable. If both are on Wi-Fi, everything goes through the air twice.
- **The rate** is about one bit for each pixel, in HDR a quarter more. When the network carries less, pictures get coarser by themselves; when it carries less than about 30 Mbit/s at 60 pictures a second, some are
  left out.

| Picture, 60 a second | Mbit/s, reckoned |
|---|---|
| 1280x800 | 61 |
| 1920x1080 | 124 |
| 2560x1440 | 221 |
| 3840x2160 | 498 |

The app asks for the size of its screen. Settings, Picture size takes a smaller one. Settings, Bitrate sets a ceiling. When that is too low for the size, there are fewer pictures instead
of worse ones: 3840x2160 at 50 Mbit/s has 30 a second.

## If something is wrong

Open an [issue](https://github.com/erewego/KytyLink/issues) with what you did, what you saw, and `report.txt`; also `report-before.txt` if it is there, which is from a start that was
cut off. Settings, Report shows where they are:

| | |
|---|---|
| Windows | `%APPDATA%\kytylink` |
| Linux, Steam Frame | `~/.local/share/kytylink` |
| Quest | `Android/data/kytylink.app/files` |

In it are: the steps of the start, the device's model, its system, graphics card and driver, the headset's software, how fast and how right pictures are unpacked, and what went wrong. There are
no names, addresses, networks, serial numbers or titles in it. Read it before you send it. The other files in that folder are the device's key and its pairings: give them to nobody.

## Build

It takes CMake 3.28, a compiler for C++20 (clang, g++ or Visual Studio 2022) and git. CMake fetches the libraries. On Linux SDL needs the headers of X11 or Wayland
([its list](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md)).

```
git clone https://github.com/erewego/KytyLink.git
cd KytyLink
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j8
ctest --test-dir build -C Release -j8            # about a minute
```

`-DKYTYLINK_PLAYER=OFF` leaves out PyroWave, and with it the program: only the rest and its tests are built.

The packages: `packages/windows/build.sh`, `packages/linux/build.sh`, `packages/frame/build.sh` and `packages/quest/build.sh`. Each says at its beginning what it needs. `packages/release.sh`
makes what is published.

**Without Kyty**, `made_up_host` from the same build is the other end, with a moving picture, a tone and a menu:

```
mkdir keys && made_up_host --keys keys --at 0.0.0.0:47800 --size 1920x1080    # or --eyes 4096x2048 for a headset
kytylink                                                                      # here or on another machine; the code is what made_up_host writes
```

What is where:

- `protocol/`: how the two ends talk, without sockets, clock or graphics. [docs/PROTOCOL.md](docs/PROTOCOL.md) is for whoever writes another end.
- `transport/`: sockets, ciphers, and who may connect. `session/`: both ends of a connection; an emulator uses `HostSession`.
- `app/`: the program ([app/README-parts.md](app/README-parts.md)). `packages/`: what is handed on. `tests/`: for all of them.

## Licence and thanks

MIT ([LICENSE](LICENSE)). It stands on the work of others:

- [PyroWave](https://github.com/Themaister/pyrowave) by Hans-Kristian Arntzen (Themaister), which codes and unpacks the pictures. Without it there would be no KytyLink.
- [SDL](https://libsdl.org) for window, controllers and sound, [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut for the pages, [libsodium](https://libsodium.org) by Frank Denis for the
  encryption, [OpenXR](https://www.khronos.org/openxr/) by the Khronos Group for headsets.
- [Noise](https://noiseprotocol.org) by Trevor Perrin and [CPace](https://datatracker.ietf.org/doc/draft-irtf-cfrg-cpace/) by Michel Abdalla, Björn Haase and Julia Hesse, by which the two ends know each
  other.

All of them, with their licences: [THIRD-PARTY.md](THIRD-PARTY.md). Kyty itself is under the GPL, version 2; none of its other authors' code is copied here. KytyLink has nothing to do with Sony, Valve or
Meta.
