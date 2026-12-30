#!/bin/bash
# The package for Meta Quest 3 and 3S: build.sh [more words for cmake]
#
#   ANDROID_SDK    the folder with Google's ndk/ (r29), build-tools/ (35) and platforms/ (android-34)
#   KYTYLINK_KEY   the folder with the key that the package is signed with; made there if it is not. Whoever installs a newer package over an older one needs
#                  both to be signed with the same: keep it, and give it to nobody
#   OUT            where all of it goes; build-quest in the repository if not said
#
# Also CMake, ninja and a JDK (17 or newer). On Windows it runs in the shell that comes with git.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$here/../.." && pwd)
: "${ANDROID_SDK:?the folder of the Android SDK}" "${KYTYLINK_KEY:?the folder for the key}"
OUT=${OUT:-$repo/build-quest}; mkdir -p "$OUT" "$KYTYLINK_KEY"
exe=; case $(uname -s) in MINGW* | MSYS* | CYGWIN*) exe=.exe; native() { cygpath -m "$1"; } ;; *) native() { echo "$1"; } ;; esac
here=$(native "$here"); repo=$(native "$repo"); OUT=$(native "$OUT"); KEY=$(native "$KYTYLINK_KEY"); SDK=$(native "$ANDROID_SDK")
last() { ls -d "$@" | tail -1; }
NDK=${ANDROID_NDK:-$(last "$SDK"/ndk/*/)}; NDK=${NDK%/}
TOOLS=$(last "$SDK"/build-tools/*/); JAR=$(last "$SDK"/platforms/*/android.jar); BIN=$(last "$NDK"/toolchains/llvm/prebuilt/*/bin)
VERSION=$(sed -n 's/^project(KytyLink VERSION \([0-9.]*\).*/\1/p' "$repo/CMakeLists.txt")
IFS=. read -r major minor patch <<< "$VERSION"

flags=; for word in "$@"; do case $word in -DFETCHCONTENT_SOURCE_DIR_*=*) flags+=" -ffile-prefix-map=${word#*=}=." ;; esac; done # (the others are in CMakeLists.txt)
[ -f "$OUT/cmake/build.ninja" ] || cmake -S "$repo" -B "$OUT/cmake" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a \
	-DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -DKYTYLINK_USUAL_MBIT=400 "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" "$@"
cmake --build "$OUT/cmake" --target kytylink pyrowave-shared
SDL=$(sed -n 's/^SDL3_SOURCE_DIR:STATIC=//p' "$OUT/cmake/CMakeCache.txt")

# What is in the package.
rm -rf "$OUT/in"; mkdir -p "$OUT/in/lib/arm64-v8a" "$OUT/in/assets" "$OUT/in/res/drawable-nodpi" "$OUT/in/classes" "$OUT/in/dex"
for library in main pyrowave-shared; do
	"$BIN/llvm-strip$exe" --strip-all -o "$OUT/in/lib/arm64-v8a/lib$library.so" "$OUT/cmake/lib$library.so"
done
cp "$repo/LICENSE" "$repo/THIRD-PARTY.md" "$repo/app/ui/Roboto-LICENSE.txt" "$OUT/in/assets/"
cp "$repo/app/icon/kytylink-512.png" "$OUT/in/res/drawable-nodpi/icon.png"
javac -nowarn -Xlint:-options -source 8 -target 8 -encoding UTF-8 -bootclasspath "$JAR" -d "$OUT/in/classes" "$here"/java/kytylink/app/*.java "$SDL"/android-project/app/src/main/java/org/libsdl/app/*.java 2>&1 | grep -v "^Note:" || true
[ -f "$OUT/in/classes/kytylink/app/KytyLinkActivity.class" ]
java -cp "$TOOLS/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 29 --lib "$JAR" --output "$OUT/in/dex" $(find "$OUT/in/classes" -name '*.class')

"$TOOLS/aapt2$exe" compile --dir "$OUT/in/res" -o "$OUT/in/res.zip"
"$TOOLS/aapt2$exe" link -o "$OUT/1.apk" -I "$JAR" --manifest "$here/AndroidManifest.xml" -A "$OUT/in/assets" --version-name "$VERSION" --version-code $((major * 10000 + minor * 100 + patch + 1)) "$OUT/in/res.zip"
# Not packed a second time: the system reads the libraries from where they are.
when=2026-01-01T00:00:00Z
jar -u -M -0 --date="$when" -f "$OUT/1.apk" -C "$OUT/in/dex" classes.dex -C "$OUT/in" lib
"$TOOLS/zipalign$exe" -f -P 16 4 "$OUT/1.apk" "$OUT/2.apk"
if [ ! -f "$KEY/kytylink.jks" ]; then
	# (noclobber: a password that is there belongs to a key, perhaps to another one, and without it that key is lost)
	(umask 077; set -o noclobber; head -c 30 /dev/urandom | base64 | tr -d '\n' > "$KEY/kytylink-password.txt")
	keytool -genkeypair -keystore "$KEY/kytylink.jks" -storetype PKCS12 -storepass:file "$KEY/kytylink-password.txt" -alias kytylink -keyalg RSA -keysize 3072 -validity 20000 -dname "CN=KytyLink" 2> /dev/null
	echo "a new key is in $KEY"
fi
apk=$OUT/kytylink-$VERSION-quest.apk
java -jar "$TOOLS/lib/apksigner.jar" sign --ks "$KEY/kytylink.jks" --ks-pass "file:$KEY/kytylink-password.txt" --ks-key-alias kytylink --v1-signing-enabled false --v2-signing-enabled true --v3-signing-enabled true --out "$apk" "$OUT/2.apk"
rm -f "$apk.idsig" "$OUT/1.apk" "$OUT/2.apk"
java -jar "$TOOLS/lib/apksigner.jar" verify --min-sdk-version 29 "$apk"
"$TOOLS/zipalign$exe" -c -P 16 4 "$apk"
(cd "$OUT" && sha256sum "$(basename "$apk")" | tee "$(basename "$apk").sha256")
