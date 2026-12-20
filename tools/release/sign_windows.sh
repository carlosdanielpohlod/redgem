#!/usr/bin/env bash
# Signs Windows programs (Authenticode, SHA-256, timestamped) where they are packed, on Linux,
# with jsign (fetch_jsign.sh pins it). The Windows download, its installer and the Windows
# player the Linux download carries are signed through here (package.sh).
#   bash tools/release/sign_windows.sh program.exe [more.exe...]
#
# Signing is off until WINDOWS_SIGNING_STORETYPE is set: without it the programs go out
# unsigned, as they always have, and this says so and succeeds. With it, jsign is told where
# the key is; which accounts and secrets each choice needs is docs/release-signing.md.
#   WINDOWS_SIGNING_STORETYPE        jsign's keystore type: PKCS12 (a .pfx file),
#                                    TRUSTEDSIGNING (Azure Artifact Signing), ESIGNER
#                                    (SSL.com eSigner), CERTUMCLOUD (Certum in the cloud),
#                                    or any other jsign takes
#   WINDOWS_SIGNING_KEYSTORE         the keystore's name or endpoint (the Azure endpoint host,
#                                    Certum's card number, ...); not needed for ESIGNER
#   WINDOWS_SIGNING_KEYSTORE_BASE64  for PKCS12: the .pfx file itself, base64
#   WINDOWS_SIGNING_STOREPASS        jsign's storepass: the .pfx password, or the cloud
#                                    service's credentials in its own form
#                                    (docs/release-signing.md)
#   WINDOWS_SIGNING_KEYPASS          jsign's keypass, when the service asks one (eSigner's
#                                    TOTP secret)
#   WINDOWS_SIGNING_ALIAS            the certificate's alias (Azure: <account>/<profile>;
#                                    eSigner: the credential id)
#   WINDOWS_SIGNING_TSAURL           the timestamp server (DigiCert's by default;
#                                    "none" signs with no timestamp)
# Passwords reach jsign through the environment (its env: prefix), never on a command line.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
APP_NAME="RedGem"
APP_URL="https://github.com/carlosdanielpohlod/redgem"
DEFAULT_TSAURL="http://timestamp.digicert.com"
NO_TIMESTAMP="none"

main() {
  local jar keystore args=()
  if [[ $# -eq 0 ]]; then
    echo "usage: sign_windows.sh program.exe [more.exe...]" >&2
    exit 1
  fi
  if [[ -z "${WINDOWS_SIGNING_STORETYPE:-}" ]]; then
    # (In the workflow this is an annotation on the run; by hand, a plain line.)
    if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
      echo "::warning::WINDOWS_SIGNING_STORETYPE is not set: the Windows programs go out unsigned (docs/release-signing.md)."
    else
      echo "WINDOWS_SIGNING_STORETYPE is not set: the Windows programs go out unsigned (docs/release-signing.md)."
    fi
    return
  fi
  command -v java > /dev/null || {
    echo "signing the Windows programs needs java (jsign runs on it)" >&2
    exit 1
  }
  jar="$(bash "${REPO_ROOT}/tools/release/fetch_jsign.sh")"
  args=(--storetype "${WINDOWS_SIGNING_STORETYPE}" --alg SHA-256
    --name "${APP_NAME}" --url "${APP_URL}")
  keystore="${WINDOWS_SIGNING_KEYSTORE:-}"
  if [[ "${WINDOWS_SIGNING_STORETYPE}" == "PKCS12" && -n "${WINDOWS_SIGNING_KEYSTORE_BASE64:-}" ]]; then
    # (A global: the trap runs after main has returned.)
    KEYSTORE_FILE="$(mktemp "${TMPDIR:-/tmp}/redgem-signing.XXXXXX.pfx")"
    trap 'rm -f "${KEYSTORE_FILE}"' EXIT
    base64 --decode <<<"${WINDOWS_SIGNING_KEYSTORE_BASE64}" > "${KEYSTORE_FILE}"
    keystore="${KEYSTORE_FILE}"
  fi
  if [[ -n "${keystore}" ]]; then args+=(--keystore "${keystore}"); fi
  if [[ -n "${WINDOWS_SIGNING_STOREPASS:-}" ]]; then
    args+=(--storepass "env:WINDOWS_SIGNING_STOREPASS")
  fi
  if [[ -n "${WINDOWS_SIGNING_KEYPASS:-}" ]]; then
    args+=(--keypass "env:WINDOWS_SIGNING_KEYPASS")
  fi
  if [[ -n "${WINDOWS_SIGNING_ALIAS:-}" ]]; then args+=(--alias "${WINDOWS_SIGNING_ALIAS}"); fi
  if [[ "${WINDOWS_SIGNING_TSAURL:-${DEFAULT_TSAURL}}" != "${NO_TIMESTAMP}" ]]; then
    args+=(--tsaurl "${WINDOWS_SIGNING_TSAURL:-${DEFAULT_TSAURL}}" --tsmode RFC3161)
  fi
  echo "Signing $* (${WINDOWS_SIGNING_STORETYPE})..."
  java -jar "${jar}" "${args[@]}" "$@"
  # jsign has no verify command yet: what was signed is verified where Windows itself reads
  # it (the release workflow's Windows check, when signing is set up) and in the packaging
  # workflow, with osslsigncode against the test certificate.
}

main "$@"
