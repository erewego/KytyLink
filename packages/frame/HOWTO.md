# KytyLink on a Steam Frame, without a PC

This folder runs from wherever it lies and changes nothing outside of it but `~/.local/share/kytylink`, where the app keeps its own files, unless you add it to Steam. To remove it, delete both.

It is a window, which SteamVR lets you move, resize and curve, and it goes into VR by itself while a VR game is played.

**Tried in a Steam Frame**, one evening, with one person: pairing; a game in the window at 1920x1080 and 120 pictures a second, started from Steam, with the headset's controllers as a gamepad; a VR
game with all of the app in VR (`--headset`). **Not tried there yet**: that the window goes into VR for a game and comes back (by tests with a made-up headset only), the row "Add to Steam", and this script as it is now.

## Copy it there

In the headset switch on developer mode (Steam Settings > System) and set a password for the user (Developer). Then on a PC in the same network:

```
scp kytylink-0.1.0-frame.tar.gz steamos@frame:
ssh steamos@frame "tar xzf kytylink-0.1.0-frame.tar.gz"
```

If the name `frame` is not found, use the headset's address from its network settings.

## Start it

1. **Once from the PC**, while the headset is worn: `ssh steamos@frame ./kytylink-0.1.0-frame/kytylink.sh`. The controllers' ray works the pages as a mouse. Their buttons do nothing in a window that Steam has not
   started.
2. In it, Settings > Add to Steam. If it does not appear in the library: in the headset's desktop, Steam > Games > Add a Non-Steam Game to My Library > Browse, and pick `kytylink.sh` in the folder. Then quit it: Settings >
   Quit.
3. **From then on from Steam's library.** Leave Steam Input on for it: only by that the window gets the controllers, as a gamepad. (All of it in VR, with `--headset`, is the other way round: the app reads
   the controllers itself there.)

On the machine with Kyty, start a game. "Systems" lists what is found in your network. Pick yours, and type the six digits that are on the TV; the code is good for two minutes. That is needed once. If yours
is not in the list, choose "Address".

**A VR game**: pick it and choose "In VR". The app goes into VR when the game is there, and back into the window when it ends, or when you choose Library in its panel (both grips and Menu). If the pages are not
before you in there, recentre the view in the headset's own menu.

**If the buttons do nothing in a game**: with the headset's controllers in gamepad mode, look whether another controller is on at the machine with Kyty. That one is player 1 then; switch it off, or join with the PS button.
`report.txt` (below) says how many pads the app has, and whether the window was in front.

`./kytylink.sh --headset` has all of it in VR, `--window` never goes there, `--help` says what else there is. To quit: Settings > Quit. The game goes on.

The Frame has no HDR, so games are shown in SDR, and the row HDR says "SDR headset". (HDR in a headset is built for one whose software offers it, and was **not tried on a real HDR headset**.) Brightness in the settings
is for VR games and for those that are in HDR, Tone mapping for the latter.

Bitrate is 400 Mbit/s at first: over the Frame's Wi-Fi more brought no more, and some pictures came late. If the picture stutters, try 300 or 200; with faster Wi-Fi, 600 or Automatic. What you choose stays.

## If something is wrong

To compare a VR game's colours, while it plays: `ssh steamos@frame "echo 5 > .local/share/kytylink/panel"` shows them for five seconds as the PS VR2's panel does and for five as before, in turn. `1` in
place of `5` keeps the first, `0` the second, and without the file it is the second.

Send `~/.local/share/kytylink/report.txt`, and `report-before.txt` if it is there. The app writes the first at each start, and keeps the one before if that start was cut off; Settings > Report adds
how it runs now. There are no names, addresses or serial numbers in it, and it can be read before it is sent. The files beside them are this headset's key and its pairing: give them to nobody.
