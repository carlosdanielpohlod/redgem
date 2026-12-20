#!/usr/bin/env bash
# What every download of a release carries, for the scripts that make and check them
# (package.sh, package_macos.sh, check_downloads.sh, smoke_test.sh) to source: the downloads'
# names, the programs, the demos and the licenses, and the check that what is packed was built.

# (What the scripts that source this read: shellcheck sees no use of it here.)
# shellcheck disable=SC2034
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT_DIR="${REPO_ROOT}/dist/release"
PACKAGE_NAME="redgem"
# The downloads a release carries. The README's links (releases/latest/download/<name>) depend on
# these names: a release gets all of them or none (check_downloads.sh).
LINUX_DOWNLOAD="${PACKAGE_NAME}-linux-x86_64.tar.gz"
# The same programs, players and demos as the Linux tarball, in one file that runs as it is. (Named
# as the AppImage catalog asks: the application's name, no "linux".)
APPIMAGE_DOWNLOAD="RedGem-x86_64.AppImage"
# The same files again, as a Flatpak bundle (package_flatpak.sh): installed with
# `flatpak install --user redgem-linux-x86_64.flatpak`, it runs in the freedesktop runtime's
# sandbox, with the home folder shared so projects open and save where they are.
FLATPAK_DOWNLOAD="${PACKAGE_NAME}-linux-x86_64.flatpak"
FLATPAK_APP_ID="io.github.carlosdanielpohlod.redgem"
WINDOWS_DOWNLOAD="${PACKAGE_NAME}-windows-x86_64.zip"
# The Windows zip's files in an installer (package_windows_installer.sh, NSIS): Program Files,
# a Start Menu entry and an uninstaller.
WINDOWS_INSTALLER="${PACKAGE_NAME}-windows-x86_64-installer.exe"
MAC_ARM_DOWNLOAD="${PACKAGE_NAME}-macos-arm64.zip"
MAC_INTEL_DOWNLOAD="${PACKAGE_NAME}-macos-x86_64.zip"
# Each Mac zip's app in a disk image beside it, to drag into Applications. (The disk image is
# also what notarization staples its ticket to; a zip cannot hold one.)
MAC_ARM_DMG="${PACKAGE_NAME}-macos-arm64.dmg"
MAC_INTEL_DMG="${PACKAGE_NAME}-macos-x86_64.dmg"
DOWNLOADS=("${LINUX_DOWNLOAD}" "${APPIMAGE_DOWNLOAD}" "${FLATPAK_DOWNLOAD}" "${WINDOWS_DOWNLOAD}"
  "${WINDOWS_INSTALLER}" "${MAC_ARM_DOWNLOAD}" "${MAC_ARM_DMG}" "${MAC_INTEL_DOWNLOAD}"
  "${MAC_INTEL_DMG}")
# What the AppImage holds at its top besides the tarball's folder: what starts it, and the menu
# entry and icon the system shows it by (from branding/).
APPIMAGE_ENTRY="AppRun"
APPIMAGE_DESKTOP="redgem.desktop"
APPIMAGE_ICON="redgem.svg"
APPIMAGE_UNPACKED="squashfs-root"   # where an AppImage's --appimage-extract puts its files
# The oldest glibc the Linux programs run on, as the docs say it (README-linux.txt, docs/install.md,
# KNOWN_LIMITATIONS.md): they are built on Ubuntu 22.04, with libstdc++ linked in. glibc_floor.sh
# fails when a program needs a newer one, or when a doc says another.
LINUX_GLIBC_FLOOR="2.35"
# libgcc stays the system's (libgcc_s, which every glibc system has): the newest of its symbol
# versions a program may take, that of GCC 7's libgcc_s, which every system of that floor has.
LINUX_LIBGCC_FLOOR="7.0.0"
# The programs of the Linux and Mac downloads. The editor first: it is what the Mac's app starts.
# The others stand beside it as they do in a build (a game is built with the player found beside
# the editor).
PROGRAMS=(redgem redgem-player redgem-relay redgem-server redgem-test)
# The Windows download's programs.
WINDOWS_PROGRAMS=(redgem.exe redgem-player.exe redgem-relay.exe redgem-server.exe redgem-test.exe)
# The players for other systems the Linux download carries in bin/runtimes/.
WINDOWS_RUNTIME="runtimes/windows/redgem-player.exe"
ANDROID_RUNTIMES=(runtimes/android/arm64-v8a/libredgem.so runtimes/android/x86_64/libredgem.so)
# (The showcase is built from downloaded assets that may not be passed on.)
DEMOS=(platformer driving city)
DEMO_FILE="scene.glb"   # what every demo's folder holds at its top (for check_downloads.sh)
NOTICES=(LICENSE THIRD_PARTY_LICENSES.md)

# The symbols of the players: each player as it was linked, before it was stripped for the
# downloads, which `redgem symbolize` finds by the build id a crash report names. They are assets
# of the release of their own, never in a download: redgem-symbols-<system>.zip, which holds
# redgem-symbols/<system>/<the player> (for Android, one per processor).
SYMBOLS_PACKAGE="${PACKAGE_NAME}-symbols"
LINUX_SYMBOLS="${SYMBOLS_PACKAGE}-linux.zip"
WINDOWS_SYMBOLS="${SYMBOLS_PACKAGE}-windows.zip"
ANDROID_SYMBOLS="${SYMBOLS_PACKAGE}-android.zip"
SYMBOL_DOWNLOADS=("${LINUX_SYMBOLS}" "${WINDOWS_SYMBOLS}" "${ANDROID_SYMBOLS}")
LINUX_PLAYER_SYMBOLS="linux/redgem-player"
WINDOWS_PLAYER_SYMBOLS="windows/redgem-player.exe"
ANDROID_ABIS=(arm64-v8a x86_64)
ANDROID_PLAYER="libredgem.so"
# What the AppImage says it is updated from (AppImageUpdate reads it): the .zsync of the latest
# release of this repository. appimagetool embeds it and writes that .zsync, which goes up beside
# the AppImage.
GITHUB_OWNER="carlosdanielpohlod"
GITHUB_REPOSITORY="redgem"
APPIMAGE_UPDATE_INFO="gh-releases-zsync|${GITHUB_OWNER}|${GITHUB_REPOSITORY}|latest|RedGem-*x86_64.AppImage.zsync"
APPIMAGE_UPDATE_FILE="${APPIMAGE_DOWNLOAD}.zsync"
# Everything a release carries: the downloads, the AppImage's .zsync and the symbols.
RELEASE_ASSETS=("${DOWNLOADS[@]}" "${APPIMAGE_UPDATE_FILE}" "${SYMBOL_DOWNLOADS[@]}")

# The engine's version, as CMakeLists.txt says it.
engine_version() {
  sed -n 's/^project(redgem VERSION \([0-9.]*\).*/\1/p' "${REPO_ROOT}/CMakeLists.txt"
}

need() {
  [[ -e "$1" ]] || { echo "missing $1: build it first (see the top of this script)" >&2; exit 1; }
}

# The demos as git has them: no saves, builds or editor leftovers.
copy_demos() {
  local demo
  for demo in "${DEMOS[@]}"; do
    git -C "${REPO_ROOT}" archive --format=tar --prefix="games/${demo}/" "HEAD:games/${demo}" | tar -x -C "$1"
  done
}

# The licenses, and the download's README (tools/release/<$2>) as README.txt.
copy_notices() {
  local notice
  for notice in "${NOTICES[@]}"; do cp "${REPO_ROOT}/${notice}" "$1/"; done
  cp "${REPO_ROOT}/tools/release/$2" "$1/README.txt"
}
