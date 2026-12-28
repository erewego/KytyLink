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
| Who may connect | a secret in a file | pairing with a code on the screen: only its keys are there (docs/SECURITY.md) |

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

Both machines need the same secret in a file that nobody else can read, and a graphics card with Vulkan 1.3. The programs are in `build/`, on Windows in `build/Release/`;
`two_ends` and `made_up_host` are not installed.

```
two_ends secret kytylink.secret                                              # once; copy the file to the other machine
made_up_host --secret kytylink.secret --at 0.0.0.0:47800 --size 1920x1080    # on the one that has the picture
kytylink --secret kytylink.secret --connect 192.0.2.7                        # on the one with the screen: the other one's address
```

The host's firewall has to let in TCP port 47800. The first picture takes some seconds, in 3840x2160 up to a minute, in which the host makes a round of them. Started without `--secret`, as from the
menu of a desktop, the app only says that it needs one.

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
