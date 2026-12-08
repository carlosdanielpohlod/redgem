"""Downloads the CC0 assets of the river showcase into .deps/assets/river (not committed):
tools/blender/build_river.py reads them from there and writes games/river.

    python3 -I tools/assets/fetch_river.py

Sources (all CC0, no attribution required): Poly Haven, https://polyhaven.com
"""

import json
import os
import sys
import urllib.request

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEST = os.path.join(REPO_ROOT, ".deps", "assets", "river")
HEADERS = {"User-Agent": "redgem-asset-fetch/1.0"}  # Poly Haven refuses Python's default one
POLYHAVEN_API = "https://api.polyhaven.com/files/{}"
HDRI_URL = "https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/{res}/{id}_{res}.hdr"
TEXTURE_MAPS = ("Diffuse", "nor_gl", "arm", "Displacement")  # color, OpenGL normal, AO/rough/metal, height
TIMEOUT_SECONDS = 300

HDRIS = {"forest_slope": "1k"}
MODELS = {  # Poly Haven model id -> glTF resolution
    "fir_sapling": "1k",
    "fern_02": "1k",
    "boulder_01": "1k",
    "namaqualand_boulder_02": "1k",
    "dead_tree_trunk": "1k",
    "rock_face_01": "1k",       # scanned cliff faces round the waterfall
    "rock_moss_set_01": "1k",   # mossy stones along the banks
    "grass_medium_02": "1k",    # bank grass
    "shrub_02": "1k",           # bank shrubs
}
TEXTURES = {  # the ground layers: forest floor, cliff rock, stones for the bed and banks
    "forest_ground_04": "1k",
    "forest_leaves_04": "1k",
    "cliff_side": "1k",
    "river_small_rocks": "1k",
}


def fetch(url):
    request = urllib.request.Request(url, headers=HEADERS)
    with urllib.request.urlopen(request, timeout=TIMEOUT_SECONDS) as response:
        return response.read()


def save(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as file:
        file.write(data)


def fetch_hdri(asset_id, res):
    path = os.path.join(DEST, "hdri", f"{asset_id}_{res}.hdr")
    if not os.path.exists(path):
        save(path, fetch(HDRI_URL.format(id=asset_id, res=res)))


def fetch_model(asset_id, res):
    """Poly Haven glTF: the .gltf plus every file it includes, at their relative paths."""
    folder = os.path.join(DEST, "models", asset_id)
    entry = json.loads(fetch(POLYHAVEN_API.format(asset_id)))["gltf"][res]["gltf"]
    gltf_path = os.path.join(folder, os.path.basename(entry["url"]))
    if os.path.exists(gltf_path):
        return
    for relative, include in entry.get("include", {}).items():
        save(os.path.join(folder, relative), fetch(include["url"]))
    save(gltf_path, fetch(entry["url"]))


def fetch_texture(asset_id, res):
    folder = os.path.join(DEST, "textures", asset_id)
    files = json.loads(fetch(POLYHAVEN_API.format(asset_id)))
    for map_name in TEXTURE_MAPS:
        image = files.get(map_name, {}).get(res, {}).get("jpg")
        path = image and os.path.join(folder, os.path.basename(image["url"]))
        if path and not os.path.exists(path):
            save(path, fetch(image["url"]))


def main():
    steps = ([(fetch_hdri, k, v) for k, v in HDRIS.items()] + [(fetch_model, k, v) for k, v in MODELS.items()] +
             [(fetch_texture, k, v) for k, v in TEXTURES.items()])
    for function, asset_id, res in steps:
        print(f"{function.__name__}: {asset_id} ({res})", flush=True)
        function(asset_id, res)
    print(f"assets ready in {DEST}")


if __name__ == "__main__":
    sys.exit(main())
