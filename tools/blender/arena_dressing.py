"""The arena's wear: grime up the foot of its walls, rain streaks down from their tops and stains
between, puddles on the asphalt, and power lines slung over the yard. Everything here is made here,
not downloaded: noise drawn into pictures, and wires hung the way cables hang. Used by build_arena.py.
"""

import math

import bpy
from mathutils import Vector

import scene_kit as kit

HALF = 0.5
SEED = 11

# --- Pictures of noise ---------------------------------------------------------------------------
def value_noise(shape, cells, rng):
    """Smooth noise over a picture of `shape` (rows, columns): random values on a grid of `cells`
    (rows, columns), eased between. It wraps round, so the picture tiles."""
    import numpy

    (height, width), (rows, columns) = shape, cells
    grid = rng.random((rows, columns))
    ys, xs = numpy.arange(height) * rows / height, numpy.arange(width) * columns / width
    y0, x0 = ys.astype(int), xs.astype(int)
    fy, fx = eased(ys - y0)[:, None], eased(xs - x0)[None, :]
    y1, x1 = (y0 + 1) % rows, (x0 + 1) % columns
    top = grid[y0][:, x0] + (grid[y0][:, x1] - grid[y0][:, x0]) * fx
    bottom = grid[y1][:, x0] + (grid[y1][:, x1] - grid[y1][:, x0]) * fx
    return top + (bottom - top) * fy


def eased(t):
    return t * t * (3.0 - 2.0 * t)


def fractal(shape, octaves, rng):
    """Value noise of several sizes, (cells, weight) each, summed and spread over 0 to 1."""
    total = sum(weight * value_noise(shape, cells, rng) for cells, weight in octaves)
    return (total - total.min()) / max(total.max() - total.min(), 1e-6)


def picture(name, rgba):
    """A packed picture (its rows from the bottom up, as Blender keeps them) of an RGBA array."""
    height, width, _ = rgba.shape
    image = bpy.data.images.new(name, width, height, alpha=True)
    image.pixels[:] = rgba.ravel()
    image.pack()
    return image


def blended(name, image, color, roughness):
    """A see-through material: `color` (linear), its alpha from the picture's."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = nodes[kit.PRINCIPLED_BSDF]
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = image
    links.new(texture.outputs["Alpha"], bsdf.inputs["Alpha"])
    mat.surface_render_method = "BLENDED"
    return mat


# --- Grime, streaks and stains on the walls -----------------------------------------------------
# The three are drawn into one picture of the wall's whole height, one see-through strip a wall:
# strips of their own a hair apart would be drawn in the order of the strips' middles, which turns
# over as the eye rises, so where they overlap the wall would change as the eye moves.
WEAR_REPEAT = 8.0            # meters of wall one picture covers
WEAR_TEXELS = 256            # pixels a meter, along the wall and up it
WALL_GAP = 0.012             # meters off the bricks the wear lies
GRIME_HEIGHT = 2.2           # meters up the wall the dirt splashed at its foot climbs
STREAKS_HEIGHT = 3.4         # meters down from the top the rain's streaks run
# Dirt is not one shade: soot, mud, green damp and rust, mixed over the wall in broad drifts.
SOOT = (0.014, 0.013, 0.011)
MUD = (0.1, 0.066, 0.036)
ALGAE = (0.035, 0.055, 0.016)
RUST = (0.16, 0.065, 0.022)
TINT_SPREAD = [((2, 8), 0.7), ((6, 30), 0.3)]  # how the tints drift over a picture
TINT_SHARPNESS = 3.0         # each spot mostly one tint, not a grey average of all
# "strength" scales the dirt before it is capped at "most": the filmic curve flattens a light
# darkening, so the dirt must cover most of the bricks where it is thick to read as dirt at all.
# "most" stays under the engine's opaque core (0.9), and so does WEAR_MOST where the layers overlap,
# so the dirt is mixed with the bricks everywhere.
WEAR_MOST = 0.88
GRIME = {"tints": (SOOT, MUD, ALGAE), "strength": 3.0, "most": 0.88, "falloff": 1.1, "streakiness": 0.5}
STREAKS = {"tints": (SOOT, SOOT, RUST), "strength": 2.8, "most": 0.86, "falloff": 0.6, "streakiness": 0.95}
PATCHES = [((3, 24), 0.6), ((8, 80), 0.3), ((32, 320), 0.1)]  # blotches, over a wall picture
DRIPS = [((1, 360), 0.7), ((1, 840), 0.3)]                      # vertical runs, a few texels wide
DRIP_SHARPNESS = 3.0         # drips as the noise's peaks only
PATCH_FLOOR = 0.08           # the dirt's share between blotches
PATCH_CONTRAST = 1.6         # blotches as the noise's highs: clean brick between them
RISES = [((1, 12), 0.6), ((1, 46), 0.3), ((1, 140), 0.1)]         # how far the dirt climbs, along the wall
RISE_FLOOR = 0.3             # the least of the picture the dirt climbs, where it climbs least
WEAR_ROUGHNESS = 0.9
# Stains anywhere up the wall: soot and water marks in sparse blotches, smeared down by the rain.
STAINS = {"tints": (SOOT, MUD, RUST), "most": 0.75}
STAIN_BLOTCHES = [((2, 7), 0.55), ((5, 23), 0.3), ((16, 110), 0.15)]  # taller than wide: run down by rain
STAIN_RUNS = [((1, 80), 0.7), ((1, 180), 0.3)]                         # its vertical runs, a hand wide
STAIN_COVER = 0.58           # the blotches' noise level under which the wall is clean
STAIN_SOFTNESS = 0.1         # how far over it a stain takes to darken fully
STAIN_SMEAR = 0.6            # the share of a stain the rain's vertical runs carry


SRGB_KNEE = 0.0031308        # sRGB's curve: straight under the knee, a power over it
SRGB_SLOPE = 12.92
SRGB_GAMMA = 2.4
SRGB_SCALE, SRGB_LIFT = 1.055, 0.055


def srgb(linear):
    """Linear colors as a picture's pixels keep them (sRGB)."""
    import numpy

    curved = SRGB_SCALE * numpy.power(linear, 1.0 / SRGB_GAMMA) - SRGB_LIFT
    return numpy.where(linear <= SRGB_KNEE, linear * SRGB_SLOPE, curved)


