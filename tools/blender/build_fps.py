"""Builds the fps template from CC0 sources: templates/fps/scene.glb, its soldier prefabs and sounds.

    tools/assets/fetch_fps.sh                         # once: downloads the sources into .deps/assets
    tools/blender/run.sh build_fps.py templates/fps

A walled concrete yard, 32 m a side, for two teams: red spawns at the south wall, blue at the
north one, with crates, low walls and pillars between them for cover. The soldiers are Kenney's
animated characters (idle, run, shoot and death clips) holding a blaster, one prefab per team;
the player sees the same blaster in first person. Every source is CC0 (see templates/fps/CREDITS.md).
"""

import math
import os
import shutil
import sys

import bpy
from mathutils import Matrix

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import scene_kit as kit  # noqa: E402

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ASSETS = os.path.join(REPO_ROOT, ".deps", "assets")
CHARACTERS = os.path.join(ASSETS, "animated-characters-protagonists")
BLASTERS = os.path.join(ASSETS, "blaster-kit", "Models", "GLB format")
TEXTURES = os.path.join(ASSETS, "polyhaven")
SOUNDS = {"shot.ogg": ("sci-fi-sounds", "laserSmall_001.ogg"),
          "hit.ogg": ("impact-sounds", "impactPlate_light_002.ogg"),
          "step.ogg": ("impact-sounds", "footstep_concrete_001.ogg"),
          "reload.ogg": ("sci-fi-sounds", "doorClose_000.ogg")}

# --- The yard ----------------------------------------------------------------------------------
HALF_YARD = 16.0           # meters from the middle to each wall
WALL_HEIGHT = 4.0
WALL_THICKNESS = 0.5
FLOOR_THICKNESS = 0.4
TEXTURE_TILE = 2.0         # meters one texture repeat covers
SURFACE_ROUGHNESS = 0.8
HALF = 0.5
QUARTER_TURN = 90.0
HALF_TURN = 180.0

# Cover, as (name, center x, center y, width, depth, height, texture), mirrored across the middle.
LOW_WALL_HEIGHT = 1.1
COVER = [
    ("MidWall", 0.0, 0.0, 6.0, 0.6, LOW_WALL_HEIGHT, "concrete_wall_008"),
    ("SideWall", 9.0, 5.0, 0.6, 5.0, 2.6, "concrete_wall_008"),
    ("Pillar", -6.0, 4.0, 1.2, 1.2, 3.4, "rusty_metal_02"),
    ("LowBlock", -10.0, 9.0, 3.0, 0.6, LOW_WALL_HEIGHT, "painted_concrete_02"),
]
# Kenney crates, as (model, x, y, heading in degrees), mirrored too.
CRATE_SCALE = 1.6
CRATES = [
    ("crate-wide", 4.5, 2.5, 0.0), ("crate-medium", -2.5, 7.5, 20.0), ("crate-medium", 12.0, 10.0, 0.0),
    ("crate-small", 12.8, 10.6, 35.0), ("crate-wide", -12.0, 2.0, QUARTER_TURN), ("crate-small", 5.2, 11.0, 10.0),
]
MIRROR = -1.0              # the blue half is the red half turned half a turn about the middle

# Spawns, two a team (the team's name, then its number), on each team's back wall.
SPAWN_Y = 13.0
SPAWN_XS = (-3.0, 3.0)
TEAMS = (("Red", 1.0), ("Blue", MIRROR))  # and which side of the middle it starts on (-y: south)

