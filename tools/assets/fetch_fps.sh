#!/usr/bin/env bash
# Downloads the CC0 sources of the fps template into .deps/assets (not committed): Kenney's
# animated characters, blaster kit, sci-fi and impact sounds (https://kenney.nl), and Poly Haven's concrete and metal
# textures (https://polyhaven.com). All are Creative Commons Zero (public domain).
#   tools/assets/fetch_fps.sh && tools/blender/run.sh build_fps.py templates/fps
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ASSETS_DIR="${REPO_ROOT}/.deps/assets"
AGENT="redgem-asset-fetch"
KENNEY="https://kenney.nl"
POLY_HAVEN="https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k"

# Kenney's packs by the name of their page; a download asks the page for a fresh signed link.
KENNEY_PACKS=(animated-characters-protagonists blaster-kit sci-fi-sounds impact-sounds)
TEXTURES=(concrete_floor_worn_001 painted_concrete_02 concrete_wall_008 rusty_metal_02)
MAPS=(diff nor_gl)

kenney_link() {
  local page=$1 cookies=$2 id
  id="$(printf 'assets/%s' "${page}" | od -An -tx1 | tr -d ' \n')"
  curl -sSf -A "${AGENT}" -c "${cookies}" "${KENNEY}/assets/${page}" -o /dev/null
  curl -sSf -A "${AGENT}" -b "${cookies}" -H "Referer: ${KENNEY}/assets/${page}" "${KENNEY}/download-link/${id}" |
    python3 -I -c 'import json, sys; print(json.load(sys.stdin)["url"])'
}

fetch_kenney() {
  local page=$1 target="${ASSETS_DIR}/$1" archive cookies
  if [[ -f "${target}/License.txt" ]]; then echo "${page}: already present"; return; fi
  archive="$(mktemp --suffix=.zip)"; cookies="$(mktemp)"
  curl -sSfL -A "${AGENT}" -b "${cookies}" -o "${archive}" "$(kenney_link "${page}" "${cookies}")"
  rm -rf "${target}"; mkdir -p "${target}"
  unzip -q "${archive}" -d "${target}"
  rm -f "${archive}" "${cookies}"
  grep -q "CC0" "${target}/License.txt" || { echo "${page}: unexpected license" >&2; exit 1; }
  echo "${page}: downloaded"
}

fetch_texture() {
  local name=$1 target="${ASSETS_DIR}/polyhaven/$1" map
  mkdir -p "${target}"
  for map in "${MAPS[@]}"; do
    local file="${name}_${map}_1k.jpg"
    [[ -f "${target}/${file}" ]] || curl -sSfL -A "${AGENT}" -o "${target}/${file}" "${POLY_HAVEN}/${name}/${file}"
  done
  echo "${name}: present"
}

mkdir -p "${ASSETS_DIR}"
for pack in "${KENNEY_PACKS[@]}"; do fetch_kenney "${pack}"; done
for texture in "${TEXTURES[@]}"; do fetch_texture "${texture}"; done
