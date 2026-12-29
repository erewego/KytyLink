# KytyLink on a Steam Frame, without a PC

This folder runs from wherever it lies and changes nothing outside of it but `~/.local/share/kytylink`, where the app keeps its own files, unless you add it to Steam. To remove it, delete both.

The app itself has not been started in a Steam Frame yet. Measured there with test programs: the unpacking of pictures, and the way of the pictures over its Wi-Fi.

## Copy it there

In the headset switch on developer mode (Steam Settings > System) and set a password for the user (Developer). Then on a PC in the same network:

```
scp kytylink-0.1.0-frame.tar.gz steamos@frame:
ssh steamos@frame "tar xzf kytylink-0.1.0-frame.tar.gz"
```

If the name `frame` is not found, use the headset's address from its network settings.

## Start it

**From Steam**, so that it is in the library: start it from the PC once (below), then Settings > Add to Steam. That has not been tried yet; if it does not appear, in the headset's desktop, Steam > Games > Add a Non-Steam Game to My Library > Browse, and pick `kytylink.sh` in the folder. That has to be done
once. Then **switch Steam Input off for it**: its page in the library > the gear > Properties > Controller > Disable Steam Input. Else Steam may offer the controllers as a gamepad as well, and
each press counts twice.

**From the PC**, while the headset is worn: `ssh steamos@frame ./kytylink-0.1.0-frame/kytylink.sh`

On the machine with Kyty, start a game. In the headset "Systems" lists what it finds in your network. Pick yours, and type the six
digits that are on the TV, with the ray of either controller, a gamepad or a keyboard; the code is good for two
minutes. That is needed once. If yours is not in the list, choose "Address". If the pages are not before you, recentre the view in the headset's own menu.

`./kytylink.sh --window` shows it in a window instead, `--help` says what else there is. To quit: Settings > Quit. The game goes on.

Games in HDR are shown in SDR in the headset; Brightness and Tone mapping in the settings are for these.

Bitrate is 400 Mbit/s at first: over the Frame's Wi-Fi more brought no more, and some pictures came late. If the picture stutters, try 300 or 200; with faster Wi-Fi, 600 or Automatic. What you choose stays.

## If something is wrong

Send `~/.local/share/kytylink/report.txt`, and `report-before.txt` if it is there. The app writes the first at each start, and keeps the one before if that start was cut off; Settings > Report adds
how it runs now. There are no names, addresses or serial numbers in it, and it can be read before it is sent. The files beside them are this headset's key and its pairing: give them to nobody.
