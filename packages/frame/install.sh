#!/bin/sh
# Installs KytyLink @VERSION@ on a Steam Frame, or brings an older one up to it, for this user alone and without a password. It fetches one package from the page of releases, by HTTPS and from
# nowhere else, starts what is in it only if it is the one that this file was made for, and leaves the rest to that: "kytylink --install" (app/system/install.h).
# Until the new version is whole and in its place, the one before stays as it is.
#
# packages/frame/installer.sh puts the values in, and makes two files of this one: a .desktop to be opened, and this script for a terminal.

ADDRESS='@ADDRESS@'
PACKAGE='@PACKAGE@'
FOLDER='@FOLDER@'
SHA256='@SHA256@'
BYTES='@BYTES@'
KBYTES_NEEDED='@KBYTES_NEEDED@'

window=
down=

# A window with a few words: "now" goes by itself (enough), "last" waits for the player. In a terminal they are written there. kdialog is KDE's; what is there of the others, does.
say() {
	printf '%s\n' "$2"
	[ -z "$terminal" ] || return 0
	enough
	if [ "$1" = now ]; then
		if command -v kdialog > /dev/null; then kdialog --title KytyLink --msgbox "$2" > /dev/null 2>&1 9>&- &
		elif command -v zenity > /dev/null; then zenity --info --title=KytyLink --text="$2" > /dev/null 2>&1 9>&- &
		else return 0; fi
		window=$!
		return 0
	fi
	# (1 is a window that was closed in another way; more is one that did not come)
	if command -v kdialog > /dev/null; then kdialog --title KytyLink --msgbox "$2" > /dev/null 2>&1; [ $? -gt 2 ] || return 0; fi
	if command -v zenity > /dev/null; then zenity --info --title=KytyLink --text="$2" > /dev/null 2>&1; [ $? -gt 2 ] || return 0; fi
	for with in konsole xterm; do
		if command -v $with > /dev/null; then $with -e sh -c 'printf "%s\n\nPress Enter.\n" "$1"; read -r _' sh "$2" > /dev/null 2>&1 && return 0; fi
	done
	command -v notify-send > /dev/null && notify-send KytyLink "$2"
	return 0
}

enough() {
	[ -z "$window" ] || kill "$window" 2> /dev/null
	window=
}

stop() {
	say last "$1"
	exit 1
}

leave() {
	enough
	[ -z "$down" ] || rm -rf "$down"
}

fetch() { # into the file $1. No other place than the one that is written above: an answer that sends us elsewhere is none
	if command -v curl > /dev/null; then
		code=$(curl -q -sS --proto '=https' --connect-timeout 20 --speed-limit 1000 --speed-time 30 --max-filesize "$BYTES" -o "$1" -w '%{http_code}' "$ADDRESS/$PACKAGE")
	elif command -v wget > /dev/null; then
		wget -q --https-only --max-redirect=0 --timeout=30 --tries=1 -O "$1" "$ADDRESS/$PACKAGE" && code=200
	else
		stop "KytyLink was not installed: this system has neither curl nor wget."
	fi || code=${code:-0}x
	[ "$code" = 200 ]
}

main() {
	terminal=
	[ ! -t 1 ] || terminal=yes
	again="Then open the install file again."
	[ -z "$terminal" ] || again="Then do this again."
	[ "$(uname -s) $(uname -m)" = "Linux aarch64" ] || stop "This KytyLink is for a Steam Frame. The page of releases has the ones for other devices."
	[ "$(id -u)" != 0 ] || stop "Please install KytyLink as yourself, without sudo."
	own=${XDG_DATA_HOME:-$HOME/.local/share}/kytylink
	{ mkdir -p "$own" && chmod 700 "$own" && : > "$own/install.txt"; } 2> /dev/null || stop "KytyLink was not installed: there is no room, or $own cannot be written to."
	[ -n "$terminal" ] || exec 2>> "$own/install.txt" # what the programs say, for whoever has to help
	if command -v flock > /dev/null; then
		exec 9> "$own/install.lock"
		flock -n 9 || stop "KytyLink is being installed already. Look for its window."
	fi
	trap leave EXIT
	trap 'exit 1' HUP INT TERM
	rm -rf "$own"/down.* # of one that was stopped
	free=$(df -Pk "$own" | awk 'NR == 2 {print $4}')
	[ "${free:-$KBYTES_NEEDED}" -ge "$KBYTES_NEEDED" ] || stop "Not enough room: KytyLink needs $((KBYTES_NEEDED / 1024)) MB. Make some. $again"
	down=$(mktemp -d "$own/down.XXXXXX") || stop "Not enough room for KytyLink. Make some. $again"

	say now "Downloading KytyLink @VERSION@"
	fetch "$down/$PACKAGE" || {
		echo "the server's answer: $code" >&2
		stop "KytyLink was not downloaded. Is the headset on the internet, and is there room? $again"
	}
	[ "$(sha256sum < "$down/$PACKAGE")" = "$SHA256  -" ] || stop "What came is not KytyLink @VERSION@, so it was thrown away. Nothing was changed. Take a new install file from the page of releases."
	tar -C "$down" -xzf "$down/$PACKAGE" || stop "KytyLink was not unpacked. Is there room? Nothing was changed. $again"
	rm -f "$down/$PACKAGE"
	enough

	new=$(stat -c %i "$down/$FOLDER")
	"$down/$FOLDER/bin/kytylink" --install < /dev/null > "$down/said" 9>&-
	code=$?
	if [ $code -gt 4 ]; then # it did not get to its end, perhaps for its window: once more without one
		echo "it ended with $code" >&2
		program=$own/app/bin/kytylink # (it is in its place already, and the one before may lie where it was)
		[ "$(stat -c %i "$down/$FOLDER" 2> /dev/null)" != "$new" ] || program=$down/$FOLDER/bin/kytylink
		"$program" --install --hidden < /dev/null > "$down/said" 9>&-
		code=$?
	fi
	case $code in
		0 | 1) [ -z "$terminal" ] || cat "$down/said" ;; # the player has seen it
		3 | 4) say last "$(cat "$down/said")" ;;
		*) stop "KytyLink @VERSION@ does not start on this headset. Please send the file $own/install.txt with a report." ;;
	esac
	[ $code = 0 ] || [ $code = 3 ]
}

main
