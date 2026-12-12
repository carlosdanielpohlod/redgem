"""The arena's soldiers and rifle: a MakeHuman body (made with MPFB, its output CC0) in a helmet,
sweater, cargo pants, boots and gloves from MakeHuman's CC0 packs, rigged with bones named as the
template's soldiers' are (so their hit boxes and clips stay), moving with the template's clips
carried over to its body, and holding a CC0 AKM. Used by build_arena.py, which says how to fetch
the sources.
"""

import importlib
import math
import os

import bpy
from mathutils import Matrix, Quaternion, Vector

import build_fps as fps
import scene_kit as kit

MAKEHUMAN = os.path.join(fps.ASSETS, "arena", "makehuman")
MPFB_ZIP = os.path.join(MAKEHUMAN, "mpfb.zip")
MPFB_MODULE = "bl_ext.user_default.mpfb"
RIFLE_BLEND = os.path.join(fps.ASSETS, "arena", "akm", "akm54.blend")
RIFLE_OBJECT = "AKM"
VIEW_HOLDER = "ViewBlaster"   # the name the template's weapon.rb finds its view model by

# --- The body ------------------------------------------------------------------------------------
BODY = {"gender": 1.0, "age": 0.55, "muscle": 0.7, "weight": 0.55, "height": 0.55, "proportions": 0.6}
# Each team's man: his skin (MakeHuman's weathered middle-aged ones, more lived-in than the young)
# and the people his body's shape is drawn from.
PEOPLE = {"Red": ("middleage_caucasian_male/middleage_caucasian_male.mhmat", "caucasian"),
          "Blue": ("middleage_african_male/middleage_african_male.mhmat", "african")}
RACES = ("asian", "caucasian", "african")
RIG = "mixamo"
UNIFORM = "toigo_fisherman_sweater"   # a wool sweater, the piece dyed the team's color
GEAR = ["cortu_cargo_pants", "mrgreaterthan_m1_helmet", "toigo_ankle_boots_male", "toigo_gloves_short"]
FACE = [("Eyebrows", "eyebrows", "eyebrow001/eyebrow001.mhclo"), ("Eyes", "eyes", "low-poly/low-poly.mhclo"),
        ("Eyelashes", "eyelashes", "eyelashes01/eyelashes01.mhclo"), ("Hair", "hair", "short02/short02.mhclo")]
NO_SUBDIVISION = 0
CLOTHES_PREFIX = "Human."   # MPFB names what the body wears after it
SEE_THROUGH = ("eyebrow001", "eyelashes01", "short02")  # the pieces whose pictures' alpha draws their edges
HAIR = ("eyelashes01", "short02")  # fine cards over each other: left out in a fine pattern, not blended
SKIN_LOOK = {"shading": "skin"}     # the engine lights the body's material as skin
HAIR_LOOK = {"transparency": "dithered"}
BODY_NAME = "Human"
EYES = "low-poly"
EYE_PICTURE = os.path.join(MAKEHUMAN, "data", "eyes", "materials", "brown_eye.png")
SKIN_TEXTURE_SIZE = 2048   # pixels a side, at most: the face is seen closest
CLOTHES_TEXTURE_SIZE = 1024
SKIN_GAP = 0.001           # meters off the skin a look for the clothes over it starts
COVER_DEPTH = 0.04         # skin with clothes within this many meters over it is hidden by them
SKIN_SHOWS_UNDER = ("helmet",)  # worn pieces that leave the skin under them
HEAD_BONES = ("Neck", "Head")  # skin these bones mostly move is never hidden under clothes
MOSTLY = 0.5
HEAD = "Head"
WEIGHT_SLACK = 0.01        # how far short of 1 a vertex's bone weights may add up
MOST_TRIANGLES = 6000      # a piece of clothing with more is decimated down to about this many ...
HELMET = "mrgreaterthan_m1_helmet"
GLOVES = "toigo_gloves_short"
GLOVE_BONES = ("Hand", "ForeArm")
FINE_PIECES = {HELMET: 30000}  # ... but these, seen up close on the head (fewer would hole its shell)
SHARP_PIECES = {HELMET: 2048}  # pixels a side these keep, past CLOTHES_TEXTURE_SIZE
# The uniform's color times these: muted, as dyed cloth is.
TEAM_TINTS = {"Red": (0.5, 0.2, 0.17), "Blue": (0.17, 0.23, 0.38)}
ROUGHNESS = 0.8            # cloth, skin and leather: none of it shines much
PORES = "skin_pores"
PORE_PICTURE = 1024        # pixels a side of the pores' normal map
PORE_SEED = 7
PORE_SOFTENING = 2
PORE_DEPTH = 6.0           # how steep the bumps are, in texels of height per texel across
PORE_STRENGTH = 0.35
HALF = 0.5

# The rig's bones by the names the template's soldiers use (its hit boxes hang from them).
BONE_PREFIX = "mixamorig:"
BONE_NAMES = {"Spine1": "Chest", "Spine2": "UpperChest", "LeftToeBase": "LeftToes", "RightToeBase": "RightToes"}
# The template's clips move only the index finger and thumb: the other fingers follow the index.
FINGERS_LIKE_INDEX = ("Middle", "Ring", "Pinky")
HIPS = "Hips"
HAND = "RightHand"