def tinted(shape, tints, rng):
    """An RGB picture (linear) of the tints, each where its own noise is strongest."""
    import numpy

    weights = [fractal(shape, TINT_SPREAD, rng) ** TINT_SHARPNESS for _ in tints]
    mixed = sum(weight[..., None] * numpy.array(tint) for weight, tint in zip(weights, tints, strict=True))
    return mixed / (sum(weights)[..., None] + 1e-6)


def painted(name, image, roughness):
    """A see-through material whose color and alpha both come from the picture."""
    mat = blended(name, image, (1.0, 1.0, 1.0), roughness)
    nodes = mat.node_tree.nodes
    texture = next(node for node in nodes if node.type == "TEX_IMAGE")
    mat.node_tree.links.new(texture.outputs["Color"], nodes[kit.PRINCIPLED_BSDF].inputs["Base Color"])
    return mat


def wear_layer(look, height, rng):
    """Dirt `height` pixels high (RGBA, linear), thickest at its bottom row, thinning upward, in
    blotches and vertical drips."""
    import numpy

    width = round(WEAR_REPEAT * WEAR_TEXELS)
    up = numpy.linspace(0.0, 1.0, height)[:, None]
    patches = PATCH_FLOOR + (1.0 - PATCH_FLOOR) * fractal((height, width), PATCHES, rng) ** PATCH_CONTRAST
    drips = fractal((1, width), DRIPS, rng) ** DRIP_SHARPNESS
    rise = RISE_FLOOR + (1.0 - RISE_FLOOR) * fractal((1, width), RISES, rng)  # no level line where it ends
    thinning = numpy.clip(1.0 - up / rise, 0.0, 1.0) ** look["falloff"]
    reach = thinning * (1.0 - look["streakiness"] + look["streakiness"] * drips)
    alpha = numpy.clip(reach * patches * look["strength"], 0.0, look["most"])
    return numpy.dstack((tinted((height, width), look["tints"], rng), alpha))


def stain_layer(height, rng):
    """Sparse blotches `height` pixels high (RGBA, linear), each smeared into vertical runs."""
    import numpy

    width = round(WEAR_REPEAT * WEAR_TEXELS)
    blotches = numpy.clip((fractal((height, width), STAIN_BLOTCHES, rng) - STAIN_COVER) / STAIN_SOFTNESS, 0.0, 1.0)
    smear = 1.0 - STAIN_SMEAR + STAIN_SMEAR * fractal((1, width), STAIN_RUNS, rng)
    return numpy.dstack((tinted((height, width), STAINS["tints"], rng), blotches * smear * STAINS["most"]))


