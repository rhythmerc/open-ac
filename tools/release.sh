#!/usr/bin/env bash
# open-ac Manager's release files (docs/RELEASE.md), each one program with the app's own files built in
# (OPENAC_EMBED_ASSETS):
#   tools/release.sh linux     dist/open-ac-manager-<version>-x86_64.AppImage
#   tools/release.sh windows   dist/open-ac-manager-<version>-windows-x64.zip    (MinGW-w64)
# Both in the melee-xr box (appimagetool wants `file`, which gt4r lacks).
# The Windows zip holds open-ac-manager.exe and "Check headset.bat" beside the licenses. OUT=<folder> writes elsewhere than dist/;
# OPENAC_VERSION_SUFFIX=-beta.1 makes a preview (its files and the version it says, docs/UPDATES.md); RELEASE_CMAKE_ARGS
# are given to CMake besides (CI's).
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-$root/dist}
suffix=${OPENAC_VERSION_SUFFIX:-}
version=$(sed -n 's/^project(OpenAC VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")$suffix
tools=${XDG_CACHE_HOME:-$HOME/.cache}/open-ac-tools
common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DOPENAC_EMBED_ASSETS=ON -DOPENAC_BUILD_TESTS=OFF -DOPENAC_DEBUG_PANEL=OFF
        -DOPENAC_UPDATES=ON "-DOPENAC_VERSION_SUFFIX=$suffix")
read -r -a extra <<< "${RELEASE_CMAKE_ARGS:-}"
common+=("${extra[@]}")
mkdir -p "$out" "$tools"

# A tool fetched once into the cache, at a pinned release, checked against its SHA-256.
fetch() { # url sha256 file
    local file="$tools/$3"
    if [[ ! -f $file ]] || ! echo "$2  $file" | sha256sum -c --quiet - 2>/dev/null; then
        echo "fetching $1" >&2 # (stdout is the path alone)
        curl -fsSL -o "$file.part" "$1"
        echo "$2  $file.part" | sha256sum -c --quiet - || { echo "$3: not the expected file" >&2; rm -f "$file.part"; exit 1; }
        mv "$file.part" "$file"
    fi
    chmod +x "$file"
    echo "$file"
}

linux() {
    local build="$root/build-release-linux"
    # (libstdc++ and libgcc inside the program; GLib/GIO, for KDE's MTP service, and glibc are the system's)
    cmake -S "$root" -B "$build" "${common[@]}" -DCMAKE_EXE_LINKER_FLAGS='-static-libstdc++ -static-libgcc'
    cmake --build "$build" --target open-ac-manager
    local appdir="$build/AppDir"
    rm -rf "$appdir"
    install -D -m 755 "$build/open-ac-manager" "$appdir/usr/bin/open-ac-manager"
    strip "$appdir/usr/bin/open-ac-manager"
    install -D -m 644 "$root/packaging/open-ac-manager.desktop" "$appdir/usr/share/applications/open-ac-manager.desktop"
    install -D -m 644 "$root/design/logo/open-ac-icon.svg" "$appdir/usr/share/icons/hicolor/scalable/apps/open-ac-manager.svg"
    install -D -m 644 "$root/LICENSE" "$appdir/usr/share/doc/open-ac-manager/LICENSE"
    install -D -m 644 "$root/THIRD-PARTY-NOTICES.md" "$appdir/usr/share/doc/open-ac-manager/THIRD-PARTY-NOTICES.md"
    ln -s usr/share/applications/open-ac-manager.desktop "$appdir/open-ac-manager.desktop"
    ln -s usr/share/icons/hicolor/scalable/apps/open-ac-manager.svg "$appdir/open-ac-manager.svg"
    ln -s usr/bin/open-ac-manager "$appdir/AppRun"
    local tool runtime
    tool=$(fetch https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
        ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 appimagetool-1.9.1-x86_64.AppImage)
    runtime=$(fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
        2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d runtime-20251108-x86_64)
    local image="$out/open-ac-manager-$version-x86_64.AppImage"
    # (extracted and run: the boxes have no FUSE)
    APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64 "$tool" --no-appstream --runtime-file "$runtime" "$appdir" "$image"
    echo "written $image"
}

windows() {
    local build="$root/build-release-windows"
    cmake -S "$root" -B "$build" "${common[@]}" -DCMAKE_TOOLCHAIN_FILE="$root/engine/revisited-engine/cmake/mingw-w64.cmake" \
        -DGT3R_FETCH_SDL=ON -DCMAKE_EXE_LINKER_FLAGS='-static -static-libgcc -static-libstdc++'
    cmake --build "$build" --target open-ac-manager
    local stage="$build/zip"
    rm -rf "$stage" && mkdir -p "$stage"
    x86_64-w64-mingw32-strip -o "$stage/open-ac-manager.exe" "$build/open-ac-manager.exe"
    cp "$root/LICENSE" "$stage/LICENSE.txt"
    cp "$root/THIRD-PARTY-NOTICES.md" "$stage/THIRD-PARTY-NOTICES.txt"
    # (the headset check, docs/HEADSET_TRANSFER.md "When it does not work": its report opened in Notepad)
    printf '@echo off\r\nstart "" "%%~dp0open-ac-manager.exe" --headset-check\r\n' > "$stage/Check headset.bat"
    local zip="$out/open-ac-manager-$version-windows-x64.zip"
    rm -f "$zip"
    (cd "$stage" && cmake -E tar cf "$zip" --format=zip open-ac-manager.exe "Check headset.bat" LICENSE.txt THIRD-PARTY-NOTICES.txt)
    echo "written $zip"
}

case "${1:-}" in
    linux) linux ;;
    windows) windows ;;
    *) echo "usage: tools/release.sh linux | windows" >&2; exit 2 ;;
esac