# --- The rifle ---------------------------------------------------------------------------------
# A soldier holds it the same in every clip: on the chest, its stock in the right shoulder, the
# right hand on its grip and the left under its handguard (each arm reaching there by two-bone IK).
# Places in the rifle's frame are meters (x toward the muzzle, y to its left, z up) from its middle.
CHEST = "UpperChest"
RIFLE_HALF_LENGTH = 0.486
LENGTH_TOLERANCE = 0.01    # meters the loaded rifle's half length may differ from RIFLE_HALF_LENGTH
SHOULDER_POCKET = Vector((0.05, -0.15, 0.07))  # where the stock rests, from the chest bone (forward, left, up)
GRIP = Vector((-0.11, 0.0, -0.03))    # (the rifle's middle is its box's: below its bore, the magazine reaching low)
HANDGUARD = Vector((0.14, 0.0, 0.02))
# A shooter stands bladed: the torso turned to the right (each spine bone this many degrees more),
# bringing the left shoulder forward; the rifle on it turns back as far, to point ahead.
SPINE_TWIST = {"Spine": -12.0, "Chest": -24.0, "UpperChest": -36.0}
RIFLE_YAW = 36.0
# How each hand lies on the rifle: where its fingers point (wrist to knuckles) and its palm faces.
RIGHT_HAND_ON_GRIP = (Vector((0.7, 0.0, -0.6)), Vector((0.0, 1.0, 0.0)))
LEFT_HAND_UNDER_GUARD = (Vector((0.35, -1.0, 0.25)), Vector((0.0, 0.0, 1.0)))
KNUCKLES = 0.085           # meters from the wrist to the knuckles
ELBOW_OUT = 0.4            # how far out to the side the elbows point, against straight down
ARMS = {"Right": (GRIP, RIGHT_HAND_ON_GRIP, -1.0), "Left": (HANDGUARD, LEFT_HAND_UNDER_GUARD, 1.0)}  # (and its side)
STRETCH = 0.999            # an arm reaches at most this much of its length
# In first person, in the eye's axes (x right, y up, z behind): where its middle is, and how many
# degrees it turns in toward the middle of the view.
VIEW_RIFLE_MIDDLE = Vector((0.14, -0.19, -0.5))
MUZZLE = "Muzzle"          # where weapon.rb shows the flash (Weapon::MUZZLE)
BORE_HEIGHT = 0.05         # meters the barrel runs above the rifle's middle
Y_UP = Matrix(((1, 0, 0, 0), (0, 0, 1, 0), (0, -1, 0, 0), (0, 0, 0, 1)))  # Blender's axes to the engine's (glTF's)
VIEW_RIFLE_TOE_IN = 4.0


# --- MPFB ----------------------------------------------------------------------------------------
_services = {}


def service(name):
    """An MPFB service class (installs MPFB into this Blender run the first time)."""
    if not _services:
        bpy.ops.extensions.package_install_files(filepath=MPFB_ZIP, repo="user_default", enable_on_install=True)
        bpy.context.preferences.addons[MPFB_MODULE].preferences.mpfb_second_root = os.path.join(MAKEHUMAN, "data")
        _services["ready"] = True
        mpfb_class("locationservice", "LocationService").update_second_root()
        mpfb_class("assetservice", "AssetService").update_all_asset_lists()
    return mpfb_class(name.lower(), name)


def mpfb_class(module, name):
    return getattr(importlib.import_module(f"{MPFB_MODULE}.services.{module}"), name)


def asset(fragment, kind="clothes"):
    path = service("AssetService").find_asset_absolute_path(fragment, kind)
    if path is None:
        raise SystemExit(f"MakeHuman asset missing: {kind}/{fragment} (run tools/assets/fetch_arena.py)")
    return path


def clear_scene():
    """Everything out, MPFB staying (a factory reset would turn it off)."""
    for collection in (bpy.data.objects, bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images,
                       bpy.data.actions):
        bpy.data.batch_remove(list(collection))


def dressed_human(team):
    """The team's man, skinned, rigged and dressed: his armature."""
    skin, people = PEOPLE[team]
    humans = service("HumanService")
    shape = dict(BODY, race={race: float(race == people) for race in RACES})
    body = humans.create_human(macro_detail_dict=dict(service("TargetService").get_default_macro_info_dict(), **shape))
    humans.set_character_skin(asset(skin, "skins"), body, skin_type="GAMEENGINE")
    armature = humans.add_builtin_rig(body, RIG)
    for clothing in [UNIFORM] + GEAR:
        humans.add_mhclo_asset(asset(f"{clothing}/{clothing}.mhclo"), body, subdiv_levels=NO_SUBDIVISION)
    for kind, folder, fragment in FACE:
        humans.add_mhclo_asset(asset(fragment, folder), body, asset_type=kind, subdiv_levels=NO_SUBDIVISION)
    keep_skin_under_hats(body)
    mpfb_class("exportservice", "ExportService").bake_modifiers_remove_helpers(body, bake_masks=True)
    return armature


