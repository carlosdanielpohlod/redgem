#!/usr/bin/env bash
# Makes the Windows installer from the Windows download's folder (the programs, the demos and
# the licenses, as package.sh packs them for the zip), with NSIS (windows-installer.nsi).
#   bash tools/release/package_windows_installer.sh <folder> <installer.exe>
# The installer is signed here too, when signing is set up (sign_windows.sh); the programs in
# it are signed before, in package.sh, so what it installs is already signed.
# Needs makensis (the nsis package on Ubuntu/Debian).
set -euo pipefail

# shellcheck source=tools/release/release_files.sh
source "$(dirname "${BASH_SOURCE[0]}")/release_files.sh"

INSTALLER_SCRIPT="${REPO_ROOT}/tools/release/windows-installer.nsi"
INSTALLER_ICON="${REPO_ROOT}/assets/player/redgem.ico"

main() {
  local source_dir="${1:?usage: package_windows_installer.sh <folder> <installer.exe>}"
  local out_file="${2:?usage: package_windows_installer.sh <folder> <installer.exe>}"
  local program
  command -v makensis > /dev/null || {
    echo "making the Windows installer needs makensis (the nsis package)" >&2
    exit 1
  }
  for program in "${WINDOWS_PROGRAMS[@]}"; do need "${source_dir}/${program}"; done
  mkdir -p "$(dirname "${out_file}")"
  makensis -V2 \
    -DVERSION="$(engine_version)" \
    -DSOURCE_DIR="$(cd "${source_dir}" && pwd)" \
    -DOUT_FILE="$(cd "$(dirname "${out_file}")" && pwd)/$(basename "${out_file}")" \
    -DICON="${INSTALLER_ICON}" \
    "${INSTALLER_SCRIPT}"
  bash "${REPO_ROOT}/tools/release/sign_windows.sh" "${out_file}"
  ls -l "${out_file}"
}

main "$@"
