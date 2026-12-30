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

stop() { # a word or two, and one line for what to do
	say last "$1.
$2"
	exit 1
}

leave() {
	enough
	[ -z "$down" ] || rm -rf "$down"
}

fetch() { # into the file $1, and the server's answer into $code, with an x if not all of it came; "nobody" if none of those that the system trusts vouches for the server. No other place than the one that is written above: we do not go where an answer sends us
	if command -v curl > /dev/null; then
		code=$(curl -q -sS --proto '=https' --connect-timeout 20 --speed-limit 1000 --speed-time 30 --max-filesize "$BYTES" -o "$1" -w '%{http_code}' "$ADDRESS/$PACKAGE") || case $? in 51 | 60) code=nobody ;; *) code=${code:-0}x ;; esac
	elif command -v wget > /dev/null; then # (it has no limit for the size)
		{ wget -q --server-response --https-only --max-redirect=0 --timeout=30 --tries=1 -O - "$ADDRESS/$PACKAGE" 2> "$1.answer" || echo "wget: $?" >> "$1.answer"; } | head -c $((BYTES + 1)) > "$1"
		cat "$1.answer" >&2
		code=$(awk '$1 ~ /^HTTP\// {code = $2} /^wget: 5$/ {code = "nobody"} END {print code}' "$1.answer")
		rm -f "$1.answer"
		[ "$(stat -c %s "$1")" -ge "$BYTES" ] || code=${code:-0}x
	else
		stop "Not installed" "This system has neither curl nor wget."
	fi
	[ "$code" = 200 ]
}

main() {
	terminal=
	[ ! -t 1 ] || terminal=yes
	again="then open the file again."
	[ -z "$terminal" ] || again="then do it again."
	[ "$(uname -s) $(uname -m)" = "Linux aarch64" ] || stop "Not installed" "This file is only for a Steam Frame."
	[ "$(id -u)" != 0 ] || stop "Not installed" "Do it without sudo."
	own=${XDG_DATA_HOME:-$HOME/.local/share}/kytylink
	{ mkdir -p "$own" && chmod 700 "$own" && : >> "$own/install.txt"; } 2> /dev/null || stop "Not installed" "Nothing can be written to your home folder. Is it full?"
	locked=
	if command -v flock > /dev/null; then
		exec 9> "$own/install.lock"
		flock -n 9 || stop "Still installing" "Look for its window."
		locked=yes
	fi
	: > "$own/install.txt"
	exec 2>> "$own/install.txt" # what the programs say, for whoever has to help
	trap leave EXIT
	trap 'exit 1' HUP INT TERM
	for old in "$own"/down.*; do # of those that were stopped. Its name has the number of the process that made it
		pid=${old#"$own"/down.}
		pid=${pid%%.*}
		case $pid in
			'' | *[!0-9]*) ;; # (what the first version left. A shell may say yes to "kill" with what is no number)
			*) [ -n "$locked" ] || ! kill -0 "$pid" 2> /dev/null || continue ;;
		esac
		rm -rf "$old"
	done
	free=$(df -Pk "$own" | awk 'NR == 2 {print $4}')
	[ "${free:-$KBYTES_NEEDED}" -ge "$KBYTES_NEEDED" ] || stop "No room" "Free $((KBYTES_NEEDED / 1024)) MB, $again"
	down=$(mktemp -d "$own/down.$$.XXXXXX") || stop "No room" "Free $((KBYTES_NEEDED / 1024)) MB, $again"

	say now "Downloading @VERSION@"
	fetch "$down/$PACKAGE" || {
		echo "the server's answer: $code" >&2
		case $code in
			nobody*) stop "Not downloaded" "The server's certificate is not good. Look at the headset's date, and whether your Wi-Fi wants a login first." ;;
			3??*) stop "Not downloaded" "The page of releases has moved it. Get a new install file there." ;;
			*) stop "Not downloaded" "Look at the headset's internet and at its free room, $again" ;;
		esac
	}
	[ "$(sha256sum < "$down/$PACKAGE")" = "$SHA256  -" ] || stop "Wrong file" "It was thrown away. Get a new install file from the page of releases."
	tar -C "$down" -xzf "$down/$PACKAGE" || stop "Not unpacked" "Make some room, $again"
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
		*) stop "Does not start" "Please send $own/install.txt with a report." ;;
	esac
	[ $code = 0 ] || [ $code = 3 ]
}

main
