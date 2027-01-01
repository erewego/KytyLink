# KytyLink on a Meta Quest 3 or 3S

It runs in the headset itself, without a PC. **Nobody has tried it in a Quest yet.** If it does not work, its report says where it ended (below).

## Install

1. Update the headset. Switch on developer mode as [Meta describes](https://developers.meta.com/horizon/documentation/native/android/mobile-device-setup/): it needs an account that is
   verified as a developer's, and on Windows Meta's driver for the cable.
2. Get Google's [platform-tools](https://developer.android.com/tools/releases/platform-tools), and put the `.apk` into the same folder.
3. Connect the headset by cable, put it on and allow debugging. In that folder type `./adb install kytylink-0.1.3-quest.apk` (Windows: `.\adb install ...`).

A newer version goes over the old one: `./adb install -r ...`. The app says at the end of its settings when there is one; it cannot install it itself.

## Start

App library > the filter at the top > Unknown sources > KytyLink, with both controllers awake. If the headset asks to switch to controllers, choose Continue.

- The pages hang before you. If they do not, or when you have turned to another side: **hold the Meta button** to have them straight ahead.
- On the machine with Kyty, switch KytyLink on in Decky, or start a game with it on. "Systems" in the headset lists what it finds in your network. Pick yours, and type the
  six digits that are on the TV. To see it, press the side of the headset twice or
  take it off for a moment: the code is good for two minutes. That is needed once. If yours is not in the list, choose "Address". "Library" has its games: pick one to start it. One that runs already is the first there: press it, then "Play".
- The ray of either controller works the pages: the trigger presses, the stick scrolls. A gamepad or a keyboard by Bluetooth does it too.
- With the pages you see your controllers: the shape that the headset gives for them, in grey, because this app does not read the kind of picture that a Quest has for them. Their buttons do not move. If a plain handle is seen
  instead, the report says why ("controllers:"). **Not tried on a Quest yet.**
- While a game runs: both grips and Menu open the app's panel, the left stick pressed and Menu are the PS button, the right stick and Menu are Share.
- Only to look on: for a game that runs already choose "Watch". Your controllers take no place then, and the machine keeps its sound, HDR and frame rate. To join, press the left stick and Menu, and Kyty asks who plays. Not in a VR game.
- A Quest has no HDR, so games are shown in SDR, and the row HDR says "SDR headset". (HDR in a headset is built for one whose software offers it, and was **not tried on a real HDR headset**.) Brightness in the settings is
  for VR games and for those that are in HDR, Tone mapping for the latter.
- Bitrate is 400 Mbit/s at first, as measured on another headset's Wi-Fi and not on a Quest's. If the picture stutters, try 300 or 200; with faster Wi-Fi, 600 or Automatic. What you choose stays.
  If an earlier KytyLink was here, its Automatic may still be set though you never chose it: look at the row once, and set 400.
- To quit: Settings > Quit. The game goes on.
- Taken off, it lets go of the system, and connects again when it is put on.

## If something is wrong

Send `report.txt`, and `report-before.txt` if it is there. With the cable on, and the access to files allowed in the headset, they are in
`Quest 3 > Internal shared storage > Android > data > kytylink.app > files`, or: `./adb pull /sdcard/Android/data/kytylink.app/files`

The app writes the file at each start, and keeps the one before if that start was cut off; Settings > Report adds how it runs now. It has the headset's model, the versions of its software, times and
errors, and no names, addresses or serial numbers. Read it before you send it, if you like. If there is no file at all, `./adb logcat -d -s SDL OpenXR-Loader AndroidRuntime DEBUG` may say why;
that is the system's log, and may name other apps.

## What it may do

The network and Wi-Fi (to find a system, to reach it, and to keep Wi-Fi awake while a game plays), and what OpenXR asks for. No camera, no microphone, no files but its own, and no right to install anything.

It asks the internet for one thing, once a day at most: whether there is a newer version. Settings > Update check switches that off. [What it sends, and what it keeps](https://github.com/erewego/KytyLink/blob/main/PRIVACY.md)

To remove it: `./adb uninstall kytylink.app`, or in the headset. That deletes its files too, and with them its pairing.
