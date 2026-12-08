"""Builds the river showcase: a steep forested valley with a river, a cascade and a waterfall.

    python3 -I tools/assets/fetch_river.py          # the CC0 assets, into .deps/assets/river
    python3 -I tools/assets/make_water_sounds.py
    tools/blender/run.sh build_river.py games/river

Writes games/river: scene.glb (the valley's ground, its rocks, and the templates the scene script
scatters as trees and ferns), the ground layers (terrains/valley.json, its splat picture and
textures), the sky picture, and scripts/river_paths.rb, the rivers' and the waterfall's points the
scene script lays the water along. The ground is shaped round those same points: a bed under the
water, banks that hold it, a cliff at the waterfall's lip and a steep hillside to the west.

Coordinates in this file are the engine's (Y up, -Z forward); Blender's are (x, -z, y).
"""

import math
import os
import random
import shutil
import struct
import sys
import zlib

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import scene_kit as kit  # noqa: E402

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ASSETS = os.path.join(REPO_ROOT, ".deps", "assets", "river")
SEED = 5

# --- The water: points of the middle of the surface, upstream first, and widths (meters) ---------
UPPER = [(-16.0, 13.9, -78.0), (-11.0, 13.7, -60.0), (-5.0, 13.4, -42.0), (-1.5, 13.15, -27.0),
         (0.0, 13.0, -16.0)]
UPPER_WIDTHS = [5.0, 5.0, 4.5, 4.0, 4.5]
LIP = UPPER[-1]
FOOT = (0.0, 6.0, -13.0)
FALL_WIDTH = 4.5
LOWER = [(0.5, 5.95, -8.5), (2.5, 5.7, 1.0), (2.0, 5.5, 7.0), (0.0, 4.1, 12.0),
         (-2.5, 3.8, 18.0), (-4.0, 3.5, 32.0), (-2.0, 3.2, 50.0), (3.0, 2.9, 78.0)]
LOWER_WIDTHS = [6.5, 5.5, 3.5, 3.5, 5.0, 6.0, 6.0, 6.0]
# The plunge basin the waterfall lands in, round with a few soft lobes, the lower river leaving it
# downstream. The scene script's Waterfall lays its water (basin:), whose rim has these lobes.
BASIN = FOOT                  # its middle, at the water's height
BASIN_RADIUS = 4.6
BASIN_LOBES = ((3.0, 0.12, 0.0), (5.0, 0.06, 1.3))  # lobes, depth (share of the radius), turn
BASIN_BANK = 0.4              # of the radius past the rim over which the bank rises
CLIFF_MIDDLE = 0.5       # of the way down the ledge: which river's water a place is by
CLIFF_Z = -16.0          # the ledge the waterfall leaves from runs across the valley here

# --- The ground -------------------------------------------------------------------------------
GROUND_MIN = (-70.0, -80.0)   # x, z
GROUND_MAX = (70.0, 80.0)
GROUND_STEP = 0.7             # meters between vertices
BED_DEPTH = 0.9               # meters of water over the bed
POOL_DEPTH = 1.8              # under the waterfall
POOL_RADIUS = 7.0
BANK_RISE = 0.6               # meters over the water where the bank meets the forest floor
BANK_EDGE = 0.42              # of the width from the middle where it has risen that far: the
                              # water's edges (and the skirts past them) lie in the bank
BED_SHARE = 0.2               # of the width from the middle that is all bed
WEST_RISE = 0.85              # meters up for each meter west of a bank (the steep side)
EAST_RISE = 0.3
RISE_POWER = 1.15
MOST_RISE = 48.0
CLIFF_SOFT_NEAR = 0.4         # meters over which the ledge steps down by the water
CLIFF_SOFT_FAR = 14.0         # and far from it, where the hill takes it
CLIFF_SOFT_REACH = 18.0       # meters from the water over which the ledge softens
BUMP_SIZE = 9.0               # meters across the ground's small bumps
BUMP_HEIGHT = 0.6

