#!/bin/sh
# Installs KytyLink @VERSION@ on a Steam Frame, or brings an older one up to it, for this user alone and without a password. It fetches one package from the page of releases, by HTTPS, starts
# what is in it only if it is the one that this file was made for (its checksum is below), and leaves the rest to that: "kytylink --install" (app/system/install.h).
# Until the new version is whole and in its place, the one before stays as it is.
#
# It asks before it fetches or writes anything: in a window, or in a terminal there. --yes: it does not ask, for where nobody can be asked (over SSH: "sh frame.sh --yes", "... | sh -s -- --yes").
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
fetching=
fresh=

# A window with a few words, and the player closes it. In a terminal they are written there. kdialog is KDE's; what is there of the others, does.
# Of all windows here: 1 and 2 are a "no", or one that was closed in another way; more is one that did not come.
say() {
	printf '%s\n' "$1"
	[ -z "$terminal" ] || return 0
	enough
	if command -v kdialog > /dev/null; then kdialog --title KytyLink --msgbox "$1" > /dev/null 2>&1; [ $? -gt 2 ] || return 0; fi
	if command -v zenity > /dev/null; then zenity --info --title=KytyLink --text="$1" > /dev/null 2>&1; [ $? -gt 2 ] || return 0; fi
	for with in konsole xterm; do
		if command -v $with > /dev/null; then $with -e sh -c 'printf "%s\n\nPress Enter.\n" "$1"; read -r _' sh "$1" > /dev/null 2>&1 && return 0; fi
	done
	command -v notify-send > /dev/null && notify-send KytyLink "$1"
	return 0
}

# The window beside the download. Its one button stops that (fetched).
say_downloading() {
	printf '%s\n' "Downloading @VERSION@"
	[ -z "$terminal" ] || return 0
	if command -v kdialog > /dev/null && kdialog --help 2> /dev/null | grep -q -e --ok-label; then kdialog --title KytyLink --msgbox "Downloading @VERSION@" --ok-label Cancel > /dev/null 2>&1 9>&- &
	elif command -v zenity > /dev/null; then zenity --info --title=KytyLink --text="Downloading @VERSION@" --ok-label=Cancel > /dev/null 2>&1 9>&- &
	else # (an older kdialog: words without a button, and they go by themselves)
		if command -v kdialog > /dev/null; then kdialog --title KytyLink --passivepopup "Downloading @VERSION@" 6 > /dev/null 2>&1 9>&- & fi
		return 0
	fi
	window=$!
}

enough() {
	[ -z "$window" ] || kill "$window" 2> /dev/null
	window=
}

stop() { # a word or two, and one line for what to do
	say "$1.
$2"
	exit 1
}

leave() {
	enough
	[ -z "$fetching" ] || kill "$fetching" 2> /dev/null
	[ -z "$down" ] || rm -rf "$down"
	[ -z "$fresh" ] || { rm -f "$own/install.txt" "$own/install.lock" && rmdir "$own"; } 2> /dev/null
}

cancelled() { # nothing is left of it, and nothing more is said
	fresh=$made
	exit 0
}

is_older() { # $1 than $2: numbers with points between them, as CompareVersions in app/system/install.cpp
	awk -v a="$1" -v b="$2" 'BEGIN {
		n = split(a, x, "."); m = split(b, y, ".")
		for (i = 1; i <= n || i <= m; i++) if (x[i] + 0 != y[i] + 0) exit !(x[i] + 0 < y[i] + 0)
		exit 1
	}'
}

# Into $may what "kytylink --install" is told of the answer: with nothing it asks itself, in its own window. Its questions (app/system/install.cpp) are these.
ask() {
	head="Install KytyLink @VERSION@?"
	yes=Install
	may=--yes
	what="It goes into your home folder and into Steam."
	if [ -z "$there" ]; then
		[ ! -e "$own/app" ] || { head="Update KytyLink?
An older one is installed, this is @VERSION@."; yes=Update; } # (the first ones did not write down which they are)
	elif is_older "$there" @VERSION@; then
		head="Update KytyLink?
$there is installed, this is @VERSION@."
		yes=Update
	elif is_older @VERSION@ "$there"; then
		head="$there is installed.
This file has the older @VERSION@."
		yes="Install older"
		may="--yes --older"
	else
		head="Install again?
KytyLink $there is installed."
	fi
	if [ -n "$terminal" ] && (: < /dev/tty) 2> /dev/null; then
		printf '%s\n%s\n%s? [y/N] ' "$head" "$what" "$yes" > /dev/tty
		read -r answer < /dev/tty || answer=
		case $answer in y | Y | yes | Yes | YES) return 0 ;; esac
		exit 0
	fi
	[ -n "$DISPLAY$WAYLAND_DISPLAY" ] || stop "Not installed" "Nobody can be asked here. With --yes it installs without asking."
	if command -v kdialog > /dev/null; then
		kdialog --title KytyLink --yesno "$head
$what" --yes-label "$yes" --no-label Cancel > /dev/null 2>&1
		case $? in 0) return 0 ;; 1 | 2) exit 0 ;; esac
	fi
	if command -v zenity > /dev/null; then
		zenity --question --title=KytyLink --text="$head
