"""Builds the fps arena demo: the fps template's game (its scripts, soldiers, bot and rounds) in a
back lot of scanned CC0 props, brick walls and asphalt under an open sky, to play and to look at.

    tools/assets/fetch_fps.sh                      # the soldiers, blasters and sounds
    python3 -I tools/assets/fetch_arena.py         # the props, textures and sky, into .deps/assets/arena
    tools/blender/run.sh build_arena.py games/arena

It writes games/arena: the scene, the soldier prefabs, the sky, and the template's game.json,
scripts, texts, sounds and tests (none of it committed but CREDITS.md). Everything here is CC0
(see games/arena/CREDITS.md).
"""

import json
import math
import os
import shutil
import sys
import wave

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import arena_dressing as dressing  # noqa: E402
import arena_soldier as soldier  # noqa: E402
import build_fps as fps  # noqa: E402
import scene_kit as kit  # noqa: E402

ARENA_ASSETS = os.path.join(fps.ASSETS, "arena")
TEMPLATE = os.path.join(fps.REPO_ROOT, "templates", "fps")
TEMPLATE_COPIES = ("scripts", "locales", "tests")   # what the game takes from the template as it is
GAME_SETTINGS = {"studio": "RedGem Demos", "title": "Arena"}
SKY = "qwantani_late_afternoon_puresky"
SKY_RESOLUTION = "2k"
TEXTURE_RESOLUTION = "2k"
MODEL_RESOLUTION = "1k"

# --- The yard: the template's size (its spawns and tests hold), its walls taller -----------------
HALF_YARD = fps.HALF_YARD
WALL_HEIGHT = 5.0
WALL_THICKNESS = 0.5
FLOOR_THICKNESS = 0.4
FLOOR_TILE = 4.0           # meters an asphalt repeat covers
WALL_TILE = 2.5            # ... a brick one
COPING_HEIGHT = 0.25       # the concrete band along the walls' top
COPING_OVERHANG = 0.08
HALF = 0.5

# Scanned props, as (model, x, y, heading in degrees, height above the floor, collides), on the red
# half; the blue half is the same turned half a turn about the middle. (Blender axes: y is the
# engine's -z.) The lines between the spawns (x = ±3, and across the middle), where the bot walks,
# stay clear of them. A copy is named model + index here + A (red) or B (blue): tests find them so.
PROPS = [
    ("covered_car", 7.0, 0.5, 10.0, 0.0, True),
    ("concrete_road_barrier", -6.0, -4.0, 0.0, 0.0, True),
    ("concrete_road_barrier", -4.4, -4.0, 0.0, 0.0, True),
    ("concrete_road_barrier", 9.5, -8.0, 90.0, 0.0, True),
    ("concrete_road_barrier_02", 5.0, -3.0, 15.0, 0.0, True),
    ("concrete_road_barrier_02", -11.0, -8.0, 0.0, 0.0, True),
    ("Barrel_01", 12.0, -12.0, 0.0, 0.0, True),
    ("Barrel_01", 12.7, -11.3, 40.0, 0.0, True),
    ("barrel_03", 11.3, -12.6, 10.0, 0.0, True),
    ("metal_trash_can", -14.7, -4.0, 90.0, 0.0, True),
    ("utility_box_01", 15.5, -2.0, -90.0, 0.0, True),
    ("plastic_crate_03", -9.0, -12.5, 0.0, 0.0, True),
    ("plastic_crate_03", -9.0, -12.5, 5.0, 0.27, True),
    ("plastic_crate_03", -8.4, -12.2, 80.0, 0.0, True),
    ("cardboard_box_01", -12.0, -13.2, 20.0, 0.0, True),
    ("cardboard_box_01", -12.5, -12.6, -10.0, 0.0, True),
    ("old_tyre", -6.0, -10.0, 30.0, 0.3, True),
    ("street_lamp_01", 14.8, -14.8, 225.0, 0.0, False),  # a box about the arm would be an unseen wall
    ("street_lamp_01", -14.8, -14.8, 135.0, 0.0, False),
    ("rollershutter_door", 7.0, -15.75, 0.0, 0.0, False),
    ("exterior_aircon_unit", -6.0, -15.55, 0.0, 2.6, False),
    ("fire_hydrant", -15.3, -9.0, 90.0, 0.0, True),
    ("water_manhole_cover", 8.0, -8.0, 0.0, 0.0, False),
    ("barrel_stove", 11.0, -5.5, 0.0, 0.0, True),
    ("rusted_wheel_rim_01", -13.8, -11.2, 0.0, 0.2, False),  # on its rim
    ("utility_box_02", -15.6, -6.8, 90.0, 0.0, True),
    ("propane_tank", 10.6, -13.8, 0.0, 0.0, True),
    ("portable_generator", 14.6, -6.5, -90.0, 0.0, True),
    ("security_light", -10.5, -15.98, 180.0, 3.6, False),
    ("rollershutter_window_02", 12.0, -15.99, 180.0, 1.3, False),
    ("hand_truck", -7.8, -13.9, 160.0, 0.0, False),
]
PROP_TRIANGLES = 15000     # a prop with more is decimated down to about this many
MIRROR = fps.MIRROR
CAMERA = "Camera"           # the player's eyes (build_fps.build_people)