# --- The ground layers ------------------------------------------------------------------------
SPLAT_SIZE = 256
LAYERS = ["leaves", "rock", "pebbles", "moss", "wet", "wet_rock"]
ROCK_SLOPE = (34.0, 46.0)     # degrees: from all ground to all rock
PEBBLE_REACH = 0.8            # meters past the water's edge the stones reach
WET_REACH = 1.6               # and the ground stays dark and wet
BANK_GREEN = (1.2, 4.5)       # meters past the water's edge: the grassy, ferny bank
SPRAY_REACH = (4.0, 11.0)     # meters from the waterfall's foot: rock wet with spray
LIP_CLEARING = (10.0, 14.0)     # meters from the lip: grass, no firs, to keep the view of the lip open
MOSS_PATCH = 14.0             # meters across the mossy patches
TEXTURES = {"leaves": "forest_leaves_04", "rock": "cliff_side", "pebbles": "river_small_rocks",
            "moss": "forest_ground_04", "wet": "river_small_rocks", "wet_rock": "cliff_side"}
SKY = "forest_slope"

# --- Rocks in and by the water (x, z, scale, turn in degrees, sunk share) ------------------------
STREAM_ROCKS = [(1.2, -6.0, 0.9, 20.0, 0.55), (-1.8, -3.0, 0.7, 75.0, 0.5), (3.6, 3.0, 0.8, 140.0, 0.5),
                (1.0, 9.5, 1.1, 10.0, 0.45), (2.6, 10.8, 0.7, 200.0, 0.4), (-0.8, 11.5, 0.6, 300.0, 0.45),
                (-3.0, 16.0, 0.8, 50.0, 0.5), (-5.2, 26.0, 0.9, 100.0, 0.55), (-2.4, -19.5, 0.9, 30.0, 0.5),
                (-3.1, -14.0, 1.3, 160.0, 0.35), (3.4, -15.0, 1.4, 250.0, 0.35), (-3.0, -33.0, 0.8, 90.0, 0.5)]
# Scanned rock faces flanking the waterfall over the ledge's foot (x, z, height, turn in degrees).
CLIFF_FACES = [(-5.2, -16.4, 9.5, 8.0), (5.0, -16.6, 9.0, 172.0), (-9.5, -17.5, 8.0, 20.0),
               (9.8, -17.2, 8.5, 160.0), (-12.5, -13.0, 8.0, 60.0), (12.5, -13.5, 8.0, 120.0)]
CLIFF_FACE_SUNK = 1.0
CAMERA = ((2.5, 8.8, 3.0), (0.0, 9.0, -15.0))  # over the river below the basin, at the waterfall
LOG = (5.5, 6.0, -5.0, 30.0)  # x, y, z, turn: a dead trunk on the east bank
LOG_SUNK = 0.1                # of its height into the ground
LOG_LIFT = 0.1                # meters up again, so it lies on the bank


def to_blender(point):
    x, y, z = point
    return (x, -z, y)


# --- The rivers' curves, as the engine lays them (scene/flow_path.cpp) ---------------------------
DENSE_STEPS = 16
MONOTONE_LIMIT = 3.0


def hermite(t):
    t2, t3 = t * t, t * t * t
    return 2 * t3 - 3 * t2 + 1, t3 - 2 * t2 + t, 3 * t2 - 2 * t3, t3 - t2


def clamped(points, index):
    return points[max(0, min(index, len(points) - 1))]


def spline_direction(points, index):
    """Which way the curve runs at a point, as the engine's flow paths take it (scene/flow_path.cpp)."""
    after, before = clamped(points, index + 1), clamped(points, index - 1)
    run = [a - b for a, b in zip(after, before, strict=True)]
    size = math.sqrt(sum(v * v for v in run))
    return [v / size for v in run] if size > 0.0 else [0.0, 0.0, 0.0]


