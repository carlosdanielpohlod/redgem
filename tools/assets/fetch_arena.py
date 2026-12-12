"""Downloads the sources of the fps arena demo into .deps/assets/arena (not committed):
tools/blender/build_arena.py reads them from there and writes games/arena. The template's clips
and sounds come from tools/assets/fetch_fps.sh.

    python3 -I tools/assets/fetch_arena.py

Sources, all CC0 (no attribution required): Poly Haven (https://polyhaven.com) for the yard, its
props and sky; MakeHuman's CC0 asset packs (https://static.makehumancommunity.org) for the
soldiers' bodies, skin and clothes; OpenGameArt (https://opengameart.org) for the AKM by
LonesomeDucky and the shot by kurt. The soldiers are made with MPFB, MakeHuman's Blender add-on
(GPL; only run at build time, its output is CC0), from the Blender extensions platform.
"""

import hashlib
import json
import os
import sys
import urllib.request
import zipfile

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEST = os.path.join(REPO_ROOT, ".deps", "assets", "arena")
HEADERS = {"User-Agent": "redgem-asset-fetch/1.0"}  # Poly Haven refuses Python's default one
POLYHAVEN_API = "https://api.polyhaven.com/files/{}"
HDRI_URL = "https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/{res}/{id}_{res}.hdr"
TEXTURE_MAPS = {"Diffuse": "diff", "nor_gl": "nor_gl", "arm": "arm"}  # API name -> file name part:
# color, OpenGL normal, AO/roughness/metal
TIMEOUT_SECONDS = 300

HDRIS = {"qwantani_late_afternoon_puresky": "2k"}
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
    "fire_hydrant": "1k",
    "water_manhole_cover": "1k",
    "barrel_stove": "1k",
    "rusted_wheel_rim_01": "1k",
    "utility_box_02": "1k",
    "propane_tank": "1k",
    "portable_generator": "1k",
    "security_light": "1k",
    "rollershutter_window_02": "1k",
    "hand_truck": "1k",
}
TEXTURES = {  # the yard: its floor, its walls, and the concrete of its low walls
    "asphalt_02": "2k",
    "red_brick_03": "2k",
    "concrete_wall_008": "2k",
}
MAKEHUMAN_PACKS = ("makehuman_system_assets", "shirts01", "pants01", "hats02", "shoes01", "gloves01")  # body, clothes
MAKEHUMAN_PACK_URL = "https://files.makehumancommunity.org/asset_packs/{0}/{0}_cc0.zip"
MPFB_SHA256 = "c075b3e9b94b8e5556a5f03f4653602d02ea306de08126e8f55ed6dee28a2dad"
MPFB_URL = f"https://extensions.blender.org/download/sha256:{MPFB_SHA256}/add-on-mpfb-v2.0.18.zip"
OPENGAMEART = "https://opengameart.org/sites/default/files/"
PARTIAL = ".part"  # a download being written
FILES = {  # path under DEST -> where it comes from
    "akm/akm54.blend": OPENGAMEART + "akm54.blend",
    "sounds/rifle_shots.wav": OPENGAMEART + "Unkown.wav",
    "makehuman/mpfb.zip": MPFB_URL,
}


def fetch(url):
    request = urllib.request.Request(url, headers=HEADERS)
    with urllib.request.urlopen(request, timeout=TIMEOUT_SECONDS) as response:
        return response.read()


def save(path, data):
    """Writes the file whole or not at all: a download cut short is fetched again next time."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + PARTIAL, "wb") as file:
        file.write(data)
    os.replace(path + PARTIAL, path)


def fetch_hdri(asset_id, res):
    path = os.path.join(DEST, "hdri", f"{asset_id}_{res}.hdr")
    if not os.path.exists(path):
        save(path, fetch(HDRI_URL.format(id=asset_id, res=res)))


def fetch_model(asset_id, res):
    """Poly Haven glTF: the .gltf plus every file it includes, at their relative paths."""
    folder = os.path.join(DEST, "models", asset_id)
    gltf_path = os.path.join(folder, f"{asset_id}_{res}.gltf")
    if os.path.exists(gltf_path):
        return
    entry = json.loads(fetch(POLYHAVEN_API.format(asset_id)))["gltf"][res]["gltf"]
    for relative, include in entry.get("include", {}).items():
        save(os.path.join(folder, relative), fetch(include["url"]))
    save(gltf_path, fetch(entry["url"]))


def texture_path(asset_id, kind, res):
    return os.path.join(DEST, "textures", asset_id, f"{asset_id}_{kind}_{res}.jpg")


def fetch_texture(asset_id, res):
    missing = {name: kind for name, kind in TEXTURE_MAPS.items()
               if not os.path.exists(texture_path(asset_id, kind, res))}
    if not missing:
        return
    files = json.loads(fetch(POLYHAVEN_API.format(asset_id)))
    for map_name, kind in missing.items():
        image = files.get(map_name, {}).get(res, {}).get("jpg")
        if image is None:
            raise SystemExit(f"Poly Haven has no {res} jpg {map_name} map for {asset_id}")
        save(texture_path(asset_id, kind, res), fetch(image["url"]))


def fetch_file(relative, url):
    path = os.path.join(DEST, relative)
    if not os.path.exists(path):
        save(path, checked(url, fetch(url)))


def checked(url, data):
    """The add-on Blender will run must be the very one published (its URL names its sha256)."""
    if url == MPFB_URL and hashlib.sha256(data).hexdigest() != MPFB_SHA256:
        sys.exit(f"{url}: the download is not the published add-on")
    return data


def fetch_pack(pack, _=None):
    """A MakeHuman asset pack, unpacked into makehuman/data (its clothes/, skins/ ... folders)."""
    marker = os.path.join(DEST, "makehuman", "packs", f"{pack}.done")
    if os.path.exists(marker):
        return
    archive = os.path.join(DEST, "makehuman", "packs", f"{pack}_cc0.zip")
    save(archive, fetch(MAKEHUMAN_PACK_URL.format(pack)))
    with zipfile.ZipFile(archive) as packed:
        packed.extractall(os.path.join(DEST, "makehuman", "data"))
    os.remove(archive)
    save(marker, b"")


def main():
    steps = ([(fetch_hdri, k, v) for k, v in HDRIS.items()] + [(fetch_model, k, v) for k, v in MODELS.items()] +
             [(fetch_texture, k, v) for k, v in TEXTURES.items()] + [(fetch_file, k, v) for k, v in FILES.items()] +
             [(fetch_pack, pack, "cc0") for pack in MAKEHUMAN_PACKS])
    for function, asset_id, res in steps:
        print(f"{function.__name__}: {asset_id} ({res})", flush=True)
        function(asset_id, res)
    print(f"assets ready in {DEST}")


if __name__ == "__main__":
    sys.exit(main())
