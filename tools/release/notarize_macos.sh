#!/usr/bin/env bash
# Notarizes the Mac download: sends it to Apple's notary service, which scans the signed app
# and issues the ticket Gatekeeper asks for, and staples the ticket to the disk image (a zip
# cannot hold one; the app in it is the same signed app, so its ticket is found online).
#   bash tools/release/notarize_macos.sh redgem-macos-arm64.dmg redgem-macos-arm64.zip
#
# Notarization is off until its three secrets are set: without them this says so and
# succeeds, and the download goes out as it always has. With only some of them set it fails,
# because half a setup silently shipping unnotarized is worse than a red run. Which account
# and key they come from is docs/release-signing.md.
#   MACOS_NOTARY_KEY_ID         the App Store Connect API key's id
#   MACOS_NOTARY_ISSUER_ID      the issuer id above the keys in App Store Connect
#   MACOS_NOTARY_KEY_P8_BASE64  the key file (AuthKey_<id>.p8) itself, base64
# The app must already be signed with a Developer ID identity and the hardened runtime
# (package_macos.sh, with MACOS_SIGNING_IDENTITY set): Apple refuses anything else.
set -euo pipefail

main() {
  local file key_file
  if [[ $# -eq 0 ]]; then
    echo "usage: notarize_macos.sh <download.dmg> [more...]" >&2
    exit 1
  fi
  if [[ -z "${MACOS_NOTARY_KEY_ID:-}" && -z "${MACOS_NOTARY_ISSUER_ID:-}" &&
    -z "${MACOS_NOTARY_KEY_P8_BASE64:-}" ]]; then
    if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
      echo "::warning::No MACOS_NOTARY_* secrets: the Mac download is not notarized (docs/release-signing.md)."
    else
      echo "No MACOS_NOTARY_* secrets: the Mac download is not notarized (docs/release-signing.md)."
    fi
    return
  fi
  if [[ -z "${MACOS_NOTARY_KEY_ID:-}" || -z "${MACOS_NOTARY_ISSUER_ID:-}" ||
    -z "${MACOS_NOTARY_KEY_P8_BASE64:-}" ]]; then
    echo "notarization is half set up: MACOS_NOTARY_KEY_ID, MACOS_NOTARY_ISSUER_ID and" >&2
    echo "MACOS_NOTARY_KEY_P8_BASE64 must all be set, or none (docs/release-signing.md)" >&2
    exit 1
  fi
  # (A global: the trap runs after main has returned.)
  KEY_FILE="$(mktemp "${TMPDIR:-/tmp}/redgem-notary.XXXXXX.p8")"
  trap 'rm -f "${KEY_FILE}"' EXIT
  base64 --decode <<<"${MACOS_NOTARY_KEY_P8_BASE64}" > "${KEY_FILE}"
  key_file="${KEY_FILE}"
  for file in "$@"; do
    echo "Notarizing ${file}..."
    xcrun notarytool submit "${file}" --key "${key_file}" \
      --key-id "${MACOS_NOTARY_KEY_ID}" --issuer "${MACOS_NOTARY_ISSUER_ID}" --wait
    case "${file}" in
      *.dmg)
        xcrun stapler staple "${file}"
        xcrun stapler validate "${file}"
        ;;
    esac
  done
}

main "$@"