def piece_tangents(points, index):
    """The tangents of the piece from point `index` to the next: each end's direction, as long as it."""
    chord = math.dist(points[index], points[index + 1])
    return ([v * chord for v in spline_direction(points, index)],
            [v * chord for v in spline_direction(points, index + 1)])


def height_tangent(points, index):
    before = clamped(points, index)[1] - clamped(points, index - 1)[1]
    after = clamped(points, index + 1)[1] - clamped(points, index)[1]
    if index == 0:
        return after
    if index == len(points) - 1:
        return before
    if before * after <= 0.0:
        return 0.0
    limit = MONOTONE_LIMIT * min(abs(before), abs(after))
    return max(-limit, min(limit, (before + after) * 0.5))


def curve(points, widths):
    """The dense curve through the points: (x, y, z, width) every 1/16 of the way between two."""
    dense = []
    for i in range(len(points) - 1):
        a, b = points[i], points[i + 1]
        ta, tb = piece_tangents(points, i)
        ha, hb = height_tangent(points, i), height_tangent(points, i + 1)
        for step in range(DENSE_STEPS):
            t = step / DENSE_STEPS
            h = hermite(t)
            x = a[0] * h[0] + ta[0] * h[1] + b[0] * h[2] + tb[0] * h[3]
            z = a[2] * h[0] + ta[2] * h[1] + b[2] * h[2] + tb[2] * h[3]
            y = a[1] * h[0] + ha * h[1] + b[1] * h[2] + hb * h[3]
            dense.append((x, y, z, widths[i] + (widths[i + 1] - widths[i]) * t))
    dense.append((*points[-1], widths[-1]))
    return dense


def nearest(dense, x, z):
    """The distance across the ground to the curve, and its height, width and x there."""
    best = (1e9, 0.0, 1.0, 0.0)
    for (ax, ay, az, aw), (bx, by, bz, bw) in zip(dense, dense[1:], strict=False):
        dx, dz = bx - ax, bz - az
        span = dx * dx + dz * dz
        t = 0.0 if span <= 0.0 else max(0.0, min(1.0, ((x - ax) * dx + (z - az) * dz) / span))
        px, pz = ax + dx * t, az + dz * t
        distance = math.hypot(x - px, z - pz)
        if distance < best[0]:
            best = (distance, ay + (by - ay) * t, aw + (bw - aw) * t, px)
    return best


def smoothstep(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3.0 - 2.0 * t)


# --- The ground's shape -------------------------------------------------------------------------
def bumps(x, z):
    k = math.tau / BUMP_SIZE
    return BUMP_HEIGHT * (math.sin(x * k * 0.7 + 1.3) * math.sin(z * k * 0.9 + 0.4) +
                          0.5 * math.sin(x * k * 1.9 + z * k * 1.3))


def channel(distance, water, width, *, x, river_x, depth):
    """The ground across a river: its bed, a bank holding the water, then the hill."""
    bed = water - depth
    bank_from, bank_to = BED_SHARE * width, width * BANK_EDGE
    if distance <= bank_to:
        return bed + (depth + BANK_RISE) * smoothstep(bank_from, bank_to, distance)
    rise = WEST_RISE if x < river_x else EAST_RISE
    return water + BANK_RISE + min(MOST_RISE, rise * (distance - bank_to) ** RISE_POWER)


def depth_at(x, z):
    near_pool = math.hypot(x - FOOT[0], z - (FOOT[2] - 1.0))
    return BED_DEPTH + (POOL_DEPTH - BED_DEPTH) * (1.0 - smoothstep(POOL_RADIUS * 0.4, POOL_RADIUS, near_pool))


def basin_reach(angle):
    """How far the basin reaches from its middle at `angle` (radians from +x toward +z)."""
    return BASIN_RADIUS * (1.0 + sum(depth * math.sin(lobes * angle + turn) for lobes, depth, turn in BASIN_LOBES))


def basin_share(x, z):
    """How far out (x, z) is in the basin: 0 in its middle, 1 at its rim."""
    dx, dz = x - BASIN[0], z - BASIN[2]
    return math.hypot(dx, dz) / basin_reach(math.atan2(dz, dx))


