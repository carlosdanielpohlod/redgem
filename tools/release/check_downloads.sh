#!/usr/bin/env bash
# Checks that the downloads of a release are all there and hold what they must: the programs, the
# players for other systems (in the Linux ones), the demos and the licenses; and that the players'
# symbols (redgem-symbols-<system>.zip) hold each player as it was linked. The AppImage must say
# where it is updated from, and its .zsync (what AppImageUpdate fetches) must be made of it. The
# installer, the Flatpak bundle and the disk images list no files to read here: the installer
# must at least be a Windows program, and the rest are checked where they are made (the Flatpak
# is installed and run, the disk image verified and mounted, the installer installed silently).
# It reads the archives' lists of files, so it checks the downloads of every system on any
# machine; the AppImage lists its files by unpacking itself, which takes a Linux x86_64 machine.
#   tools/release/check_downloads.sh dist/release                  # every download, the .zsync and the symbols
#   tools/release/check_downloads.sh dist/release redgem-macos-arm64.zip   # only the ones named
# Every problem is printed before it fails, so one missing download does not hide another.
set -euo pipefail

# shellcheck source=tools/release/release_files.sh
source "$(dirname "${BASH_SOURCE[0]}")/release_files.sh"

problems=0

problem() {
  echo "  $1" >&2
  problems=$((problems + 1))
}

# A runnable copy of AppImage $1, in a folder of its own.
appimage_copy() {
  local copy
  copy="$(mktemp -d "${WORK_DIR}/appimage.XXXXXX")/download"
  cp "$1" "${copy}"
  chmod +x "${copy}"
  echo "${copy}"
}

# What AppImage $1 holds, one file per line: a copy of it unpacks itself in a folder of its own
# (--appimage-extract, which needs no FUSE).
list_appimage() {
  local unpacked
  unpacked="$(dirname "$(appimage_copy "$1")")"
  (cd "${unpacked}" && ./download --appimage-extract > /dev/null) || return 1
  (cd "${unpacked}/${APPIMAGE_UNPACKED}" && find . -mindepth 1 | sed 's|^\./||')
}

# The AppImage in folder $1 says it is updated from this repository's latest release.
check_update_information() {
  local said
  said="$("$(appimage_copy "$1/${APPIMAGE_DOWNLOAD}")" --appimage-updateinformation 2> /dev/null)" || said=""
  [[ "${said}" == "${APPIMAGE_UPDATE_INFO}" ]] ||
    problem "${APPIMAGE_DOWNLOAD}: its update information is \"${said}\", not \"${APPIMAGE_UPDATE_INFO}\""
}

# Field $2 of the header of .zsync file $1 (the lines before the first empty one).
zsync_field() { LC_ALL=C sed -n -e '/^$/q' -e "s/^$2: //p" "$1"; }

# The .zsync in folder $1 is zsync's, for the AppImage beside it (by name and by its SHA-1).
check_update_file() {
  local file="$1/${APPIMAGE_UPDATE_FILE}" appimage="$1/${APPIMAGE_DOWNLOAD}" sha1
  [[ "$(zsync_field "${file}" Filename)" == "${APPIMAGE_DOWNLOAD}" ]] ||
    problem "${APPIMAGE_UPDATE_FILE}: not the .zsync of ${APPIMAGE_DOWNLOAD}"
  [[ -s "${appimage}" ]] || return 0
  sha1="$(sha1sum "${appimage}" | cut -d' ' -f1)"
  [[ "$(zsync_field "${file}" SHA-1)" == "${sha1}" ]] ||
    problem "${APPIMAGE_UPDATE_FILE}: made of another ${APPIMAGE_DOWNLOAD} (its SHA-1 differs)"
}

# What archive $1 lists, one file per line.
list_archive() {
  case "$1" in
    *.tar.gz) tar -tzf "$1" ;;
    *.zip) unzip -Z1 "$1" ;;
    *.AppImage) list_appimage "$1" ;;
  esac
}

# The Linux programs and the players for other systems, in folder $1.
linux_programs() {
  local program runtime
  for program in "${PROGRAMS[@]}"; do echo "$1/${program}"; done
  for runtime in "${WINDOWS_RUNTIME}" "${ANDROID_RUNTIMES[@]}"; do echo "$1/${runtime}"; done
}

