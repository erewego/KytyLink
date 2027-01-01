KytyLink @VERSION@ for Windows

Shows a PS5 game that runs in the emulator Kyty on another machine in your home
network, in a window or in a VR headset, and plays it from here.

It needs
- Windows 10 or 11, 64 bits, and a graphics card with Vulkan 1.3
- Kyty on the other machine, with KytyLink switched on there

Start
1. Unpack the whole folder. The two files kytylink.exe and
   libpyrowave-shared-1.dll have to stay together.
2. On the other machine switch KytyLink on in Decky. Without Decky, start a
   game in Kyty.
3. Start kytylink.exe. Windows may ask whether you trust it, because it is not
   signed. If it asks about the network, allow private networks.
4. Systems lists what was found. Pick yours and type the six digits that come on
   the TV. That is needed once. If yours is not in the list, choose Address.
   The other machine's firewall has to let in TCP 47800 and UDP 5353.
5. Library has its games: pick one to start it. One that runs already is the
   first there: press it, then Play.

Keys
F11                       full screen
Escape                    the app's own panel
L1 + R1 held, then Share  the same, on a controller

The panel has the state of the connection and, under Picture, frame rate,
bitrate, HDR, brightness and tone mapping. An HDR game is shown in HDR when
Windows has HDR switched on for that screen, else in SDR.

To quit: Settings, Quit, or Escape under Systems. The game goes on in Kyty.

Steam: Settings, Add to Steam puts it into your library. If Steam runs, close
it while KytyLink is open, and start it again when the row says "In Steam".
That has not been tried with a real Steam yet.

A Steam Controller works without Steam: close Steam, then start KytyLink. If
Settings, Controllers says "Steam runs", Steam may use the controller at
the same time, press keys and move the mouse with it: a press may count twice.
Close Steam, or add KytyLink to Steam and start it from there. This has not
been tried with a real one yet.
The one of 2026 can also play a game's fine haptics on its grips. Nobody has
tried that with a real one yet, so it is off: "kytylink.exe --grip-haptics"
switches it on for that start. Please say how it was.

VR: while SteamVR runs, a VR game that you start with "Play in VR" goes into the
headset, and the app is back in its window when the game ends. No real headset
has been tried with Windows yet. "kytylink.exe --headset" has all of the app in
the headset, "kytylink.exe --window" nothing, "kytylink.exe --help" says what
else there is.

If something is wrong
Press Settings, Report while the fault is there. Then send report.txt, and
report-before.txt if it is there. The row Report shows where they are:
%APPDATA%\kytylink. There are no names, addresses or titles in them, and you
can read them before you send them. Give nobody the other files there: they are
this PC's key and its pairing.

A newer version
Once a day at most the app looks on GitHub whether there is one, and says so in
the last line of its settings. Update there downloads and checks it, puts it
into this folder and starts it; your other files here are left alone. That needs
a folder that you may write to, on a disk with NTFS. Nothing about you, this PC
or your games is sent, and Settings, Update check switches it off. More:
https://github.com/erewego/KytyLink/blob/main/PRIVACY.md

To remove it, delete this folder and %APPDATA%\kytylink.

Licence: LICENSE (MIT), and THIRD-PARTY.md for what it has from others.
Source, and where faults are reported: https://github.com/erewego/KytyLink
