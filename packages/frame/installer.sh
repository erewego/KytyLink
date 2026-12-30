#!/bin/bash
# What a Steam Frame is given to install a package: installer.sh PACKAGE.tar.gz ADDRESS FOLDER
#
#   ADDRESS   https://... of the folder on the page of releases in which the package will lie
#   FOLDER    gets install-kytylink-frame.desktop, one file to be opened on the desktop, and frame.sh, the same for a terminal
#
# Both are for this package alone: its checksum is in them. The .desktop has the script in it, each line as a comment, because a desktop runs a .desktop when it is opened, but shows a script.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
[ $# = 3 ] || { sed -n '2,7p' "$0"; exit 2; }
package=$1; address=${2%/}; out=$3
[[ $address =~ ^https://[A-Za-z0-9._:/~-]+$ ]] || { echo "installer.sh: this is no address for it: $address" >&2; exit 1; }
name=$(basename "$package"); folder=$(tar -tzf "$package" | sed -n '1s,/.*,,p;1q' || true)
[[ $name =~ ^kytylink-([0-9.]+)-frame\.tar\.gz$ && $folder = "${name%.tar.gz}" ]] || { echo "installer.sh: this is no package for a Steam Frame: $name" >&2; exit 1; }
version=${BASH_REMATCH[1]}
unpacked=$(gzip -dc "$package" | wc -c); bytes=$(stat -c %s "$package")
sum=$(sha256sum < "$package"); sum=${sum%% *}
script=$out/frame.sh; entry=$out/install-kytylink-frame.desktop
# (Room for the packed one, the unpacked one, and as much again as a reserve.)
sed -e "s|@VERSION@|$version|g" -e "s|@ADDRESS@|$address|" -e "s|@PACKAGE@|$name|" -e "s|@FOLDER@|$folder|" -e "s|@SHA256@|$sum|" -e "s|@BYTES@|$bytes|" \
	-e "s|@KBYTES_NEEDED@|$(((2 * unpacked + bytes) / 1024 + 1024))|" "$here/install.sh" > "$script"
! grep -n '@[A-Z_0-9]*@' "$script" || { echo "installer.sh: a value is missing" >&2; exit 1; }
{
	# In "Exec" a backslash before a sign is written as two. %k is the path of this file. A desktop knows the file by the end of its name: under another one, as Firefox gives it (.desktop.download),
	# it is a text for "gio", whatever its first lines are; how KDE sees it nobody has tried yet.
	sed "s|@VERSION@|$version|" <<'X'
#!/usr/bin/env xdg-open
[Desktop Entry]
Type=Application
Name=Install KytyLink @VERSION@
Comment=Installs KytyLink for you, and adds it to Steam
Exec=sh -c "sed -n 's/^#://p' \\"\\$1\\" | sh" sh %k
Icon=folder-download
Terminal=false
Categories=Game;

X
	sed 's/^/#:/' "$script"
} > "$entry"
chmod 755 "$script" "$entry"
echo "for $address/$name: $(basename "$entry"), $(basename "$script")"
