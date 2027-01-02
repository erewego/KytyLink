<p align="center"><img src="app/icon/kytylink.svg" width="112" alt=""></p>

# KytyLink

KytyLink shows a game that runs in the PS5 emulator Kyty on another device in your home network, and plays it from there. That device is a PC with Windows or Linux, or a VR headset:
at the PC through SteamVR, or a Steam Frame or Quest 3 by itself.

| | |
|---|---|
| ![The list of systems in the app](docs/pictures/systems.png) | ![Typing the code from the TV](docs/pictures/code.png) |
| ![The panel with the state of the connection](docs/pictures/panel.png) | ![The same page in a headset, worked with a controller's ray](docs/pictures/headset.png) |

The names and numbers in the pictures are made up.

## What it does

| | |
|---|---|
| Show and play | the game that runs in Kyty: picture, sound, controllers, and Kyty's own menu |
| Library | the games of that machine with their own pictures, the last played first |
| Start, switch | pick a game. It starts on the TV as if you had picked it there, and the app goes to it as soon as it can be seen. One that can be played in VR asks how. If another one runs, that one is closed first, and the app asks before it does so |
| Close | the game that runs, as from Kyty's menu. If it does not answer within ten seconds you can wait or end it. The TV shows which device has closed it; nobody there has to agree |
| Beside somebody | while somebody plays at the machine with Kyty, you join from here as player 2, or only watch |
| How it ended | the app says whether a game crashed, ran out of memory, or was closed from another device. When you quit it yourself you are just back in the library |

Each device can be kept from starting and closing, on the machine with Kyty: in the app its library then says "Watch only". Such a device can still play.

## What has been tried, and what has not

"By its tests" means: a made-up game, a hidden window, both ends on one machine.

| Where the app runs | Tried | Not tried yet |
|---|---|---|
| Windows PC, window | a real game from another machine, both on cable, GeForce RTX 4090, 2560x1440: 13 minutes in SDR with keyboard, mouse and a DualSense, 5 minutes in HDR | finding and pairing between two machines (by its tests only), Wi-Fi, a PC without Visual Studio, cards that are not from NVIDIA |
| Linux PC, window | by its tests; the package starts on Debian 12, Ubuntu 24.04 and Arch as far as it goes without a graphics card | a real game, a desktop, HDR |
| Steam Deck OLED | by its owner: real games over Wi-Fi, with the picture, the gyro and the trackpads | touch screen, and Steam's menus over a game: by their tests only |
| SteamVR, on Windows or Linux | with a made-up headset, also the way from the window into VR and back | a real headset |
| Steam Frame | in it, by its owner: the install file, starting it from Steam, pairing, a flat game in the window at 1920x1080 and 120 pictures a second, and a VR game with all of the app in VR; with a test program: unpacking pictures, and [its Wi-Fi](#network) | the way from the window into VR and back |
| Meta Quest 3 and 3S | the package is built | all of it |
| BC-250 | **does not work**: its graphics chip unpacks the pictures wrongly. It is fine as the machine that Kyty runs on | AMD cards other than this one and the Steam Deck's chip, which unpacks them right. At its first start the app checks a known picture, and `report.txt` says how that went |

| What | Tried | Not tried yet |
|---|---|---|
| Add to Steam, on a PC or a Steam Deck | with a made-up Steam folder, on Windows and Linux | a real Steam |
| 5.1 and 7.1 sound | by its tests, into a file | real loudspeakers, and a headset that makes a room of them |
| Player 2, and Watch | by its tests | two people with a real game |
| VR controllers other than the Steam Frame's, also a PS VR2's on a PC | by its tests, with made-up ones | [every one of them](#controllers-of-other-headsets) |
| The games list, starting and closing | by its tests, with a made-up service, made-up games and 300 of them | the real Kyty |
| Telling the game how bright the PC's HDR screen goes | by its tests, without an HDR screen | a real game |
| A VR game | on a Steam Frame, one game for some minutes: both eyes, 55 to 66 pictures a second at 2000x2040 for each, 18 to 21 ms from Kyty to the headset | any other headset |

- In the 13 minutes 36,776 pictures came. 48 of them had holes, 54 were left out, and each took 13 to 16 ms from Kyty to the window. At most 246 Mbit/s were used.
- What it costs the game, with Kyty on a BC-250, one game, two runs: 1 to 2 % fewer pictures, and 1.2 ms of the graphics chip for each picture of 1920x1080.

**What it does not do**
- Show more than Kyty has: a game that Kyty does not run in VR is flat in a headset too, and an SDR game stays SDR on an HDR screen.
- HDR in a headset that has none, and none is known that has: such games are shown in SDR there. [The way for one that does](#hdr-in-a-headset) is built and **not tried on a real HDR headset**.
- Show a game on two devices at a time: one app has it, and another one sees "Busy". Player 2 and Watch are for beside somebody who plays at the machine with Kyty itself.
- Play over the internet: it is for the network at home.

## What you need

- **[KytyPS5-Native for the BC-250](https://github.com/MastaG/KytyPS5-Native/tree/bc250)** by MastaG, on the machine that runs the game: a [release](https://github.com/MastaG/KytyPS5-Native/releases) from 1 January 2027 on. If KytyLink is greyed there, [PyroWave's library](https://github.com/MastaG/KytyPS5-Native/blob/bc250/docs/VR.md#the-library) is missing.
- **KytyLink switched on** there, in the Decky plugin's side panel. A game that runs already has to be started again. That also starts the small service that lists, starts and closes games. Without Decky: `kytyps5-run.sh --kytylink on` in Kyty's folder, and `off`. A single game without that service: start it with
  `KYTY_KYTYLINK=1`, and the app shows that one alone.
- On the device with the app: a graphics card with Vulkan 1.3. On a PC, one from NVIDIA is the only kind that was tried.
- A network that carries the picture ([below](#network)).

Someone who does not switch it on has nothing of it: no open port, and nothing that runs. Switched on, the machine can be found and connected to also while no game runs.

## Install

Take one file from the [page of releases](https://github.com/erewego/KytyLink/releases), for the device that you want to play on. Nothing of it goes on the machine with Kyty.
`SHA256SUMS` has their checksums. (`kytylink-release.txt` and `.sig` there are for the app, which [looks for newer versions](#a-newer-version).)

**Windows 10 and 11** (`windows.zip`): unpack the folder and start `kytylink.exe`. Windows may warn, because the program is not signed. If it asks about the network, allow private networks.

**Linux, x86-64** (`linux-x86_64.AppImage`): `chmod +x` it and start it. It needs glibc 2.36 or newer: Debian 12, Ubuntu 24.04 and what is newer. Without FUSE, start it with
`--appimage-extract-and-run`. On a Steam Deck do this on the desktop, then [add it to Steam](#in-steams-library).

**Steam Frame** (`install-kytylink-frame.desktop`): all in the headset, without a PC. It is a window there, and in VR while a VR game is played.

1. Dashboard, **+**, **Desktop**.
2. In the browser there, download the file from the page of releases.
3. In the folder Downloads, take `.download` off the end of its name, if it is there.
4. Open it. When the desktop asks: **Execute**, then **Continue**. Then **Install**, and wait for "In Steam".
5. Start KytyLink from Steam's library.

[If something of that is different, a newer version, and how to remove it](packages/frame/HOWTO.md)

**Meta Quest 3 and 3S** (`quest.apk`): switch on developer mode, then `adb install kytylink-*-quest.apk`. [Step by step](packages/quest/HOWTO.md)

**SteamVR**: install it as for a window. While SteamVR runs, a VR game that is started with "Play in VR" goes into the headset, and all else is in the window. `--headset` has all of the app in
the headset, `--window` nothing. Once you have taken the headset off, Escape or a click in the window brings the app back there; put it on again, and the game goes on in it.

**While you cannot play**, with the headset's own menu open or the headset taken off, the game is told that the system's menu is up, as it is of Steam's menu. Many games pause by themselves then; one that does not care plays on. A controller that the headset's
cameras do not see stays connected, for as long as the headset says that it is there; that needs the Kyty after the one that came with KytyLink 0.1.2.

### A newer version

From 0.1.3 on, the app looks at most once a day whether there is a newer one, and the last line of its settings then says "New" and which. **Update** beside it downloads and checks it, puts it in the old one's place and starts it. Nothing happens by itself, and
nothing while you play or are connected: then it says "Disconnect first". Pairing, settings and the entry in Steam stay. It is for the app alone: Kyty on the other machine has its own way.

| | |
|---|---|
| Windows | the files in its folder are replaced, and others there are left as they are. It has to be a folder that you may write to, on a disk with NTFS |
| Linux, the AppImage | the file is replaced and keeps its name, also when a version is in that name: Steam's entry leads to it. From the `.tar.gz`, or built by yourself: it only says that there is a newer one |
| Steam Frame | as the install file does it, but Steam is not asked again: its entry stays as it is |
| Meta Quest | it only says so: `adb install -r` with the new `.apk` |

"Not writable": the folder is not yours to change. "Wrong file": what came was not what was signed, and it was thrown away; try again later. "Disk full", "No connection" and "Busy", when another KytyLink is at it, say it themselves, and the button tries again. "Not installed": the new one does not start on this system, or something was in the way. After each of these the old
version is as it was. To have none of this: [Update check](#settings), Off. **What has been tried of it so far are the tests, with made-up releases: no real one has been updated yet.**

### In Steam's library

Settings, **Add to Steam** puts KytyLink there with its name, icon and pictures.

- If Steam runs, the row says "Close Steam". Close it while KytyLink is open, wait until the row says "In Steam", and start it again.
- If you move KytyLink to another folder, the row says "Update in Steam".
- Steam from Flatpak or Snap is left alone: add KytyLink by hand, with Games, Add a Non-Steam Game.
- On a Steam Frame the install file does it. Steam cannot be closed there, so it is asked to take KytyLink as it runs; an entry from an older folder is kept, and starts the new one from then on, as long as that folder is there.

The pictures alone are in [packages/steam-art](packages/steam-art), and in the folders for Windows and the Steam Frame: right-click KytyLink in the library, Manage, Set custom artwork
(`library.png`); on its page, right-click the background (`hero.png`) and then the name (`logo.png`). `header.png` is for the wide tile.

## Pair

Once for each device:

1. Switch KytyLink on in Decky, on the machine with Kyty. Without Decky, start a game after `--kytylink on`: the code comes on the game's screen.
2. In the app, pick the machine under **Systems**. If it is not there, choose **Address** and type its address.
3. Type the six digits that come on the TV. The app connects by itself.

From then on the device gets in without a code: pick the machine under **Systems**. Either end can unpair: with the cross in the app's list, or in Kyty's **Linked devices**.

A code on the TV that you did not ask for: press the PS button and choose **Turn away**. Kyty's menu, Settings, Console, KytyLink, **New devices: Blocked** keeps all new ones out. After 100 wrong codes
in a row that comes by itself, until you allow new devices again.

## Play

F11 is full screen and back, until the app ends; how it opens is in the settings. Escape, or L1 and R1 held and then Share, opens the app's panel over the game: how the connection is, **Picture**
with the settings for it, and **Library**, which leads to the other pages. Escape again goes back to the game.

**Library**: a game in the focus shows its own background. One that says "Missing" has its files on a drive that is not there. While a game starts, "Back" leads to the other pages, and the app still goes to
the game when it is there. A game that runs already, whoever has started it, is the first in the library: press it, and **Play** shows it (**Continue** if you
have seen it before), **Player 2** lets you join whoever plays at the machine, **Watch** shows it without playing, **Close game** ends it. "TV only" on it: that game runs there without KytyLink, so it can be closed from here, but not seen. The line above says who you are now: "Player 1", "Player 2" or "Watching". Back, or a press beside the card, leads back to the library. The pictures are kept on this device, 256 MB at most, so each comes over the network once;
unpairing the machine deletes them.

**To disconnect**: press the name of the machine at the top right, or **Disconnect** beside it under Systems or in the panel over a game. A game that runs goes on, and the app stays disconnected until you pick a machine.

**To quit**: Settings, Quit, or Escape (Circle) under Systems. The game goes on in Kyty.

**Controllers**: one at the device with the app is one of Kyty's, with its own kind, buttons, touchpad and gyro. Vibration, light and trigger effects come back to it, and on a DualSense
also its fine haptics and its speaker, where the system lets the app do that. The two trackpads of a Steam Deck or a Steam Controller (2026) are the left and the right half of the touchpad, and either can be pressed; with "Trackpads" on Single the left one is the whole touchpad and the right one does nothing. A press is felt as a click: on a Steam Controller this app
makes it, as strong as "Click feedback" says; on a Steam Deck Steam does, and there is no such setting. "Xbox pad" in the settings takes the controller as Steam Input gives it.

**A touch screen** (a Steam Deck's, a tablet's) is the controller's touchpad while you play: the place on the picture is the place on the touchpad, a swipe is a swipe, and a tap presses it there. A finger that stays where it came down for half a second holds it pressed until you lift it. That needs a controller, and goes to
the one you pressed last. One finger works by itself; for two on a Steam Deck choose the command "Touchscreen Native Support" in the game's layout in Steam. A controller without a touchpad has one from the first time a finger was on
the screen, and its View button is then no longer the touchpad's press, as Kyty makes it for such a controller; to the title it is once taken out and
put in again at that moment. Not with **Watch** and not in a VR game.

**Fine haptics on a Steam Controller** (2026), only with `--grip-haptics`: on its two grips you feel what the title does with a DualSense's, by the cable, by its receiver (the Puck), and on Windows by Bluetooth;
not on a Quest. **Not tried with a real controller yet**: it follows what others have measured, and that is why it is off by itself, and the controller vibrates simply. So it does too when it does not take the haptics,
and always with `--plain-vibration`. How strong it is you set in Kyty's menu, Settings, Controllers, as for a controller there. Of two controllers on one receiver only one gets it.

**A Steam Controller** (2015, 2026) or a Steam Deck's own controls work without Steam too, by SDL's drivers. A Deck's were tried on a real one, a Steam Controller not yet. If something is in the way, **Controllers** in the settings says it.
"No access", on Linux: the system does not let you open it, which two rules for udev allow ([what to do](packages/linux/HOWTO.md#a-steam-controller-without-steam)). "Steam runs": Steam may use it at
the same time and press keys with it. Close Steam, or start KytyLink from Steam.
Steam leaves the motion sensor of a Steam Deck off when nothing of its own wants it. With **Controllers** on Direct, KytyLink switches it on for as long as a game is on the screen, and off again when you disconnect.

<a name="gyro-on-a-steam-deck"></a>**Gyro on a Steam Deck.** Games are made for a controller that is held about level, and turn when it is turned around the axis that points up out of it. A Deck is held upright, and there the same axis points at you: unchanged, a game turns when you
tilt the Deck like a steering wheel. **Gyro aim** says what turns the game to the left and right; up and down is always tilting the Deck up and down.

- **Yaw**, as it is by itself: a Deck that stands upright counts as a controller that lies flat. Turn it to its own left and right, around the line from its lower to its upper edge. For sitting with the Deck upright, and for lying on your back with the Deck above
  you. The more it lies flat in your lap, the less a turn in the room does: seven tenths at 45 degrees, nothing when it is quite flat.
- **Player space**: gravity says what left and right in the room is, and all of the turning counts. For whoever holds the Deck now upright, now flat in the lap. Not for lying on your back: there only tilting it like a steering wheel is a turn in the room. While it is shaken, and in the first tenth
  of a second, it is as Yaw.
- **Roll**: tilt it like a steering wheel. The game gets what the sensor says.

Games that turn a pointer by the controller's place in space, and not by its turning, are better off with Yaw or Roll. Tried on one Deck, by its owner; its tests have made-up motion. It is for "Controllers" on Direct: with Steam Input the gyro is Steam's to set.

**Steam's menus** over the app, on a Steam Deck and wherever else Steam's Gaming Mode shows it: as long as one is open, nothing of controllers, keys, pointer, touch or gyro reaches the game or the app's pages;
only Steam's own keyboard types into the pages. What was held is let go, and a button that is still down when the menu closes counts from its next press on. Picture and sound go on. The Steam button itself is PS for the game, as long as controllers are on "Direct",
and is there before the menu is. The game is told of the menu as of Kyty's own, so that many pause by themselves; this needs the Kyty after the one that came with KytyLink 0.1.0. On a desktop, in Windows or Linux, Steam draws its overlay into the app's own
window, and the app is not told, nor is it by the window that a Steam Frame shows: a controller that it reads itself ("Direct") goes on playing under it. Open the app's own panel first there.

**The way back to the app** stands on the page that you see while a game starts, with the buttons of the pad that you have, and in the settings under **Controllers**. Where a game's picture comes without that page,
as when you join one that runs or the connection comes back, it is said below in the picture for five seconds. The two shoulder buttons reach the game when you press them, because the app cannot know yet what comes
third; with the third all are let go.

**Player 1 or 2**: a game that you start, and one that you go to with **Play**, has you as player 1: your first controller has that place at once, and whoever had it gets it back when you leave.
With **Player 2** player 1 stays as it is; it is grey while somebody is player 2 ("Taken") and in a VR game. More controllers join with their PS button.
With **Watch** you only look on: your controllers take no place, and the machine keeps its sound, HDR and frame rate. To join, press Share and Options together, or the PS button, and Kyty asks who plays; or choose Play. Not in a VR game.

**Keyboard and mouse** are a controller too: W A S D and the mouse are the sticks, the mouse's buttons R2 and L2, Space, C, R and F are Cross, Circle, Square and Triangle.

**In a headset** the ray of either controller works the pages, and you see the controllers there as the headset shows them; games show their own hands. While a game runs, both grips and Menu open the panel. On controllers with a single menu button, that button with the left stick
pressed opens Kyty's menu, with the right stick pressed it is Share. A game that is not in VR hangs before you as a screen. What stands for what on controllers
other than the Steam Frame's and Meta's: [below](#controllers-of-other-headsets).

**Gyro in a headset.** For a game that is not in VR the two controllers are one pad, and that has a gyro: the turning of one of them, the right one, or the left one with **Gyro hand** in the settings. Point it up, down, left or right, and the game's aim goes
that way; tilting it like a steering wheel is that on a pad too. It goes on while the headset does not see where the controller is, as long as it knows how it is turned. The game feels gravity, but not that the controller is shaken: a headset does not tell that.
"Gyro aim" is for a Steam Deck alone. **Not tried with a real headset yet**: its tests have made-up controllers.

### Controllers of other headsets

**Not tried with a real one**, none of them: the tables come from OpenXR's specification, and the tests use made-up controllers. If something is wrong, the report has their kind ("controllers:").
On all of them, on the app's pages: point and pull the trigger, or press Cross; Circle goes back, the stick scrolls. Of the kinds with a single menu button, or two that are the same,
Menu with the right stick pressed is Share, Menu with the left stick pressed opens Kyty's menu, and Menu with both grips held opens the panel. The touchpad's click and the cross are on none.
The system button is the headset's own. SteamVR lets you put everything elsewhere, under its controller bindings for KytyLink.

**HTC Vive wands**

| On a wand | is |
|---|---|
| Finger on the trackpad | the stick: full from half the way out on |
| Trackpad pressed in the middle, or at its left or right | the stick pressed (L3, R3) |
| Trackpad pressed at the bottom | right: Cross, left: Square |
| Trackpad pressed at the top | right: Circle, left: Triangle |
| Grips | L1, R1 |
| Trigger | L2, R2 |
| Menu, either one | Options |

A press stays what it was when it began, wherever the thumb slides. To run and press the stick, press just inside the middle's border. A thumb that comes down moves the stick after a tenth
of a second, or when it slides; one that comes down and presses only when it slides. So pressing Cross does not turn the camera.

**Valve Index**

| On an Index controller | is |
|---|---|
| Stick, and pressed | the stick, L3, R3 |
| A, B | right: Cross, Circle; left: Square, Triangle |
| Grip, squeezed | L1, R1. Only to hold it presses nothing |
| Trigger | L2, R2 |
| Trackpad pressed hard, either one | Options: that is Menu here |

**Windows Mixed Reality**

| On the controller | is |
|---|---|
| Stick, and pressed | the stick, L3, R3 |
| Trackpad pressed in its lower half | right: Cross, left: Square |
| Trackpad pressed in its upper half | right: Circle, left: Triangle |
| Grips | L1, R1 |
| Trigger | L2, R2 |
| Menu, either one | Options |

HP's later ones (Reverb G2) have A, B, X and Y and no trackpad: as Meta's Touch, with Menu on either hand.

**Pico Neo 3 and 4**

| On the controller | is |
|---|---|
| Stick, and pressed | the stick, L3, R3 |
| A, B; X, Y | Cross, Circle; Square, Triangle |
| Grips | L1, R1 |
| Trigger | L2, R2 |
| Menu: on the left, on a Neo 3 either one | Options |

That is where the headset's software has Pico's own kind. SteamVR does not: there they come as Meta's Touch, the same but for **Menu, which probably does nothing**: SteamVR's file for them has
no such button, nor has the one for a Quest's. For that there are [both sticks](#both-sticks-for-menu).

**PlayStation VR2 Sense**, on a PC with Sony's adapter

| On the controller | is |
|---|---|
| Stick, and pressed | the stick, L3, R3 |
| Cross, Circle; Square, Triangle | themselves |
| L1, R1; L2, R2 | themselves |
| Both sticks pressed | Options: [see below](#both-sticks-for-menu) |
| Create, Options, PS | **probably nothing**: OpenXR has no kind of its own for these controllers, SteamVR hands them out as Meta's Touch, and its file for that leaves these buttons out |

#### Both sticks for Menu

Only for controllers that come as Meta's Touch through SteamVR: PS VR2 Sense, Pico, Quest. There both sticks, pressed at once (within a quarter of a second), are the Menu button that does not arrive:

| Both sticks pressed | is |
|---|---|
| alone | Options |
| with the right grip (R1) held | Share |
| with the left grip (L1) held | Kyty's menu |
| with both grips held | the panel |

If Menu does arrive, because SteamVR has learned it or you have given a button that place under its controller bindings, its first press ends this, and both sticks are L3 and R3 again.

What it cannot do: a game that wants L3 and R3 pressed together, as some do for a special move or a photo mode, gets Options there. Press one a little later than the other, and it gets both. And a
game hears the first of the two sticks for a moment before it gets Options.

## Settings

They are kept on this device. Those marked * are also in the panel, under Picture, and count at once.

| Row | |
|---|---|
| Controllers | Direct, or Steam Input: the controller as Steam gives it, an Xbox pad. Beside it, what is in the way of a [Steam Controller](#play) |
| Swap A/B, X/Y | Off or On: the lower and the right button change places, and so do the left and the upper one, for whoever is used to a Nintendo pad. In games and on these pages alike, on every controller, a headset's too; the signs at the bottom of a page follow. Not on the keyboard. Kyty's own settings for buttons come after it |
| Pads in background | Off or On: controllers go on playing the game while another window is in front, and can open and close the panel. Not the keyboard and the mouse, and not on the other pages. A program in front may get the same presses. On Windows the system allows it; what Steam Input gives an app that is not in front is Steam's to decide, and "Direct" does not depend on that. Not in a headset |
| Trackpads | with a Steam Deck or a Steam Controller: Split, each is half of the touchpad, or Single, the left one is all of it and the right one nothing |
| Gyro aim | with a Steam Deck's own controls: what turns the game to the left and right. Yaw, turning a Deck that is held upright; Player space, turning it in the room, by gravity; or Roll, tilting it like a steering wheel. [Which one suits how you hold it](#gyro-on-a-steam-deck) |
| Gyro hand | in a headset, for a game that is not in VR: Right or Left, the controller whose turning is [the pad's gyro](#play) |
| Click feedback | with a Steam Controller (2026) by cable or by its receiver: how strongly its trackpads click in a title, 100% by itself. Not on a Steam Deck, where Steam makes the click |
| Picture size | Automatic is the size of the screen. Another one counts from the next connection |
| Full screen | whether the window is now: Off or On. In Steam's Gaming Mode, as on a Steam Deck, it opens On as long as you have not changed this row; elsewhere Off. A change here counts at once, and at each start from then on; F11, `--fullscreen` and `--window` are for this time only. Not in a headset |
| Frame rate * | the most frames that the game is to give: Automatic is the screen's rate, else 30, 40, 60, 90 or 120 a second, as far as the screen goes. Not in a headset: its own rate counts |
| Frame pacing * | when a flat game's pictures go to the screen, [evenly or as they come](#frame-pacing): Off, Automatic or Even. "Even: slow screen" beside it: that one is not to be had here. Grey, "No times": Kyty does not say when its pictures are due, because it is too old for that. Not in a headset |
| Bitrate * | the most that pictures may take: Automatic, 50, 100, 200, 300, 400, 600 or 800 Mbit/s. At first 400 on a Steam Frame and a Quest, [for their Wi-Fi](#network), and Automatic on a PC |
| HDR * | Automatic or Off. Grey when the screen has no HDR; in a headset it says why: "SDR headset", or "Headset refuses" |
| Full colour * | On or Off: colour at every pixel (4:4:4) and not at every second one each way (4:2:0), so that coloured letters and thin lines are sharp. It takes half as much again of the network, and more of both graphics cards. "Now 4:2:0" beside it: [it does not run now](#full-colour). Not in a headset |
| Brightness * | for an HDR game that is shown in SDR, and for a VR game in a headset, which has a value of its own. Grey otherwise |
| Tone mapping * | for an HDR game that is shown in SDR. Grey otherwise |
| Sound | always here in this version. In 5.1 or 7.1 where the device's sound output has that and the machine with Kyty gives it; else, and with `--stereo`, in stereo |
| Mute in background | Off or On: the game is silent here while another window is in front. Its picture and the controllers' own sound go on. Not in a headset |
| Connection warning | On or Off: "Weak network" at the edge of the picture, [while it is so](#how-well-it-runs). Not in a headset |
| TV picture * | while a game in VR runs: what the TV at the machine with Kyty shows. One eye: an ordinary picture that fills the TV; Both eyes: side by side; Off: black. It is Kyty's own setting, and Kyty's menu has the same row. Grey, "Older system": that Kyty does not have it yet |
| Eye tracking | when a headset that has it was used |
| Update check | On or Off: whether the app looks on GitHub [for a newer version](#a-newer-version), once a day at most. Off: nothing goes to the internet |
| Add to Steam, Report, Quit | and under them the version of this app, with **Update** when there is a newer one |

**Tone mapping** says what becomes of all that is brighter than an SDR screen. Natural is like Kyty on an SDR TV, Highlights keeps more of what is in bright places, Contrast is stronger.

**In a headset** a game's picture has the light and the colours of the screen that it was made for: gamma 2.2, as on a TV, and for a VR game the colours of the PS VR2's display. No headset has shown it to us yet. If a
game looks too dark in shadows or its colours too strong, tell us, with the headset's name; `KYTYLINK_PANEL=0` in the app's environment shows it as before.

### Frame pacing

Kyty is not ready with each picture equally soon, above all when it makes some of them itself (frame generation), and Wi-Fi brings some later than others. The app
can let those that are early wait, so that they follow each other here as they do there:
- **Even**, as it is at first, lets those that are early wait until three of four would have come: the smoothest, and some 3 ms later. It needs a screen with at least 1.4 refreshes for each of the game's pictures: 120 Hz for a
  game with 60, 60 Hz for a game with 30. On others pictures that wait would never be seen. There Automatic counts, and "Now Automatic" stands beside the row.
- **Automatic** lets only the earliest wait, for about half a millisecond on average over all pictures.
- **Off** shows each picture when it comes: the least delay.

While pictures come evenly by themselves none waits, and nothing is added to the delay. None waits longer than 12 ms or half of the time from one to the next, and a late one goes to the screen at once. Kyty has to say when its pictures are due; with one that does not, nothing changes.

**Measured once**, with a game whose every second picture Kyty made itself, and an app without a window on the same machine, so neither with a real screen nor with Wi-Fi: 2400 pictures each way, from the TV's picture to the moment at which the app gave ours away.

| | within 2 ms of their time | delay, half of them and all but one of 20 | on average |
|---|---|---|---|
| Off | 27 % | 12.7 and 17.5 ms | 13.4 ms |
| Automatic | 54 % | 12.3 and 17.4 ms | 13.6 ms |
| Even | 98 % | 16.3 and 17.4 ms | 16.5 ms |

Calculated from recordings of 28 more sessions with pictures that Kyty made: 17 were as uneven as this one (in the middle 21, 32 and 87 % for 15.4, 15.8 and 18.9 ms). In the other 11, and in 5 without such pictures, 82 to 99 % came at their time by themselves, and there is nothing to gain. On a screen with a fixed
refresh less is gained. Pictures that Wi-Fi holds up for longer than most stay late each way.

`--due-times compare` changes between Off and Even every ten seconds, and `report.txt` then has once a minute what came of either.

### HDR

The app shows the game's own HDR picture when the game is in HDR, HDR is switched on for the screen with the app's window, and the row HDR is on Automatic. On Windows that switch is in Settings,
System, Display. On Linux the desktop or gamescope has to offer HDR to the app. The panel then says "HDR" beside the picture's size.

Everybody else gets SDR, which Kyty makes of it. The TV keeps its own picture either way.

#### HDR in a headset

**Not tried on a real HDR headset: none is known whose software offers it.** With a made-up one it works. By itself, and with the row HDR on Automatic, the app shows its pictures in HDR when the headset's software takes images in
BT.2020 with PQ (OpenXR's `XR_SONY_swapchain_color_space`). `report.txt` says each time whether it does, and if it does not, why. What it gives:
- An HDR game on its plane comes as it is, up to its own brightest.
- A VR game gets the brightness that it was made for: its brightest is put at 265 nits, about what a PS VR2 shows, and Brightness moves that between 133 and 530. It gets **no brighter highlights** than it has: such a game ends its picture at a PS VR2's brightest itself.
- No headset can say how bright its display goes; that is not in OpenXR.

While an HDR game is seen in HDR on a Windows PC, the game is told how bright that PC's screen goes, in place of what was adjusted for the TV. Many games ask only when they start: connect the app,
then restart the game from Kyty's menu.

### Full colour

It comes about a second after the first picture, when the network has shown that it is fast enough. With too little of it 4:4:4 looks worse than 4:2:0, so Kyty then sends 4:2:0 by itself, and the row
says "Now 4:2:0":

- The network is too slow for it. Kyty tries it again after a minute, then ever more rarely, up to every ten minutes, and at once when you change Full colour or Bitrate. 3840x2160 with 60 a second needs
  more than a cable of 1 Gbit/s.
- Bitrate is set too low for the picture's size: 1920x1080 with 60 a second needs 200 Mbit/s.
- The machine with Kyty or this one has no memory for it, this graphics card unpacks it wrongly, or the game is in VR. At the first start the app looks for some seconds whether it does, while no
  game is shown.

### How well it runs

The app's panel has these, for the last second:

| | |
|---|---|
| Good, Weak, No connection | Weak: more than 2 % of the data was lost, more than one picture in 20 had holes that can be seen or was not sent, more than half of them lacked some piece, or the network leaves a picture less than 30 % of what its size asks for: from there on small letters fray |
| Picture, Asked | its size, "HDR" if it is that, "4:4:4" or, when full colour is on and does not run, "4:2:0", and the size that was asked for if that is another one |
| Frames | pictures shown |
| Delay | from the game's picture being ready in Kyty to the screen being given it. What the controller, the game and the screen take is not in it |
| Network | what came |
| Lost | data that had to be sent again or was missing |

**"Weak network"** in the upper right corner of the game's picture comes when three of the last five seconds were weak, or had many pictures that came late on the way, and goes after five good
ones. A game that stutters by itself, loads or stands still does not bring it, and neither does a bitrate that you have set, nor a network that carries less than was asked while the picture still
looks good.

Kyty's performance overlay (F2 there, or Monitoring in its menu) says more while an app is connected: the delay in parts, pictures dropped and why, and **Limit**, which is what keeps it from being
smooth: Game, Network or Device.

In a headset it can hang at a controller or on a sleeve, in games that use the VR controllers: **Performance overlay position** in Kyty's menu. To put it elsewhere, open that menu, point at the overlay with the other controller, hold its
grip and move it. It stays there from then on; the stick, pressed meanwhile, puts it back. Both show it only while you look there:
turn your head towards the controller, or the back of your wrist to your eyes as with a watch.

## Network

- **Home network only.** Kyty listens at its addresses in the home network and at no other. Do not open the ports to the internet.
- **What goes over it**: the list of games with their pictures, picture, sound, Kyty's menu and what the controllers do, between the two devices only.
- **What goes to the internet**: once a day at most the question whether there is a newer version, to this page on GitHub, and the package when you press **Update**. It says nothing of you, the device or the games, and not which version you have; GitHub sees the address that it comes from.
  [Update check](#settings), Off, and there is not even that. No account, no statistics. (The install file of the Steam Frame fetches the package from the page of releases, once.) [Privacy](PRIVACY.md)
- **Always encrypted**, with no switch to turn that off. Others in the network can see that the two talk and how much, and the name of the machine with Kyty.
  [Who can connect, and what others can see](docs/SECURITY.md)
- **Firewall of the machine with Kyty**: let in TCP 47800, for the connection, and UDP 5353, for being found. Without the second one, type the address. The pictures take a UDP port of their own that
  is open only while an app is connected, and need no rule.
  With ufw: `sudo ufw allow 47800/tcp` and `sudo ufw allow 5353/udp`. With firewalld: `sudo firewall-cmd --permanent --add-port=47800/tcp --add-port=5353/udp`, then `sudo firewall-cmd --reload`.
- **Firewall of the device with the app**: when Windows asks, allow private networks. If Windows has your home network as "Public", change that in its settings. On Linux a firewall may keep the
  answers of machines away: then type the address. All else works through it.
- **Cable, or Wi-Fi 6** and newer, with the machine with Kyty on the cable. If both are on Wi-Fi, everything goes through the air twice.
- **The rate** is about one bit for each pixel, in HDR a quarter more, with full colour half as much again. When the network carries less, pictures get coarser by themselves. At the least size some are
  left out: on a made-up network with 45 Mbit/s one in ten of 60 a second, with 30 Mbit/s four in ten.

| Picture, 60 a second | Mbit/s, reckoned |
|---|---|
| 1280x800 | 61 |
| 1920x1080 | 124 |
| 2560x1440 | 221 |
| 3840x2160 | 498 |

**Marked as video.** Datagrams can carry a mark (DSCP AF41) by which some networks put them in a queue for video. Up to version 0.1.0 all had it. Now none has it by itself, because more was lost with it on the one
network where that was measured: a Steam Deck on 5 GHz, 60 Mbit/s to it and 250 small packets a second from it, test programs, twice three seconds each. With the mark at both ends 0.04 and 2.81 % were
lost, without it 0.00 and 0.09 %. Another network may do better with it: `--mark-video` marks what the app sends, which is little. The pictures are marked, or not, by the machine with Kyty: a Kyty that was built with 0.1.0 marks them always. The tables below were measured with the mark.

The app asks for the size of its screen. Settings, Picture size takes a smaller one. Settings, Bitrate sets a ceiling. When that is too low for the size, there are fewer pictures instead
of worse ones: 3840x2160 at 50 Mbit/s has 30 a second. A game that makes fewer than the screen shows has more for each.

**Measured**, with a test program and made-up pictures of 4800x2040, 60 a second, the machine with Kyty on a cable:

| The other end | Pictures whole in time | Half within / 99 % within | Mbit/s |
|---|---|---|---|
| a PC on a cable of 1 Gbit/s, 45 s | all of 2,700 | 11.5 / 12.0 ms | 647 |
| a Steam Frame on Wi-Fi, 5 times 40 s | 99.4 % (worst 99.2) | 12.2 / 16.7 ms | 418: each picture had 60 % of the bytes that were asked for |

About 10 ms of that are on purpose: a picture is not sent in one burst. No other Wi-Fi was measured.

**What Bitrate does on a Steam Frame's Wi-Fi** (5 GHz, 80 MHz), with the same program. Here the sender was another PC, on a cable of 2.5 Gbit/s, and not the machine with Kyty. Each row is the mean of three
times 18 s, and the Wi-Fi's own ups and downs are as large as most of the differences: a small series.

| Pictures | Bitrate | Whole in time | Half within / 99 % within / the latest | Mbit/s |
|---|---|---|---|---|
| 1920x1080 in 4:4:4, 120 a second | 300 | 99.3 % | 7.8 / 10.6 / 17 ms | 300 |
| | 400 | 98.9 % | 7.2 / 10.6 / 16 ms | 342 |
| | Automatic | 99.0 % | 7.2 / 12.3 / 22 ms | 446 |
| 4000x2040, both eyes, 80 a second | 400 | 99.3 % | 9.9 / 16.6 / 20 ms | 369 |
| | 500 | 99.5 % | 9.8 / 18.0 / 24 ms | 376 |
| | Automatic | 99.2 % | 8.8 / 16.7 / 104 ms | 375 |

So in VR no limit brought no more data, and in each of the three times pictures that came 80 to 150 ms late. That is why Bitrate is 400 at first in a headset. It is also enough for full colour at 1920x1080 with
120 a second, and 300 is not.

## If it does not connect

First: KytyLink has to be on at the machine with Kyty, and while a game runs Settings, Console in Kyty's menu has to say "Ready". A new device needs somebody who shows its code: Steam with Decky there, or a game that runs.

| The app says | Do |
|---|---|
| nothing under Systems | both devices in the same network, not one of them in a guest Wi-Fi? Firewall: UDP 5353. Or choose Address |
| Not found, with "KytyLink off?" | is that machine on, and KytyLink switched on there? |
| Not found, after an address | firewall: TCP 47800. The address is that of the machine with Kyty, such as 192.168.1.20 |
| Not paired, "New devices blocked in Kyty" | in Kyty's menu: Settings, Console, KytyLink, set New devices to Allowed |
| Wrong code, Locked | after five wrong codes this device gets none for a minute, then for two, four, eight and ten. The app says how long, and then asks for the next one. Other devices can pair meanwhile |
| Not paired, "Wrong code" | pick the machine again, and type the code that is on the TV then |
| Wait a minute | somebody else is pairing. The app asks again by itself |
| Not paired, System changed | pair again: the device was removed in Kyty, or this is another machine |
| Busy | another app is connected. Leave it there |
| Library with nothing but "Game" | nobody lists games on that machine: Kyty is older than its service, or KytyLink was not switched on there |
| TV only | that game runs without KytyLink, and can only be seen at the TV. It can be closed from here |
| Watch only | this device may not start games: allow it in Decky, on the machine with Kyty |
| Not started, with "Another game runs", "Files missing", "Nobody signed in" | what it says, at the machine with Kyty |
| Not started, "Other version" | take the newest of both, KytyLink and Kyty |
| No memory | take the smaller picture that it offers, or close what uses the graphics card |

When it stutters or the picture is coarse, look whether the app says "Weak network", and at **Limit** in Kyty's performance overlay. Network: a cable, a smaller picture, or a lower bitrate. Game: Kyty itself is slow. `report.txt` has a
line for each second that was uneven, and says whether it came from the host, on the way or here, and one when "Weak network" comes and one when it goes, with the reason: please send it with a
report of either. When the colours are
wrong from the start, the graphics card unpacks wrongly: please send `report.txt`.

## If something is wrong

Open an [issue](https://github.com/erewego/KytyLink/issues) with what you did, what you saw, and `report.txt`; also `report-before.txt` if it is there, which is from a start that was
cut off. Settings, Report shows where they are:

| | |
|---|---|
| Windows | `%APPDATA%\kytylink` |
| Linux, Steam Frame | `~/.local/share/kytylink` |
| Quest | `Android/data/kytylink.app/files` |

**"No picture"** over the game, and first in the panel: pictures come, and for a second or longer none of them can be shown. What you see is the last one that could, or black; the game goes on, and
nothing is started anew by itself. `report.txt` has the reason and what the pictures were like ("none can be shown"). A smaller picture size, or Full colour or HDR off, may help.

The file is written at each start. Pressing Report adds how it runs now: do that while the fault is there. Copy the file before you start KytyLink again.
After hours it keeps its beginning and its latest lines, and says how many are left out between them: it is never larger than half a megabyte.

In it are: the steps of the start, the device's model, its system, graphics card and driver, the screen's HDR, the headset's software, how fast and how right pictures are unpacked, and what went
wrong. There are no names, addresses, networks, serial numbers or titles in it. Read it before you send it. The other files in that folder are the device's key and its pairings: give them to nobody. `art` has the games' pictures.

## Build

It takes CMake 3.28, a compiler for C++20 (clang, g++ or Visual Studio 2022) and git. CMake fetches the libraries. On Linux SDL needs the headers of X11 or Wayland
([its list](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md)).

```
git clone https://github.com/erewego/KytyLink.git
cd KytyLink
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j8
ctest --test-dir build -C Release -j8            # some minutes, and more without a graphics card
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

**Measuring what becomes of each picture (FKAT)**: a host can draw a strip of blocks into its pictures that says which one each is, and a bar over the whole height at the left edge that shows
whether a picture is put together from two (`protocol/fkat.h`; Kyty does with `KYTY_FKAT=1`). `kytylink --fkat FILE` reads both from each picture that it shows and writes down when that came and was
shown; `tools/fkat.py FILE --page out.html` says which were missing, repeated, torn or in the wrong order, how long each stayed, and how long it took from the host's clock to this screen. It needs
Python 3 and nothing else.

## Privacy

[PRIVACY.md](PRIVACY.md): what goes out, what is kept on the device and how to delete it.

## Licence and thanks

MIT ([LICENSE](LICENSE)). It stands on the work of others:

- [PyroWave](https://github.com/Themaister/pyrowave) by Hans-Kristian Arntzen (Themaister), which codes and unpacks the pictures. Without it there would be no KytyLink.
- **iafx**, who measured how the grips of the Steam Controller (2026) play a sound, **trzz1214** with [RenHDrum](https://github.com/trzz1214/RenHDrum), where that is written down, and **FamBoy32-dev** with
  [LiveHaptics](https://github.com/FamBoy32-dev/steam-controller-live-haptics), who found the way to them. Their facts, our code
- **Jibb Smart**, whose [article on the ways to read a gyro](http://gyrowiki.jibbsmart.com/blog:player-space-gyro-and-alternatives-explained) describes the player space that **Gyro aim** offers, with its numbers, and why a device with a screen needs a choice. His way, our code
- [SDL](https://libsdl.org) for window, controllers and sound, [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut for the pages, [libsodium](https://libsodium.org) by Frank Denis for the
  encryption, [OpenXR](https://www.khronos.org/openxr/) by the Khronos Group for headsets.
- [Noise](https://noiseprotocol.org) by Trevor Perrin and [CPace](https://datatracker.ietf.org/doc/draft-irtf-cfrg-cpace/) by Michel Abdalla, Björn Haase and Julia Hesse, by which the two ends know each
  other.

All of them, with their licences: [THIRD-PARTY.md](THIRD-PARTY.md). Kyty itself is under the GPL, version 2; none of its other authors' code is copied here. KytyLink has nothing to do with Sony, Valve or
Meta.