def hide_covered_skin(armature):
    """Deletes the body's skin just under its clothes: nobody sees it, and in a bent pose it would
    poke through them. Not the head's and neck's: a collar standing up the back of the neck would
    cut a hole under the back of the head."""
    import bmesh
    from mathutils.bvhtree import BVHTree

    body = body_of(armature)
    depsgraph = bpy.context.evaluated_depsgraph_get()
    clothes = [BVHTree.FromObject(obj, depsgraph) for obj in meshes_of(armature) if hides_skin(obj)]
    head = [body.vertex_groups[bone].index for bone in HEAD_BONES]
    mesh = bmesh.new()
    mesh.from_mesh(body.data)
    weights = mesh.verts.layers.deform.active
    covered = [vertex for vertex in mesh.verts
               if not on_head(vertex[weights], head) and under_clothes(vertex.co, vertex.normal, clothes)]
    bmesh.ops.delete(mesh, geom=covered, context="VERTS")
    mesh.to_mesh(body.data)
    mesh.free()


def body_of(armature):
    return next(obj for obj in meshes_of(armature) if not obj.name.startswith(CLOTHES_PREFIX))


def on_head(weights, head_groups):
    return sum(weights.get(group, 0.0) for group in head_groups) >= MOSTLY


def keep_skin_under_hats(body):
    """Each piece of clothing masks the skin it covers away. A hat's rim stands off the head, so the
    scalp cut away under it shows the inside of the head through the gap: a hat keeps its skin."""
    for mask in [modifier for modifier in body.modifiers if hat_mask(modifier)]:
        body.modifiers.remove(mask)


def hat_mask(modifier):
    return modifier.type == "MASK" and leaves_skin(modifier.vertex_group)


def leaves_skin(name):
    return any(hat in name for hat in SKIN_SHOWS_UNDER)


def hides_skin(obj):
    """Clothes hide the skin under them; a hat does not (see keep_skin_under_hats)."""
    return obj.name.startswith(CLOTHES_PREFIX) and not leaves_skin(obj.name)


def under_clothes(point, normal, clothes):
    start = point + normal * SKIN_GAP
    return any(tree.ray_cast(start, normal, COVER_DEPTH)[0] is not None for tree in clothes)


def meshes_of(armature):
    return [obj for obj in bpy.data.objects if obj.type == "MESH" and obj.find_armature() == armature]


def rename_bones(armature):
    """The rig's bones (and with them its meshes' groups) as the template's soldiers name them."""
    for bone in armature.data.bones:
        plain = bone.name.removeprefix(BONE_PREFIX)
        bone.name = BONE_NAMES.get(plain, plain)


def face_on_head(armature, body):
    """The face's skin weighs on the face bones of MakeHuman's own rig, which this rig lacks: what
    they held goes to the head. (Left short, a game engine spreads it over the bones that remain,
    and the inside of the mouth slides out through the back of the head as the neck bends.)"""
    bones = {bone.name for bone in armature.data.bones}
    head = body.vertex_groups[HEAD]
    for vertex in body.data.vertices:
        weights = [group for group in vertex.groups if body.vertex_groups[group.group].name in bones]
        missing = 1.0 - sum(group.weight for group in weights)
        if missing > WEIGHT_SLACK and any(group.group == head.index for group in weights):
            head.add([vertex.index], head.weight(vertex.index) + missing, "REPLACE")


def gloves_on_hands(armature):
    """MPFB carries the body's weights over to the gloves, a few of them onto the shoulder: the
    cuff then stretched back to it in spikes as the arm reached for the rifle. A glove follows only
    the hand (its fingers named after it) and the forearm."""
    bones = {bone.name for bone in armature.data.bones}
    for gloves in (obj for obj in meshes_of(armature) if obj.name.endswith(GLOVES)):
        for group in [group for group in gloves.vertex_groups if group.name in bones and not on_hand(group.name)]:
            gloves.vertex_groups.remove(group)
        names = [group.name for group in gloves.vertex_groups]
        bare = [vertex for vertex in gloves.data.vertices if not any(names[g.group] in bones for g in vertex.groups)]
        assert not bare, f"{len(bare)} of the gloves' vertices follow no bone"


def on_hand(bone):
    return any(part in bone for part in GLOVE_BONES)


def decimate(obj):
    if obj.data.shape_keys is not None:  # (clothes are fitted to the body by shape keys: kept as they are)
        service("TargetService").bake_targets(obj)
    most = piece_setting(obj, FINE_PIECES, MOST_TRIANGLES)
    triangles = sum(len(polygon.vertices) - 2 for polygon in obj.data.polygons)
    if triangles <= most:
        return
    modifier = obj.modifiers.new("Decimate", "DECIMATE")
    modifier.ratio = most / triangles
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=modifier.name)


# --- Materials the glTF exporter carries over ----------------------------------------------------
def images_of(mat):
    if not mat.use_nodes:
        return []
    return [node.image for node in mat.node_tree.nodes if node.type == "TEX_IMAGE" and node.image]