# --- Light ---------------------------------------------------------------------------------------
# A late afternoon sun, low in the southwest: warm, its shadows long across the yard.
SUN_HEADING = 225.0        # degrees from +x, counterclockwise from above, the sun lies toward
SUN_ELEVATION = 19.0       # degrees above the horizon, as high as the sky picture's sun
SUN_DISTANCE = 30.0        # meters (a sun's place only says its direction)
SUN_TARGET = (0.0, 0.0, 0.0)
SUN_STRENGTH = 4.2
SUN_COLOR = (1.0, 0.8, 0.62)  # the picture's low sun, through a long way of air
SKY_SUN_IN_PICTURE = -36.0  # degrees, as SUN_HEADING, the picture's own sun lies at, unturned (19 up)
# The engine turns the sky picture the other way round from a heading: a direction at heading H shows
# the picture at H + sky_rotation, so the picture's sun lies at the sun light's heading when turned by
# its own heading less the light's.
FULL_TURN = 360.0
SKY_ROTATION = (SKY_SUN_IN_PICTURE - SUN_HEADING) % FULL_TURN
# A photograph's finish: the filmic curve, a little less color and more contrast than the light
# gives, a lens's dark corners and fringes, film grain, and eyes that adapt between sun and shade.
ENVIRONMENT = {"environment": True, "sky_image": SKY, "sky_rotation": SKY_ROTATION, "ambient": 1.0,
               "shadows": 1.0, "shadow_cascades": 4, "shadow_distance": 80.0, "shadow_softness": 0.6,
               "ambient_occlusion": 1.0, "fog_density": 0.004, "fog_color": "#c9bca8", "fog_sun_scatter": 0.35,
               "bloom": 0.1, "aerial_perspective": 1.0, "exposure": 1.0, "contrast": 1.12, "saturation": 0.9,
               "tone_mapping": "filmic", "vignette": 0.3, "aberration": 0.2, "grain": 0.03,
               "auto_exposure": True, "exposure_min_ev": -1.0, "exposure_max_ev": 1.0, "antialias": "temporal"}


# --- Materials -------------------------------------------------------------------------------------
def texture(nodes, name, kind, colorspace):
    node = nodes.new("ShaderNodeTexImage")
    path = os.path.join(ARENA_ASSETS, "textures", name, f"{name}_{kind}_{TEXTURE_RESOLUTION}.jpg")
    node.image = bpy.data.images.load(path, check_existing=True)
    node.image.colorspace_settings.name = colorspace
    return node


