#!/bin/bash
# What is published of a version, from a checkout in which nothing was changed: release.sh [--trial] FOLDER PART...
#
#   windows   kytylink-V-windows.zip              on Windows, in the shell that comes with git
#   quest     kytylink-V-quest.apk                on Windows or Linux
#   linux     kytylink-V-linux-x86_64.AppImage    on Linux
#   frame     kytylink-V-frame.tar.gz             on Linux; with install-kytylink-frame.desktop and frame.sh, which fetch it from RELEASE_AT and know its checksum
#   sums      SHA256SUMS, when all of these are in FOLDER (what was made elsewhere is copied there first, with FOLDER/commits), and the install files are for the package beside them
#   published   after the upload: fetches all of it once from where the install files look, and compares
#
# What each part needs its own build.sh says (packages/PART/build.sh). CMAKE_WORDS: more words for cmake, for all parts.
# RELEASE_AT: https://.../vV, the folder in which the files of this version will lie, without the last slash; for "frame". The version's tag is "v" and the version, and nothing else is taken.
# It refuses a checkout with changes, a library from a folder that is missing or not the one that cmake/ names (packages/sources.sh), a notice that is missing, a text in which something is still open (@OPEN...@), a package with a path of this machine in it, and
# packages that are not from the same commit. --trial lets the open texts, a missing AppImage and a missing RELEASE_AT pass; "sums" without it then refuses those packages.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$here/.." && pwd)
fail() { echo "release.sh: $*" >&2; exit 1; }
trial=; [ "${1:-}" != --trial ] || { trial=trial; shift; }
[ $# -ge 2 ] || { sed -n '2,9p' "$0"; exit 2; }
mkdir -p "$1/commits"; folder=$(cd "$1" && pwd); shift
cd "$repo"
VERSION=$(sed -n 's/^project(KytyLink VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
NOTICES=(LICENSE THIRD-PARTY.md app/ui/Roboto-LICENSE.txt)

changed=$(git status --porcelain) || fail "this is no checkout"
[ -z "$changed" ] || fail "the checkout has changes:"$'\n'"$changed"
commit=$(git rev-parse HEAD)
# shellcheck disable=SC2086
bash packages/sources.sh ${CMAKE_WORDS:-} || fail "nothing was built"
for notice in "${NOTICES[@]}"; do [ -s "$notice" ] || fail "$notice is missing"; done
if open=$(git grep -n '@OPEN[^@]*@' -- '*.md' '*.txt'); then
	[ -n "$trial" ] || fail "still open:"$'\n'"$open"
	echo "still open:"$'\n'"$open"
fi

take() { # PART FILE: into the folder, when nothing in it says where it was built and the notices are there
	local in=$folder/build/look file place notice where
	rm -rf "$in"; mkdir -p "$in"; (cd "$in" && cmake -E tar xf "$2")
	for notice in "${NOTICES[@]}"; do [ -n "$(find "$in" -name "$(basename "$notice")" -size +0 | head -1)" ] || fail "$(basename "$2") is without $(basename "$notice")"; done
	for place in "$repo" "$folder" "$HOME" ${CMAKE_WORDS:-}; do
		case $place in -DFETCHCONTENT_SOURCE_DIR_*=*) place=${place#*=} ;; -*) continue ;; esac
		[ ${#place} -gt 5 ] || continue # (a home that is / or /root says nothing)
		if command -v cygpath > /dev/null; then place=$(cygpath -m "$place"); place=${place#?:}; fi # (its letter may be small or large)
		for file in "$place" "${place//\//\\}"; do
			where=$(LC_ALL=C grep -ralF -- "$file" "$in") || [ $? = 1 ] || fail "grep did not work"
			[ -z "$where" ] || fail "$(basename "$2") has $file in it: $where"
		done
	done
	rm -rf "$in"; cp "$2" "$folder/"
	echo "$commit $trial" > "$folder/commits/$(basename "$2")"
	echo "$1: $(basename "$2")"
}

at_its_tag() { [[ $1 == https://?*/v$VERSION ]] || fail "this is not https://.../v$VERSION: $1"; }
value() { sed -n "s/^$1='\(.*\)'\$/\1/p" "$folder/frame.sh"; }

make() { # PART: from the beginning
	rm -rf "$folder/build/$1"; mkdir -p "$folder/build"
	# shellcheck disable=SC2086
	OUT=$folder/build/$1 bash "packages/$1/build.sh" ${CMAKE_WORDS:-} > "$folder/build/$1.log" 2>&1 || { tail -30 "$folder/build/$1.log"; fail "$1 failed: $folder/build/$1.log"; }
}

wanted=("kytylink-$VERSION-windows.zip" "kytylink-$VERSION-linux-x86_64.AppImage" "kytylink-$VERSION-frame.tar.gz" "kytylink-$VERSION-quest.apk" install-kytylink-frame.desktop frame.sh)
for part in "$@"; do
	case $part in
		windows) make windows; take windows "$folder/build/windows/${wanted[0]}" ;;
		linux)
			[ -n "${APPIMAGE_RUNTIME:-}" ] || [ -n "$trial" ] || fail "APPIMAGE_RUNTIME is not said (packages/linux/build.sh)"
			make linux; take linux "$folder/build/linux/kytylink-$VERSION-linux-x86_64.tar.gz"
			if [ -n "${APPIMAGE_RUNTIME:-}" ]; then # the same folder, looked at above
				cp "$folder/build/linux/${wanted[1]}" "$folder/"; mv "$folder/commits/kytylink-$VERSION-linux-x86_64.tar.gz" "$folder/commits/${wanted[1]}"
				rm "$folder/kytylink-$VERSION-linux-x86_64.tar.gz"; echo "linux: ${wanted[1]}"
			fi ;;
		frame)
			[ -n "${RELEASE_AT:-}" ] || [ -n "$trial" ] || fail "RELEASE_AT is not said: where the files of this version will lie"
			at=${RELEASE_AT:-https://not-published.invalid/v$VERSION}
			at_its_tag "$at"
			RELEASE_AT='' make frame; take frame "$folder/build/frame/${wanted[2]}"
			bash packages/frame/installer.sh "$folder/${wanted[2]}" "$at" "$folder"
			for file in "${wanted[@]:4}"; do echo "$commit $trial" > "$folder/commits/$file"; done ;;
		quest) make quest; take quest "$folder/build/quest/${wanted[3]}" ;;
		sums)
			[ -z "$trial" ] || [ -f "$folder/${wanted[1]}" ] || wanted[1]=kytylink-$VERSION-linux-x86_64.tar.gz
			for file in "${wanted[@]}"; do
				[ -f "$folder/$file" ] && [ -f "$folder/commits/$file" ] || fail "$file is missing"
				read -r from how < "$folder/commits/$file" || true
				[ "$from" = "$commit" ] || fail "$file is from ${from:0:12} and not from ${commit:0:12}"
				[ -z "$how" ] || [ -n "$trial" ] || fail "$file was made with --trial"
			done
			sed -n 's/^#://p' "$folder/${wanted[4]}" | cmp -s - "$folder/frame.sh" || fail "${wanted[4]} and frame.sh do not do the same"
			# (the sum alone: Git for Windows writes another mark behind it)
			[ "$(value PACKAGE) $(value SHA256)" = "${wanted[2]} $(sha256sum < "$folder/${wanted[2]}" | cut -c 1-64)" ] || fail "the install files are for another ${wanted[2]} than the one here"
			at=$(value ADDRESS); at_its_tag "$at"
			if [ -z "$trial" ]; then
				[[ $at != *.invalid/* ]] || fail "the install files look at $at"
				grep -qF "$at/frame.sh" packages/frame/HOWTO.md || fail "packages/frame/HOWTO.md does not name $at/frame.sh"
			fi
			(cd "$folder" && sha256sum --text "${wanted[@]}" | tee SHA256SUMS) ;;
		published)
			at=$(value ADDRESS); there=$(mktemp -d); trap 'rm -rf "$there"' EXIT
			for file in SHA256SUMS $(awk '{print $2}' "$folder/SHA256SUMS"); do # (as the install file does it)
				code=$(curl -q -sS --proto '=https' --location --proto-redir '=https' --max-redirs 3 -o "$there/$file" -w '%{http_code}' "$at/$file") || true
				[ "$code" = 200 ] || fail "$at/$file: the server's answer is $code"
				cmp -s "$there/$file" "$folder/$file" || fail "$at/$file is not the $file that is here"
				echo "as here: $at/$file"
			done ;;
		*) fail "there is no part $part" ;;
	esac
	rm -rf "$folder/build/$part" # (the log stays)
done