def is_normal_map(image):
    name = image.name.lower()
    return "norm" in name or "_nor" in name


def is_roughness_map(image):
    return "rough" in image.name.lower()


def is_color_map(image):
    return not is_normal_map(image) and not is_roughness_map(image)


def piece_setting(obj, settings, otherwise):
    """A piece of clothing's own setting, if it has one."""
    return next((value for piece, value in settings.items() if obj.name.endswith(piece)), otherwise)


def plain_material(mat, tint=None, see_through=False):
    """The material as an image color (and alpha, if it is see-through) and a normal map on a
    Principled BSDF, tinted if asked. (The exporter writes a picture with alpha as PNG, the others
    as JPEG: a tenth of the size.)"""
    images = images_of(mat)
    color = next((image for image in images if is_color_map(image)), None)
    normal = next((image for image in images if is_normal_map(image)), None)
    rough = next((image for image in images if is_roughness_map(image)), None)
    mat.node_tree.nodes.clear()
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = nodes.new("ShaderNodeBsdfPrincipled")
    links.new(bsdf.outputs["BSDF"], nodes.new("ShaderNodeOutputMaterial").inputs["Surface"])
    bsdf.inputs["Roughness"].default_value = ROUGHNESS
    if color is not None:
        texture = image_node(nodes, tinted(color, tint) if tint else color, "sRGB")
        links.new(texture.outputs["Color"], bsdf.inputs["Base Color"])
        if see_through:
            links.new(texture.outputs["Alpha"], bsdf.inputs["Alpha"])
    if normal is not None:
        normal_map = nodes.new("ShaderNodeNormalMap")
        links.new(image_node(nodes, normal, "Non-Color").outputs["Color"], normal_map.inputs["Color"])
        links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])
    if rough is not None:
        channels = nodes.new("ShaderNodeSeparateColor")  # (glTF reads roughness from green)
        links.new(image_node(nodes, rough, "Non-Color").outputs["Color"], channels.inputs["Color"])
        links.new(channels.outputs["Green"], bsdf.inputs["Roughness"])


def image_node(nodes, image, colorspace):
    node = nodes.new("ShaderNodeTexImage")
    node.image = image
    image.colorspace_settings.name = colorspace
    return node


def tinted(image, tint):
    """A copy of the image times the tint (in the image's own values), packed into the file."""
    import numpy

    copy = image.copy()
    copy.name = f"{image.name}_{'_'.join(str(round(c, 2)) for c in tint)}"
    pixels = numpy.array(image.pixels[:]).reshape(-1, 4)
    pixels[:, :3] *= numpy.array(tint)
    copy.pixels[:] = pixels.ravel()
    copy.pack()
    return copy


def dress_materials(armature, team):
    for obj in meshes_of(armature):
        tint = TEAM_TINTS[team] if obj.name.endswith(UNIFORM) else None
        for mat in (slot.material for slot in obj.material_slots if slot.material is not None):
            if obj.name.endswith(EYES):
                eye_color(mat)
            plain_material(mat, tint, see_through=obj.name.endswith(SEE_THROUGH))
            for key, value in look_of(obj).items():
                mat[key] = value
            if obj.name == BODY_NAME:
                add_pores(mat)
            shrink_images(mat, size_of(obj))


def look_of(obj):
    """What the engine is told of how the piece is drawn (as the material's custom properties)."""
    return SKIN_LOOK if obj.name == BODY_NAME else HAIR_LOOK if obj.name.endswith(HAIR) else {}


def size_of(obj):
    return SKIN_TEXTURE_SIZE if obj.name == BODY_NAME else piece_setting(obj, SHARP_PIECES, CLOTHES_TEXTURE_SIZE)


def add_pores(mat):
    """MakeHuman's skins come with color only: a fine normal map of pores and creases (made here,
    from noise) keeps the light off it from looking like plastic's."""
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = next(node for node in nodes if node.type == "BSDF_PRINCIPLED")
    normal_map = nodes.new("ShaderNodeNormalMap")
    normal_map.inputs["Strength"].default_value = PORE_STRENGTH
    links.new(image_node(nodes, pores_picture(), "Non-Color").outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])


def pores_picture():
    """A normal map of fine bumps: noise, softened a little, its slopes as normals."""
    import numpy

    existing = bpy.data.images.get(PORES)
    if existing is not None:
        return existing
    rng = numpy.random.default_rng(PORE_SEED)
    height = rng.random((PORE_PICTURE, PORE_PICTURE))
    for _ in range(PORE_SOFTENING):  # (each pass averages a texel with its four neighbours)
        height = (height + numpy.roll(height, 1, 0) + numpy.roll(height, -1, 0) + numpy.roll(height, 1, 1)
                  + numpy.roll(height, -1, 1)) / 5.0
    dx, dy = numpy.gradient(height * PORE_DEPTH)
    normal = numpy.dstack((-dy, -dx, numpy.ones_like(height)))
    normal /= numpy.linalg.norm(normal, axis=2, keepdims=True)
    image = bpy.data.images.new(PORES, PORE_PICTURE, PORE_PICTURE)
    image.pixels[:] = numpy.dstack((normal * HALF + HALF, numpy.ones_like(height))).ravel()
    image.pack()
    return image