def basin_floor(x, z):
    """The ground the basin carves: deep in its middle, rising past its rim into the bank."""
    out = basin_share(x, z)
    depth = POOL_DEPTH * (1.0 - smoothstep(0.45, 1.0, out))
    return BASIN[1] - depth + BANK_RISE * smoothstep(1.0, 1.0 + BASIN_BANK, out) + BANK_RISE * max(0.0, out - 1.0)


def in_basin_reach(x, z):
    return z > CLIFF_Z and basin_share(x, z) < 1.0 + BASIN_BANK * 2.0


def ground(x, z, upper, lower):
    """The ground's height at (x, z), and the distance to the water there and its width."""
    height, water = river_ground(x, z, upper, lower)
    if in_basin_reach(x, z):
        carved = min(height, basin_floor(x, z))
        fade = smoothstep(1.0 + BASIN_BANK, 1.0 + BASIN_BANK * 2.0, basin_share(x, z))
        height = carved + (height - carved) * fade  # into the rivers' ground with no step
    return height, water


def river_ground(x, z, upper, lower):
    """The ground the rivers shape, and the distance to their water there and its width."""
    du, yu, wu, xu = nearest(upper, x, z)
    dl, yl, wl, xl = nearest(lower, x, z)
    high = channel(du, yu, wu, x=x, river_x=xu, depth=BED_DEPTH)
    low = channel(dl, yl, wl, x=x, river_x=xl, depth=depth_at(x, z))
    soft = CLIFF_SOFT_NEAR + (CLIFF_SOFT_FAR - CLIFF_SOFT_NEAR) * smoothstep(0.0, CLIFF_SOFT_REACH, min(du, dl))
    share = smoothstep(CLIFF_Z - soft, CLIFF_Z + soft, z)
    river_near = min(du / wu, dl / wl)
    calm = smoothstep(0.6, 2.5, river_near)  # no bumps in the water
    height = high + (low - high) * share + bumps(x, z) * calm
    water = (du, wu) if share < CLIFF_MIDDLE else (dl, wl)
    return height, water


def grid():
    columns = int((GROUND_MAX[0] - GROUND_MIN[0]) / GROUND_STEP) + 1
    rows = int((GROUND_MAX[1] - GROUND_MIN[1]) / GROUND_STEP) + 1
    return columns, rows


def ground_mesh(upper, lower):
    columns, rows = grid()
    heights = {}
    vertices = []
    for row in range(rows):
        z = GROUND_MIN[1] + row * GROUND_STEP
        for column in range(columns):
            x = GROUND_MIN[0] + column * GROUND_STEP
            height, _ = ground(x, z, upper, lower)
            heights[(column, row)] = height
            vertices.append(to_blender((x, height, z)))
    faces = []
    for row in range(rows - 1):
        for column in range(columns - 1):
            a = row * columns + column
            faces.append((a, a + 1, a + columns + 1, a + columns))
    mesh = bpy.data.meshes.new("Valley")
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    for polygon in mesh.polygons:
        polygon.use_smooth = True
    return mesh, heights


# --- The ground layers' weights ------------------------------------------------------------------
def noise(x, z, size, seed):
    k = math.tau / size
    return 0.5 + 0.25 * (math.sin(x * k + seed) * math.sin(z * k * 1.3 + seed * 2.0) +
                         math.sin((x + z) * k * 0.6 + seed * 3.0))


def slope_at(x, z, upper, lower):
    step = GROUND_STEP
    hx = ground(x + step, z, upper, lower)[0] - ground(x - step, z, upper, lower)[0]
    hz = ground(x, z + step, upper, lower)[0] - ground(x, z - step, upper, lower)[0]
    return math.degrees(math.atan(math.hypot(hx, hz) / (2.0 * step)))


