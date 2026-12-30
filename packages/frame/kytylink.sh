#!/bin/sh
# Starts KytyLink from the folder that this file lies in, wherever that is: as a window over all of the screen that the headset gives it, and in VR while a VR game is played. "--headset" has all of it in VR.
here=$(dirname "$(readlink -f "$0")")
[ -n "$DISPLAY$WAYLAND_DISPLAY" ] || export DISPLAY=:0 # over SSH nobody says which screen; this one is the headset's
# In the headset's desktop gamescope's layer for Vulkan finds that the window is none of its own, and asks about it in a box, whose Cancel ends the app. What Steam starts is not in that desktop, and keeps the layer.
[ "${KDE_FULL_SESSION:-}" != true ] || export DISABLE_GAMESCOPE_WSI=1
# Fullscreen is said here and not left to the settings: else the window has 1280x720 pixels, whatever the headset gives it, and a settings file of an earlier KytyLink has it off though nobody chose that.
exec "$here/bin/kytylink" --fullscreen "$@"