# --- People --------------------------------------------------------------------------------------
SOLDIER_HEIGHT = 1.8                      # meters
CHARACTER_MODEL = "character-medium"
CHARACTER_HEIGHT = 3.765                  # the model's height in its own units
UNIFORM_SKIN = "adventurer"               # both teams wear it, their clothes dyed their team's color
TEAM_DYES = {"Red": (0.55, 0.13, 0.11), "Blue": (0.13, 0.24, 0.55)}  # sRGB of each uniform, as the skin image stores it
CLOTHES_FROM_ROW = 490                    # the skin's rows from the top below which the clothes are
DYE_BASE = 0.35                           # a dyed pixel: the dye times (this + its brightness)
CLIPS = {"idle": "Idle", "run": "Run", "shoot": "Shoot", "death": "Death"}
TARGETING_POSE = "Targeting Pose"         # a rest pose every clip file carries too: left out
BLASTER = "blaster-a"
HAND_BONE = "RightHand"
# The blaster in the soldier's hand: meters from the hand bone, in its axes, and its size.
HAND_BLASTER_OFFSET = (0.0, 0.12, 0.05)
HAND_BLASTER_ROTATION = (-90.0, 0.0, 0.0)  # degrees
HAND_BLASTER_SCALE = 0.55
CAPSULE_RADIUS = 0.35
CAPSULE_HEIGHT = 1.8
EYE_HEIGHT = 0.7                          # meters above the capsule's middle: 1.6 above the feet
# The blaster in first person, in front of and below the eye (meters, the camera's axes).
VIEW_BLASTER_OFFSET = (0.16, -0.16, -0.35)
VIEW_BLASTER_SCALE = 0.3
FIGHTER_LAYER = "fighter"                 # the capsules' collision layer (see game.json)
PLAYER_SPAWN = ("Red", 0)                 # the player stands on red's first spawn as the scene opens
BOT_SPAWN = ("Blue", 0)

# --- Light ---------------------------------------------------------------------------------------
SUN_LOCATION = (12.0, -16.0, 24.0)
SUN_TARGET = (0.0, 0.0, 0.0)
SUN_STRENGTH = 4.0
ENVIRONMENT = {"environment": True, "atmosphere": True, "atmosphere_haze": 1.5, "ambient_occlusion": 1.0,
               "shadows": 1.0, "shadow_softness": 0.8, "bloom": 0.3, "exposure": 1.0, "contrast": 1.05}

GAME_SCRIPTS = "arena.rb, match.rb, hud.rb"


def texture_node(nodes, name, kind, colorspace):
    node = nodes.new("ShaderNodeTexImage")
    node.image = bpy.data.images.load(os.path.join(TEXTURES, name, f"{name}_{kind}_1k.jpg"), check_existing=True)
    node.image.colorspace_settings.name = colorspace
    return node


