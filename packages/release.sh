#!/bin/bash
# What is published of a version, from a checkout in which nothing was changed: release.sh [--trial] FOLDER PART...
#
#   windows   kytylink-V-windows.zip              on Windows, in the shell that comes with git
#   quest     kytylink-V-quest.apk                on Windows or Linux
#   linux     kytylink-V-linux-x86_64.AppImage    on Linux
#   frame     kytylink-V-frame.tar.gz             on Linux; with install-kytylink-frame.desktop and frame.sh, which fetch it from RELEASE_AT and know its checksum
#   sums      SHA256SUMS, when all of these are in FOLDER (what was made elsewhere is copied there first, with FOLDER/commits), and the install files are for the package beside them
#             Also kytylink-release.txt, by which the app finds a newer version and its package, and with KYTYLINK_RELEASE_KEY its signature, kytylink-release.sig
#   published   after the upload: fetches all of it once from where the install files look, and compares
#
# What each part needs its own build.sh says (packages/PART/build.sh). CMAKE_WORDS: more words for cmake, for all parts.
# RELEASE_AT: https://.../vV, the folder in which the files of this version will lie, without the last slash; for "frame". The version's tag is "v" and the version, and nothing else is taken.
# KYTYLINK_RELEASE_KEY: for "sums", the file with the secret key of the releases (tools/release-key.cpp; docs/SECURITY.md says how it is made and kept). It may lie neither in the checkout nor in FOLDER.
#                       Not said: the release is not signed, and no app offers it. That is refused as soon as the apps know a key (app/update/releaseKeys.h)
# It refuses a checkout with changes, a library from a folder that is missing or not the one that cmake/ names (packages/sources.sh), a notice that is missing, a text in which something is still open (@OPEN...@), a package with a path of this machine in it, and
# packages that are not from the same commit, or are not as they were when they were made. --trial lets the open texts, a missing AppImage, a missing RELEASE_AT and a missing key pass; "sums" without it then refuses those packages.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$here/.." && pwd)
fail() { echo "release.sh: $*" >&2; exit 1; }
trial=; [ "${1:-}" != --trial ] || { trial=trial; shift; }
[ $# -ge 2 ] || { sed -n '2,10p' "$0"; exit 2; }
mkdir -p "$1/commits"; folder=$(cd "$1" && pwd); shift
cd "$repo"
VERSION=$(sed -n 's/^project(KytyLink VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
HAS_KEY=$(grep -cE '"[0-9a-f]{64}"' app/update/releaseKeys.h || true)
NOTICES=(LICENSE THIRD-PARTY.md app/ui/Roboto-LICENSE.txt)

sha256() { sha256sum < "$1" | cut -c 1-64; } # (the sum alone: Git for Windows writes another mark behind it)

# Nobody uploads or commits the secret key by mistake. By the folders themselves, whatever their names lead through.
if [ -n "${KYTYLINK_RELEASE_KEY:-}" ]; then
	[ -f "$KYTYLINK_RELEASE_KEY" ] || fail "there is no key file $KYTYLINK_RELEASE_KEY"
	for at in "$KYTYLINK_RELEASE_KEY" "$(realpath "$KYTYLINK_RELEASE_KEY")"; do
		at=$(cd "$(dirname "$at")" && pwd -P)
		while :; do
			[ ! "$at" -ef "$repo" ] || fail "the key is in the checkout: keep it somewhere else"
			[ ! "$at" -ef "$folder" ] || fail "the key is in the folder of what is published: keep it somewhere else"
			[ "$at" != "$(dirname "$at")" ] || break
			at=$(dirname "$at")
		done
	done
fi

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

note() { echo "$commit $(sha256 "$folder/$1") $trial" > "$folder/commits/$1"; } # FILE, which is made and in the folder: of which commit it is, and that it is this one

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
	note "$(basename "$2")"
	echo "$1: $(basename "$2")"
}

at_its_tag() { [[ $1 == https://?*/v$VERSION ]] || fail "this is not https://.../v$VERSION: $1"; }
value() { sed -n "s/^$1='\(.*\)'\$/\1/p" "$folder/frame.sh"; }

make() { # PART: from the beginning
	rm -rf "$folder/build/$1"; mkdir -p "$folder/build"
	# shellcheck disable=SC2086
	OUT=$folder/build/$1 bash "packages/$1/build.sh" ${CMAKE_WORDS:-} > "$folder/build/$1.log" 2>&1 || { tail -30 "$folder/build/$1.log"; fail "$1 failed: $folder/build/$1.log"; }
}

# What the app is told of this version (app/update/release.h), and signed, if the key is here: by a program of this checkout, which says also whether the apps of this checkout take it.
signed_text() {
	local text=$folder/kytylink-release.txt signature=$folder/kytylink-release.sig names=(windows linux frame quest) i file tool
	rm -f "$text" "$signature"
	{
		echo "kytylink-release 1"; echo "version $VERSION"
		for i in "${!names[@]}"; do file=$folder/${wanted[i]}; echo "package ${names[i]} ${wanted[i]} $(stat -c %s "$file") $(sha256 "$file")"; done
	} > "$text"
	if [ -z "${KYTYLINK_RELEASE_KEY:-}" ] || [ -n "$trial" ]; then
		[ -n "$trial" ] || [ "$HAS_KEY" = 0 ] || fail "KYTYLINK_RELEASE_KEY is not said, and the apps wait for a release that is signed"
		echo "NOT SIGNED: $([ -z "$trial" ] && echo "KYTYLINK_RELEASE_KEY is not said" || echo "a trial never is"). Apps that are there will not offer this release as an update."
		return
	fi
	# shellcheck disable=SC2086
	{ cmake -S . -B "$folder/build/sums" -DKYTYLINK_APP=OFF -DCMAKE_BUILD_TYPE=Release ${CMAKE_WORDS:-} && cmake --build "$folder/build/sums" --config Release --target release_key; } > "$folder/build/sums.log" 2>&1 ||
		{ tail -30 "$folder/build/sums.log"; fail "release_key could not be built: $folder/build/sums.log"; }
	tool=$(find "$folder/build/sums" -type f \( -name release_key -o -name release_key.exe \) | head -1)
	"$tool" sign "$KYTYLINK_RELEASE_KEY" "$text" "$signature" || fail "it could not be signed"
	"$tool" check "$text" "$signature" || { rm -f "$signature"; fail "the apps would not take it: is this the key whose other half is in app/update/releaseKeys.h?"; }
}

wanted=("kytylink-$VERSION-windows.zip" "kytylink-$VERSION-linux-x86_64.AppImage" "kytylink-$VERSION-frame.tar.gz" "kytylink-$VERSION-quest.apk" install-kytylink-frame.desktop frame.sh)
for part in "$@"; do
	case $part in
		windows) make windows; take windows "$folder/build/windows/${wanted[0]}" ;;
		linux)
			[ -n "${APPIMAGE_RUNTIME:-}" ] || [ -n "$trial" ] || fail "APPIMAGE_RUNTIME is not said (packages/linux/build.sh)"
			make linux; take linux "$folder/build/linux/kytylink-$VERSION-linux-x86_64.tar.gz"
			if [ -n "${APPIMAGE_RUNTIME:-}" ]; then # the same folder, looked at above
				cp "$folder/build/linux/${wanted[1]}" "$folder/"; note "${wanted[1]}"
				rm "$folder/commits/kytylink-$VERSION-linux-x86_64.tar.gz" "$folder/kytylink-$VERSION-linux-x86_64.tar.gz"; echo "linux: ${wanted[1]}"
			fi ;;
		frame)
			[ -n "${RELEASE_AT:-}" ] || [ -n "$trial" ] || fail "RELEASE_AT is not said: where the files of this version will lie"
			at=${RELEASE_AT:-https://not-published.invalid/v$VERSION}
			at_its_tag "$at"
			RELEASE_AT='' make frame; take frame "$folder/build/frame/${wanted[2]}"
			bash packages/frame/installer.sh "$folder/${wanted[2]}" "$at" "$folder"
			for file in "${wanted[@]:4}"; do note "$file"; done ;;
		quest) make quest; take quest "$folder/build/quest/${wanted[3]}" ;;
		sums)
			[ -z "$trial" ] || [ -f "$folder/${wanted[1]}" ] || wanted[1]=kytylink-$VERSION-linux-x86_64.tar.gz
			for file in "${wanted[@]}"; do
				[ -f "$folder/$file" ] && [ -f "$folder/commits/$file" ] || fail "$file is missing"
				read -r from sum how < "$folder/commits/$file" || true
				[ "$from" = "$commit" ] || fail "$file is from ${from:0:12} and not from ${commit:0:12}"
				[ "$sum" = "$(sha256 "$folder/$file")" ] || fail "$file is not the one that was made: it has changed since, or on its way here"
				[ -z "$how" ] || [ -n "$trial" ] || fail "$file was made with --trial"
			done
			sed -n 's/^#://p' "$folder/${wanted[4]}" | cmp -s - "$folder/frame.sh" || fail "${wanted[4]} and frame.sh do not do the same"
			[ "$(value PACKAGE) $(value SHA256)" = "${wanted[2]} $(sha256 "$folder/${wanted[2]}")" ] || fail "the install files are for another ${wanted[2]} than the one here"
			at=$(value ADDRESS); at_its_tag "$at"
			if [ -z "$trial" ]; then
				[[ $at != *.invalid/* ]] || fail "the install files look at $at"
				grep -qF "$at/frame.sh" packages/frame/HOWTO.md || fail "packages/frame/HOWTO.md does not name $at/frame.sh"
			fi
			mkdir -p "$folder/build"
			signed_text
			wanted+=(kytylink-release.txt); [ ! -f "$folder/kytylink-release.sig" ] || wanted+=(kytylink-release.sig)
			(cd "$folder" && sha256sum --text "${wanted[@]}" | tee SHA256SUMS) ;;
		published)
			[ -n "$trial" ] || [ "$HAS_KEY" = 0 ] || [ -f "$folder/kytylink-release.sig" ] || fail "it is not signed, and the apps wait for a release that is"
			at=$(value ADDRESS); there=$(mktemp -d); trap 'rm -rf "$there"' EXIT
			for file in SHA256SUMS $(awk '{print $2}' "$folder/SHA256SUMS"); do # (as the install file does it)
				code=$(curl -q -sS --proto '=https' --location --proto-redir '=https' --max-redirs 3 -o "$there/$file" -w '%{http_code}' "$at/$file") || true
				[ "$code" = 200 ] || fail "$at/$file: the server's answer is $code"
				cmp -s "$there/$file" "$folder/$file" || fail "$at/$file is not the $file that is here"
				echo "as here: $at/$file"
			done
			[ -f "$folder/kytylink-release.sig" ] || { echo "not signed: no app offers it"; continue; }
			newest=${at%/download/v*}/latest/download # (where the apps look)
			for file in kytylink-release.txt kytylink-release.sig; do
				code=$(curl -q -sS --proto '=https' --location --proto-redir '=https' --max-redirs 3 -o "$there/$file" -w '%{http_code}' "$newest/$file") || true
				[ "$code" = 200 ] && cmp -s "$there/$file" "$folder/$file" || fail "$newest/$file is not this release's (the server's answer is $code): is it marked as the latest one?"
			done
			echo "the apps will find it: $newest" ;;
		*) fail "there is no part $part" ;;
	esac
	rm -rf "$folder/build/$part" # (the log stays)
done
