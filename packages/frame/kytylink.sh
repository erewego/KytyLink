#!/bin/sh
# Starts KytyLink from the folder that this file lies in, wherever that is. In the headset, if "--window" is not said.
here=$(dirname "$(readlink -f "$0")")
exec "$here/bin/kytylink" --headset "$@"
