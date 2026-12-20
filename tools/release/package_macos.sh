#!/usr/bin/env bash
# Makes the Mac's downloads from what is already built on this Mac: RedGem.app (the editor and
# its tools; opened, it shows the project hub), the demos and the licenses, for this Mac's
# kind of processor, as a zip and as a disk image to drag into Applications.
#   tools/release/package_macos.sh      # dist/release/redgem-macos-arm64.zip (or -x86_64)
#                                       # dist/release/redgem-macos-arm64.dmg (or -x86_64)
# Build first: cmake -S . -B build -G Ninja && cmake --build build
# With MACOS_SIGNING_IDENTITY set to a Developer ID Application identity in the keychain, the
# app and the disk image are signed with it, the app under the hardened runtime, ready to
# notarize (notarize_macos.sh; docs/release-signing.md). Without it, the programs only carry
# the ad hoc signature an Apple Silicon Mac requires of everything it runs, and a Mac that
# downloads them warns that their developer cannot be verified.
set -euo pipefail

# shellcheck source=tools/release/release_files.sh
source "$(dirname "${BASH_SOURCE[0]}")/release_files.sh"

BUILD="${REPO_ROOT}/build/src"
APP_NAME="RedGem.app"
INFO_TEMPLATE="${REPO_ROOT}/tools/release/Info.plist"
ENTITLEMENTS="${REPO_ROOT}/tools/release/entitlements.plist"
VERSION_MARK="@VERSION@"
MINIMUM_MARK="@MINIMUM_SYSTEM@"
DEFAULT_MINIMUM_SYSTEM="11.0"   # the oldest macOS the programs were built for, unless the build said
AD_HOC_IDENTITY="-"              # codesign's name for "no identity"
IDENTITY="${MACOS_SIGNING_IDENTITY:-${AD_HOC_IDENTITY}}"
ARM_PROCESSOR="arm64"            # what uname -m says on Apple Silicon
INTEL_PROCESSOR="x86_64"         # and on an Intel Mac

# The app's description, with the version and the oldest macOS it opens on written in.
write_info() {
  local minimum="${MACOSX_DEPLOYMENT_TARGET:-${DEFAULT_MINIMUM_SYSTEM}}"
  sed -e "s/${VERSION_MARK}/$(engine_version)/g" -e "s/${MINIMUM_MARK}/${minimum}/g" "${INFO_TEMPLATE}" > "$1/Info.plist"
}

# Signs $1 with the identity there is: ad hoc, or Developer ID under the hardened runtime
# with a secure timestamp, as notarization requires. The app itself ($2 = "app") also takes
# the entitlements (entitlements.plist); its programs take none.
sign() {
  if [[ "${IDENTITY}" == "${AD_HOC_IDENTITY}" ]]; then
    codesign --force --sign "${AD_HOC_IDENTITY}" "$1"
  elif [[ "${2:-}" == "app" ]]; then
    codesign --force --sign "${IDENTITY}" --options runtime --timestamp \
      --entitlements "${ENTITLEMENTS}" "$1"
  else
    codesign --force --sign "${IDENTITY}" --options runtime --timestamp "$1"
  fi
}

# RedGem.app, in folder $1: its description and its programs, stripped and signed again,
# inside out: every program first, the app around them last.
make_app() {
  local contents="$1/${APP_NAME}/Contents" program
  mkdir -p "${contents}/MacOS" "${contents}/Resources"
  write_info "${contents}"
  for program in "${PROGRAMS[@]}"; do
    need "${BUILD}/${program}"
    cp "${BUILD}/${program}" "${contents}/MacOS/"
    strip "${contents}/MacOS/${program}"
    sign "${contents}/MacOS/${program}"
  done
  sign "$1/${APP_NAME}" app
}

# The downloads' names for this Mac's kind of processor $1 (as uname -m says it): the zip,
# then the disk image.
downloads_for() {
  case "$1" in
    "${ARM_PROCESSOR}") echo "${MAC_ARM_DOWNLOAD} ${MAC_ARM_DMG}" ;;
    "${INTEL_PROCESSOR}") echo "${MAC_INTEL_DOWNLOAD} ${MAC_INTEL_DMG}" ;;
    *) echo "no download for a Mac with a $1 processor" >&2; exit 1 ;;
  esac
}

# The disk image $2, holding folder $1's app, demos and licenses beside a shortcut to
# Applications, to drag the app onto. Signed too when an identity signs the app: Gatekeeper
# checks the image it was downloaded as, and notarization staples its ticket to it.
make_dmg() {
  local stage="${WORK_DIR}/dmg"
  mkdir -p "${stage}"
  cp -a "$1/${APP_NAME}" "${stage}/"
  cp -a "$1/games" "${stage}/"
  local notice
  for notice in "${NOTICES[@]}" README.txt; do cp "$1/${notice}" "${stage}/"; done
  ln -s /Applications "${stage}/Applications"
  hdiutil create -volname "RedGem" -srcfolder "${stage}" -ov -format UDZO \
    "${OUT_DIR}/$2" > /dev/null
  if [[ "${IDENTITY}" != "${AD_HOC_IDENTITY}" ]]; then
    codesign --force --sign "${IDENTITY}" --timestamp "${OUT_DIR}/$2"
  fi
}

main() {
  local download dmg root
  read -r download dmg <<<"$(downloads_for "$(uname -m)")"
  WORK_DIR="$(mktemp -d)"
  trap 'rm -rf "${WORK_DIR}"' EXIT
  root="${WORK_DIR}/${PACKAGE_NAME}"
  rm -rf "${OUT_DIR}"
  mkdir -p "${OUT_DIR}" "${root}"
  if [[ "${IDENTITY}" == "${AD_HOC_IDENTITY}" ]]; then
    if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
      echo "::warning::MACOS_SIGNING_IDENTITY is not set: the app is signed ad hoc, not with a Developer ID (docs/release-signing.md)."
    else
      echo "MACOS_SIGNING_IDENTITY is not set: the app is signed ad hoc, not with a Developer ID (docs/release-signing.md)."
    fi
  fi
  make_app "${root}"
  copy_demos "${root}"
  copy_notices "${root}" README-macos.txt
  (cd "${WORK_DIR}" && zip -qry "${OUT_DIR}/${download}" "${PACKAGE_NAME}")
  make_dmg "${root}" "${dmg}"
  ls -l "${OUT_DIR}"
}

main "$@"