def past_water(x, z, upper, lower):
    """Meters from (x, z) to the nearest water's edge (negative under it): rivers or the basin."""
    _, (distance, width) = ground(x, z, upper, lower)
    edge = distance - width * 0.5
    if z > CLIFF_Z:
        out = basin_share(x, z)
        edge = min(edge, (out - 1.0) * BASIN_RADIUS)
    return edge


def weights_at(x, z, upper, lower):
    """Each layer's weight: stones under and by the water, dark and wet past them, a green bank,
    rock on the steep (wet near the waterfall), the forest floor everywhere else."""
    edge = past_water(x, z, upper, lower)
    steep = smoothstep(*ROCK_SLOPE, slope_at(x, z, upper, lower))
    spray = 1.0 - smoothstep(*SPRAY_REACH, math.hypot(x - FOOT[0], z - FOOT[2]))
    stones = (1.0 - smoothstep(PEBBLE_REACH * 0.5, PEBBLE_REACH, edge)) * (1.0 - steep)
    wet = smoothstep(-0.3, 0.1, edge) * (1.0 - smoothstep(WET_REACH * 0.6, WET_REACH, edge)) * (1.0 - steep)
    bank = smoothstep(BANK_GREEN[0], BANK_GREEN[0] + 0.6, edge) * (1.0 - smoothstep(*BANK_GREEN, edge))
    clearing = 1.0 - smoothstep(*LIP_CLEARING, math.hypot(x - LIP[0], z - LIP[2]))
    green = max(bank, clearing, smoothstep(0.45, 0.7, noise(x, z, MOSS_PATCH, 1.0))) * (1.0 - steep)
    raw = [0.0, steep * (1.0 - spray), stones * (1.0 - wet), green * (1.0 - stones) * (1.0 - wet), wet,
           steep * spray]
    raw[0] = max(0.0, 1.0 - sum(raw))
    total = sum(raw)
    return [w / total for w in raw]


def write_png(path, size, rows):
    """An RGBA PNG, `rows` of bytes (4 a texel), first row first."""
    raw = b"".join(b"\x00" + bytes(row) for row in rows)
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    with open(path, "wb") as file:
        file.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) +
                   chunk(b"IEND", b""))


def write_splat(folder, upper, lower):
    """The layers' weights: the first four in splat0's red, green, blue and alpha, the rest in splat1's."""
    first, second = [], []
    for row in range(SPLAT_SIZE):
        z = GROUND_MIN[1] + (GROUND_MAX[1] - GROUND_MIN[1]) * (row + 0.5) / SPLAT_SIZE
        line, more = [], []
        for column in range(SPLAT_SIZE):
            x = GROUND_MIN[0] + (GROUND_MAX[0] - GROUND_MIN[0]) * (column + 0.5) / SPLAT_SIZE
            weights = [int(round(255 * w)) for w in weights_at(x, z, upper, lower)]
            line += weights[:4]
            more += weights[4:] + [0] * (8 - len(weights))
        first.append(line)
        second.append(more)
    write_png(os.path.join(folder, "valley.splat0.png"), SPLAT_SIZE, first)
    write_png(os.path.join(folder, "valley.splat1.png"), SPLAT_SIZE, second)


def write_layers(out):
    terrains = os.path.join(out, "terrains")
    os.makedirs(terrains, exist_ok=True)
    layers = []
    for name in LAYERS:
        asset = TEXTURES[name]
        folder = os.path.join(out, "textures", asset)
        os.makedirs(folder, exist_ok=True)
        source = os.path.join(ASSETS, "textures", asset)
        files = {}
        for kind, suffix in (("albedo", "diff"), ("normal", "nor_gl"), ("height", "disp")):
            match = [f for f in os.listdir(source) if f"_{suffix}_" in f]
            if match:
                shutil.copy(os.path.join(source, match[0]), os.path.join(folder, match[0]))
                files[kind] = f"textures/{asset}/{match[0]}"
        layers.append({"name": name, **files, **LAYER_LOOKS[name]})
    import json
    with open(os.path.join(terrains, "valley.json"), "w") as file:
        json.dump({"splat_size": SPLAT_SIZE, "picture_size": 1024, "variation_size": 30, "layers": layers}, file,
                  indent=2)
        file.write("\n")
    return terrains