def over(top, under):
    """`top` laid over `under` (RGBA, linear, as tall as each other)."""
    import numpy

    top_alpha, under_alpha = top[..., 3:], under[..., 3:] * (1.0 - top[..., 3:])
    alpha = top_alpha + under_alpha
    rgb = (top[..., :3] * top_alpha + under[..., :3] * under_alpha) / numpy.maximum(alpha, 1e-6)
    return numpy.dstack((rgb, alpha))


def padded(layer, height, *, at_top):
    """A layer set at the bottom (or the top) of a clear picture `height` pixels high."""
    import numpy

    clear = numpy.zeros((height - layer.shape[0], *layer.shape[1:]))
    return numpy.vstack((clear, layer) if at_top else (layer, clear))


def wall_wear_picture(name, wall_height, rng):
    """The wall's whole height: stains anywhere, grime over them at the foot, streaks from the top."""
    import numpy

    height = round(wall_height * WEAR_TEXELS)
    grime = padded(wear_layer(GRIME, round(GRIME_HEIGHT * WEAR_TEXELS), rng), height, at_top=False)
    streaks = padded(wear_layer(STREAKS, round(STREAKS_HEIGHT * WEAR_TEXELS), rng)[::-1], height, at_top=True)
    wear = over(streaks, over(grime, stain_layer(height, rng)))
    return picture(name, numpy.dstack((srgb(wear[..., :3]), numpy.minimum(wear[..., 3], WEAR_MOST))))


def wall_faces(half_yard):
    """(from, to, inward normal) along the foot of each wall's yard side, a hair off the bricks."""
    inner = half_yard - WALL_GAP
    corners = [(-inner, -inner), (inner, -inner), (inner, inner), (-inner, inner)]
    faces = []
    for index, start in enumerate(corners):
        end = corners[(index + 1) % len(corners)]
        along = Vector((end[0] - start[0], end[1] - start[1], 0.0))
        faces.append((Vector((*start, 0.0)), Vector((*end, 0.0)), Vector((0.0, 0.0, 1.0)).cross(along).normalized()))
    return faces


def wall_strip(name, face, height, mat):
    """The wall's face from its foot to `height` meters up, its picture repeating along it."""
    start, end, normal = face
    up = Vector((0.0, 0.0, height))
    corners = [start, end, end + up, start + up]
    if (corners[1] - corners[0]).cross(corners[3] - corners[0]).dot(normal) < 0:
        corners = [corners[1], corners[0], corners[3], corners[2]]
    repeats = (end - start).length / WEAR_REPEAT
    return quad(name, corners, [(0.0, 0.0), (repeats, 0.0), (repeats, 1.0), (0.0, 1.0)], mat)


def quad(name, corners, uvs, mat):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(corner) for corner in corners], [], [(0, 1, 2, 3)])
    layer = mesh.uv_layers.new()
    for loop, uv in zip(layer.data, uvs, strict=True):
        loop.uv = uv
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj["cast_shadow"] = False
    return obj


def build_wall_wear(half_yard, wall_height, rng):
    wear = painted("WallWear", wall_wear_picture("wall_wear", wall_height, rng), WEAR_ROUGHNESS)
    for index, face in enumerate(wall_faces(half_yard)):
        wall_strip(f"WallWear{index}", face, wall_height, wear)