def eye_color(mat):
    """The eyes' picture: MPFB draws them without one, which the exporter cannot carry."""
    nodes = mat.node_tree.nodes
    nodes.clear()
    node = nodes.new("ShaderNodeTexImage")
    node.image = bpy.data.images.load(EYE_PICTURE, check_existing=True)


def shrink_images(mat, most):
    """The material's pictures at most `most` pixels a side: a soldier is seen across a yard."""
    for image in images_of(mat):
        width, height = image.size
        if max(width, height) > most:
            image.scale(width * most // max(width, height), height * most // max(width, height))
            image.pack()


# --- The template's clips on this body -----------------------------------------------------------
def bones_from_root(armature):
    """The bones, each after its parent."""
    order = []

    def visit(bone):
        order.append(bone)
        for child in bone.children:
            visit(child)

    for root in (bone for bone in armature.data.bones if bone.parent is None):
        visit(root)
    return order


def source_bone_for(name, source):
    """The bone of the template's skeleton a bone of this rig moves like, or None."""
    if name in source.data.bones:
        return name
    for finger in FINGERS_LIKE_INDEX:
        like_index = name.replace(finger, "Index")
        if finger in name and like_index in source.data.bones:
            return like_index
    return None


def world_rotation(obj, matrix):
    return (obj.matrix_world.to_3x3() @ matrix.to_3x3()).to_quaternion()


def facing_turn(source, target):
    """A half turn about the vertical when the two skeletons face opposite ways, else none."""
    def left_side(armature):
        bone = armature.data.bones["LeftUpLeg"]
        hips = armature.data.bones[HIPS].head_local
        return (armature.matrix_world @ bone.head_local).x - (armature.matrix_world @ hips).x

    same = (left_side(source) > 0) == (left_side(target) > 0)
    return Quaternion() if same else Quaternion((0.0, 0.0, 1.0), math.pi)


def pose_bones(target, wanted, hips_offset=None):
    """Poses the target so each bone in `wanted` (name -> world rotation) turns that way; the hips
    move by `hips_offset` (world meters). Each bone is solved after its parent, with no scene update."""
    if hips_offset is None:
        hips_offset = Vector()
    to_armature = target.matrix_world.to_quaternion().inverted()
    posed = {}
    for bone in bones_from_root(target):
        parent = posed.get(bone.parent.name) if bone.parent else Matrix.Identity(4)
        local = bone.matrix_local if bone.parent is None else bone.parent.matrix_local.inverted() @ bone.matrix_local
        unposed = parent @ local
        basis = Matrix.Identity(4)
        if bone.name in wanted:
            rotation = unposed.to_quaternion().inverted() @ (to_armature @ wanted[bone.name])
            basis = rotation.to_matrix().to_4x4()
        if bone.parent is None:
            basis.translation = bone.matrix_local.to_3x3().inverted() @ (to_armature @ hips_offset)
        target.pose.bones[bone.name].matrix_basis = basis
        posed[bone.name] = unposed @ basis
    return posed


def match_rest(target, source, turn):
    """Bends the target's rest pose into the source's (each mapped bone pointing the same way), so a
    clip's turns away from the source's rest mean the same on the target."""
    wanted = {}
    for bone in target.data.bones:
        name = source_bone_for(bone.name, source)
        if name is None:
            continue
        rest = world_rotation(target, bone.matrix_local)
        source_bone = source.data.bones[name]
        aim = turn @ (source.matrix_world.to_3x3() @ (source_bone.tail_local - source_bone.head_local))
        now = target.matrix_world.to_3x3() @ (bone.tail_local - bone.head_local)
        wanted[bone.name] = now.rotation_difference(aim) @ rest
    pose_bones(target, wanted)
    bpy.context.view_layer.update()
    mpfb_class("rigservice", "RigService").apply_pose_as_rest_pose(target)


def retargeted_action(target, source, clip, turn, scale):
    """The source's clip as an action of the target: every frame, each bone turned as the source's
    turned from its rest, and the hips moved as far (times the bodies' size ratio)."""
    action = bpy.data.actions.new(clip)
    target.animation_data_create().action = action
    names = {bone.name: source_bone_for(bone.name, source) for bone in target.data.bones}
    hips_rest = source.matrix_world @ source.data.bones[HIPS].head_local
    start, end = (int(frame) for frame in source.animation_data.action.frame_range)
    for frame in range(start, end + 1):
        bpy.context.scene.frame_set(frame)
        wanted = {}
        for name, from_name in names.items():
            if from_name is None:
                continue
            pose = source.pose.bones[from_name]
            moved = world_rotation(source, pose.matrix) @ world_rotation(source, pose.bone.matrix_local).inverted()
            wanted[name] = turn @ moved @ turn.inverted() @ world_rotation(target, target.data.bones[name].matrix_local)
        bladed(wanted)
        hips = turn @ (source.matrix_world @ source.pose.bones[HIPS].head - hips_rest) * scale
        wanted.update(arms_on_rifle(target, pose_bones(target, wanted, hips), wanted))
        pose_bones(target, wanted, hips)
        key_pose(target, frame - start)
    target.animation_data.action = None
    return action


def bladed(wanted):
    """The spine turned to the right, bone by bone, in a shooter's stance (the head still ahead)."""
    for name, degrees in SPINE_TWIST.items():
        if name in wanted:
            wanted[name] = Quaternion((0.0, 0.0, 1.0), math.radians(degrees)) @ wanted[name]


def key_pose(target, frame):
    for pose in target.pose.bones:
        pose.rotation_mode = "QUATERNION"
        pose.keyframe_insert("rotation_quaternion", frame=frame)
        if pose.bone.parent is None:
            pose.keyframe_insert("location", frame=frame)


def add_clips(target):
    """The template's idle, run, shoot and death clips, as NLA tracks the exporter writes."""
    turn = scale = None
    for source_file, clip in fps.CLIPS.items():
        before = set(bpy.data.actions)
        made = fps.imported(os.path.join(fps.CHARACTERS, "Animations", "GLB format", source_file + ".glb"))
        source = next(obj for obj in made if obj.type == "ARMATURE")
        source.animation_data.action = next(a for a in bpy.data.actions
                                            if a not in before and fps.TARGETING_POSE not in a.name)
        if turn is None:
            turn = facing_turn(source, target)
            scale = hips_height(target) / hips_height(source)
            match_rest(target, source, turn)
        action = retargeted_action(target, source, clip, turn, scale)
        bpy.data.batch_remove(made + [a for a in bpy.data.actions if a not in before and a is not action])
        action.name = clip
        track = target.animation_data_create().nla_tracks.new()
        track.name = clip
        track.strips.new(clip, 0, action)


def hips_height(armature):
    return (armature.matrix_world @ armature.data.bones[HIPS].head_local).z


# --- Both hands on the rifle ---------------------------------------------------------------------
def body_axes(armature):
    """The body's forward, left and up at rest, in the armature's space."""
    forward, left = facing(armature)
    to_armature = armature.matrix_world.to_3x3().inverted()
    up = Vector((0, 0, 1))
    return (to_armature @ forward).normalized(), (to_armature @ left).normalized(), (to_armature @ up).normalized()


def rifle_frame(armature, chest_posed):
    """Where the rifle is (its middle, and its x, y, z axes) in the armature's space, as the chest
    stands in `chest_posed`: on the chest, its stock in the right shoulder."""
    chest = armature.data.bones[CHEST]
    turned = chest_posed.to_3x3() @ chest.matrix_local.to_3x3().inverted()
    axes = Matrix(body_axes(armature)).transposed()
    aimed = turned @ axes @ Matrix.Rotation(math.radians(RIFLE_YAW), 3, "Z")
    middle = chest_posed.translation + turned @ axes @ SHOULDER_POCKET + aimed @ Vector((RIFLE_HALF_LENGTH, 0.0, 0.0))
    return Matrix.Translation(middle) @ aimed.to_4x4()


def hand_basis(armature, side):
    """A hand's own fingers and palm directions (its local axes), from where its knuckles are."""
    bones = armature.data.bones
    hand = bones[f"{side}Hand"]
    to_hand = hand.matrix_local.to_3x3().inverted()
    fingers = to_hand @ (bones[f"{side}HandMiddle1"].head_local - hand.head_local)
    across = to_hand @ (bones[f"{side}HandIndex1"].head_local - bones[f"{side}HandPinky1"].head_local)
    palm = fingers.cross(across) * (1.0 if side == "Left" else -1.0)  # (a palm faces down with the index ahead)
    return orthonormal(fingers, palm)


def orthonormal(first, second):
    """Columns: `first`, `second` made square to it, and their cross."""
    x = first.normalized()
    y = (second - x * second.dot(x)).normalized()
    return Matrix((x, y, x.cross(y))).transposed()


def arms_on_rifle(armature, posed, clip_turns):
    """World rotations of both arms' bones that put the hands on the rifle, the body posed as `posed`;
    the fingers keep the clip's grip, turned with their hand."""
    frame = rifle_frame(armature, posed[CHEST])
    to_world = armature.matrix_world.to_quaternion()
    wanted = {}
    for side, (point, (fingers, palm), outward) in ARMS.items():
        fingers_at, palm_at = frame.to_3x3() @ fingers.normalized(), frame.to_3x3() @ palm
        wrist = frame @ point - fingers_at * KNUCKLES
        hand = orthonormal(fingers_at, palm_at) @ hand_basis(armature, side).inverted()
        pole = frame.to_3x3() @ Vector((0.0, ELBOW_OUT * outward, -1.0))
        solved = reach(armature, posed, side, wrist, pole=pole, hand=hand.to_quaternion())
        arm = {name: to_world @ rotation for name, rotation in solved.items()}
        wanted.update(arm)
        wanted.update(fingers_with_hand(clip_turns, f"{side}Hand", arm[f"{side}Hand"]))
    return wanted


def fingers_with_hand(clip_turns, hand, turned_hand):
    """The hand's finger bones (world rotations of the clip) turned along with the hand."""
    if hand not in clip_turns:
        return {}
    change = turned_hand @ clip_turns[hand].inverted()
    return {name: change @ turn for name, turn in clip_turns.items() if name.startswith(hand) and name != hand}


def reach(armature, posed, side, wrist, *, pole, hand):
    """Two-bone IK: armature-space rotations of the upper arm, forearm and hand putting the wrist at
    `wrist`, the elbow bent toward `pole`, the hand turned `hand`."""
    bones = armature.data.bones
    arm, fore = bones[f"{side}Arm"], bones[f"{side}ForeArm"]
    unposed_arm = posed[arm.parent.name] @ arm.parent.matrix_local.inverted() @ arm.matrix_local
    shoulder = unposed_arm.translation
    elbow = elbow_at(shoulder, wrist, pole, arm.length, fore.length)
    arm_turn = swung(unposed_arm.to_quaternion(), elbow - shoulder)
    unposed_fore = arm_turn @ (arm.matrix_local.inverted() @ fore.matrix_local).to_quaternion()
    return {arm.name: arm_turn, fore.name: swung(unposed_fore, wrist - elbow), f"{side}Hand": hand}


def swung(rotation, toward):
    """`rotation` swung (no twist) so its y axis, a bone's length, points `toward`."""
    return (rotation @ Vector((0.0, 1.0, 0.0))).rotation_difference(toward) @ rotation


def elbow_at(shoulder, wrist, pole, upper, lower):
    reach_to = wrist - shoulder
    distance = min(reach_to.length, (upper + lower) * STRETCH)
    along = reach_to.normalized()
    ahead = (upper * upper - lower * lower + distance * distance) / (2.0 * distance)
    out = (pole - along * pole.dot(along)).normalized()
    return shoulder + along * ahead + out * math.sqrt(max(upper * upper - ahead * ahead, 0.0))


def chest_rifle(armature):
    """The rifle on the chest bone, where the hands reach for it in every clip."""
    gun = rifle(HELD_RIFLE_TEXTURE_SIZE)
    gun.name = "HeldRifle"
    chest = armature.data.bones[CHEST]
    frame = rifle_frame(armature, chest.matrix_local)
    mesh_to_frame = rifle_turn(Vector((1.0, 0.0, 0.0)), Vector((0.0, 0.0, 1.0))).to_4x4()
    held_by = chest.matrix_local @ Matrix.Translation((0.0, chest.length, 0.0))  # (a bone holds at its tail)
    gun.parent, gun.parent_type, gun.parent_bone = armature, "BONE", CHEST
    gun.matrix_parent_inverse = Matrix.Identity(4)
    gun.matrix_basis = held_by.inverted() @ frame @ mesh_to_frame


# --- The rifle -----------------------------------------------------------------------------------
HELD_RIFLE_TEXTURE_SIZE = 1024   # its 4k scanned maps, in a soldier's hands ...
VIEW_RIFLE_TEXTURE_SIZE = 2048   # ... and in the player's, close to the eye
_rifle = {}


def rifle(texture_size):
    """A new copy of the AKM (its mesh and maps shared, at most `texture_size` pixels a side), its
    origin at its middle."""
    if bpy.data.meshes.get(_rifle.get("mesh", "")) is None:  # (not loaded, or a scene reset dropped it)
        with bpy.data.libraries.load(RIFLE_BLEND, link=False) as (source, loaded):
            loaded.objects = [RIFLE_OBJECT]
        source_rifle = loaded.objects[0]
        source_rifle.data.transform(source_rifle.matrix_basis)  # (the file turns and sizes the object, not its mesh)
        lay_along_x(source_rifle.data)
        check_length(source_rifle.data)
        _rifle["mesh"] = source_rifle.data.name
        _rifle["muzzle"] = muzzle_side(source_rifle.data)
        bpy.data.objects.remove(source_rifle)
    shrink_images(bpy.data.meshes[_rifle["mesh"]].materials[0], texture_size)
    copy = bpy.data.objects.new("Rifle", bpy.data.meshes[_rifle["mesh"]])
    bpy.context.collection.objects.link(copy)
    return copy


def check_length(mesh):
    """The hold and the muzzle are placed by RIFLE_HALF_LENGTH (the hold is worked out before the
    rifle is loaded): a different rifle must change it."""
    low, high = bounds(mesh)
    half = (high.x - low.x) / 2
    assert abs(half - RIFLE_HALF_LENGTH) < LENGTH_TOLERANCE, f"the rifle is {half:.3f} m from middle to end"


def bounds(mesh):
    low = Vector([min(vertex.co[axis] for vertex in mesh.vertices) for axis in range(3)])
    high = Vector([max(vertex.co[axis] for vertex in mesh.vertices) for axis in range(3)])
    return low, high


def lay_along_x(mesh):
    """The mesh turned so its length runs along x and its height along z, its middle at the origin."""
    low, high = bounds(mesh)
    size = high - low
    long_axis, short_axis = max(range(3), key=lambda axis: size[axis]), min(range(3), key=lambda axis: size[axis])
    height_axis = 3 - long_axis - short_axis
    axes = [Vector([1.0 if axis == which else 0.0 for axis in range(3)]) for which in (long_axis, height_axis)]
    turn = Matrix((axes[0], axes[1].cross(axes[0]), axes[1]))  # rows: what becomes x, y, z
    mesh.transform(turn.to_4x4() @ Matrix.Translation(-(low + high) / 2))


def muzzle_side(mesh):
    """+1 when the muzzle is the rifle's +x end (the thin one; the stock end is tall), else -1."""
    xs = [vertex.co.x for vertex in mesh.vertices]
    low, high = min(xs), max(xs)
    end = (high - low) * 0.1

    def height(near):
        zs = [vertex.co.z for vertex in mesh.vertices if abs(vertex.co.x - near) < end]
        return max(zs) - min(zs)

    return 1.0 if height(high) < height(low) else -1.0


def rifle_turn(forward, up):
    """The rotation that points the rifle's muzzle along `forward`, its top toward `up`."""
    along = Vector((_rifle["muzzle"], 0.0, 0.0))
    side = forward.cross(up).normalized()
    up = side.cross(forward).normalized()
    goal = Matrix((forward.normalized(), side, up)).transposed()
    source = Matrix((along, Vector((0.0, -_rifle["muzzle"], 0.0)), Vector((0.0, 0.0, 1.0)))).transposed()
    return goal @ source.inverted()


def facing(armature):
    """The way the body faces, and its left (world)."""
    bones = armature.data.bones
    left = (armature.matrix_world @ bones["LeftUpLeg"].head_local) - (armature.matrix_world @ bones[HIPS].head_local)
    left.z = 0.0
    return left.normalized().cross(Vector((0.0, 0.0, 1.0))), left.normalized()


def view_rifle(eye):
    """The rifle in first person, as the template's view blaster is: under an empty that weapon.rb
    turns (Weapon::HELD, a half turn about the eye's up, and its kick). The rifle's place under it
    is set in the engine's axes, which the exporter's conversion of a child under the eye does not
    keep (x right, y up, z behind the eye, as Blender's camera axes are)."""
    bpy.data.objects.remove(bpy.data.objects[VIEW_HOLDER], do_unlink=True)
    holder = kit.empty(VIEW_HOLDER, (0.0, 0.0, 0.0), props={"view_model": True})
    holder.parent = eye
    holder.matrix_parent_inverse = Matrix.Identity(4)
    holder.location = fps.VIEW_BLASTER_OFFSET
    holder.rotation_euler = (0.0, math.radians(fps.HALF_TURN), 0.0)
    gun = rifle(VIEW_RIFLE_TEXTURE_SIZE)
    gun.name = "ViewRifle"
    gun.parent = holder
    gun.matrix_parent_inverse = Matrix.Identity(4)
    held = Matrix.Rotation(math.radians(fps.HALF_TURN), 4, "Y")
    place = held.inverted() @ (VIEW_RIFLE_MIDDLE - Vector(fps.VIEW_BLASTER_OFFSET))
    # (its +x toward the eye's back, turned in)
    muzzle_ahead = Matrix.Rotation(math.radians(VIEW_RIFLE_TOE_IN - fps.QUARTER_TURN), 4, "Y")
    muzzle_on_x = Matrix.Identity(4) if _rifle["muzzle"] > 0 else Matrix.Rotation(math.pi, 4, "Y")
    gun.matrix_basis = Y_UP.inverted() @ Matrix.Translation(place) @ muzzle_ahead @ muzzle_on_x @ Y_UP
    muzzle = kit.empty(MUZZLE, (_rifle["muzzle"] * RIFLE_HALF_LENGTH, 0.0, BORE_HEIGHT), parent=gun)
    muzzle.matrix_parent_inverse = Matrix.Identity(4)


# --- The prefabs ---------------------------------------------------------------------------------
def face_forward(armature):
    """MakeHuman's people face -y; the template's soldiers face +y (the engine's -z, the way a
    fighter looks and walks): a half turn, the clips and the rifle going with the armature."""
    armature.rotation_euler.z += math.pi


def build_soldier(team, out_dir):
    """prefabs/soldier_<team>.glb: the body, its clips and its rifle, under one root, facing as the
    template's soldiers face."""
    clear_scene()
    armature = dressed_human(team)
    rename_bones(armature)
    face_on_head(armature, body_of(armature))
    gloves_on_hands(armature)
    hide_covered_skin(armature)
    for obj in meshes_of(armature):
        if obj.name.startswith(CLOTHES_PREFIX):  # (the body keeps its detail: its face is seen close)
            decimate(obj)
    dress_materials(armature, team)
    add_clips(armature)
    chest_rifle(armature)
    face_forward(armature)
    fps.scene_to_prefab_root(f"Soldier{team}", {"script": "soldier.rb", "team": team.lower()})
    fps.export(os.path.join(out_dir, "prefabs", f"soldier_{team.lower()}.glb"), animations=True, image_format="JPEG")