LAYER_LOOKS = {
    "leaves": {"tiling": 3.0, "variation": 0.35, "stochastic": True},
    "rock": {"tiling": 7.0, "sharpness": 0.7, "triplanar": True, "stochastic": True, "variation": 0.25},
    "pebbles": {"tiling": 2.2, "sharpness": 0.6, "stochastic": True, "variation": 0.2},
    "moss": {"tiling": 3.5, "variation": 0.3, "stochastic": True},
    "wet": {"tiling": 2.2, "sharpness": 0.6, "stochastic": True, "tint": [0.45, 0.45, 0.47],
            "roughness_scale": 0.35},
    "wet_rock": {"tiling": 7.0, "sharpness": 0.7, "triplanar": True, "stochastic": True,
                 "tint": [0.5, 0.5, 0.52], "roughness_scale": 0.4},
}


# --- Models ------------------------------------------------------------------------------------
def import_model(asset, ratio=None):
    """Imports a Poly Haven glTF; its mesh objects, joined, decimated to `ratio` of its triangles."""
    before = set(bpy.data.objects)
    path = os.path.join(ASSETS, "models", asset, f"{asset}_1k.gltf")
    bpy.ops.import_scene.gltf(filepath=path)
    meshes = [o for o in bpy.data.objects if o not in before and o.type == "MESH"]
    for obj in [o for o in bpy.data.objects if o not in before and o.type != "MESH"]:
        bpy.data.objects.remove(obj)
    bpy.ops.object.select_all(action="DESELECT")
    for obj in meshes:
        obj.parent = None
        obj.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.active_object
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    if ratio:
        decimate = obj.modifiers.new("Decimate", "DECIMATE")
        decimate.ratio = ratio
        bpy.ops.object.modifier_apply(modifier=decimate.name)
    return obj


def template(asset, name, ratio=None, scale=1.0, props=None):
    obj = import_model(asset, ratio)
    obj.name = name
    obj.scale = (scale, scale, scale)
    obj.location = (0.0, 0.0, -200.0)  # out of sight: scripts copy it
    obj["prefab"] = True
    for key, value in (props or {}).items():
        obj[key] = value
    return obj


def rock_at(source, name, placement, upper, lower):
    """A copy of `source` at placement (x, z, scale, turn in degrees, share sunk into the ground)."""
    x, z, scale, turn, sunk = placement
    rock = source.copy()
    bpy.context.collection.objects.link(rock)
    rock.name = name
    height, _ = ground(x, z, upper, lower)
    size = source.dimensions.z * scale
    rock.location = to_blender((x, height - size * sunk * 0.5, z))
    rock.rotation_euler = (0.0, 0.0, math.radians(turn))
    rock.scale = (scale, scale, scale)
    rock["prefab"] = False
    rock["collider"] = "mesh"
    return rock


# --- The scene ---------------------------------------------------------------------------------
def write_paths(out):
    def points(values):
        return "[\n" + ",\n".join(f"    Vector3[{x}, {y}, {z}]" for x, y, z in values) + "\n  ]"
    lines = ["# Written by tools/blender/build_river.py: the ground was shaped round these points.",
             "module RiverPaths",
             f"  UPPER = {points(UPPER)}.freeze",
             f"  UPPER_WIDTHS = {UPPER_WIDTHS}.freeze",
             f"  FALL = {points([LIP, FOOT])}.freeze",
             f"  FALL_WIDTH = {FALL_WIDTH}",
             f"  BASIN_RADIUS = {BASIN_RADIUS}",
             f"  LOWER = {points(LOWER)}.freeze",
             f"  LOWER_WIDTHS = {LOWER_WIDTHS}.freeze",
             "end", ""]
    with open(os.path.join(out, "scripts", "river_paths.rb"), "w") as file:
        file.write("\n".join(lines))


