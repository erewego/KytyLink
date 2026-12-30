# KytyLink on a Steam Frame, without a PC

It is a window, which SteamVR lets you move, resize and curve, and it goes into VR by itself while a VR game is played.

## Install

All in the headset. No PC, no developer mode, no password.

1. Open the dashboard, choose **+**, then **Desktop**.
2. There, in the browser, go to the [page of releases](https://github.com/erewego/KytyLink/releases) and download **`install-kytylink-frame.desktop`**. If the browser asks whether to keep it, keep it.
3. Open the folder Downloads and open the file. The desktop asks what to do with it, and whether you trust it: **Execute**, then **Continue**.
4. A window says "Installed" and "Added to Steam". Close it.
5. Start **KytyLink** from Steam's library, among the non-Steam games. Always from there: only so its window gets the controllers.

Leave Steam Input on for it.

| If | Then |
|---|---|
| there is no browser on the desktop | install one in Discover, the desktop's own shop |
| the file is called `...desktop.download` (Firefox does that) | rename it, so that it ends in `.desktop` |
| the file opens as text, or nothing happens | open Konsole on the desktop, and paste this line: `curl -fsS @OPEN: the address of this version's files@/frame.sh \| sh` |
| it says that Steam has not answered | look in the library. If KytyLink is not there: Steam, Games, **Add a Non-Steam Game to My Library**, KytyLink |
| it says that Steam has another KytyLink | remove that one from the library, and open the file again |

**A newer version**: the same steps with the file of that version. Pairing and settings stay, and so does the entry in Steam. If something goes wrong on the way, the version that you have stays as it is.

**To remove it**: on the desktop, in the menu, **Remove KytyLink**. It asks whether pairing and settings go too. The entry in Steam is removed in Steam: KytyLink, Manage, Remove non-Steam game from your library.

**What the file does**: it downloads KytyLink from the page of releases, by HTTPS and from nowhere else, checks that it is the one that it was made for, and puts it into `~/.local/share/kytylink/app`, with
two entries in the menu beside it (`~/.local/share/applications`). It changes nothing else, and nothing is sent. The app itself asks the internet for nothing, so it does not say when there is a newer version.

**Tried in a Steam Frame**, one evening, with one person: pairing; a game in the window at 1920x1080 and 120 pictures a second, started from Steam, with the headset's controllers as a gamepad; a VR
game with all of the app in VR (`--headset`). **Not tried there yet**: this way to install it (by tests with a made-up Steam and a server on the same machine only), and that the window goes into VR for a
game and comes back (by tests with a made-up headset only).

## Play

On the machine with Kyty, start a game. "Systems" lists what is found in your network. Pick yours, and type the six digits that are on the TV; the code is good for two minutes. That is needed once. If yours
is not in the list, choose "Address".

**A VR game**: pick it and choose "In VR". The app goes into VR when the game is there, and back into the window when it ends, or when you choose Library in its panel (both grips and Menu). If the pages are not
before you in there, recentre the view in the headset's own menu.

**If the buttons do nothing in a game**: with the headset's controllers in gamepad mode, look whether another controller is on at the machine with Kyty. That one is player 1 then; switch it off, or join with the PS button.
`report.txt` (below) says how many pads the app has, and whether the window was in front.

`~/.local/share/kytylink/app/kytylink.sh --headset` has all of it in VR, `--window` never goes there, `--help` says what else there is. To quit: Settings > Quit. The game goes on.

VR shows games in SDR; Brightness and Tone mapping in the settings are for those that are in HDR.

Bitrate is 400 Mbit/s at first: over the Frame's Wi-Fi more brought no more, and some pictures came late. If the picture stutters, try 300 or 200; with faster Wi-Fi, 600 or Automatic. What you choose stays.

## If something is wrong

Send `~/.local/share/kytylink/report.txt`, and `report-before.txt` if it is there. The app writes the first at each start, and keeps the one before if that start was cut off; Settings > Report adds
how it runs now. If it was not installed: `install.txt` in the same folder. There are no names, addresses or serial numbers in it, and it can be read before it is sent. The files beside them are this headset's key and its pairing: give them to nobody.

## From a PC, for developers

`kytylink-0.1.0-frame.tar.gz` is the package alone. It runs from wherever it is unpacked. In the headset switch on developer mode (Steam Settings > System) and set a password for the user (Developer). Then on a PC
in the same network:

```
scp kytylink-0.1.0-frame.tar.gz steamos@frame:
ssh steamos@frame "tar xzf kytylink-0.1.0-frame.tar.gz"
ssh steamos@frame ./kytylink-0.1.0-frame/kytylink.sh --install --hidden    # as the file above does it. What it did is written there
ssh steamos@frame ./kytylink-0.1.0-frame/kytylink.sh                       # or without that: it starts as it lies there, while the headset is worn
```

If the name `frame` is not found, use the headset's address from its network settings. In a window that Steam has not started the controllers' ray works the pages as a mouse, and their buttons do nothing.

An entry in Steam from such a folder is kept: nobody can change it while Steam runs, so at the place that it looks for there is a link to the installed KytyLink from then on. Do not delete that link.
