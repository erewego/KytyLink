<p align="center"><img src="app/icon/kytylink.svg" width="128" alt=""></p>

# KytyLink

Shows a game that runs in the PS5 emulator Kyty on another device in the home network, in a window on a PC or a Steam Deck, in a VR headset at the PC or in one that is alone, and sends that
device's controllers back with their vibration, triggers, light and sound.

## Where it stands

**No emulator has its end built in yet, so there is nothing to play.** What there is was tried with a made-up host: a moving picture, a tone, a menu.

| | Tried | Not tried yet |
|---|---|---|
| Picture, sound, menu, connection | both ends on one machine, Linux and Windows, up to 3840x2160 with 60 pictures a second, also with losses made up | a real title, two machines, Wi-Fi |
| The app | hidden, by its tests | by anybody who looks at it |
| Controllers | SDL's virtual ones | a real one |
| Finding a host and pairing by a code | both ends on one machine, Linux and Windows | two machines, several networks, beside another mDNS program, a code that an emulator draws |
| VR headset | a made-up one: both eyes, flat picture, menu, pages, controllers, taken off, lost | a real one, by OpenXR (SteamVR and others) |
| Steam Frame and Meta Quest 3 without a PC | the packages are built and their libraries fit; the same app with the made-up headset on a PC | any of it in one of these headsets |

## Build

It takes CMake 3.28, a compiler for C++20 (clang, g++ or Visual Studio 2022) and git. CMake fetches the rest: libsodium, SDL, Dear ImGui, PyroWave and OpenXR. Everything
below is typed in the folder of this repository:

```
git clone ADDRESS-OF-THIS-REPOSITORY KytyLink
cd KytyLink
```

Linux; SDL needs the headers of X11 or Wayland ([its list](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md)):

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
ctest --test-dir build -j8                  # about a minute
cmake --install build --prefix ~/.local --component kytylink
```

Windows:

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release -j8
cmake --install build --config Release --prefix build/KytyLink --component kytylink
```

On a Windows without Visual Studio the program also needs Microsoft's [Visual C++ runtime](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist).
`-DKYTYLINK_PLAYER=OFF` leaves out PyroWave, and with it the program: only the rest and its tests are built.

For a headset without a PC, from the same source; each script says at its beginning what it needs:

```
SYSROOT=~/arm64 packages/frame/build.sh                               # Steam Frame: a folder and a .tar.gz, on Linux
ANDROID_SDK=~/android KYTYLINK_KEY=~/key packages/quest/build.sh      # Quest 3 and 3S: an .apk, on Linux or Windows
```

How they get into the headset and are started: [packages/frame/HOWTO.md](packages/frame/HOWTO.md), [packages/quest/HOWTO.md](packages/quest/HOWTO.md).

## Try it

Both machines need a graphics card with Vulkan 1.3. The programs are in `build/`, on Windows in `build/Release/`; `made_up_host` is not installed.

```
mkdir keys && made_up_host --keys keys --at 0.0.0.0:47800 --size 1920x1080    # on the one that has the picture
kytylink                                                                      # on the one with the screen
```

The app lists the hosts that it finds; if a firewall or the network keeps it from that, its address can be typed. Pick it, and type the code that `made_up_host` writes. After that it
connects without one.

The host's firewall has to let in TCP port 47800, and UDP port 5353 for being found. The first picture takes some seconds, in 3840x2160 up to a minute, in which the host makes a round of them.

F11 is full screen. Escape, or L1 and R1 held and then Share, opens the panel with the state of the connection. Start opens the host's menu, and the lower face button makes the
pad shake.

**In a headset**: when one is there, `kytylink` shows itself in it; `--window` keeps to the window, and `--headset` waits for one. SteamVR counts as there only while it runs: it is not
started for that. `made_up_host --eyes 4096x2048` has a picture for each eye. The pages are worked with the ray of either controller, or with their buttons. The panel opens with View while
both bumpers are held. Controllers with a single menu button have three more things on it: Menu with both grips held opens the panel, with the left stick pressed it is the PS button, and with
the right stick pressed Share.

## If something is wrong

At each start the app writes `report.txt`: the steps of the start, model, system, graphics card and driver, the headset's software, how fast and how right pictures are unpacked, and what
went wrong. After a crash its last line says where it was, and it is kept as `report-before.txt`. Settings > Report shows where it lies and makes a new one. There are no names, addresses,
networks, serial numbers or titles in it. `--report FOLDER` puts it elsewhere.

## What is where

- `protocol/`: how the two ends talk, without sockets, clock or graphics. [docs/PROTOCOL.md](docs/PROTOCOL.md) is for whoever writes another end.
- `transport/`: sockets, ciphers, and who may connect ([docs/SECURITY.md](docs/SECURITY.md)).
- `session/`: both ends of a connection. An emulator gives `HostSession` its pictures, sound and menu, and gets the pads from it.
- `packages/`: what is handed on for a Steam Frame and a Quest, each with its script and how it is used.
- `app/`: the program ([app/README-parts.md](app/README-parts.md)). `tests/`: beside each of them.

## Licence

MIT (LICENSE). It stands on the work of others, above all PyroWave by Hans-Kristian Arntzen: [THIRD-PARTY.md](THIRD-PARTY.md). Kyty itself is under the GPL, version 2; none of its
other authors' code is copied here.