# What download $1 must hold, one path per line (inside the archive). The archives hold one
# folder; the AppImage's files are at its top.
required_files() {
  local root="${PACKAGE_NAME}/" bin program demo notice
  case "$1" in
    "${LINUX_DOWNLOAD}")
      linux_programs "${root}bin"
      ;;
    "${APPIMAGE_DOWNLOAD}")
      root=""
      echo "${APPIMAGE_ENTRY}"
      echo "${APPIMAGE_DESKTOP}"
      echo "${APPIMAGE_ICON}"
      linux_programs bin
      ;;
    "${WINDOWS_DOWNLOAD}")
      for program in "${WINDOWS_PROGRAMS[@]}"; do echo "${root}${program}"; done
      ;;
    "${MAC_ARM_DOWNLOAD}" | "${MAC_INTEL_DOWNLOAD}")
      bin="${root}RedGem.app/Contents/MacOS"
      echo "${root}RedGem.app/Contents/Info.plist"
      for program in "${PROGRAMS[@]}"; do echo "${bin}/${program}"; done
      ;;
    "${WINDOWS_INSTALLER}" | "${FLATPAK_DOWNLOAD}" | "${MAC_ARM_DMG}" | "${MAC_INTEL_DMG}")
      # No list of files to read (see the top): checked where they are made.
      return
      ;;
  esac
  for demo in "${DEMOS[@]}"; do echo "${root}games/${demo}/${DEMO_FILE}"; done
  for notice in "${NOTICES[@]}" README.txt; do echo "${root}${notice}"; done
}

# What symbols archive $1 must hold.
required_symbols() {
  local root="${SYMBOLS_PACKAGE}" abi
  case "$1" in
    "${LINUX_SYMBOLS}") echo "${root}/${LINUX_PLAYER_SYMBOLS}" ;;
    "${WINDOWS_SYMBOLS}") echo "${root}/${WINDOWS_PLAYER_SYMBOLS}" ;;
    "${ANDROID_SYMBOLS}")
      for abi in "${ANDROID_ABIS[@]}"; do echo "${root}/android/${abi}/${ANDROID_PLAYER}"; done
      ;;
  esac
}

is_symbols() {
  local symbols
  for symbols in "${SYMBOL_DOWNLOADS[@]}"; do
    [[ "$1" == "${symbols}" ]] && return 0
  done
  return 1
}

# What asset $1 of a release must hold.
required() {
  if is_symbols "$1"; then required_symbols "$1"; else required_files "$1"; fi
}

is_known_download() {
  local download
  for download in "${RELEASE_ASSETS[@]}"; do
    [[ "$1" == "${download}" ]] && return 0
  done
  return 1
}

check_download() {
  local dir="$1" name="$2" listing file
  if ! is_known_download "${name}"; then
    problem "${name}: not a download of a release (they are: ${RELEASE_ASSETS[*]})"
    return
  fi
  if [[ ! -s "${dir}/${name}" ]]; then
    problem "${name}: missing from ${dir}"
    return
  fi
  if [[ "${name}" == "${APPIMAGE_UPDATE_FILE}" ]]; then
    check_update_file "${dir}"
    return
  fi
  if [[ "${name}" == "${WINDOWS_INSTALLER}" ]]; then
    # A Windows program starts with MZ; anything else is not the installer.
    [[ "$(head -c 2 "${dir}/${name}")" == "MZ" ]] ||
      problem "${name}: not a Windows program (no MZ header)"
    return
  fi
  if [[ "${name}" == "${FLATPAK_DOWNLOAD}" || "${name}" == "${MAC_ARM_DMG}" ||
    "${name}" == "${MAC_INTEL_DMG}" ]]; then
    return   # there and not empty, above; the rest is checked where they are made
  fi
  if ! listing="$(list_archive "${dir}/${name}")"; then
    problem "${name}: not a readable archive"
    return
  fi
  while IFS= read -r file; do
    grep -Fxq -- "${file}" <<<"${listing}" || problem "${name}: has no ${file}"
  done < <(required "${name}")
  if [[ "${name}" == "${APPIMAGE_DOWNLOAD}" ]]; then check_update_information "${dir}"; fi
}

main() {
  local dir="${1:?usage: check_downloads.sh <folder> [download...]}" name
  shift
  local names=("$@")
  [[ ${#names[@]} -gt 0 ]] || names=("${RELEASE_ASSETS[@]}")
  # (A global: the trap runs after main has returned.)
  WORK_DIR="$(mktemp -d)"
  trap 'rm -rf "${WORK_DIR}"' EXIT
  for name in "${names[@]}"; do
    check_download "${dir}" "${name}"
  done
  if [[ "${problems}" -gt 0 ]]; then
    echo "The downloads in ${dir} are not ready for a release: ${problems} problem(s), above." >&2
    exit 1
  fi
  echo "The downloads in ${dir} are complete: ${names[*]}"
}

main "$@"
