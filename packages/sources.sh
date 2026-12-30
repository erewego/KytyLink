#!/bin/bash
# Are the libraries that are given from folders the ones that cmake/ names? sources.sh [words for cmake]; of the words it looks at -DFETCHCONTENT_SOURCE_DIR_NAME=FOLDER
#
# CMake takes such a folder as it is: an old one is built in without a word, and stands under the wrong version in THIRD-PARTY.md. So this ends with an error when one is missing,
# is not the version that cmake/NAME.cmake downloads, or was changed. A checkout has to be at that very commit. Without one the version in the library's own files has to be right;
# PyroWave says none there, so it has to be a checkout, and so do Granite in it and the two that Granite brings.
set -euo pipefail
cd "$(dirname "$0")/.."
fail() { echo "sources.sh: $*" >&2; exit 1; }
pin() { sed -n 's/^[[:space:]]*GIT_TAG \([0-9a-f]\{40\}\).*/\1/p' "cmake/$1.cmake" | sed -n "${2:-1}p"; }
checkout() { # NAME FOLDER COMMIT
	local at
	[ -e "$2/.git" ] || fail "$1 in $2 is no checkout, and nothing in it says which one it is"
	at=$(git -C "$2" rev-parse HEAD) || fail "$1 in $2: git does not say which one it is"
	[ -n "$3" ] || fail "cmake/ does not say which $1 it wants"
	[ "$at" = "$3" ] || fail "$1 in $2 is another one: ${at:0:12} and not ${3:0:12}"
	[ -z "$(git -C "$2" status --porcelain --untracked-files=no --ignore-submodules=all)" ] || fail "$1 in $2 was changed"
	echo "$1: ${at:0:12}"
}
version() { # NAME FOLDER WANTED SAID
	[ -n "$3" ] || fail "cmake/ does not say which $1 it wants"
	[ "$4" = "$3" ] || fail "$1 in $2 is another one: ${4:-no version} and not $3"
	echo "$1: $4"
}
granite() { # FOLDER
	local part
	checkout Granite "$1" "$(pin pyrowave 2)"
	for part in third_party/volk third_party/khronos/vulkan-headers; do checkout "${part##*/}" "$1/$part" "$(git -C "$1" rev-parse "HEAD:$part")"; done
}
for word in "$@"; do
	case $word in -DFETCHCONTENT_SOURCE_DIR_*=*) ;; *) continue ;; esac
	folder=${word#*=}; name=${word%%=*}; name=${name#-DFETCHCONTENT_SOURCE_DIR_}
	[ -n "$(ls -A "$folder" 2> /dev/null)" ] || fail "$name is not in $folder"
	case $name in
		PYROWAVE) checkout "$name" "$folder" "$(pin pyrowave)"; [[ " $* " == *" -DFETCHCONTENT_SOURCE_DIR_GRANITE="* ]] || granite "$folder/Granite" ;;
		GRANITE) granite "$folder" ;;
		SDL3 | IMGUI | OPENXR)
			if [ -e "$folder/.git" ]; then checkout "$name" "$folder" "$(pin "${name,,}")"; continue; fi
			wanted=$(sed -n 's/^[[:space:]]*GIT_TAG .*# \(release-\|v\)//p' "cmake/${name,,}.cmake")
			case $name in
				SDL3) said=$(sed -n 's/^#define SDL_\(MAJOR\|MINOR\|MICRO\)_VERSION  *\([0-9]*\).*/\2/p' "$folder/include/SDL3/SDL_version.h" | paste -sd.) ;;
				IMGUI) said=$(sed -n 's/^#define IMGUI_VERSION  *"\(.*\)".*/\1/p' "$folder/imgui.h") ;;
				OPENXR) said=$(sed -n 's/^#define XR_CURRENT_API_VERSION XR_MAKE_VERSION(\([0-9]*\), \([0-9]*\), \([0-9]*\)).*/\1.\2.\3/p' "$folder/include/openxr/openxr.h") ;;
			esac
			version "$name" "$folder" "$wanted" "$said" ;;
		LIBSODIUM) version "$name" "$folder" "$(sed -n 's/.*\/libsodium-\([0-9.]*\)\.tar\.gz.*/\1/p' cmake/libsodium.cmake)" "$(sed -n 's/^AC_INIT(\[libsodium\],\[\([0-9.]*\)\].*/\1/p' "$folder/configure.ac")" ;;
		*) fail "it is not known what $name should be" ;;
	esac
done
