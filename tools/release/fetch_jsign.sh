#!/usr/bin/env bash
# Downloads jsign (https://ebourg.github.io/jsign/), what signs the Windows programs on Linux
# (sign_windows.sh), into .deps/jsign, pinned by version and checksum. Prints where the jar is.
# A file whose checksum is not the pinned one is never kept.
#   bash tools/release/fetch_jsign.sh
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DEST="${REPO_ROOT}/.deps/jsign"
JSIGN_VERSION="7.7"
JSIGN_SHA256="61045bff112a523422fc0a8aa90b45c3606666608ad07b180809adc25dea4db1"
JSIGN_URL="https://github.com/ebourg/jsign/releases/download/${JSIGN_VERSION}/jsign-${JSIGN_VERSION}.jar"
JSIGN_JAR="jsign-${JSIGN_VERSION}.jar"

has_checksum() { [[ -f "$1" ]] && echo "$2  $1" | sha256sum --check --status -; }

main() {
  local partial
  mkdir -p "${DEST}"
  if ! has_checksum "${DEST}/${JSIGN_JAR}" "${JSIGN_SHA256}"; then
    partial="$(mktemp "${DEST}/.${JSIGN_JAR}.XXXXXX")"
    echo "Downloading ${JSIGN_URL}..." >&2
    curl -fsSL --retry 3 -o "${partial}" "${JSIGN_URL}"
    if ! has_checksum "${partial}" "${JSIGN_SHA256}"; then
      rm -f "${partial}"
      echo "${JSIGN_URL}: not the file pinned (sha256 ${JSIGN_SHA256})" >&2
      exit 1
    fi
    mv "${partial}" "${DEST}/${JSIGN_JAR}"
  fi
  echo "${DEST}/${JSIGN_JAR}"
}

main "$@"
