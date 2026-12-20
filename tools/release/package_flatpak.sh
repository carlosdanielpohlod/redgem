#!/usr/bin/env bash
# Packs the Linux download's files as a Flatpak bundle, from the tarball's unpacked folder:
# the same editor, tools, players and demos, in the freedesktop runtime's sandbox
# (flatpak/io.github.carlosdanielpohlod.redgem.yml says what it may reach).
#   bash tools/release/package_flatpak.sh <unpacked redgem folder> <bundle.flatpak>
# Needs flatpak and flatpak-builder. The runtime and SDK are fetched from Flathub when they
# are not installed yet, and the bundle names Flathub as where its runtime comes from, so
# `flatpak install --user redgem-linux-x86_64.flatpak` brings the runtime with it.
set -euo pipefail

# shellcheck source=tools/release/release_files.sh
source "$(dirname "${BASH_SOURCE[0]}")/release_files.sh"

FLATPAK_DIR="${REPO_ROOT}/tools/release/flatpak"
MANIFEST="${FLATPAK_APP_ID}.yml"
FLATHUB_REPO="https://dl.flathub.org/repo/flathub.flatpakrepo"

main() {
  local payload="${1:?usage: package_flatpak.sh <unpacked redgem folder> <bundle.flatpak>}"
  local bundle="${2:?usage: package_flatpak.sh <unpacked redgem folder> <bundle.flatpak>}"
  local program stage
  if ! command -v flatpak > /dev/null || ! command -v flatpak-builder > /dev/null; then
    echo "making the Flatpak bundle needs flatpak and flatpak-builder" >&2
    exit 1
  fi
  for program in "${PROGRAMS[@]}"; do need "${payload}/bin/${program}"; done
  # (A global: the trap runs after main has returned.)
  WORK_DIR="$(mktemp -d)"
  trap 'rm -rf "${WORK_DIR}"' EXIT
  stage="${WORK_DIR}/stage"
  mkdir -p "${stage}/payload"
  cp -a "${payload}/." "${stage}/payload/"
  cp "${FLATPAK_DIR}/${MANIFEST}" "${FLATPAK_DIR}/redgem.sh" \
    "${FLATPAK_DIR}/${FLATPAK_APP_ID}.desktop" \
    "${FLATPAK_DIR}/${FLATPAK_APP_ID}.metainfo.xml" "${stage}/"
  cp "${REPO_ROOT}/branding/redgem-mark.svg" "${stage}/${FLATPAK_APP_ID}.svg"
  flatpak remote-add --user --if-not-exists flathub "${FLATHUB_REPO}"
  flatpak-builder --user --install-deps-from=flathub --force-clean \
    --state-dir="${WORK_DIR}/state" --repo="${WORK_DIR}/repo" \
    "${WORK_DIR}/build" "${stage}/${MANIFEST}"
  mkdir -p "$(dirname "${bundle}")"
  flatpak build-bundle --runtime-repo="${FLATHUB_REPO}" \
    "${WORK_DIR}/repo" "${bundle}" "${FLATPAK_APP_ID}"
  ls -l "${bundle}"
}

main "$@"