def textured(name):
    """A material of a Poly Haven texture: its color and (OpenGL) normal maps."""
    existing = bpy.data.materials.get(name)
    if existing:
        return existing
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = nodes[kit.PRINCIPLED_BSDF]
    links.new(texture_node(nodes, name, "diff", "sRGB").outputs["Color"], bsdf.inputs["Base Color"])
    bsdf.inputs["Roughness"].default_value = SURFACE_ROUGHNESS  # (a roughness map would double the file)
    normal_map = nodes.new("ShaderNodeNormalMap")
    links.new(texture_node(nodes, name, "nor_gl", "Non-Color").outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def tiled_box(name, location, dimensions, texture, props=None):
    """A box whose texture repeats every TEXTURE_TILE meters, whatever its size."""
    obj = kit.box(name, location, dimensions, mat=textured(texture), props=props, bake_scale=True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.cube_project(cube_size=TEXTURE_TILE)
    bpy.ops.object.mode_set(mode="OBJECT")
    return obj


def build_yard():
    tiled_box("Floor", (0.0, 0.0, -FLOOR_THICKNESS * HALF), (2 * HALF_YARD, 2 * HALF_YARD, FLOOR_THICKNESS),
              "concrete_floor_worn_001", {"collider": "box"})
    span = 2 * HALF_YARD + WALL_THICKNESS
    middle = HALF_YARD + WALL_THICKNESS * HALF
    for name, location, size in (("WallSouth", (0.0, -middle), (span, WALL_THICKNESS)),
                                 ("WallNorth", (0.0, middle), (span, WALL_THICKNESS)),
                                 ("WallWest", (-middle, 0.0), (WALL_THICKNESS, span)),
                                 ("WallEast", (middle, 0.0), (WALL_THICKNESS, span))):
        tiled_box(name, (*location, WALL_HEIGHT * HALF), (*size, WALL_HEIGHT), "painted_concrete_02",
                  {"collider": "box"})


def build_cover():
    for name, x, y, width, depth, height, texture in COVER:
        sides = ((name, 1.0),) if (x, y) == (0.0, 0.0) else ((f"{name}A", 1.0), (f"{name}B", MIRROR))
        for placed, side in sides:
            tiled_box(placed, (x * side, y * side, height * HALF), (width, depth, height), texture,
                      {"collider": "box"})


def imported(path):
    """Imports a GLB; the objects it made."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=path)
    return [obj for obj in bpy.data.objects if obj not in before]


def mesh_of(objects):
    return next(obj for obj in objects if obj.type == "MESH")


def build_crates():
    for index, (model, x, y, heading) in enumerate(CRATES):
        for side, suffix in ((1.0, "A"), (MIRROR, "B")):
            crate = mesh_of(imported(os.path.join(BLASTERS, model + ".glb")))
            crate.name = f"Crate{index}{suffix}"
            crate.location = (x * side, y * side, 0.0)
            crate.rotation_euler = (0.0, 0.0, math.radians(heading + (HALF_TURN if side < 0 else 0.0)))
            crate.scale = (CRATE_SCALE,) * 3
            crate["collider"] = "box"


def spawn_point(team, index):
    _, side = dict((name, (name, s)) for name, s in TEAMS)[team]
    return (SPAWN_XS[index] * side, -SPAWN_Y * side, 0.0)


def build_spawns():
    for team, side in TEAMS:
        for index in range(len(SPAWN_XS)):
            spawn = kit.empty(f"Spawn{team}{index + 1}", spawn_point(team, index),
                              props={"tag": "spawn", "team": team.lower()})
            spawn.rotation_euler = (0.0, 0.0, 0.0 if side > 0 else math.radians(HALF_TURN))


def scene_to_prefab_root(name, props):
    """An empty at the origin that every object without a parent goes under: a prefab file's one root."""
    root = kit.empty(name, (0.0, 0.0, 0.0), props=props)
    for obj in list(bpy.data.objects):
        if obj is not root and obj.parent is None:
            obj.parent = root
    return root


def clip_actions(armature):
    """Each clip file's action, renamed, laid on the armature as a track the exporter writes."""
    armature.animation_data_create()
    for source, clip in CLIPS.items():
        before = set(bpy.data.actions)
        made = imported(os.path.join(CHARACTERS, "Animations", "GLB format", source + ".glb"))
        action = next(a for a in bpy.data.actions if a not in before and TARGETING_POSE not in a.name)
        action.name = clip
        track = armature.animation_data.nla_tracks.new()
        track.name = clip
        track.strips.new(clip, 0, action)
        for obj in made:
            bpy.data.objects.remove(obj, do_unlink=True)
    armature.animation_data.action = None


# Skin's color (0..1): red above this, green and blue within these.
SKIN_RED_LEAST = 0.9
SKIN_GREEN = (0.45, 0.7)
SKIN_BLUE = (0.3, 0.55)


def bare_skin(rgb):
    """Whether pixels are skin (warm orange-pink), which dyeing leaves alone."""
    red, green, blue = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    return ((red > SKIN_RED_LEAST) & (green > SKIN_GREEN[0]) & (green < SKIN_GREEN[1])
            & (blue > SKIN_BLUE[0]) & (blue < SKIN_BLUE[1]))


def team_skin(team):
    """The uniform skin with its lower rows (the clothes, hands and boots) dyed the team's color, all but
    the bare skin; the face and hair, above CLOTHES_FROM_ROW, stay as they are."""
    import numpy

    image = bpy.data.images.load(os.path.join(CHARACTERS, "Skins", UNIFORM_SKIN + ".png"))
    image.name = f"soldier_{team.lower()}_skin"
    width, height = image.size
    pixels = numpy.array(image.pixels[:]).reshape(height, width, 4)  # (rows from the bottom)
    clothes = pixels[: height - CLOTHES_FROM_ROW, :, :3]
    brightness = clothes.mean(axis=2, keepdims=True)
    dyed = numpy.clip(numpy.array(TEAM_DYES[team]) * (DYE_BASE + brightness), 0.0, 1.0)
    clothes[...] = numpy.where(bare_skin(clothes)[..., None], clothes, dyed)
    image.pixels[:] = pixels.ravel()
    image.pack()
    return image


def skin(mesh, team):
    image = team_skin(team)
    mat = mesh.data.materials[0]
    nodes = mat.node_tree.nodes
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = image
    mat.node_tree.links.new(texture.outputs["Color"], nodes[kit.PRINCIPLED_BSDF].inputs["Base Color"])
    mat.name = f"soldier_{team.lower()}"


def hand_blaster(armature):
    blaster = mesh_of(imported(os.path.join(BLASTERS, BLASTER + ".glb")))
    for child in list(blaster.children):
        child.parent = None
        bpy.data.objects.remove(child, do_unlink=True)
    blaster.name = "HandBlaster"
    blaster.parent = armature
    blaster.parent_type = "BONE"
    blaster.parent_bone = HAND_BONE
    scale = HAND_BLASTER_SCALE / armature.scale[0]  # (the hand is in the armature's units)
    blaster.matrix_parent_inverse = Matrix.Identity(4)
    blaster.location = tuple(v / armature.scale[0] for v in HAND_BLASTER_OFFSET)
    blaster.rotation_euler = tuple(math.radians(d) for d in HAND_BLASTER_ROTATION)
    blaster.scale = (scale,) * 3


def build_soldier(team, out_dir):
    """prefabs/soldier_<team>.glb: the character, its clips and its blaster, under one root."""
    kit.reset_scene()
    made = imported(os.path.join(CHARACTERS, "Models", "GLB format", CHARACTER_MODEL + ".glb"))
    armature = next(obj for obj in made if obj.type == "ARMATURE")
    for obj in made:  # (the file carries a stray sphere: only the skinned body stays)
        if obj.type == "MESH" and obj.parent is not armature:
            bpy.data.objects.remove(obj, do_unlink=True)
    armature.scale = (SOLDIER_HEIGHT / CHARACTER_HEIGHT,) * 3
    # Kenney's characters face glTF's +Z (Blender's -y); a fighter looks along +y (the engine's -z):
    # a half turn, the clips and the blaster going with the armature. (The importer leaves the armature
    # turning by quaternion, which would ignore an Euler turn.)
    armature.rotation_mode = "XYZ"
    armature.rotation_euler.z += math.radians(HALF_TURN)
    skin(next(obj for obj in armature.children if obj.type == "MESH"), team)
    clip_actions(armature)
    hand_blaster(armature)
    scene_to_prefab_root(f"Soldier{team}", {"script": "soldier.rb", "team": team.lower()})
    export(os.path.join(out_dir, "prefabs", f"soldier_{team.lower()}.glb"), animations=True)


def soldier_reference(name, team, parent=None, props=None):
    """An empty that loads the team's soldier prefab where it stands."""
    feet = (0.0, 0.0, -CAPSULE_HEIGHT * HALF) if parent is not None else (0.0, 0.0, 0.0)
    return kit.empty(name, feet, parent=parent,
                     props={"prefab_file": f"prefabs/soldier_{team.lower()}.glb", **(props or {})})


def capsule(name, team_spawn, props):
    """A character body standing on a spawn: a cylinder only the capsule is sized from, never drawn
    (what is under it is). It is on the fighter layer, which shots pass through: they meet the hit
    boxes inside it."""
    x, y, _ = spawn_point(*team_spawn)
    body = kit.cylinder(name, (x, y, CAPSULE_HEIGHT * HALF), CAPSULE_RADIUS, CAPSULE_HEIGHT,
                        props={"body": "character", "collider_only": True, "layer": FIGHTER_LAYER, **props})
    body.rotation_euler = (0.0, 0.0, 0.0 if team_spawn[0] == "Red" else math.radians(HALF_TURN))
    return body


def view_blaster(eye):
    blaster = mesh_of(imported(os.path.join(BLASTERS, BLASTER + ".glb")))
    for child in list(blaster.children):
        bpy.data.objects.remove(child, do_unlink=True)
    blaster.name = "ViewBlaster"
    blaster.parent = eye
    blaster.matrix_parent_inverse = Matrix.Identity(4)
    blaster.location = VIEW_BLASTER_OFFSET
    blaster.rotation_euler = (0.0, math.radians(HALF_TURN), 0.0)  # (its turn in the eyes is Weapon::HELD)
    blaster.scale = (VIEW_BLASTER_SCALE,) * 3
    blaster["view_model"] = True


def build_people():
    player = capsule("Player", PLAYER_SPAWN, {"script": "fps_player.rb, weapon.rb, health.rb", "tag": "player",
                                              "team": "red"})
    soldier_reference("PlayerBody", "Red", parent=player)
    eye = kit.camera("Camera", (0.0, 0.0, 0.0), (0.0, 1.0, 0.0))
    eye.parent = player
    eye.location = (0.0, 0.0, EYE_HEIGHT)
    eye.rotation_euler = (math.radians(QUARTER_TURN), 0.0, 0.0)  # level, looking along the body's +Y
    view_blaster(eye)
    bot = capsule("Bot", BOT_SPAWN, {"script": "bot.rb, health.rb", "tag": "bot", "team": "blue"})
    soldier_reference("BotBody", "Blue", parent=bot)
    for team, _ in TEAMS:  # what the other players are copied from: a capsule's middle, the soldier under it
        holder = kit.empty(f"Soldier{team}", (0.0, 0.0, CAPSULE_HEIGHT * HALF), props={"prefab": True})
        soldier_reference(f"Soldier{team}Body", team, parent=holder)


def build_world():
    kit.sun("Sun", SUN_LOCATION, SUN_TARGET, SUN_STRENGTH)
    kit.empty("Environment", (0.0, 0.0, 0.0), props=ENVIRONMENT)
    kit.empty("Game", (0.0, 0.0, 0.0), props={"script": GAME_SCRIPTS})


def build_scene(out_dir):
    kit.reset_scene()
    build_yard()
    build_cover()
    build_crates()
    build_spawns()
    build_people()
    build_world()
    export(os.path.join(out_dir, "scene.glb"), animations=False)


def export(path, animations, image_format="AUTO"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_extras=True, export_cameras=True,
                              export_lights=True, export_yup=True, export_apply=True,
                              export_import_convert_lighting_mode="RAW", export_animations=animations,
                              export_animation_mode="NLA_TRACKS", export_image_format=image_format)
    print(f"[build_fps] exported {path}")


def copy_sounds(out_dir):
    folder = os.path.join(out_dir, "sounds")
    os.makedirs(folder, exist_ok=True)
    for name, (pack, source) in SOUNDS.items():
        shutil.copyfile(os.path.join(ASSETS, pack, "Audio", source), os.path.join(folder, name))


def main():
    out_dir = kit.output_path_from_argv("templates/fps")
    if not os.path.isdir(CHARACTERS):
        raise SystemExit("CC0 sources missing: run tools/assets/fetch_fps.sh first")
    for team, _ in TEAMS:
        build_soldier(team, out_dir)
    build_scene(out_dir)
    copy_sounds(out_dir)


if __name__ == "__main__":
    main()