# --- Puddles -------------------------------------------------------------------------------------
# A puddle is still water (the engine's water: it mirrors the walls and the sky, and the asphalt
# shows through it) in a ragged outline, on a damp patch of darker asphalt reaching past its edge.
PUDDLE_LOBES = range(2, 7)     # the outline's waves round the puddle: as many lobes as each
PUDDLE_LOBE_SIZE = 0.22        # how far each lobe swells or pinches the outline, of the radius, at most
PUDDLE_SIDES = 96              # corners of the water's outline
PUDDLE_DAMP_REACH = 1.45       # the damp patch's reach, of the water's outline
PUDDLE_PICTURE = 256           # pixels across a damp patch's picture
PUDDLE_GRAIN = [((6, 6), 0.6), ((16, 16), 0.3), ((48, 48), 0.1)]  # how raggedly the damp dries out
PUDDLE_GRAIN_REACH = 0.35      # how far the grain moves the damp's edge in and out, of its reach
PUDDLE_DAMP_MOST = 0.85        # the damp's opacity at the water's edge (under the opaque core)
DAMP_COLOR = (0.006, 0.006, 0.0065)  # asphalt soaked dark
DAMP_ROUGHNESS = 0.3
PUDDLE_WATER_COLOR = (0.01, 0.011, 0.01)  # what the water fades to: the dark of soaked asphalt
# Dirty rainwater, as murky as water gets: the asphalt under it darkens, most where the eye looks
# through it at a slant (the longer way through it), and its reflections stand out.
PUDDLE_MURK = 10.0             # light lost per meter (the engine's most)
PUDDLE_WATER = {"wave_height": 0.0004, "wavelength": 0.5, "wave_speed": 0.4, "foam_width": 0.0, "refraction": 0.005,
                "absorption_red": PUDDLE_MURK, "absorption_green": PUDDLE_MURK, "absorption_blue": PUDDLE_MURK}
PUDDLE_WATER_ROUGHNESS = 0.02
DAMP_HEIGHT = 0.003            # meters over the asphalt
WATER_HEIGHT = 0.03            # meters over the asphalt: deep enough for the murk to darken it
# (x, y, meters across, heading in degrees) on the red half; the blue half has the same turned.
PUDDLES = [(-7.5, -6.5, 3.2, 20.0), (9.0, -11.0, 2.4, 70.0), (-1.0, -9.5, 1.8, 0.0), (12.5, -3.0, 2.0, 35.0)]


def puddle_shape(rng):
    """The outline's radius, of its mean, at an angle: a few lobes of random size and phase."""
    lobes = [(count, rng.uniform(-PUDDLE_LOBE_SIZE, PUDDLE_LOBE_SIZE) / count ** HALF, rng.uniform(0.0, math.tau))
             for count in PUDDLE_LOBES]
    return lambda angle: 1.0 + sum(size * math.cos(count * angle + phase) for count, size, phase in lobes)


def damp_picture(name, shape, rng):
    """Damp inside PUDDLE_DAMP_REACH of the outline, drying out raggedly toward its edge."""
    import numpy

    size = PUDDLE_PICTURE
    across = numpy.linspace(-1.0, 1.0, size)
    x, y = across[None, :], across[:, None]
    reach = numpy.vectorize(shape)(numpy.arctan2(y, x)) * PUDDLE_DAMP_REACH / max_reach(shape)
    grain = (fractal((size, size), PUDDLE_GRAIN, rng) - HALF) * PUDDLE_GRAIN_REACH
    beyond_water = (1.0 - numpy.hypot(x, y) / reach) / (1.0 - 1.0 / PUDDLE_DAMP_REACH)  # 1 at the water's edge
    alpha = numpy.clip(beyond_water + grain, 0.0, 1.0) ** HALF * PUDDLE_DAMP_MOST
    rgba = numpy.dstack((numpy.broadcast_to(numpy.array(DAMP_COLOR), (size, size, 3)), alpha))
    return picture(name, rgba)


def max_reach(shape):
    """The outline's farthest, of its mean (so the damp patch, scaled to it, fits its picture)."""
    return max(shape(math.tau * side / PUDDLE_SIDES) for side in range(PUDDLE_SIDES)) * PUDDLE_DAMP_REACH


def water_outline(name, shape, radius, mat):
    """A flat fan of water, its middle and the outline's corners, facing up."""
    ring = [(radius * shape(angle) * math.cos(angle), radius * shape(angle) * math.sin(angle), 0.0)
            for angle in (math.tau * side / PUDDLE_SIDES for side in range(PUDDLE_SIDES))]
    faces = [(0, 1 + side, 1 + (side + 1) % PUDDLE_SIDES) for side in range(PUDDLE_SIDES)]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([(0.0, 0.0, 0.0), *ring], [], faces)
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj["cast_shadow"] = False
    return obj


def damp_patch(name, shape, radius, mat):
    half = radius * max_reach(shape)
    corners = [Vector((-half, -half, 0.0)), Vector((half, -half, 0.0)), Vector((half, half, 0.0)),
               Vector((-half, half, 0.0))]
    return quad(name, corners, [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)], mat)


def place(obj, x, y, height, heading):
    obj.location = (x, y, height)
    obj.rotation_euler = (0.0, 0.0, math.radians(heading))


