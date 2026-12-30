#!/bin/bash
# The .AppImage for Linux on x86-64, and the same folder as a .tar.gz: build.sh [more words for cmake]
#
#   APPIMAGE_RUNTIME    the file that begins every AppImage: runtime-x86_64 of https://github.com/AppImage/type2-runtime, release 20251108 (MIT; about 1 MB). Not
#                       said: only the .tar.gz
#   CONTAINER           an image of docker or podman to compile in, with a compiler for C++20, CMake, ninja and what SDL is built for (its docs/README-linux.md: X11,
#                       Wayland, PipeWire, PulseAudio, udev and the others). SDL loads them when it runs. Not said: it is compiled here
#   CONTAINER_OPTIONS   more words for "docker run"
#   NEWEST_GLIBC        no newer C library may be needed; 2.36 if not said: Debian 12, Ubuntu 24.04
#   OUT                 where all of it goes; build-linux in the repository if not said
#
# Also mksquashfs (squashfs-tools) for the AppImage.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$here/../.." && pwd)
OUT=${OUT:-$repo/build-linux}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
NEWEST_GLIBC=${NEWEST_GLIBC:-2.36}
RUNTIME_SHA256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
VERSION=$(sed -n 's/^project(KytyLink VERSION \([0-9.]*\).*/\1/p' "$repo/CMakeLists.txt")
name=kytylink-$VERSION-linux-x86_64

if [ "${1:-}" = --compile ]; then
	shift
	flags="-isystem $here/older-libc -ffile-prefix-map=$OUT=. -ffile-prefix-map=$repo=."
	for word in "$@"; do case $word in -DFETCHCONTENT_SOURCE_DIR_*=*) flags+=" -ffile-prefix-map=${word#*=}=." ;; esac; done
	# (SDL has these itself, and takes them from glibc when that is 2.38.)
	own=(); for function in STRLCPY STRLCAT WCSLCPY WCSLCAT; do own+=("-DLIBC_HAS_$function=0"); done
	older=$OUT/strtoul.o; cc -O2 -fPIC $flags -c "$here/older-libc/strtoul.c" -o "$older"
	[ -f "$OUT/cmake/CMakeCache.txt" ] || cmake -S "$repo" -B "$OUT/cmake" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_LIBDIR=lib "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" \
		"-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc $older" "-DCMAKE_SHARED_LINKER_FLAGS=-static-libstdc++ -static-libgcc $older" "${own[@]}" "$@"
	cmake --build "$OUT/cmake" --target kytylink -j "${JOBS:-$(nproc)}"
	rm -rf "$OUT/$name"
	cmake --install "$OUT/cmake" --prefix "$OUT/$name/usr" --component kytylink --strip > /dev/null
	exit
fi
if [ -n "${CONTAINER:-}" ]; then
	# (HOME: git and CMake want one that can be written to)
	"$(command -v docker || command -v podman)" run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e OUT="$OUT" -e JOBS="${JOBS:-$(nproc)}" -v "$repo:$repo:ro" -v "$OUT:$OUT" ${CONTAINER_OPTIONS:-} \
		"$CONTAINER" bash "$here/build.sh" --compile "$@"
else
	bash "$here/build.sh" --compile "$@"
fi

for has in X11 WAYLAND; do grep -q "SDL_VIDEO_DRIVER_$has 1" "$OUT"/cmake/_deps/sdl3-build/include-config-*/build_config/SDL_build_config.h || { echo "SDL was built without $has" >&2; exit 1; }; done
grep -q '^KYTYLINK_HAS_XCB:INTERNAL=1$' "$OUT/cmake/CMakeCache.txt" || { echo "xcb/xcb.h was not there: the app would not see Steam's menus" >&2; exit 1; } # (app/window/part.cmake)
for has in PIPEWIRE PULSEAUDIO; do grep -q "SDL_AUDIO_DRIVER_$has 1" "$OUT"/cmake/_deps/sdl3-build/include-config-*/build_config/SDL_build_config.h || { echo "SDL was built without $has" >&2; exit 1; }; done
programs=("$OUT/$name/usr/bin/kytylink" "$OUT/$name"/usr/lib/kytylink/*.so.*)
needs=$(objdump -T "${programs[@]}" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1); needs=${needs#GLIBC_}
echo "needs of the system: glibc $needs, $(objdump -p "${programs[@]}" | awk '$1 == "NEEDED" {print $2}' | sort -u | tr '\n' ' ')"
[ "$(printf '%s\n' "$needs" "$NEWEST_GLIBC" | sort -V | tail -1)" = "$NEWEST_GLIBC" ] || { echo "that is newer than $NEWEST_GLIBC" >&2; exit 1; }

# As an AppImage wants its folder: what starts it, its entry for the menu and its picture at the top.
app=$OUT/$name
ln -s usr/bin/kytylink "$app/AppRun"
ln -s usr/share/applications/kytylink.desktop "$app/kytylink.desktop"
cp "$repo/app/icon/kytylink-256.png" "$app/kytylink.png"
ln -s kytylink.png "$app/.DirIcon"
sed "s/@VERSION@/$VERSION/g" "$here/HOWTO.md" > "$app/HOWTO.md"
tar -C "$OUT" --owner=0 --group=0 --numeric-owner --sort=name -czf "$OUT/$name.tar.gz" "$name"
(cd "$OUT" && sha256sum "$name.tar.gz" | tee "$name.tar.gz.sha256")
[ -n "${APPIMAGE_RUNTIME:-}" ] || { echo "no .AppImage: APPIMAGE_RUNTIME is not said"; exit 0; }
echo "$RUNTIME_SHA256  $APPIMAGE_RUNTIME" | sha256sum -c --quiet -
image=$OUT/$name.AppImage
rm -f "$OUT/squashfs"
mksquashfs "$app" "$OUT/squashfs" -root-owned -noappend -comp zstd -quiet -no-progress
cat "$APPIMAGE_RUNTIME" "$OUT/squashfs" > "$image"; rm "$OUT/squashfs"; chmod 755 "$image"
(cd "$OUT" && sha256sum "$name.AppImage" | tee "$name.AppImage.sha256")
