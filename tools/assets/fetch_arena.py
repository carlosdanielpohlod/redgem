"""Downloads the CC0 assets of the fps arena demo into .deps/assets/arena (not committed):
tools/blender/build_arena.py reads them from there and writes games/arena. The soldiers, blasters
and sounds are the fps template's (tools/assets/fetch_fps.sh).

    python3 -I tools/assets/fetch_arena.py

Sources (all CC0, no attribution required): Poly Haven, https://polyhaven.com
"""

import json
import os
import sys
import urllib.request

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEST = os.path.join(REPO_ROOT, ".deps", "assets", "arena")
HEADERS = {"User-Agent": "redgem-asset-fetch/1.0"}  # Poly Haven refuses Python's default one
POLYHAVEN_API = "https://api.polyhaven.com/files/{}"
HDRI_URL = "https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/{res}/{id}_{res}.hdr"
TEXTURE_MAPS = ("Diffuse", "nor_gl", "arm")  # color, OpenGL normal, AO/roughness/metal
TIMEOUT_SECONDS = 300

HDRIS = {"kloofendal_48d_partly_cloudy_puresky": "2k"}
MODELS = {  # Poly Haven model id -> glTF resolution
    "concrete_road_barrier": "1k",
    "concrete_road_barrier_02": "1k",
    "covered_car": "1k",
    "Barrel_01": "1k",
    "barrel_03": "1k",
    "metal_trash_can": "1k",
    "utility_box_01": "1k",
    "old_tyre": "1k",
    "plastic_crate_03": "1k",
    "cardboard_box_01": "1k",
    "street_lamp_01": "1k",
    "rollershutter_door": "1k",
    "exterior_aircon_unit": "1k",
}
TEXTURES = {  # the yard: its floor, its walls, and the concrete of its low walls
    "asphalt_02": "2k",
    "red_brick_03": "2k",
    "concrete_wall_008": "2k",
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