def environment():
    kit.empty("Environment", (0.0, 0.0, 0.0), props={
        "environment": True, "sky_image": SKY, "sky_rotation": 0.0, "ambient": 1.0,
        "shadows": 1.0, "shadow_cascades": 4, "shadow_distance": 120.0, "shadow_softness": 1.0,
        "ambient_occlusion": 1.0, "fog_density": 0.004, "fog_color": "#9fb3c0", "bloom": 0.15,
        "aerial_perspective": 1.0, "exposure": 1.0, "antialias": "temporal", "wind": 0.3})


def cliff_face(source, name, placement):
    """A scanned rock face standing at (x, z) on the ledge's foot, `height` meters tall, turned."""
    x, z, height, turn = placement
    rock = source.copy()
    bpy.context.collection.objects.link(rock)
    rock.name = name
    scale = height / max(source.dimensions.z, 0.01)
    rock.scale = (scale, scale, scale)
    rock.rotation_euler = (0.0, 0.0, math.radians(turn))
    rock.location = to_blender((x, BASIN[1] - CLIFF_FACE_SUNK, z))
    rock["prefab"] = False
    rock["collider"] = "mesh"
    return rock


def place_rocks(boulder, log, upper, lower):
    for index, placement in enumerate(STREAM_ROCKS):
        rock_at(boulder, f"StreamRock{index}", placement, upper, lower)
    lying = rock_at(log, "BankLog", (LOG[0], LOG[2], 1.0, LOG[3], LOG_SUNK), upper, lower)
    lying.location.z += LOG_LIFT


def furnish(upper, lower):
    """The templates the scene script scatters, the rocks in and by the water, the rock faces round
    the waterfall."""
    boulder = template("boulder_01", "Boulder", ratio=0.12)
    template("namaqualand_boulder_02", "FlatBoulder", ratio=0.1)
    template("fir_sapling", "Fir", ratio=0.3, scale=6.0)
    template("fern_02", "Fern", scale=1.4)
    log = template("dead_tree_trunk", "Log", ratio=0.15)
    template("grass_medium_02", "Grass")
    template("shrub_02", "Shrub", ratio=0.6)
    template("rock_moss_set_01", "MossyStones", ratio=0.15)
    face = template("rock_face_01", "CliffFace", ratio=0.12)
    place_rocks(boulder, log, upper, lower)
    for index, placement in enumerate(CLIFF_FACES):
        cliff_face(face, f"CliffFace{index}", placement)


def build(out):
    random.seed(SEED)
    kit.reset_scene()
    upper, lower = curve(UPPER, UPPER_WIDTHS), curve(LOWER, LOWER_WIDTHS)
    mesh, _ = ground_mesh(upper, lower)
    valley = bpy.data.objects.new("Valley", mesh)
    bpy.context.collection.objects.link(valley)
    valley.data.materials.append(kit.material("ValleyGround", (0.5, 0.5, 0.5), roughness=0.9))
    valley["terrain_layers"] = "valley"
    valley["collider"] = "mesh"
    furnish(upper, lower)
    kit.camera("Camera", to_blender(CAMERA[0]), to_blender(CAMERA[1]))
    kit.sun("Sun", to_blender((30.0, 60.0, 20.0)), to_blender((0.0, 0.0, 0.0)), strength=4.0)
    environment()
    os.makedirs(os.path.join(out, "images"), exist_ok=True)
    os.makedirs(os.path.join(out, "scripts"), exist_ok=True)
    shutil.copy(os.path.join(ASSETS, "hdri", f"{SKY}_1k.hdr"), os.path.join(out, "images", f"{SKY}.hdr"))
    terrains = write_layers(out)
    write_splat(terrains, upper, lower)
    write_paths(out)
    kit.export_glb(os.path.join(out, "scene.glb"))


build(kit.output_path_from_argv(os.path.join(REPO_ROOT, "games", "river")))
