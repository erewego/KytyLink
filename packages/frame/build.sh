#!/bin/bash
# The folder and the .tar.gz for a Steam Frame, and for any other Linux on ARM64: build.sh [more words for cmake]
#
#   SYSROOT   a folder whose usr/ has, for ARM64, what SDL is built for (its docs/README-linux.md): at least X11 with Xext, Xcursor, Xi, Xfixes, Xrandr and
#             Xss, PulseAudio, PipeWire and udev. SDL loads them when it runs, so that a machine without one of them does without. Not said: then there
#             is no sound, and the build says so
#   OUT       where all of it goes; build-frame in the repository if not said
#   RELEASE_AT  https://... of the folder on the page of releases in which it will lie: then the files are made that install it from there (installer.sh)
#
# Also CMake, ninja or make, and aarch64-linux-gnu-g++. The C library here must not be newer than the one there (a Frame has 2.43).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$here/../.." && pwd)
OUT=${OUT:-$repo/build-frame}; mkdir -p "$OUT"
VERSION=$(sed -n 's/^project(KytyLink VERSION \([0-9.]*\).*/\1/p' "$repo/CMakeLists.txt")
# Where this was built is nobody's business: messages of the libraries have the name of their source file in them.
flags="-ffile-prefix-map=$OUT=. -ffile-prefix-map=$repo=."
for word in "$@"; do case $word in -DFETCHCONTENT_SOURCE_DIR_*=*) flags+=" -ffile-prefix-map=${word#*=}=." ;; esac; done
[ -f "$OUT/cmake/CMakeCache.txt" ] || cmake -S "$repo" -B "$OUT/cmake" -DCMAKE_TOOLCHAIN_FILE="$here/aarch64-linux.cmake" -DKYTYLINK_SYSROOT="${SYSROOT:-}" -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_LIBDIR=lib -DSDL_UNIX_CONSOLE_BUILD=ON -DKYTYLINK_USUAL_MBIT=400 "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" "$@"
cmake --build "$OUT/cmake" --target kytylink -j "${JOBS:-$(nproc)}"
grep -qE "SDL_AUDIO_DRIVER_(PULSEAUDIO|PIPEWIRE) 1" "$OUT"/cmake/_deps/sdl3-build/include-config-*/build_config/SDL_build_config.h || echo "WITHOUT SOUND: SYSROOT has neither PulseAudio nor PipeWire"
name=kytylink-$VERSION-frame
rm -rf "$OUT/$name"
cmake --install "$OUT/cmake" --prefix "$OUT/$name" --component kytylink --strip > /dev/null
install -m 755 "$here/kytylink.sh" "$OUT/$name/kytylink.sh"
install -m 644 "$here/HOWTO.md" "$OUT/$name/HOWTO.md"
mkdir -p "$OUT/$name/steam-art"
install -m 644 "$here"/../steam-art/*.png "$OUT/$name/steam-art/"
tar -C "$OUT" --owner=0 --group=0 --numeric-owner --sort=name -czf "$OUT/$name.tar.gz" "$name"
echo "needs of the C library: $(aarch64-linux-gnu-objdump -T "$OUT/$name/bin/kytylink" "$OUT/$name"/lib/kytylink/*.so.* | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)"
(cd "$OUT" && sha256sum "$name.tar.gz" | tee "$name.tar.gz.sha256")
[ -z "${RELEASE_AT:-}" ] || bash "$here/installer.sh" "$OUT/$name.tar.gz" "$RELEASE_AT" "$OUT"
