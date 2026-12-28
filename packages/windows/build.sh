#!/bin/bash
# The folder and the .zip for Windows x64: build.sh [more words for cmake]. In the shell that comes with git.
#
#   OUT   where all of it goes; build-windows in the repository if not said
#
# Also Visual Studio 2022 with C++, and CMake. Microsoft's C++ library is built in (/MT), which its licence allows; so nothing has to be installed beside it.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$here/../.." && pwd)
OUT=${OUT:-$repo/build-windows}; mkdir -p "$OUT"
here=$(cygpath -m "$here"); repo=$(cygpath -m "$repo"); OUT=$(cygpath -m "$(cd "$OUT" && pwd)")
VERSION=$(sed -n 's/^project(KytyLink VERSION \([0-9.]*\).*/\1/p' "$repo/CMakeLists.txt")
# Where this was built is nobody's business: messages of the libraries have the name of their source file in them.
trim=(); for folder in "$repo" "$OUT" "$@"; do
	case $folder in -DFETCHCONTENT_SOURCE_DIR_*=*) folder=${folder#*=} ;; -*) continue ;; esac
	trim+=("/d1trimfile:$(cygpath -w "$folder")\\")
done
export _CL_="${trim[*]}"
[ -f "$OUT/cmake/CMakeCache.txt" ] || cmake -S "$repo" -B "$OUT/cmake" -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded "$@"
cmake --build "$OUT/cmake" --config Release --target kytylink pyrowave-shared -- -m:"${JOBS:-$(nproc)}" -v:m
name=kytylink-$VERSION-windows
rm -rf "$OUT/$name" "$OUT/$name.zip"
cmake --install "$OUT/cmake" --config Release --prefix "$OUT/$name" --component kytylink > /dev/null
sed -e "s/@VERSION@/$VERSION/g" -e 's/$/\r/' "$here/README.txt" > "$OUT/$name/README.txt"
mkdir -p "$OUT/$name/steam-art"; cp "$here"/../steam-art/*.png "$OUT/$name/steam-art/"

# It has to start where nothing of Visual Studio is, and Windows is to know its version.
dumpbin=$("$(cygpath -u "$(printenv 'ProgramFiles(x86)')")/Microsoft Visual Studio/Installer/vswhere.exe" -latest -find 'VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe' | tail -1 | tr -d '\r')
for file in "$OUT/$name"/*.exe "$OUT/$name"/*.dll; do
	for wants in $(MSYS2_ARG_CONV_EXCL='*' "$dumpbin" /nologo /dependents "$file" | tr -d '\r' | sed -n 's/^ *\([^ ]*\.dll\)$/\1/Ip'); do
		[ -f "$OUT/$name/$wants" ] && continue
		case ${wants,,} in
			vcruntime* | msvcp* | concrt* | ucrtbased* | vulkan-1* | openxr*) echo "$(basename "$file") wants $wants, which is not a part of Windows" >&2; exit 1 ;;
		esac
		[ -f "$(cygpath -S)/$wants" ] || { echo "$(basename "$file") wants $wants, which is not here" >&2; exit 1; }
		echo "$(basename "$file") wants $wants"
	done
done
said=$(powershell -NoProfile -Command "\$v = (Get-Item '$OUT/$name/kytylink.exe').VersionInfo; \$v.ProductName + ' ' + \$v.ProductVersion" | tr -d '\r')
[ "$said" = "KytyLink $VERSION" ] || { echo "kytylink.exe says that it is \"$said\"" >&2; exit 1; }

(cd "$OUT" && cmake -E tar cf "$name.zip" --format=zip "$name" && sha256sum "$name.zip" | tee "$name.zip.sha256")