def scanned(name):
    """A material of a Poly Haven texture: color, OpenGL normal, and roughness and metal (from its
    AO/rough/metal map, as glTF packs them)."""
    existing = bpy.data.materials.get(name)
    if existing:
        return existing
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = nodes[kit.PRINCIPLED_BSDF]
    links.new(texture(nodes, name, "diff", "sRGB").outputs["Color"], bsdf.inputs["Base Color"])
    channels = nodes.new("ShaderNodeSeparateColor")
    links.new(texture(nodes, name, "arm", "Non-Color").outputs["Color"], channels.inputs["Color"])
    links.new(channels.outputs["Green"], bsdf.inputs["Roughness"])
    links.new(channels.outputs["Blue"], bsdf.inputs["Metallic"])
    normal_map = nodes.new("ShaderNodeNormalMap")
    links.new(texture(nodes, name, "nor_gl", "Non-Color").outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def tiled_box(name, location, dimensions, material, tile, *, props=None):
    """A box whose texture repeats every `tile` meters, whatever its size."""
    obj = kit.box(name, location, dimensions, mat=scanned(material), props=props, bake_scale=True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.cube_project(cube_size=tile)
    bpy.ops.object.mode_set(mode="OBJECT")
    return obj


# --- The yard --------------------------------------------------------------------------------------
def walls():
    """(name, center, size across) of the four walls."""
    span = 2 * HALF_YARD + 2 * WALL_THICKNESS
    middle = HALF_YARD + WALL_THICKNESS * HALF
    return (("WallSouth", (0.0, -middle), (span, WALL_THICKNESS)), ("WallNorth", (0.0, middle), (span, WALL_THICKNESS)),
            ("WallWest", (-middle, 0.0), (WALL_THICKNESS, span)), ("WallEast", (middle, 0.0), (WALL_THICKNESS, span)))


def build_yard():
    tiled_box("Floor", (0.0, 0.0, -FLOOR_THICKNESS * HALF), (2 * HALF_YARD, 2 * HALF_YARD, FLOOR_THICKNESS),
              "asphalt_02", FLOOR_TILE, props={"collider": "box"})
    for name, (x, y), (width, depth) in walls():
        tiled_box(name, (x, y, WALL_HEIGHT * HALF), (width, depth, WALL_HEIGHT), "red_brick_03", WALL_TILE,
                  props={"collider": "box"})
        coping = (width + 2 * COPING_OVERHANG, depth + 2 * COPING_OVERHANG, COPING_HEIGHT)
        tiled_box(f"{name}Coping", (x, y, WALL_HEIGHT + COPING_HEIGHT * HALF), coping, "concrete_wall_008", WALL_TILE)


# --- Props -----------------------------------------------------------------------------------------
def imported_model(model):
    """A Poly Haven glTF as one mesh object, its parts joined with their transforms, decimated when
    it has more than PROP_TRIANGLES; kept out of the scene, to copy."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=os.path.join(ARENA_ASSETS, "models", model, f"{model}_{MODEL_RESOLUTION}.gltf"))
    made = [obj for obj in bpy.data.objects if obj not in before]
    meshes = [obj for obj in made if obj.type == "MESH"]
    bpy.ops.object.select_all(action="DESELECT")
    for obj in meshes:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
    for obj in made:
        if obj.type != "MESH":
            bpy.data.objects.remove(obj, do_unlink=True)
    if len(meshes) > 1:
        bpy.ops.object.join()
    joined = bpy.context.view_layer.objects.active
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    decimate(joined)
    bpy.context.collection.objects.unlink(joined)
    return joined


def decimate(obj):
    triangles = sum(len(polygon.vertices) - 2 for polygon in obj.data.polygons)
    if triangles <= PROP_TRIANGLES:
        return
    if obj.data.shape_keys is not None:  # (a prop stands still: its shape keys only stop the decimation)
        obj.shape_key_clear()
    modifier = obj.modifiers.new("Decimate", "DECIMATE")
    modifier.ratio = PROP_TRIANGLES / triangles
    bpy.ops.object.modifier_apply(modifier=modifier.name)


def place(source, name, location, heading, collides):
    """A copy of `source` (sharing its mesh) standing at `location`, turned `heading` degrees."""
    copy = source.copy()
    bpy.context.collection.objects.link(copy)
    copy.name = name
    copy.location = location
    copy.rotation_euler = (0.0, 0.0, math.radians(heading))
    if collides:
        copy["collider"] = "box"
    return copy


def build_props():
    sources = {}
    for index, (model, x, y, heading, lift, collides) in enumerate(PROPS):
        source = sources.get(model) or sources.setdefault(model, imported_model(model))
        for side, suffix in ((1.0, "A"), (MIRROR, "B")):
            turn = heading + (fps.HALF_TURN if side < 0 else 0.0)
            place(source, f"{model}{index}{suffix}", (x * side, y * side, lift), turn, collides)


# --- The rifle's sound: one shot cut out of a CC0 recording of several --------------------------
SHOTS_RECORDING = os.path.join(ARENA_ASSETS, "sounds", "rifle_shots.wav")
SHOT_FROM, SHOT_TO = 0.25, 0.95   # seconds: the first shot and its echo off the range
SHOT_FADE = 0.3                   # seconds the echo fades out over at the end
SHOT_GAIN = 0.8                   # (the recording clips at its loudest)
SHOT_RATE_STEP = 2                # samples averaged into one: 96 kHz down to 48 kHz
SHOT_SAMPLE_BYTES = 2             # 16-bit samples ...
SHOT_RECORDED_RATE = 96000        # ... at 96 kHz, as the recording comes
TEMPLATE_SHOT = "shot.ogg"        # the template's laser, which the rifle's shot takes the place of


def rifle_shot(out_dir):
    import numpy

    with wave.open(SHOTS_RECORDING) as recording:
        rate, channels = recording.getframerate(), recording.getnchannels()
        assert (recording.getsampwidth(), rate) == (SHOT_SAMPLE_BYTES, SHOT_RECORDED_RATE), "not the recording expected"
        samples = numpy.frombuffer(recording.readframes(recording.getnframes()), dtype=numpy.int16)
    mono = samples.reshape(-1, channels).mean(axis=1)[int(SHOT_FROM * rate):int(SHOT_TO * rate)]
    # (pairs averaged: less aliasing)
    mono = mono[:len(mono) // SHOT_RATE_STEP * SHOT_RATE_STEP].reshape(-1, SHOT_RATE_STEP).mean(axis=1)
    rate //= SHOT_RATE_STEP
    fade = int(SHOT_FADE * rate)
    mono[-fade:] *= numpy.linspace(1.0, 0.0, fade)
    sounds = os.path.join(out_dir, "sounds")
    os.remove(os.path.join(sounds, TEMPLATE_SHOT))
    with wave.open(os.path.join(sounds, "shot.wav"), "wb") as shot:
        shot.setnchannels(1)
        shot.setsampwidth(SHOT_SAMPLE_BYTES)
        shot.setframerate(rate)
        shot.writeframes((mono * SHOT_GAIN).astype(numpy.int16).tobytes())


def sun_location():
    heading, elevation = math.radians(SUN_HEADING), math.radians(SUN_ELEVATION)
    toward = (math.cos(heading) * math.cos(elevation), math.sin(heading) * math.cos(elevation), math.sin(elevation))
    return tuple(SUN_DISTANCE * part for part in toward)


# --- The game --------------------------------------------------------------------------------------
def build_world(out_dir):
    sun = kit.sun("Sun", sun_location(), SUN_TARGET, SUN_STRENGTH)
    sun.data.color = SUN_COLOR
    kit.empty("Environment", (0.0, 0.0, 0.0), props=ENVIRONMENT)
    kit.empty("Game", (0.0, 0.0, 0.0), props={"script": fps.GAME_SCRIPTS})
    os.makedirs(os.path.join(out_dir, "images"), exist_ok=True)
    shutil.copy(os.path.join(ARENA_ASSETS, "hdri", f"{SKY}_{SKY_RESOLUTION}.hdr"),
                os.path.join(out_dir, "images", f"{SKY}.hdr"))


def copy_template(out_dir):
    """The template's game: its scripts, texts and tests as they are, its settings named for the demo."""
    for folder in TEMPLATE_COPIES:
        shutil.rmtree(os.path.join(out_dir, folder), ignore_errors=True)
        shutil.copytree(os.path.join(TEMPLATE, folder), os.path.join(out_dir, folder))
    with open(os.path.join(TEMPLATE, "game.json")) as file:
        settings = json.load(file)
    settings.update(GAME_SETTINGS)
    with open(os.path.join(out_dir, "game.json"), "w") as file:
        json.dump(settings, file, indent=2)
        file.write("\n")


def build_scene(out_dir):
    kit.reset_scene()
    build_yard()
    build_props()
    dressing.build_dressing(HALF_YARD, WALL_THICKNESS, WALL_HEIGHT, WALL_HEIGHT + COPING_HEIGHT, MIRROR)
    fps.build_spawns()
    fps.build_people()
    soldier.view_rifle(bpy.data.objects[CAMERA])
    build_world(out_dir)
    fps.export(os.path.join(out_dir, "scene.glb"), animations=False, image_format="JPEG")


def main():
    out_dir = kit.output_path_from_argv("games/arena")
    if not (os.path.isdir(fps.CHARACTERS) and os.path.isdir(ARENA_ASSETS)):
        raise SystemExit("CC0 sources missing: run tools/assets/fetch_fps.sh and tools/assets/fetch_arena.py first")
    for team, _ in fps.TEAMS:
        soldier.build_soldier(team, out_dir)
    build_scene(out_dir)
    fps.copy_sounds(out_dir)
    rifle_shot(out_dir)
    copy_template(out_dir)


if __name__ == "__main__":
    main()
