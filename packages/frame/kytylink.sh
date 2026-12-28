#!/bin/sh
# Starts KytyLink from the folder that this file lies in, wherever that is. In the headset, if nothing else is said; "./kytylink.sh --window" is a window.
here=$(dirname "$(readlink -f "$0")")
if [ $# -eq 0 ]; then
	set -- --headset
fi
exec "$here/bin/kytylink" "$@"
