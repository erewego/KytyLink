# Privacy

KytyLink has no account, no advertising and no statistics. Its makers receive nothing from it: there is no server of ours that it could send anything to.

This is about the app. What goes over the internet is the update check alone, and you can switch that off. (On a Steam Frame the install file also fetches KytyLink from GitHub, once.)

## The update check

At most once a day the app asks GitHub, where KytyLink is published, whether there is a newer version. If you press Update, it downloads that version from there.

- As with every page that you open, GitHub sees your internet address and the time. What GitHub does with that is in
  [its privacy statement](https://docs.github.com/site-policy/privacy-policies/github-general-privacy-statement).
- The app adds nothing about you, your device, your games or the version that you have: what it sends is the address of the file and the word "KytyLink". It keeps no cookies.
- After you have pressed Update, the address says which version you want and for which system: Windows, Linux or Steam Frame. In a Quest there is no such button, and the app only says that there is a newer version.
- To switch it off: Settings, **Update check**. Then the app asks nothing and nobody over the internet.

A build without the keys of the releases, and a Linux without `curl`, have no update check. Then that row is not in the settings, and nothing goes over the internet.

## What stays in your home network

All of this goes between the app and your own machine with Kyty, encrypted, and nowhere else. It is used while you play and is not recorded by KytyLink.

- The list of the games on that machine with their pictures, and when each was last played.
- The picture and sound of the game.
- What you do on controllers, keyboard, mouse and touch screen, how a controller is turned, and which kinds of controllers they are.
- In a headset: where your head and hands are, what its lenses show, how far your eyes are apart and the width and depth of the play area that you have set up. Where you look, if the headset has eye tracking; Settings, **Eye tracking** switches that off.
- The microphone of a DualSense on a cable, only while a game listens to it.
- What your screen and your loudspeakers can show and play.
- The name of your device, so that Kyty can show who is connected. On a PC that is the computer's name, in a Quest the headset's model.

What is not encrypted: a machine with Kyty tells everybody in the same network who asks its name and that it is there, so that the app can find it. While you pair a device, its name and that of the machine can be read in the network too.
Others in the network can also see that the two talk, and how much. [Who can connect, and what others can see](docs/SECURITY.md)

## What is kept on your device

- Your settings.
- This device's own key, and the machines that you have paired: their names, their addresses in your network, the keys that belong to them, when you paired them and the day on which you were last connected.
- Pictures of the games on those machines, 256 MB at most. Unpairing a machine deletes them.
- `report.txt`, which helps to find out why something does not work, and `report-before.txt`, the one of an earlier start that did not end well. It says which device, system, graphics card, screen, headset and kinds of controllers you have, and how the
  connection was. With a headset it also has the size of the area that you have set up, and where your head was in it when the view was recentred. It is made so that no names of people or machines, addresses or titles of games are in it. Nobody gets it unless you
  send it.
- When the last update check was, and which version it found.
- Which way of unpacking pictures works on your graphics card.
- `grips-on`, an empty mark that is there while the vibration in a Steam Controller's grips is in use. On a Steam Frame also `install.txt`, which says how the last install went, and two entries in the desktop's menu.

The machine with Kyty keeps the names and keys of the devices that you have paired with it, and when each was paired and last there. Its log has the name of a device that starts or closes a game, and which one.

Unpairing in the app deletes the machine from this list, and tells it to take your device off its own. If it is off or does not answer, your device stays on its list until you remove it there, in Kyty's **Linked devices**.

To remove all that it has kept:

| | Delete |
|---|---|
| Windows | the folder of KytyLink, and `%APPDATA%\kytylink` |
| Linux | the AppImage or the folder, and `~/.local/share/kytylink` |
| Steam Frame | in the menu of the desktop: **Remove KytyLink**, and say there that pairing and settings go too |
| Meta Quest | uninstalling the app deletes all of it |

If you have added KytyLink to Steam, its entry and the pictures for it stay there, until you remove the entry in Steam.

## When you write to us

Issues on GitHub are public. Look through a report before you attach it.

## Changes

This page belongs to the version of KytyLink that it comes with. Its older versions are in the history of the repository.
