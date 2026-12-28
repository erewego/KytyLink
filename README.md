<p align="center"><img src="app/icon/kytylink.svg" width="128" alt=""></p>

# KytyLink

Shows a game that runs in the PS5 emulator Kyty on another device in the home network, in a window on a PC or a Steam Deck, and sends that device's controllers back with
their vibration, triggers, light and sound. A face for VR headsets is to come.

## Where it stands

**No emulator has its end built in yet, so there is nothing to play.** What there is was tried with a made-up host: a moving picture, a tone, a menu.

| | Tried | Not tried yet |
|---|---|---|
| Picture, sound, menu, connection | both ends on one machine, Linux and Windows, up to 3840x2160 with 60 pictures a second, also with losses made up | a real title, two machines, Wi-Fi |
| The app | hidden, by its tests | by anybody who looks at it |
| Controllers | SDL's virtual ones | a real one |
| Finding a host and pairing by a code | both ends on one machine, Linux and Windows | two machines, several networks, beside another mDNS program, a code that an emulator draws |

## Build

It takes CMake 3.28, a compiler for C++20 (clang, g++ or Visual Studio 2022) and git. CMake fetches the rest: libsodium, SDL, Dear ImGui and PyroWave. Everything
below is typed in the folder of this repository:

```
git clone https://github.com/erewego/KytyLink.git KytyLink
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

## What is where

- `protocol/`: how the two ends talk, without sockets, clock or graphics. [docs/PROTOCOL.md](docs/PROTOCOL.md) is for whoever writes another end.
- `transport/`: sockets, ciphers, and who may connect ([docs/SECURITY.md](docs/SECURITY.md)).
- `session/`: both ends of a connection. An emulator gives `HostSession` its pictures, sound and menu, and gets the pads from it.
- `app/`: the program ([app/README-parts.md](app/README-parts.md)). `tests/`: beside each of them.

## Licence

MIT (LICENSE). It stands on the work of others, above all PyroWave by Hans-Kristian Arntzen: [THIRD-PARTY.md](THIRD-PARTY.md). Kyty itself is under the GPL, version 2; none of its
other authors' code is copied here.