def build_puddles(mirror, rng):
    water = kit.water_material("PuddleWater", PUDDLE_WATER_COLOR, **PUDDLE_WATER)
    water.node_tree.nodes[kit.PRINCIPLED_BSDF].inputs["Roughness"].default_value = PUDDLE_WATER_ROUGHNESS
    for index, (x, y, size, heading) in enumerate(PUDDLES):
        shape = puddle_shape(rng)
        damp = blended(f"Damp{index}", damp_picture(f"damp{index}", shape, rng), DAMP_COLOR, DAMP_ROUGHNESS)
        for side, suffix in ((1.0, "A"), (mirror, "B")):
            turn = heading + (0.0 if side > 0 else 180.0)
            place(water_outline(f"Puddle{index}{suffix}", shape, size * HALF, water), x * side, y * side,
                  WATER_HEIGHT, turn)
            place(damp_patch(f"Damp{index}{suffix}", shape, size * HALF, damp), x * side, y * side, DAMP_HEIGHT, turn)


# --- Power lines ---------------------------------------------------------------------------------
WIRE_RADIUS = 0.011          # meters
WIRE_SAG = 0.7               # meters the middle of a span hangs under its ends
WIRE_POINTS = 24             # points along a span
WIRE_SPACING = 0.32          # meters between the wires of one line
WIRE_COLOR = (0.015, 0.015, 0.015)
WIRE_ROUGHNESS = 0.55
POLE_WIDTH = 0.09           # meters across the steel post each line hangs from, on the wall's top
ARM_SIZE = (0.07, 0.9, 0.07)  # ... and its crossarm, the wires on top of it
BRACKET_COLOR = (0.08, 0.08, 0.085)
# (y of the line, height of its ends, wires) on the red half, across the yard from wall to wall.
LINES = [(-6.0, 5.9, 3), (-11.5, 5.7, 2)]


def dark(name, color, roughness):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes[kit.PRINCIPLED_BSDF]
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def wire(name, start, end, mat):
    """A cable hanging between two points: a parabola (as a short, taut cable's catenary is)."""
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions = "3D"
    curve.bevel_depth = WIRE_RADIUS
    spline = curve.splines.new("POLY")
    spline.points.add(WIRE_POINTS - 1)
    for index, point in enumerate(spline.points):
        t = index / (WIRE_POINTS - 1)
        sag = WIRE_SAG * (1.0 - (2.0 * t - 1.0) ** 2)
        point.co = (*(start.lerp(end, t) - Vector((0.0, 0.0, sag))), 1.0)
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target="MESH")
    return bpy.context.view_layer.objects.active


def pole(name, x, y, wall_top, height, *, steel):
    """A steel post standing on the wall's top, a crossarm at `height` for the wires to rest on."""
    tall = height - wall_top
    kit.box(f"{name}Post", (x, y, wall_top + tall * HALF), (POLE_WIDTH, POLE_WIDTH, tall), mat=steel)
    kit.box(f"{name}Arm", (x, y, height), ARM_SIZE, mat=steel)


def build_power_lines(across, wall_top, mirror):
    """Lines from wall to wall, their posts `across` meters either side of the middle (on the walls' tops)."""
    cable = dark("Cable", WIRE_COLOR, WIRE_ROUGHNESS)
    steel = dark("Bracket", BRACKET_COLOR, WIRE_ROUGHNESS)
    for index, (y, height, count) in enumerate(LINES):
        for side, suffix in ((1.0, "A"), (mirror, "B")):
            for end in (-across, across):
                pole(f"Pole{index}{suffix}{'W' if end < 0 else 'E'}", end, y * side, wall_top, height, steel=steel)
            for strand in range(count):
                offset = (strand - (count - 1) * HALF) * WIRE_SPACING
                rest = height + ARM_SIZE[2] * HALF + WIRE_RADIUS
                wire(f"Wire{index}{strand}{suffix}", Vector((-across, y * side + offset, rest)),
                     Vector((across, y * side + offset, rest)), cable)


def build_dressing(half_yard, wall_thickness, wall_height, wall_top, mirror):
    import numpy

    build_wall_wear(half_yard, wall_height, numpy.random.default_rng(SEED))
    build_puddles(mirror, numpy.random.default_rng(SEED + 1))  # (their own draws: wall changes leave them be)
    build_power_lines(half_yard + wall_thickness * HALF, wall_top, mirror)