$what" --ok-label="$yes" --cancel-label=Cancel > /dev/null 2>&1
		case $? in 0) return 0 ;; 1 | 2) exit 0 ;; esac
	fi
	may=
}

still_wanted() { # when the window beside the download was closed, it is not
	[ -n "$window" ] || return 0
	! kill -0 "$window" 2> /dev/null || return 0
	wait "$window"
	[ $? -gt 2 ] || cancelled
	window=
}

fetched() { # waits for $fetching, which writes into the file $1; its result
	while kill -0 "$fetching" 2> /dev/null; do
		still_wanted
		[ ! -f "$1" ] || [ "$(stat -c %s "$1")" -le "$BYTES" ] || kill "$fetching" 2> /dev/null # (wget has no limit for the size)
		sleep 0.2
	done
	wait "$fetching"
	result=$?
	fetching=
	return $result
}

fetch() { # into the file $1, and the server's answer into $code, with an x if not all of it came; "nobody" if none of those that the system trusts vouches for the server. The page of releases may send us on to where it keeps its files, as GitHub does: three times at most. Whatever comes from there has to have the checksum above
	if command -v curl > /dev/null; then
		curl -q -sS --proto '=https' --location --proto-redir '=https' --max-redirs 3 --connect-timeout 20 --speed-limit 1000 --speed-time 30 --max-filesize "$BYTES" -o "$1" -w '%{http_code}' "$ADDRESS/$PACKAGE" > "$1.answer" &
		fetching=$!
		fetched "$1"
		result=$?
		code=$(cat "$1.answer")
		case $result in 0) ;; 51 | 60) code=nobody ;; *) code=${code:-0}x ;; esac
		rm -f "$1.answer"
	elif command -v wget > /dev/null; then
		wget -q --server-response --https-only --max-redirect=3 --timeout=30 --tries=1 -O "$1" "$ADDRESS/$PACKAGE" 2> "$1.answer" &
		fetching=$!
		fetched "$1"
		result=$?
		cat "$1.answer" >&2
		code=$(awk '$1 ~ /^HTTP\// {code = $2} END {print code}' "$1.answer")
		[ $result != 5 ] || code=nobody
		rm -f "$1.answer"
		[ "$(stat -c %s "$1" 2> /dev/null || echo 0)" -ge "$BYTES" ] || code=${code:-0}x
	else
		stop "Not installed" "This system has neither curl nor wget."
	fi
	[ "$code" = 200 ]
}

main() {
	may=
	for word in "$@"; do
		[ "$word" = --yes ] || { printf 'Only --yes: it installs without asking.\n' >&2; exit 2; }
		may=--yes
	done
	terminal=
	[ ! -t 1 ] && [ -n "$DISPLAY$WAYLAND_DISPLAY" ] || terminal=yes # (without a screen no window can come, and a program for them that ends at once says "no": what there is to say is written there too)
	again="then open the file again."
	[ -z "$terminal" ] || again="then do it again."
	[ "$(uname -s) $(uname -m)" = "Linux aarch64" ] || stop "Not installed" "This file is only for a Steam Frame."
	[ "$(id -u)" != 0 ] || stop "Not installed" "Do it without sudo."
	own=${XDG_DATA_HOME:-$HOME/.local/share}/kytylink
	if [ -f "$own/install.lock" ] && command -v flock > /dev/null; then
		flock -n "$own/install.lock" sh -c : || stop "Still installing" "Look for its window."
	fi
	there=$(sed -n '1s/^\([0-9][0-9.]*\)$/\1/p' "$own/app/version" 2> /dev/null)
	[ -n "$may" ] || ask
	made=
	[ -e "$own" ] || made=yes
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

	say_downloading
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
	still_wanted
	enough

	new=$(stat -c %i "$down/$FOLDER")
	# shellcheck disable=SC2086
	"$down/$FOLDER/bin/kytylink" --install $may < /dev/null > "$down/said" 9>&-
	code=$?
	if [ $code -gt 5 ]; then # it did not get to its end, perhaps for its window: once more without one
		echo "it ended with $code" >&2
		program=$own/app/bin/kytylink # (it is in its place already, and the one before may lie where it was)
		[ "$(stat -c %i "$down/$FOLDER" 2> /dev/null)" != "$new" ] || program=$down/$FOLDER/bin/kytylink
		# shellcheck disable=SC2086
		"$program" --install --hidden $may < /dev/null > "$down/said" 9>&-
		code=$?
	fi
	case $code in
		0 | 1) [ -z "$terminal" ] || cat "$down/said" ;; # the player has seen it
		3 | 4) say "$(cat "$down/said")" ;;
		5) cancelled ;; # it has asked
		*) stop "Does not start" "Please send $own/install.txt with a report." ;;
	esac
	[ $code = 0 ] || [ $code = 3 ]
}

main "$@"
