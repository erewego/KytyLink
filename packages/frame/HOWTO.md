# KytyLink on a Steam Frame, without a PC

It is a window, which SteamVR lets you move, resize and curve, and it goes into VR by itself while a VR game is played.

## Install

All in the headset. No PC, no developer mode, no password.

1. Open the dashboard, choose **+**, then **Desktop**.
2. There, in the browser, go to the [page of releases](https://github.com/erewego/KytyLink/releases) and download **`install-kytylink-frame.desktop`**. If the browser asks whether to keep it, keep it.
3. Open the folder Downloads. Firefox puts `.download` behind the file's name: take that off again (F2), so that it ends in `.desktop`.
4. Open the file. The desktop asks what to do with it, and whether you trust it: **Execute**, then **Continue**. Then KytyLink asks whether to install it: **Install**. **Cancel**, or closing that window, leaves
   everything as it was; so does Cancel while it downloads. At the end a window says "Installed" and "In Steam". Close it.
5. Start **KytyLink** from Steam's library, among the non-Steam games. Only so its window gets the controllers. The desktop's menu has it too, and hands it over to Steam.

Leave Steam Input on for it. Its pictures show in Steam after the headset has restarted once.

| If | Then |
|---|---|
| there is no browser on the desktop | install Firefox in Discover, the desktop's own shop |
| the file opens as text, or nothing happens | open Konsole on the desktop, and paste this line: `curl -fsSL https://github.com/erewego/KytyLink/releases/download/v0.1.5/frame.sh \| sh` |
| "Not downloaded" | the line below it says where to look: the internet, the headset's date, or a new install file |
| "No answer" | Steam was asked and has not answered. Look in the library. If KytyLink is not there: Steam, Games, **Add a Non-Steam Game to My Library**, KytyLink |
| "Old entry" | Steam has a KytyLink that is not there any more, or that is not ours to change. Remove it from the library, and open the file again |
| "Outside Steam" | KytyLink was opened in the desktop, and Steam could not start it instead: so the headset's controllers do nothing in it. Quit it, and start it from Steam's library |
| "Nobody can be asked here" | it was started where there is neither a window nor a terminal, over SSH for example. With `--yes` it installs without asking: `sh frame.sh --yes` |
| "0.2.0 is installed" | you have a newer version than this file's. **Cancel** leaves it; **Install older** puts the older one in its place |

**A newer version**: KytyLink says so at the end of its settings, and **Update** there puts it in place and starts it. Or by hand, the same steps with the file of that version. The question is "Update KytyLink?" then, and names both. Pairing and settings stay, and so does the entry in Steam. If something goes wrong on the way, the version that you have stays as it is.

**If KytyLink was in Steam before, from another folder**: that entry stays, because nobody can change it while Steam runs. In its folder there is a link to the new KytyLink from then on, and what was
in the link's place lies beside it, with `.before-kytylink` at the end of its name. **Keep that folder**: without it the entry starts nothing and has no picture. If you want to be rid of it, remove
KytyLink from Steam, delete the folder, and open the install file again.

**To remove it**: on the desktop, in the menu, **Remove KytyLink**. It asks whether pairing and settings go too. The entry in Steam is removed in Steam: KytyLink, Manage, Remove non-Steam game from your library.

**What the file does**: it downloads KytyLink from the page of releases, by HTTPS and from nowhere else, and checks that it is the one that it was made for. Nothing is sent. It needs no rights, and writes only this:

- `~/.local/share/kytylink`: the app in `app`, its picture, `KytyLink.desktop` (which Steam is given) and `install.txt`
- `~/.local/share/applications`: two entries in the menu, KytyLink and Remove KytyLink
- in Steam: the entry, which Steam makes itself, and the pictures for it. To ask Steam it makes the empty file `/tmp/addnonsteamgamefile`, as SteamOS does
- in the folder of an older KytyLink that Steam starts: the link, as said above

The app itself asks the internet for one thing, once a day at most: whether there is a newer version. Settings, **Update check** switches that off. An update writes into `~/.local/share/kytylink` and the menu's two entries, and nowhere else. [What it sends, and what it keeps](https://github.com/erewego/KytyLink/blob/main/PRIVACY.md)

**Tried in a Steam Frame**, by its owner: this way to install it, though not yet from the page of releases; starting it from Steam; pairing; a flat game in the window at 1920x1080 and
120 pictures a second, with the headset's controllers as a gamepad; a VR game with all of the app in VR (`--headset`).
**Not tried there yet**: that the window goes into VR for a game and comes back (by tests with a made-up headset only).

## Play

On the machine with Kyty, switch KytyLink on in Decky, or start a game with it on. "Systems" lists what is found in your network. Pick yours, and type the six digits that are on the TV; the code is good for two minutes. That is needed once. If yours
is not in the list, choose "Address". "Library" has its games: pick one to start it. One that runs already is the first there: press it, then "Play".

**A VR game**: pick it and choose "Play in VR". The app goes into VR when the game is there, and back into the window when it ends, or when you choose Library in its panel (both grips and Menu). If the pages are not
before you in there, recentre.

**To recentre**, hold SteamVR's button for it (View), or Options (Menu) for a second. In a VR game the view is straight ahead again. Without one SteamVR moves KytyLink's window, and by its own rule: to where its menu was open last. If you want the window straight before you each time, try **Theater Alignment**, Play Area, in SteamVR's settings with Advanced Settings shown (not tried by us yet). In a flat game Options is the game's.

**Only to look on**: for a game that runs already choose "Watch". Your controllers take no place then, and the machine keeps its sound, HDR and frame rate. To join, press View and Menu together, and Kyty asks who plays. Not in a VR game.

**If the buttons do nothing in a game**: with the headset's controllers in gamepad mode, look whether another controller is on at the machine with Kyty. That one is player 1 then; switch it off, or join with the PS button.
`report.txt` (below) says how many pads the app has, and whether the window was in front.

`~/.local/share/kytylink/app/kytylink.sh --headset` has all of it in VR, `--window` never goes there, `--help` says what else there is. To quit: Settings > Quit. The game goes on.

The Frame has no HDR, so games are shown in SDR, and the row HDR says "SDR headset". (HDR in a headset is built for one whose software offers it, and was **not tried on a real HDR headset**.) Brightness in the settings
is for VR games and for those that are in HDR, Tone mapping for the latter.

Bitrate is 400 Mbit/s at first: over the Frame's Wi-Fi more brought no more, and some pictures came late. If the picture stutters, try 300 or 200; with faster Wi-Fi, 600 or Automatic. What you choose stays.
If an earlier KytyLink was here, its Automatic may still be set though you never chose it: look at the row once, and set 400.

## If something is wrong

Send `~/.local/share/kytylink/report.txt`, and `report-before.txt` if it is there. The app writes the first at each start, and keeps the one before if that start was cut off; Settings > Report adds
how it runs now. There are no names, addresses or serial numbers in it, and it can be read before it is sent. If it was
not installed: `install.txt` in the same folder. In that one the path of your home folder can stand. The files beside them are this headset's key and its pairing: give them to nobody.

## From a PC, for developers

`kytylink-0.1.5-frame.tar.gz` is the package alone. It runs from wherever it is unpacked. In the headset switch on developer mode (Steam Settings > System) and set a password for the user (Developer). Then on a PC
in the same network:

```
scp kytylink-0.1.5-frame.tar.gz steamos@frame:
ssh steamos@frame "tar xzf kytylink-0.1.5-frame.tar.gz"
ssh steamos@frame ./kytylink-0.1.5-frame/kytylink.sh --install --yes --hidden    # as the file above does it, without its question. What it did is written there
ssh steamos@frame ./kytylink-0.1.5-frame/kytylink.sh                       # or without that: it starts as it lies there, while the headset is worn
```

If the name `frame` is not found, use the headset's address from its network settings. In a window that Steam has not started the controllers' ray works the pages as a mouse, and their buttons do nothing.
