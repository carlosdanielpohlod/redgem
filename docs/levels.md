---
description: "Levels made in Blender or the editor: custom properties, physics, lighting, environment, scatter."
---

# Levels, lighting and Blender

## How a scene is made

1. Model the level in Blender. Gameplay is configured with **custom properties**
   (*Object Properties → Custom Properties*), e.g. `script = "coin.rb"`, `trigger = true`.
2. Export to `scene.glb` (glTF binary). The exporter writes custom properties to each node's `extras`.
3. The runtime loads the `.glb` with cgltf, reads the extras, builds physics bodies and instantiates
   the Ruby class named after each script (`camera_follow.rb` → `CameraFollow`).

A game is just a folder:

```
games/platformer/
  scene.glb          # exported from Blender
  platformer.blend   # the editable source
  scripts/*.rb       # behaviours
```

## Look of a scene: environment, lights and effects

Scenes are drawn in HDR and finished with bloom (bright things glow), filmic tone mapping, a
vignette and anti-aliasing. One object with the property `environment = true` (GameObject >
Environment in the editor, or a Blender empty) sets the mood through its properties:

| Property | Meaning |
|----------|---------|
| `atmosphere` | `true` (the default) draws the sky from the air itself: blue overhead, paler and hazier toward the horizon, red and gold when the sun is low, the sun's light reddened as it crosses the air, the light of that sky on every surface, and haze on far things (see "The air") |
| `atmosphere_haze` | how much haze the air holds: 1 (the default) is a clear day, 3 to 6 a humid or summer haze (whiter sky, thicker air far away), 0 only the air's molecules |
| `aerial_perspective` | the world's distances times this as they cross the air (1, the default, is as they are): a small world looks as deep as a large one with 5 to 20; 0 puts no haze on things |
| `clouds`, `cloud_height` | a layer of clouds lit by the sun, 0 (a clear sky, unless given) to 1 (overcast), its underside `cloud_height` meters up (1500 unless given); they drift with the wind and their shadows sweep the ground |
| `sky_top`, `sky_horizon`, `ground_color` | colors of the sky gradient, as `#rrggbb`; they also light the scene (with `atmosphere`, only `ground_color` counts: the ground the air's light bounces off far away) |
| `fog_color`, `fog_density` | distance fog. The sky and the sun light it, so it darkens at dusk and in a dim scene. `fog_color` is its tint: white (the default) throws back their light as it comes, `#d0d8ff` a cooler fog |
| `fog_height`, `fog_falloff` | experimental: fog that lies low. `fog_density` is its thickness at `fog_height` meters, and it thins by e every 1/`fog_falloff` meters up (0, the default, keeps it as thick at any height). Fog that lies low, and `haze`, cover the sky near the horizon too, so they fade into it; fog as thick at any height leaves the sky clear |
| `fog_sun_scatter` | experimental: how much sunlight the fog throws toward the eye: looking toward the sun, fog glows (0, the default, is none; 1 is a lot). With shadows on, fog in a shadow takes no sunlight: shafts of light fall between a wood's trunks and through a window |
| `haze` | experimental: the thin air of long distances, per meter (0, the default, is none; 0.0002 to 0.001 suits open land): far hills turn pale and blue, as it takes blue out of their light first. It thins with height too, by e every 1200 m |
| `fog_start`, `fog_ramp` | meters from the eye with no air at all (no fog, `haze` or `atmosphere` haze), and meters past that over which it comes in evenly (both 0, the default: from the eye). Far trees drawn as impostors, water, particles and the sky meet the same air. Fog thick enough to hide what is far, with a start, keeps the near view clear |
| `ambient`, `exposure` | strength of the sky's light, overall brightness |
| `bloom`, `vignette`, `sun_glow` | glow around bright things (what shows over 3 EV above middle grey, past where the tone curve keeps detail; the sky only over 6 EV, so a bright overcast does not glow over the leaves in front of it but the sun's disc does), dark corners, the sun's disc and halo (0 turns each off) |
| `wind` | how much foliage sways |
| `shadows` | darkness of the sun's shadows (0 = none, 1 = full) |
| `ambient_occlusion` | darkening of the ambient light in creases and contact areas (0 = none, 1 = full); above 0, small contact shadows of the sun too, and the sky's light kept off what a roof, a canopy or a wall hides from the sky (interiors and deep shade) |
| `contrast`, `saturation` | the grade, in the scene's light before the tone curve: 1 leaves it as it is. Contrast steepens the light around middle grey, as film does; saturation lowers or raises color at the same brightness |
| `tone_mapping` | experimental: the curve the light is shown through. The standard one (the default, an ACES fit) bends each color channel on its own, so bright greens slide toward yellow-lime and bright reds toward pink. `"filmic"` is the same fit keeping each color's hue as it brightens, pale toward white as film is: suits sunlit foliage. `"agx"` is flatter and paler. All three show middle grey alike |
| `grain`, `aberration` | film grain, and color fringes toward the corners as through a lens (0 turns each off) |
| `sky_image`, `sky_rotation`, `sky_intensity` | a picture of the sky in the game's `images/` folder, drawn behind everything and lighting the scene (see "A sky picture"), the degrees it is turned around the vertical, and its brightness (1 = as the picture is) |
| `msaa` | samples per pixel of the scene's picture (2, 4 or 8; 0, the default, is one): smoother edges, and grass and leaves whose cut-out edges are smoothed too |
| `antialias` | `"temporal"` smooths edges with the frames before (see "Large outdoor scenes"); anything else, the default, smooths them after the picture is drawn |
| `shadow_cascades`, `shadow_distance` | sun shadows over a large area: 1 to 4 maps around the camera, each reaching farther, the last `shadow_distance` meters (150 unless given) |
| `shadow_softness` | how wide the sun is, in degrees: shadows grow softer the farther they fall from what casts them (the real sun is about 0.5; 0, the default, keeps every edge equally soft) |
| `local_shadows` | how many point and spot lights may cast shadows at once, 0 to 4 (4 unless given; the player's quality may allow fewer): of the lights whose `cast_shadow` is on, those that matter most to the camera |
| `auto_exposure` | `true` adapts the exposure to how bright the scene is, as eyes do: brighter in the dark, darker in bright light, over a moment (see "Auto exposure"; off unless given) |
| `exposure_min_ev`, `exposure_max_ev` | the darkest and brightest scene auto exposure adapts to, in EV (doublings of brightness: 0 is a scene whose average is middle grey; -4 and 4 unless given) |
| `exposure_speed_up`, `exposure_speed_down` | how fast it adapts, per second (0 to 100), when the scene got brighter and when it got darker (3 and 1 unless given: eyes adapt to light faster than to the dark) |
| `exposure_compensation` | EV the adapted picture is brightened by (negative: darkened; 0 unless given) |
| `foliage_translucency` | how much light comes through leaves lit from behind, 0 to 1 (0.5 unless given): foliage between the camera and the sun, or under the sky, glows with its own color |
| `foliage_occlusion` | how much leaves darken toward the heart and the underside of their tree's crown, 0 to 1 (0, off, unless given): the sky's light most, the sun's a little, so a crown is bright on its sunlit top and dark inside. A leaf's depth is read from where it sits in the box round its mesh's leaves, placed or scattered copies, meshes and impostors alike; a flat, wide patch (grass, ground cover) is no crown and is left alone |
| `glow_limit` | the brightest glowing particles together make a pixel, in linear light (2 to 4 suits fire): many flames or sparks over each other come near it and keep their color instead of washing out to white (0, the default, sets no limit) |

Without one, scenes get a clear day. Other things worth knowing: the 16 point and spot lights
nearest to the camera are used each frame (so a street can have dozens of lamps); the sun casts
soft shadows around the camera; and materials use their glTF normal, roughness/metallic, occlusion
and emission textures.

**Point and spot lights.** A spot light shines within its cone: full strength inside Blender's
spot size minus its blend (glTF's inner cone), fading smoothly to nothing at the spot size (the
outer cone). Point and spot lights cast no shadow unless their object has the custom property
`cast_shadow = true` (in the editor: a toggle property of that name in the Inspector's
properties). Then, of the lights that matter most to the camera, up to `local_shadows` (four
unless the environment says fewer) cast shadows each frame: a spot one picture down its cone,
a point light six (a cube around it), all 512 texels a side in one atlas of sixteen, filtered as
the sun's (so at most two point lights cast shadows at once, with up to two spots beside them). They cost a
pass over the scene per picture, so give shadows to the few lights that need them (the torch in a
corridor, the lamp over a table) rather than to every lamp. The player's quality caps them: ultra
four, high two, medium one, low none; a graphics card that cannot hold them draws none. The
objects whose `cast_shadow` is false stay out of these shadows too. An object holding both a
mesh and a light shares the one property, so put a lamp's shade on an object of its own (Blender
always does). When more lights want shadows than are allowed, the ones nearest the camera get
them, and a light that drops out of the budget loses its shadow at once. A light's intensity and color can change while the game runs (see
[Gameplay recipes](scripting/gameplay.md#light-that-flickers-and-fades)).

### Changing the look while the game runs

A script changes the environment object's settings with `Environment`, and the next frame drawn
shows them: a day that turns to night, fog rolling in, a flash of lightning.

```ruby
Environment[:sky_intensity] = 0.15                      # dusk: the sky picture and its light dim
Environment.set(sky_image: "night_sky", ambient: 0.5,   # a picture of its own for the night
                fog_color: [200, 210, 235], fog_density: 0.004)
Environment[:fog_color]                                 # => "#c8d2eb"
Environment[:bloom] = nil                               # back to the default
```

Every property of the table above can be changed. Colors take a name (`:orange`), `[r, g, b]`
from 0 to 255 or `"#rrggbb"`. A number or a color costs nothing; a `sky_image` drawn for the
first time loads that picture and works out its light, which takes a moment, so first swap to a
new sky at a cut or when it is dark. Skies drawn before are kept on the graphics card (the last
few, within a memory budget), so swapping back to one — day to night and back — costs nothing,
unless its file changed since, in which case it is loaded anew. The scene needs an environment object (`Environment.present?`); a scene without
one refuses changes. Each machine keeps its own look, so a game played together changes it on
every machine, and a scene loaded anew starts from its own file.

### See-through materials and wind

Blender's material settings decide how a material shows what is behind it (the glTF exporter
writes them as the material's alpha mode):

| Alpha mode | Drawn as | For |
|------------|----------|-----|
| Opaque | whole: its alpha is not looked at | almost everything |
| Mask (alpha clip) | cut out where its alpha is below the material's cutoff | leaves, grass, fences |
| Blend | see-through: mixed with what is behind it by its alpha | glass, hair cards, fur, smoke on a card |

A cut-out's base color picture (one no other material draws whole) gets its smaller copies (what
is drawn far away) with each texel's color weighed by its alpha, so what lies round its leaves,
never seen (often black), does not darken a far crown. Its alpha is averaged as it is. A KTX2 picture keeps the copies it brought.

A blended material is drawn in two steps. What of it is nearly opaque (alpha 0.9 and above) is
drawn with the opaque surfaces, so that a dozen hair cards over each other still sort themselves
out; the rest is drawn after every opaque surface, mixed with what is behind it, one object at a
time from the farthest to the nearest. Two see-through parts of the same object are not sorted
between themselves, nor are copies scattered with `Scatter.place`. Under a lake's or a river's
surface, the see-through parts (and particles) are seen through the water as its bottom is: bent by
it and tinted by its depth. For many layers of fine cards
(fur, a mane), give the material the custom property `transparency = "dithered"` (Material
Properties → Custom Properties, exported when the exporter's *Custom Properties* is on): its texels
are then left out in a fine pattern that thins with their alpha, which needs no sorting at all,
at the price of a slight grain.

**Skin.** A material with the custom property `shading = "skin"` is lit as skin. Light goes into
the flesh, spreads up to about 5 mm (red; green and blue less) and comes back out:

- round a curve about that small (a nose, an ear, a finger) the light wraps past the shadow edge,
  red the farthest, while a broad stretch (a cheek, a back) is lit as a plain surface;
- the normal map's fine detail is softened, red the most;
- the sun shines through thin parts (ears, fingers, a nostril's edge) by how deep its shadow map
  says its light went through them, red the farthest.

Custom properties tune it per material:

| Property | Meaning | Default |
|---|---|---|
| `scatter` | how far light spreads, times the usual (0 to 10; 0 lights it as a plain matte surface, more for a child's or a creature's) | 1 |
| `scatter_color` | how far each channel spreads, as a share of the farthest (`"#rrggbb"`) | `"#ffaa89"` (red farthest) |
| `skin_mask` | the index of a glTF texture whose red says where the material is skin (1) or lit as its material says (0: eyebrows, lips, a nail), read through the base color's UV set and transform | none: all of it |

Skin shines with two soft highlights of its own, weaker head-on than other surfaces (0.028 of the
light, not 0.04), and its roughness is kept between 0.3 and 0.7 whatever the material says.
Metalness is ignored; a clearcoat (oiled or sweaty skin) still lies over it. Without a mask, give
skin a material of its own: a model whose one material covers sleeves, gloves and hands lights
them all as skin.

**Wind.** Foliage is drawn on both sides and sways with the environment's `wind`. A material is
foliage when its custom property says `foliage = true`. Unsaid, it is when its texture cuts it out
(a tree's leaves, scattered or placed by hand) and no skeleton moves what it is on, or when its
texture blends it and copies are scattered with it (`Scatter.place`, `Grass.field`: grass cards).
A deer's fur (on a skeleton) and window glass (blended, placed by hand) are not. A cut-out that is
no plant (a net, a grille) says `foliage = false`. An object whose foliage must stay still gives itself `sway =
false`; objects moved by a skeleton (characters) do not sway unless they say `sway = true`, and
then only what is said foliage (hair whose material says `foliage = true`). A material drawn both
ways takes both: scattered anywhere, it is a plant's; on a skeleton anywhere, it says. Copies scattered from an object sway as it does. Foliage between the camera and
the sun lets some of its light through (the environment's `foliage_translucency`), most of it
looking straight into the sun, held back where something shades the leaf from the sun. The sky's
light comes through the same way, from a leaf's far side, so leaves seen from under a canopy glow
green instead of going grey. Light through a leaf takes a deeper, more saturated tint than the
leaf's own color. Point and spot lights come through the same way, held back by their own
shadows. A material lets its own share of that light through with its custom property
`translucency` (0 to 1, 1 unless said): less for thick leaves, 0 for a fence cut out as leaves are.
Where on the leaf it comes through can follow a picture: the custom property `translucency_map`, the
index of a glTF texture whose red says how much of that share each texel lets through (white all
of it, black none: veins and thick parts darker), read through the base color's UV set and
transform. A file with `KHR_materials_diffuse_transmission` gives its texture (the alpha), its
factor (the share, unless `translucency` says one) and its color factor (the tint the light
through takes, besides the leaf's own color) the same way; the custom properties win over the
texture and the share, and the tint still applies. Far
trees' impostors, drawn without the map, let its average over the leaves through all over. A
skin material cannot have one (its skin mask takes the map's place).

**Auto exposure.** With `auto_exposure = true`, each frame the graphics card measures the
picture's average brightness (of the log of each pixel's, so that a few very bright pixels do not
darken everything), its middle counting about seven times as much as its corners and its darkest
5% and brightest 2% left out, and the exposure moves toward what shows that average as middle grey, within
`exposure_min_ev` and `exposure_max_ev`. It also measures how bright the brightest twentieth of
the picture is: when that is more than 2.5 EV brighter than the average, past where the tone curve
still shows detail once the average is middle grey, the exposure darkens by part of the
difference, so a bright sky seen through a dark forest keeps its clouds and the forest stays
readable. Walking out of a dark cave, the daylight is blinding for a moment, then settles. The environment's `exposure` still multiplies the result, and
`exposure_compensation` brightens or darkens what it settles on. A cut to another camera, or a
new scene, starts settled. Scripts can change each setting for the game's camera:
`Camera.auto_exposure`, `Camera.exposure_compensation`, `Camera.exposure_range` and
`Camera.exposure_speed` (see the API reference).

Glossy surfaces reflect their surroundings: the engine keeps capturing the scene around the camera
(one cube face per frame) and uses it for reflections and ambient light. Scattered copies that
look small from the camera (grass past a few meters) are left out of it.

**The air.** With `atmosphere` on, the engine works out how sunlight scatters in a planet's air
(molecules turn the sky blue; aerosols, `atmosphere_haze`, whiten it and glow around the sun) and
draws the sky from it, with the sun's disc and the clouds. Move the sun and the sky follows: low,
it turns orange and the light it gives the scene turns warm; under the horizon, it is twilight. The
same air lies between the camera and everything it sees, so far hills fade into the sky's color;
`aerial_perspective` makes a small world look as deep as a large one. Surfaces are lit by that sky
as by a sky picture, worked out again when the sun moves (a moment later, on another thread, so
the frames go on). The sun light's own color is the sun's above the air: keep it white or nearly
so, the air reddens it. The air's clouds are off unless `clouds` is given: they are one flat layer,
not yet as real as a photograph.

**A sky picture and the air together.** For the most real look, give both: a `sky_image` (an HDR
photograph of a real sky) draws the sky and lights the scene, and the air lays its haze over far
things (`aerial_perspective`, `atmosphere_haze`). Turn the picture (`sky_rotation`) so that its sun
lies where the scene's sun light comes from, and give the sun light the color of the picture's
sun: the air's haze is lit by that light, and the picture already holds the sun's own color, so
the air does not redden it again. A scene with no sun, or a sun of no light, keeps the sky's colors (`sky_top`
and the rest): the air's sky is only as bright as its sun. `fog_density` and the low fog still work
on top of it.

**A sky picture.** `sky_image = "meadow_sky"` puts a picture of the whole sky around the scene
(`images/meadow_sky.hdr`, `.png` or `.jpg`): an *equirectangular* picture, twice as wide as it is
high, the kind sites of free skies offer and Blender takes as a world texture. It is laid as
Blender lays it (the middle of the picture toward +X; `sky_rotation` turns it), and it lights the
scene in place of the gradient: matte surfaces take the light of the sky around them, and glossy
ones reflect it, sharper the smoother they are. Give the picture's sun a sun light of its own
pointing the same way (the picture's own sun is held down in the light it gives, so that it does
not light the scene twice) and set `ambient` to 1 for the sky's light as the picture has it.
A Radiance picture (`.hdr`) holds light brighter than white, as a real sky has; a PNG or JPEG
stops at white, and `sky_intensity` makes up for it. Pictures are read up to 8192 pixels a side;
the sky drawn behind everything is kept at up to 8192 pixels across (2048 at medium quality,
1024 at low), so an 8K sky stays sharp at 1080p; its light is worked out from a
smaller copy when the scene is loaded (a fraction of a second).

**Large outdoor scenes.** With `shadow_cascades = 4` the sun's shadows reach `shadow_distance`
meters, sharp up close and coarser far away; `shadow_softness = 1.5` widens their edges with the
distance to what casts them (a tree's shadow is sharp at its trunk and soft at its crown). Each
cascade covers the ground all around the camera, so turning in place changes no shadow, and a
shadow passes from one cascade to the next through a blend, with no seam. Each
cascade draws the scene's casters once more: a forest of tens of thousands of copies costs more
with four than with one, though each farther cascade draws its casters' lighter levels of detail
(as many times as far as its texels are coarser than the nearest one's: a whole scan's leaves and
its lighter level cast the same shadow there). The first two cascades (only the first, when there
are two), drawn afresh every frame, draw only the casters whose shadows can fall on what the camera sees: what
stands along the sun's light from it, behind the camera too when the sun is behind it.
Reflections, which look all around, read the shadows from the next cascade on. The cascades after
the second are kept as they were drawn
while the camera, the sun and what stands still in them stay where they were (turning the camera
keeps them). What moves is drawn
over a copy of them every frame. As the camera moves, the next of each is drawn aside a share of
its casters a frame and takes the kept one's place when whole, so a walk or a flight costs about
the same every frame; a turning sun, or a still object that moves, goes or comes to rest draws
them again at once. In a wind that sways foliage by two of their texels or more, their next is
drawn aside all the time. `msaa = 4` smooths edges with four samples a pixel; cut-out materials
(grass, leaves) then let those samples smooth their edges too, which keeps a meadow from
shimmering as the camera moves. Up close, a cut-out's edge is sharpened to about a pixel wide; a
few meters away, where its picture is read from its smaller copies, each pixel is covered by as
much as the picture's alpha says, so a blade thinner than a pixel stays a line instead of breaking
into dots. Without it, cut-out edges are smoothed afterwards with the rest of
the picture. With `msaa`, the camera's view draws the depth of its surfaces first (cut-outs with
only their alpha). Their light is then worked out once a pixel, for the surface in front, however
many layers of grass and leaves, or rocks and trunks, are behind it. Each opaque or cut-out triangle is drawn twice.

`antialias = "temporal"` goes further: each frame the view moves by less than a pixel, a different
amount every frame, and the frames before, followed to where each pixel was then, are mixed into
this one. Thin grass, leaves and the glints of shiny surfaces stop shimmering, and copies fading
out by distance turn from a fine pattern into an even shade. What moves is followed, characters'
bones and swaying foliage included; what is no longer there (a lightning flash, a character
running past, the camera cutting to another place) is not smeared over the picture; particles
take less of the frames before. A new scene, a new window size and a camera that jumps start over.
It works with `msaa` on or off and costs one more pass over the scene's opaque surfaces.
History fades out locally between 16 and 32 pixels of motion per frame, and at large motion
splits around opening edges. Fast scenery therefore favors current detail, while a tracked
subject with little screen motion still accumulates samples. While the camera moves, the frames
before are read between pixels, which blurs them a little; once a pixel moves half a pixel a
frame they count for less, so a slow turn does not smear. Reprojected previous-frame depth
rejects hidden or newly revealed surfaces, including moving and skinned objects. A still view
holds still and its edges, against the sky or other surfaces, settle smooth: depth is compared
around where each pixel was, so a silhouette keeps its history. Thin cut-outs and very fast details can still
shimmer as fewer temporal samples are retained.

`medium` and `low` draw the scene smaller than the window and rebuild it at full size from the
frames before (temporal upscaling): `medium` at two thirds of the window's width and height (about
45% of its pixels), `low` at half; `ultra` and `high` draw the window's size. The view is moved to
more places the smaller it is drawn (18 at two thirds, 32 at half), so that over a few frames each
pixel of the window is sampled near its middle; each pixel takes this frame's nearest samples, and
the frames before keep what the others saw. Textures are read as sharp as the window's pixels
would read them. The interface is always drawn at the window's size. `low`, which has no temporal
anti-aliasing, only stretches its smaller picture; a level that turns it off is drawn at full
size. A custom quality's `scene_resolution` (0.5 to 1, as `Settings.quality_details`) sets the
share; the editor's scene view always draws at full size.

**Animated characters.** glTF skeletons and animations are supported: skinned meshes are deformed on
the GPU (up to 1024 bones per skeleton, 4 per vertex: a character with fingers has about 65) and every animation in the scene plays in a
loop until a script says otherwise (see [Control animations](scripting/gameplay.md#control-animations)). The editor keeps skeletons and animations when saving, reordering or importing models.
`tools/blender/walk_rig.py` gives a scanned standing person leg bones and a walk cycle.

**Per-object color.** The property `tint = "#rrggbb"` multiplies the colors of an object's mesh, so
copies sharing one mesh (cars, crates) can each have their own color. Likewise `glow = 0.0`
darkens the glow of one object's materials (one window of a street left dark while the rest are
lit), and `glow = 2.0` makes it twice as bright; scripts set it with `GameObject#glow=`.

**No shadow.** `cast_shadow = false` keeps an object out of the shadows (a sky dome, a glow, a
light's shade): it is still drawn and still receives shadows. On a point or spot light the same
property works the other way round: `cast_shadow = true` makes the light cast shadows (see "Point
and spot lights").

**Graphics card.** On laptops with two cards the engine asks for the dedicated one and logs which
card it got. To choose: Edit > Graphics Card in the editor (saved in
`~/.config/redgem/settings.json`, used from the next start), the `REDGEM_GPU` environment
variable (read by `redgem` and `redgem-test`), or `--gpu auto|dedicated|integrated` for one run. The command line wins over the
environment, which wins over the saved setting.

**Performance.** Objects outside the view, and parts too small to see from where the camera is, are
not drawn; a part shrinking toward that size fades out through dithered pixels first, so a small
plant does not pop in as one walks toward it. Objects that share a mesh (linked duplicates in Blender, Alt+D, or copies of one model)
and come one after the other in the level are drawn together, every copy of a part in one call,
however many there are: a street of the same building costs little more than one. Blender keeps
duplicates together by their names (Tree, Tree.001, Tree.002...); copies whose turn comes between
other objects are drawn in that order, so that surfaces lying on each other look as they did. What still costs is the number of different meshes on
screen, and of separate parts in each: join the parts of a model that share a material, and give
heavy models lighter versions for far away with `visible_from` and `visible_to`, or let the editor
make them with the model's [import settings](import-settings.md) (`lod_levels`).

### Glowing materials from scripts

A material's emission (Blender's *Emission* color and strength) can change while the game runs, by
the material's name: the windows of a village that light up at dusk, a sign switched on.

```ruby
Material.set_emission("window_glass", [255, 190, 120], strength: 4.0)   # warm, bright windows
Material.reset_emission("window_glass")                                 # as the file has them
```

Every material of that name glows, in every object that has it, copies and prefabs spawned later
and the scenes loaded after, until `reset_emission`. The color is given as color pickers show it and glows as a light of that
color would. The strength goes from 0 to 1000; above 1 it glows through bloom. Each
machine keeps its own glow, so a game played together sets it on every machine.

### Coated materials

Blender's Principled BSDF coat is read through `KHR_materials_clearcoat`. A polished coating
can sit above rough paint, wood or a textured base. Its weight and roughness have independent
linear maps (red and green channels respectively), and its normal map does not change the base
normal. The coating reflects the sun, point lights and the environment while attenuating the
base layer and emission by Fresnel, rather than adding unlimited brightness.

Export the coat with the material in glTF. A zero coat weight preserves the original shading.
The editor keeps its factors, texture references and normal scale through import and saving.
The layering follows the [glTF clearcoat extension](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_materials_clearcoat).

### Compressed textures (KTX2)

A texture may carry a KTX2 picture of Basis Universal data through `KHR_texture_basisu` (ETC1S
or UASTC, the two kinds the extension allows; UASTC files may be Zstandard-compressed). The
engine prefers it over the texture's plain picture (and over a WebP one), and transcodes it when
the scene loads into what the graphics card takes: BC1 or BC3 (by whether the picture has alpha)
on cards with S3TC, which desktop cards have; ASTC 4x4, or else ETC1/ETC2, on OpenGL ES (phones);
plain RGBA8 on a card with none of them. A compressed texture takes a quarter to an eighth of the
memory of an RGBA8 one, and is drawn from the mipmaps the file brought, so make them when you
compress it (`basisu -ktx2 -mipmap picture.png`, or `toktx --t2 --encode uastc --genmipmap`). A
KTX2 picture without mipmaps, or on a card that takes none of the formats, goes up as RGBA8 with
mipmaps the card makes, as any PNG does. Its pixels are read as they are (no color conversion
from the file's transfer function), and HDR Basis data is not read. In the editor, pick one from
the game's `images/` folder in a material's texture slot, as any picture: the scene carries it
through `KHR_texture_basisu` with no plain fallback, so the saved file requires the extension.

## Grass, forests and cities

Tens of thousands of copies (a meadow's grass, a forest) are too many to be objects: a script
scatters them instead (`Scatter.place`, see the [API reference](scripting/api.md)). Model one tuft
or one tree, give it `prefab = true` so the template itself is hidden in the game, and scatter it
over the ground from a scene script's `setup`:

```ruby
Scatter.place("GrassTuft", count: 50_000, area: [Vector3[-80, 0, -80], Vector3[80, 0, 80]],
              ground: find("Ground"), seed: 7, scale: 0.7..1.4, align: true)
Scatter.place("Tree", count: 2_000, area: [Vector3[-140, 0, -140], Vector3[140, 0, -90]],
              ground: find("Ground"), seed: 8, scale: 0.8..1.5)
```

The copies take the template's own mesh (a model whose parts are children: join them), its scale,
tint, `visible_from` / `visible_to` and `cast_shadow`. They are only drawn: nothing collides with them (give the
trees a collider of their own, or invisible objects, where players must not walk through) and no
script runs on them. The same seed places them the same on every machine of a game.

They are drawn by patches of ground 16 m across: a patch out of view, or too far for its biggest
copy to show, is skipped whole. Like any object, they cast shadows, and small things (grass) only
near the camera: a tuft half a meter high stops casting one about 50 m away, a tree hundreds of
meters away. Their foliage sways in the wind (`wind` on the environment), each copy with its own
phase, so a field does not move in step.

How the copies look can vary too, the same for the same seed on every machine:

```ruby
Scatter.place("GrassTuft", count: 50_000, area: field, ground: find("Ground"), seed: 7, align: true,
              tints: [[0.85, 1.0, 0.7], [1.05, 1.0, 0.8]],  # each a color between these
              tint_variation: 0.12,                         # and a little brighter or darker
              fade: 10.0,                                   # fading out over the last 10 m
              normals_up: 0.7)                              # lit as the meadow, not as flat cards
```

On a ground with [ground layers](#ground-layers-experimental), copies can grow on one layer alone:

```ruby
Scatter.place("GrassTuft", count: 50_000, area: field, ground: find("Island"), seed: 7, align: true,
              layer: "grass", least: 0.6)     # only where grass weighs at least 0.6
```

`least` is compared with the painted weight (as `Terrain.weights_at` gives it), not with what is
drawn: a layer with a high `sharpness` can cover a spot where it weighs a little under half. A try
where the layer weighs less places nothing, so `count` is how many tries there are, as with a
ground that ends. The same seed still places the same copies on every machine. Like ground layers,
`layer:` is experimental.

Copies on a layer can hand over to it at a distance, so a meadow stays green to the horizon
without its far grass drawn:

```ruby
Scatter.place("GrassTuft", count: 50_000, area: field, ground: find("Island"), seed: 7, align: true,
              layer: "grass", fade: 6.0, cover_from: 40.0)  # grass to 40 m, its color beyond
```

The copies end at `cover_from` (or at the template's `visible_to`, if it is nearer), fading out
over the last `fade` meters. Over those same meters the layer turns to the copies' mean color:
the color their mesh shows seen low from afar, times their tints, mixed between the sets on the
layer by how much ground each covers. The layer's own picture still lightens and darkens it, so
the far meadow keeps the ground's grain. The meadow is flat color: it has no blades against the
sky and does not move with the wind, so hand over where the copies are already small on screen.
It needs `layer:` and ground layers drawn (not on phones that lack the texture units for them).

`fade` makes copies near the template's `visible_to` thin out pixel by pixel over that many meters
instead of popping away (and fade in after its `visible_from`, when it has one: two levels of
detail whose distances overlap by the fade cross over without a gap). `normals_up` bends the
copies' normals toward their own up: grass cards are then lit as the ground they stand on, so a
field does not show the cards' faces turning light and dark with the sun.

### Spacing, mixed species and clumps

Copies placed anywhere at random fall on top of each other now and then: trunks that touch,
crowns through crowns. `spacing` keeps any two copies of a set at least that many meters apart,
measured on the ground's plane; `apart_from` keeps them that far from the copies of sets placed
before too, so a forest of several species placed one call each still shares one spacing.
`clumps` gathers the copies in patches, as a species grows in groves rather than evenly:

```ruby
area = [Vector3[-140, 0, -140], Vector3[140, 0, -90]]
oaks = Scatter.place("Oak", count: 3_000, area: area, ground: find("Ground"), seed: 8, spacing: 6.0)
firs = Scatter.place("Fir", count: 3_000, area: area, ground: find("Ground"), seed: 9, spacing: 6.0,
                     apart_from: [oaks], clumps: {size: 30.0, share: 0.4})
Scatter.place("Sapling", count: 4_000, area: area, ground: find("Ground"), seed: 10, spacing: 2.0,
              apart_from: [oaks, firs])  # in the gaps between the big trees
```

A try too near a copy already placed, or between the patches, places nothing, so `count` stays the
number of tries: a crowded area simply places fewer (ask for more tries than you expect to place;
`count` on the set says how many were). `spacing` is measured from where copies stand, not from
their crowns: give it about a crown's width for canopy trees. A set keeps `spacing` from the sets
of `apart_from` with its own spacing, and only from those given (sets placed later do not move
earlier ones). `clumps: {size:, share:}` makes patches about `size` meters across that cover about
`share` of the area (above 0, up to 1), thinning out at their edges; a different seed puts them
elsewhere. Without these options copies are placed exactly as before, and with them the same seed
still places the same copies on every machine.

### Scatter distance LODs

Use lighter templates to keep vegetation visible far away without drawing the full mesh:

```ruby
forest = Scatter.place("Tree", count: 2_000, area: [corner_a, corner_b], seed: 7,
                       fade: 8.0, lods: [["TreeMid", 40.0], ["TreeFar", 120.0]])
```

All levels share the base template's placement, scale, tint, wind and shadow settings. Each
replacement contributes only its mesh and materials; model it with the same origin, orientation
and dimensions. The base template's `visible_from` and `visible_to` bound the whole chain.

At 40 meters the middle mesh begins appearing; over the next 8 meters it replaces the near
mesh through complementary dithered pixels. The far mesh takes over from 120 to 128 meters.
A zero `fade` switches immediately. Up to three replacements are supported. Distances must
increase, each more than `fade` meters past the one before (the first only past `visible_from`,
and by `fade` only when that is above zero), and the last more than `fade` before `visible_to`.
The gap is what the cross-fade needs, not a rule of its own: a level fades in over `fade` meters
from where it starts, and the pixels it leaves out there are exactly those the level before
keeps. If the next level took over before that fade-in ended, three levels would share those
distances, and the dither, which pairs two levels' pixels, would leave holes. With `fade: 8.0`
and no `visible_from`, `TreeMid` may take over at any distance, and `TreeFar` more than 8 meters
after it.

`count` reports placed copies and `remove` removes the whole chain. A scene holds at most
262,144 scattered copies; replacements take none of that budget, as every level draws the same
copies: this example uses 2,000.
An invalid chain or an exhausted budget adds nothing. Omitting `lods` keeps the original rendering.

Copies also use the levels of detail made as the game loads (see *Levels made as a game loads*,
below): between the near mesh and the middle one, and past the far one, the engine draws lighter
copies of the template's own mesh where they look the same. They take nothing of the budget
either. For small plants (grass, ferns, shrubs: copies at most 2 m from their middle to their
farthest point), a replacement that keeps more than 60% of the triangles of the one before it
cuts too little: when a lighter copy made for the mesh before it exists, the replacement is not
drawn and the made copies go on in its place. Larger copies (trees) keep every
replacement, so a canopy looks as its artist drew it.

### Impostors for far copies

Far away, a tree is a few pixels: drawing its thousands of triangles there is waste. `impostor_from`
draws each copy past that distance as one quad showing pictures of its mesh:

```ruby
forest = Scatter.place("Tree", count: 2_000, area: [corner_a, corner_b], seed: 7, fade: 8.0,
                       lods: [["TreeMid", 40.0]], impostor_from: 150.0)
```

The first time the set is drawn, the engine takes `impostor_views` by `impostor_views` pictures
of the template's own mesh (12 by 12 unless given; 4 to 32) (here `Tree`, so the far forest keeps
its full detail) from directions spread over the upper half of a sphere around it, each with its
color, its normals and how deep each pixel is, into one texture of `impostor_atlas` pixels across
(2048 unless given; 256 to 4096, a power of two). Each picture must be at least 32 pixels across:
without `impostor_views`, a small atlas gets as many as it holds. More pictures turn more smoothly
as the camera goes round a copy; larger ones stay sharp nearer. The pictures are kept for the rest
of the game, shared by every set and object of that mesh, atlas and grid. A 2048 atlas takes about
28 MB of graphics memory (its colors compressed where the card can), a 4096 one four times that.

Each copy then shows the three pictures taken nearest to where it is seen from, blended by how
near each is, shifted by their depth so that they line up instead of swimming as the camera moves,
and lit by their normals as the mesh is: by the sun, the lamps and the sky, in and out of shadow.
Where the pictures disagree (one taken from farther round shows a gap where another shows a leaf,
more so on a coarse grid of 6 or 4), the copy's cover is lifted toward the most covering of them
inside the crown, and stays near their mean at its edges, so the crown stays full instead of
letting the sky through in pale blotches. Its shadow keeps their mean.
From afar each texel of the pictures says how much of it the mesh covered, and the copy is drawn
dithered by that (with `msaa` too: the samples' own pattern would be the same every frame and leave
a stipple), so that with temporal anti-aliasing a far crown is soft and keeps its holes, hiding as
much of the sky as the mesh would; near, its edges are kept about a pixel wide. Each texel's normal
is the mean of the leaves' normals it covers, and the sun and the lamps light the leaves that mean
stands for: as many facing it as its length says, the rest facing every way, so a far crown is as
dark as its mesh instead of paler with the sun behind the eye, and as bright with the sun from the
side, where some of the leaves turn toward it though their mean does not. The pictures read a
cut-out's leaves at about the size its far level shows them where the impostor takes over, so the
crown is as thin as that level's (its smaller copies leave out more of each leaf), not fuller. A copy also casts its shadow as its picture seen
from the sun, each pixel from a depth through the crown behind the surface that picture shows (as
deep as the sun's light gets before that share of the crown stops it): the crown's side toward the
sun shades its far side, and a copy shades itself about as much as its mesh would (a lamp's shadow is still
cast from the copy's card through its middle). Only impostors write that depth, in a shadow program
of their own, so the rest of a scene's casters keep the card's early depth test. It cross-fades with the level before
over `fade` meters, through the same dithered pixels as the levels of detail; its own dither, of
how much a texel covers, picks among the pixels the fade gives it, so the two levels share out the
pixels between them on every graphics card, software renderers too. It starts once that
level has faded in, if `impostor_from` is nearer, and is left out if it would start too late to
fade in before `visible_to`. It also starts no nearer than where a pixel of its pictures covers
at most two of the screen's (a tree 6 m tall, on a 720-pixel-high screen with a 60 degree view, is
sharp from about 12 m with the default atlas): nearer, it would show blurred and rounder than the
mesh. A larger `impostor_atlas` or fewer `impostor_views` let it start nearer. When it starts
farther than asked, a set's last level of `lods:` moves out as far, keeping the length it was given
(a far level of a few leaves is not drawn over the gap); the level before it holds till then.

Pictures are taken from above the horizon only: a copy seen from below (a tree on a cliff above
the camera) shows its side. A turned copy is drawn turned, but a mirrored one (a negative scale)
shows the pictures of the unmirrored mesh. What glows (emission) is not in the pictures. Grass
(`Grass.field`) has no impostors: its blades are already a few triangles each.

An object in a level gets one with the `impostor_from` property (and `impostor_atlas`, `impostor_views`), cross-fading
with its mesh over a tenth of that distance (or its `fade`, when wider).

### Levels made as a game loads

When a game loads a scene, each opaque mesh of 128 triangles or more gets up to three lighter
copies of itself, about a half, a quarter and a tenth of its triangles. A copy is drawn once the
object is small enough on screen that its mesh strays from the full one by little enough,
cross-fading with the level before through dithered pixels, so nothing pops. A copy that strays
too far, or that loses a fifth of what the mesh covers (thin grass blades and leaf cards folding
away), is not made. Texture seams and the edges where two materials meet stay where they are.

The player's quality sets how little is little enough:

| Quality | A made copy is drawn once it is off by | Shadows and reflections switch every level at |
|---|---|---|
| ultra | a quarter of a pixel at 1080p | the camera's distance |
| high | about a third of a pixel | about five eighths of it (shadows), the camera's distance (reflections) |
| medium, low | a pixel | half the camera's distance |

The shadow maps and reflection captures show less detail, so on the lower qualities they take
lighter levels (made or the model's own) sooner. A custom quality's `level_detail` (0.25 to 1, as
`Settings.quality_details`) goes from medium's to ultra's.

Objects whose model has levels of its own (`screen_size_from` and the other props, from the
editor's `lod_levels`) keep them and get no other; `Scatter.place` copies keep their `lods` and get
made levels only between them. See-through (blended) meshes, water, meshes moved by a skeleton or
shape keys, and the view model are not given levels.

The levels are kept in the user's cache folder (`~/.cache/redgem/lods` on Linux,
`~/Library/Caches/RedGem/lods` on macOS, `%LOCALAPPDATA%\RedGem\lods` on Windows), one file per
mesh named by a hash of its content: the second time a game loads they are read, not made. The
log says how many meshes got levels and how long it took. Deleting the folder only makes the next
load slower.

### Grass blades (experimental)

Scanned grass clumps carry tens of thousands of triangles each. A grass field instead grows its
blades on the graphics card: each blade is a few triangles the vertex shader shapes from the
field's look and from where its patch stands, so a field costs a fraction of the clumps it
replaces and needs no model of its own:

```ruby
field = Grass.field("GrassTuft", area: [Vector3[-60, 0, -60], Vector3[60, 0, 60]], ground: find("Island"),
                    layer: "grass", spacing: 0.9, seed: 7,
                    blades: 60, length: 0.3..0.8, width: 0.02, tilt: 0.45, curl: 2.0,  # the look
                    lods: [[0.5, 2, 18.0], [0.25, 1, 40.0]], fade: 6.0, cover_from: 55.0)
```

A patch of `blades` blades stands in each cell of a grid about `spacing` meters a side (the cells
divide the area evenly), leaning with the ground; on a layer, only where it weighs at least
`least`. Each blade stands within `radius` of its patch's middle, is between the `length`'s
ends long and `width` wide at its root, narrowing to a point. It leans up to `tilt` from upright
at its root and bends `curl` more by its tip (radians), along an even arc. Its root is
`root_shade` as bright as its tip. `segments` are how many pieces it bends in (two triangles
each, the tip one).

Grass grows in tufts: with `tufts:` a patch's blades stand around that many tufts, within
`tuft_radius` of a tuft's middle, the outer ones leaning up to `fan` more (radians) and shorter,
so a tuft arches out. Tufts' heights differ by up to `tuft_heights` (a share), and a tuft's heart
is `heart` as bright at the root as its edge. A `stems` share of the blades are seed stems:
`stem_length` times as long, thin and nearly upright, their last `head` (a share) a seed head
`head_width` wide tinted `head_tint` (a stem's last segment is its head, so it looks the same in
every level of two segments or more; a level of one segment draws stems without heads, and they
shrink away toward it). With `spikelets:`, each stem's head branches like a panicle: the stem takes that many blades after it as its
spikelets, springing from along its head (the higher ones shorter), `spikelet_length` of its length,
splayed `spread` from upright (radians) and drooping a little, as thin as the head and of its tint
(`stems` is then the share of these groups of blades that are stems with their spikelets; in a level
of one segment, which draws stems without heads, the spikelets stand off the straight stem a little).
A `dry` share of the blades are tinted `dry_tint`, and each
blade's brightness differs by up to `brightness`. With `dry_tips:`, the other blades dry toward their
tips: up to that share of each blade's length (each its own share) turns to `dry_tint` by its tip,
as meadow grass does in summer. Tints are `[r, g, b]` or a `Vector3`.

```ruby
Grass.field("Wild", area: area, ground: island, layer: "grass", spacing: 0.8,
            tufts: 4, tuft_radius: 0.1, fan: 0.5, tuft_heights: 0.35, heart: 0.5,  # clumps
            stems: 0.1, stem_length: 1.6, head: 0.25, head_width: 0.02,         # seed heads
            dry: 0.15, brightness: 0.25, dry_tips: 0.3)                          # contrast
```

The blades are drawn with the template's material: each takes one blade of its picture (the
columns of the picture's solid texels that run longest), so a field shows the colors of the
grass card or scan it replaces. With such a material (cut out or blended by its texture: scattered, it is foliage)
they sway in the wind and are lit through as foliage is. Any blades cast and take shadows, and
work with ambient occlusion and temporal anti-aliasing as other objects do.
`scale`, `tints`, `tint_variation`, `fade`, `normals_up` and `cover_from` are as `Scatter.place`'s.

`lods` are up to three lighter levels: `[share, segments, meters]` draws that share of the blades,
in that many segments, from that distance on. Their blades are wider by the square root of how
many fewer there are, so the field thins little as it recedes. Nothing pops where a level takes
over: over the second half of the way to it, the blades the next level leaves out shrink away one
by one, the others widen, and their bends straighten onto the next level's fewer segments, so at
its distance a level is drawn as the next one is. Over the last `fade` meters before the field
ends (`cover_from`, or the template's `visible_to`) the blades shrink away the same way, as the
ground layer takes their color. The same seed grows the same blades on every machine. `field.count` is how many patches found ground,
and `field.remove` takes the field away. The look's numbers may still change.

### Ground cover (experimental)

A forest's floor seen at eye level shows its ground picture lying flat between the plants, and
scattering enough plant meshes to hide it costs too much. Ground cover grows the low layer on
the graphics card as a grass field grows its blades, but each blade is a card showing one cell of
an atlas: fallen leaves, clover, moss tufts, small ferns, seedlings. A card is a few triangles the
vertex shader places, so a field of tens of thousands of patches costs no memory a card:

```ruby
GroundCover.field("LitterAtlas", area: [Vector3[-40, 0, -40], Vector3[40, 0, 40]], ground: find("Ground"),
                  layer: "forest", spacing: 0.5, seed: 3,
                  cards: 24, atlas: [2, 2], size: 0.12..0.3, lie: 1.1..1.5, curl: -0.4,  # the look
                  lods: [[0.5, 1, 8.0], [0.25, 1, 18.0]], fade: 4.0, cover_from: 30.0)
```

The template's material holds the atlas: its picture is `atlas: [columns, rows]` cells, each a
cut-out plant or leaf standing on the cell's bottom edge, with a clear margin round it (a card
leaves a hundredth of its cell off each side, and smaller mipmaps blur neighbors together); make
the material a two-sided cut-out.
Each card takes a cell at random, is between the `size`'s ends long (meters) and `aspect` times as
wide, and leans from upright between the `lie`'s ends (radians: `0` stands up, `1.57` lies flat).
It bends `curl` more by its tip, over `segments` pieces: above zero it droops, as a fern's frond
arches over; below zero its tip curls up, as a dry leaf's. `root_shade` darkens it toward its
root, `brightness` spreads the cards' brightness, and a `dry` share of them is tinted `dry_tint`.
A patch of `cards` cards stands within `radius` of each cell of the grid, `spacing` meters apart.

Everything else is a grass field's: `layer`, `least`, `seed`, `scale`, `tints`,
`tint_variation`, `fade`, `normals_up` and `cover_from` work as `Grass.field`'s, and so do `lods`
(`[share, segments, meters]`), except that a lighter level's cards grow longer as well as wider,
so a level covers as much ground as the one before. A field takes one of the scene's 262,144
scattered copies a cell of its grid, whatever its levels. Make two fields from two atlases to mix lying
litter with standing sprouts. Cards sway with the wind, cast and take shadows (unless the template
does not cast them) and work with temporal anti-aliasing as the blades do.

## Terrain

**GameObject > Terrain** adds a square of ground, 100 m across, that you shape with a brush. It
comes selected with the brush on: mountains, holes and plateaus are a drag of the mouse away.

1. Drag the left mouse button over the ground in the Scene view. A ring shows the brush.
2. In the Inspector's **Terrain** card, pick what the brush does (**Sculpt** turns the brush off
   and on again, to move the terrain itself with the gizmo):

| Brush | Effect |
|-------|--------|
| Raise | Piles ground up under the brush (hold Shift to dig instead) |
| Lower | Digs (hold Shift to pile up) |
| Smooth | Softens bumps and edges |
| Flatten | Levels the ground to the height at the brush's center: plateaus, roads |

*Radius* is the size of the brush in meters, *Strength* how fast it works. Each stroke is one
undo step. Untick Sculpt to select and move objects again.

Turn on **Paint** in the Terrain card, choose **Paint color**, and drag over the ground to tint
it. White restores the material's original color. Each stroke is an undo step, and the tint saves
with the scene as vertex colors. Brush detail follows the terrain grid.

The terrain's collider follows its shape, so characters walk and things roll on the hills you
make. Its color and roughness are in the Mesh card, like any object's. A terrain is made and
shaped in the editor; one re-exported from Blender is an ordinary mesh.

### Ground layers (experimental)

A terrain can blend up to eight ground materials (sand, grass, rock, dirt...), each with its own
pictures. A picture of weights, the splat map, says how much of each layer covers each spot. It
has its own resolution (1024 texels across by default), not the mesh's vertices, so the layers
meet in smooth, detailed edges.

Any ground mesh can have layers: a terrain made in the editor, or one exported from Blender. Give
the object the property `terrain_layers` with a name, and write the game's
`terrains/<name>.json`:

```json
{
  "splat_size": 1024,
  "picture_size": 1024,
  "variation_size": 40,
  "layers": [
    { "name": "grass", "albedo": "textures/Grass004/Color.jpg",
      "normal": "textures/Grass004/NormalGL.jpg", "roughness": "textures/Grass004/Roughness.jpg",
      "tiling": 3, "variation": 0.3, "stochastic": true },
    { "name": "sand", "albedo": "textures/coastal-sand/Color.jpg",
      "normal": "textures/coastal-sand/NormalGL.jpg", "tiling": 4, "sharpness": 0.2 },
    { "name": "rock", "albedo": "textures/Rock030/Color.jpg", "normal": "textures/Rock030/NormalGL.jpg",
      "roughness": "textures/Rock030/Roughness.jpg", "height": "textures/Rock030/Displacement.jpg",
      "tiling": 6, "sharpness": 0.8, "triplanar": true }
  ]
}
```

| Key | Meaning |
|-----|---------|
| `splat_size` | Texels across the weights (16 to 4096). |
| `picture_size` | Pixels across each layer's pictures once loaded (64 to 2048): bigger files are scaled down. |
| `variation_size` | Meters across the large patches of `variation`. |
| `albedo`, `normal`, `roughness`, `occlusion`, `height` | The layer's pictures, relative to the game's folder. Normal maps are OpenGL style (green up); the others are grey. All are optional. |
| `tint` | `"#rrggbb"` or `[r, g, b]` (linear), times the color picture. |
| `roughness_scale`, `normal_scale` | Multiply the roughness and the normal map's bumps. |
| `tiling` | Meters one repeat of the pictures covers. |
| `sharpness` | 0 blends by weight. Toward 1, the layer with the higher height picture takes the spot near an edge: sand fills the cracks between rocks. |
| `variation` | 0 to 1: large patches of the layer a little darker, lighter or shifted in hue, which hide the repeats. |
| `stochastic` | Breaks up the repeats: the pictures are sampled at random shifts over a grid of hexagons and mixed. Costs three samples instead of one. |
| `triplanar` | Projects the layer along the three axes, so steep slopes and cliffs are not stretched. Costs three samples. |

The weights are saved beside the file: `terrains/<name>.splat0.png` holds layers 1 to 4 in its
red, green, blue and alpha, `terrains/<name>.splat1.png` layers 5 to 8. Its first row is the
terrain's smallest Z (north, for a scene made in Blender with +Y north), its first column the
smallest X. Without these pictures the first layer covers the whole terrain. The weights of a
spot are always scaled to add up to one. The map lies over the mesh's own X and Z bounds.

The layers take the place of the terrain material's color, roughness and normal map. The vertex
tint still multiplies their color, so a terrain painted with the old tint brush keeps its tint. A
terrain object without `terrain_layers` is drawn exactly as before, and a scene without any
layered terrain compiles none of the layer code into its shader. The terrain's mesh must be its
own: when another object draws the same mesh, neither gets the layers.

![Top: the vertex tint alone, two layers meeting at a hard edge, and fading by weight. Bottom: the
same fade blended by height, a striped layer seen from above on a cube, and the same layer
triplanar.](images/terrain-layers/blending.png)

How the layers meet:

- **By weight.** With `sharpness` 0, two layers fade into each other over the width where their
  weights fade.
- **By height.** Toward `sharpness` 1, where two layers meet, the one whose height picture plus
  weight is higher takes the spot, so the edge follows the stones and cracks of the pictures. A
  layer without a height picture counts as half height: the stronger weight wins with a crisp
  edge.
- **Repeats.** Every layer repeats every `tiling` meters, in world space. `variation` adds patches
  `variation_size` meters across, which hide the repeats seen from far away. `stochastic` hides
  them up close as well.
- **Slopes.** A layer seen from above is stretched on a cliff. `triplanar` projects it from the
  side there instead. Turn it on for rock, and leave it off for layers that only lie on gentle
  ground.

Each layer samples its two pictures once, three times with `stochastic` or `triplanar`, and nine
times with both. Layers whose weight is nothing at a pixel cost nothing there. See
[Ground layer cost](#ground-layer-cost) below.

#### Ground layer cost

Frame time at 1920 x 1080 on an RTX 4050 laptop GPU, a 200 m terrain filling most of the screen.
This is the worst case: every layer has an even share of every pixel. Real ground has two or three
layers at a spot, and costs about as much as the row with that many layers.

| Terrain | Frame time |
|---------|-----------:|
| No ground layers | 2.5 ms |
| 4 layers | 4.5 ms |
| 8 layers | 6.4 ms |
| 4 layers, `stochastic` | 7.5 ms |
| 8 layers, `stochastic` | 12.8 ms |
| 8 layers, `triplanar` | 10.6 ms |
| 8 layers, `stochastic` and `triplanar` | 25.3 ms |

Measure your own card with `redgem_field_benchmark terrain 8 stochastic triplanar` (built with
the tests). Keep `stochastic` for the one or two layers whose repeats show, and `triplanar` for
the layers that cover cliffs.

### Painting ground layers by rules (experimental)

Rules paint the weights from the shape of the ground: sand by the sea, grass above it, rock on
steep slopes, patches of dirt. List them in the layers file, under `"rules"`:

```json
{
  "layers": [
    { "name": "sand", "albedo": "textures/coastal-sand/Color.jpg", "tiling": 4 },
    { "name": "grass", "albedo": "textures/Grass004/Color.jpg", "tiling": 3, "variation": 0.3 },
    { "name": "rock", "albedo": "textures/Rock030/Color.jpg", "tiling": 6, "triplanar": true },
    { "name": "dirt", "albedo": "textures/Ground037/Color.jpg", "tiling": 4 }
  ],
  "rules": [
    { "layer": "sand" },
    { "layer": "grass", "height": { "min": 2, "soft": 1.5 } },
    { "layer": "rock", "slope": { "min": 35, "soft": 10 } },
    { "layer": "dirt", "height": { "min": 3 }, "noise": { "min": 0.65, "soft": 0.1 },
      "noise_size": 12, "seed": 3, "strength": 0.8 }
  ]
}
```

The rules run in order. Each one moves every spot toward its layer by how much the spot is in its
ranges, times its `strength`. Start with a rule without ranges, so that one layer covers
everything first.

| Key | Meaning |
|-----|---------|
| `layer` | The name of a layer of the file. |
| `height` | Meters, in the terrain mesh's own space: `{ "min": 2, "max": 40, "soft": 1.5 }`. |
| `slope` | Degrees from flat: 0 is level ground, 90 a wall. |
| `noise` | 0 to 1, a smooth noise of patches about `noise_size` meters across (10 by default). Another `seed` gives other patches. |
| `soft` | How wide the fade is at each end of a range, centered on the end. 0 is a hard edge. |
| `strength` | 0 to 1 (1 by default): how far toward the layer a spot fully in range goes. |

`min` and `max` may each be left out: the range is then open on that side.

Paint from the command line, which writes the splat pictures beside the file:

```bash
redgem scene paint games/island Island        # (--scene name for a scene of scenes/)
```

Or from a script while the game runs. What a script paints is kept until the scene is loaded
again. It is never written to the files.

```ruby
# On the player: a footstep sound that follows the ground under it.
class Footsteps < Behaviour
  SOUNDS = { "sand" => "step_sand", "rock" => "step_rock" }.freeze

  def start
    @ground = Scene.find("Island")
    Terrain.paint_by_rules(@ground, [{ layer: "rock", slope: { min: 25, soft: 5 } }])
  end

  def step
    layer = Terrain.layer_at(@ground, game_object.transform.position)  # the largest share
    Audio.play(SOUNDS.fetch(layer, "step_grass"))
  end
end
```

Call `step` from the walk animation or a timer. `Terrain.weights_at(ground, point)` gives every
layer's share, such as
`{"sand" => 0.7, "grass" => 0.3}`. `Terrain.layers(ground)` lists the layer names.

### Painting ground layers by hand (experimental)

The editor shows a terrain's ground layers as the game draws them. Select the terrain, turn on
**Paint** in its Terrain card, and the card shows the layer brush in place of the tint:

| Setting | Meaning |
|---------|---------|
| Layer | The ground layer the brush paints. |
| Strength | 0 to 1: how far toward the layer a held brush moves the ground in a second, at its middle. At 1 the ground under the middle turns into the layer at once. |
| Falloff | 0 to 1: the share of the radius, at its rim, over which the brush fades out. 0 is a hard edge, 1 fades from the middle on. |
| Radius | The brush's size in meters. |

Drag over the ground to paint. Each stroke is one undo step. **Save** writes the scene and the
weights beside the layers file (`terrains/<name>.splat0.png`, and `.splat1.png` past four
layers). Play shows the weights as painted, saved or not.

A typical island: paint the whole terrain by rules first (`redgem scene paint games/island Island`),
open it in the editor, then paint by hand where the rules miss: a sand path to the beach, grass
around the houses, dirt where the boats are pulled up. The rules do not run again on their own, so
the hand-painted weights stay until `redgem scene paint` runs again.

![A terrain with two ground layers, red and blue, and one stroke of the layer brush painting the
blue one across its middle.](images/terrain-layers/brush.png)

## Editing the level in Blender

```bash
blender games/platformer/platformer.blend           # edit, save
blender -b games/platformer/platformer.blend \
  --python tools/blender/export_scene.py -- games/platformer/scene.glb
```

`tools/blender/run.sh build_platformer.py games/platformer` (or `build_driving.py games/driving`)
regenerates a whole level from code; `tools/blender/scene_kit.py` has helpers to build levels with `bpy`.

### Custom properties

| Property   | Values                                         | Meaning |
|------------|------------------------------------------------|---------|
| `script`   | `"player.rb"` or `"a.rb, b.rb"`                | Behaviours to attach, loaded from `scripts/` |
| `body`     | `static`, `dynamic`, `kinematic`, `character`, `vehicle` | Physics body (characters use Jolt's `CharacterVirtual`, vehicles its `VehicleConstraint`) |
| `wheel`    | `true`                                         | On a child of a `vehicle`: it becomes a wheel (model it with its axle along X) |
| `drive`    | `all` (default), `front`, `rear`               | On a `vehicle`: the axles its engine drives |
| `engine_torque` | number, newton meters (default 600)       | On a `vehicle`: its engine's most torque, shared by the driven axles |
| `suspension_travel` | number, meters (default 0.3)          | On a `vehicle`: how far its wheels move up and down; a longer one holds the chassis higher |
| `suspension_frequency` | number, bounces a second (default 1.5) | On a `vehicle`: how stiff its springs are |
| `suspension_damping` | 0 to 1 (default 0.5)                 | On a `vehicle`: how much of a bounce its springs damp (1 stops it at once) |
| `tire_grip` | 0 to 4 (default 1)                          | On a `vehicle`: how hard its tires hold the road, times the usual car's (0 is ice, more than 1 a racing slick) |
| `gear_count` | whole number, 1 to 10 (default 5)          | On a `vehicle`: its forward gears |
| `first_gear_ratio`, `top_gear_ratio` | 0.1 to 10 (defaults 2.66 and 0.74) | On a `vehicle`: the first and top gear ratios (engine turns per gearbox turn), the gears between spaced evenly, each the same share smaller than the one before; reverse follows first. First must be at least top |
| `low_rpm_torque`, `high_rpm_torque` | 0 to 1 (default 0.8) | On a `vehicle`: the share of `engine_torque` its engine makes at low revs and at the redline |
| `torque_peak_at` | 0.01 to 0.99 (default 0.66)            | On a `vehicle`: the share of the redline where its engine's torque peaks, at the whole of `engine_torque` |
| `redline_rpm` | 1500 to 30000 (default 6000)              | On a `vehicle`: the revs a minute its engine cannot pass. It idles at 1000 |
| `shift_up_rpm`, `shift_down_rpm` | 1100 to 30000 (defaults 4000 and 2000) | On a `vehicle`: the revs a minute it shifts up and down at, the same in every gear. Shift down must be under shift up, and shift up at most the redline, or all three revs go back to the defaults |
| `collider` | `box`, `sphere`, `capsule`, `mesh`             | Shape, sized from the mesh bounds × object scale (a script that changes the scale gets colliders of the new size). `collider` alone = static body |
| `trigger`  | `true`                                         | Trigger volume: fires `on_trigger_enter/exit`, does not collide |
| `mass`     | number                                         | Mass of dynamic bodies (and of kinematic ones, should a script make them dynamic) |
| `density`  | number, kg/m³ (default 500)                    | How a dynamic body or vehicle floats in water (1000): less floats, more sinks (see "Water surfaces") |
| `layer`    | a layer of `game.json`, e.g. `"enemy"`         | Collision layer of the body or trigger: what it meets (see "Collision layers" in the gameplay recipes). Without it, `default` |
| `joint`    | `fixed`, `hinge`, `slider`, `point`, `distance` | Holds the object to another one or to the world as the scene loads (see "Joints" below) |
| `tag`      | string                                         | Used by `Scene.find_all(tag)` and `game_object.tag?` |
| `visible`  | `false`                                        | Hide the object and everything under it (they still exist; a child keeps its own `visible`) |
| `collider_only` | `true`                                    | The mesh only sizes the object's collider and is never drawn; what is under it still is (an invisible character capsule holding the visible body) |
| `prefab`   | `true`                                         | A template: hidden and inert in the game, copied by `Scene.spawn` |
| `prefab_file` | `prefabs/crate.glb` | An empty object loads a [reusable object file](prefabs.md) at its placement |
| `visible_from`, `visible_to` | meters                          | The object is drawn only while that far from the camera: give a model a detailed version up close and a light one far away |
| `impostor_from`, `impostor_atlas` | meters, pixels | Past `impostor_from` meters the object is drawn as pictures of its mesh on one quad (see "Impostors for far copies"); `impostor_atlas` is how many pixels across they are (2048 unless said, 256 to 4096, a power of two) |
| `impostor_views` | pictures | How many pictures along each side of the impostor's grid (12 unless said, 4 to 32, each at least 32 pixels across) |
| `screen_size_from`, `screen_size_to`, `lod_radius`, `lod_fade`, `lod_level` | numbers | Experimental. The object is drawn only while its bounding sphere (`lod_radius` meters, times its scale) covers that share of the view's height, cross-fading with the next level over `lod_fade`. The editor writes them when it makes a model's levels of detail (see [import settings](import-settings.md)) |
| `tint`     | `"#rrggbb"`                                    | Multiplies the colors of this object's mesh (copies sharing a mesh can differ) |
| `glow`     | number, 0 or more                              | Multiplies the glow of this object's materials (1, the default, as they are) |
| `cast_shadow` | `false` / `true`                            | `false` keeps the object out of the shadows (a sky dome); `true` on a point or spot light makes it cast shadows (off unless said) |
| `view_model` | `false` / `true`                            | `true` draws the object and what is under it as the view model: a first-person weapon drawn over the world, never into a wall (see "A first-person weapon" in [gameplay.md](scripting/gameplay.md)) |
| `sway`     | `true` / `false`                               | Whether the wind sways its foliage: unless said, yes, except on objects a skeleton moves (see "See-through materials and wind") |
| `environment` | `true`                                      | This object's properties set the sky, fog and effects (see "Look of a scene") |
| `hitbox`, `region` | `true`, a text such as `"head"`          | A hit box `Hitboxes.build` made under a bone, and the part of the body it stands for (see "Hit boxes on animated characters" in [gameplay.md](scripting/gameplay.md)). Experimental |
| `terrain`, `terrain_size`, `terrain_cells`, `terrain_layers` | written by the editor | A terrain made in the editor (meters across, quads per side) and the game's ground layers file it uses (see "Terrain") |
| `model_file` | written by the editor                          | The file in `models/` an imported object came from, to import it again when its import settings change |
| `prefab_overrides`, `prefab_parent` | written by the editor   | What a prefab placement changes of the parts it inherits, and the part an added child hangs from (see [prefabs](prefabs.md)) |
| anything   | number / string / bool                         | Available in Ruby as `props[:name]` / `prop(:name, default)` |

Cameras and lights (sun, point, spot) are taken from the Blender scene; a spot shines within its
cone. Parenting is preserved.

**Joints.** A door, a drawbridge, a lift or a hanging lamp needs no code: give the moving object
(which needs a body, `dynamic` at one end at least) `joint = "hinge"` (or another kind), and set it
up with these numbers. The editor's Inspector does the same with its **Joint** card (Add Component
> Joint), and draws the joint in the Scene view: a ball at its anchor, its axis, and its limits as
an arc.

| Property | Meaning |
|----------|---------|
| `joint_to` | The `stable_id` of the object at the other end (the editor picks it by name); none: the world |
| `joint_anchor_x`, `_y`, `_z` | The point it turns around or is held at, in the object's own space (its scale stretches it): `-0.5, 0, 0` is a unit cube's left face |
| `joint_axis_x`, `_y`, `_z` | Hinges and sliders: the axis, in the object's own space (up unless said) |
| `joint_low`, `joint_high` | Hinges: degrees from where it starts (low -180 to 0, high 0 to 180); sliders: meters. Both, or it is free |
| `joint_motor_speed`, `joint_motor_torque` | Hinges: degrees per second, with at most that many newton meters (0: no motor) |
| `joint_other_anchor_x`, `_y`, `_z` | Distance joints: the point it is kept from, in the other object's space; for the world, meters from the object along the world's axes (`0, 2, 0`: two meters above it) |
| `joint_min`, `joint_max` | Distance joints: meters; `joint_max` unsaid or 0 is as far apart as the ends start |
| `joint_spring`, `joint_damping` | Distance joints: a spring (hertz) and its damping |
| `joint_break_force` | Newtons (or newton meters) that break it; 0 never |

A joint is made after every body, like one from `Physics.joint`, and a script reads it with
`game_object.joint` (nil without one). A copy made in the editor, pasted, spawned with
`Scene.spawn` or placed from a prefab together with the object its joint holds to is held to that
object's copy; otherwise it is held to the same object as the original.

**Vehicles.** Give the chassis `body = "vehicle"` and parent the wheel meshes to it with `wheel = true`.
Wheels in front of the center (Blender `+Y`) steer, the rear ones get the hand brake, and every axle
is driven unless `drive` says `front` or `rear`; `engine_torque`, the `suspension_*` properties,
`tire_grip`, the `gear_*` properties, the torque curve's (`low_rpm_torque`, `torque_peak_at`,
`high_rpm_torque`) and its engine's revs (`redline_rpm`, `shift_up_rpm`, `shift_down_rpm`) tune
the rest. Wheel radius and width come from the wheel mesh. See
`tools/blender/build_driving.py`.
Blender is Z-up; the engine is Y-up like glTF: Blender `(x, y, z)` is engine `(x, z, -y)`
(`Vector3.blender(x, y, z)` does the conversion). Forward is `-Z` (Blender `+Y`).


## Water surfaces

A horizontal, upward-facing mesh becomes water when its material has the Blender custom
property `water = true`. Enable custom properties in the glTF export. The surface is drawn
after opaque geometry: it refracts that picture, absorbs light through the depth behind it,
and reflects on-screen objects with a sky and surroundings fallback. The material's base color is its deep-water
color and roughness controls its reflections. Its alpha is ignored; transparency comes from
water depth and absorption instead.

| Material custom property | Default | Meaning |
| --- | --- | --- |
| `water` | `false` | Use water shading. |
| `wave_height` | `0.08` | Maximum vertical displacement in world meters, from 0 to 10. |
| `wavelength` | `3` | Dominant wavelength in meters, from 0.05 to 1000. |
| `wave_speed` | `1` | Wave clock multiplier, from 0 (still) to 10. |
| `absorption_red` | `0.35` | Red light absorption per meter, from 0 to 10. |
| `absorption_green` | `0.08` | Green light absorption per meter, from 0 to 10. |
| `absorption_blue` | `0.035` | Blue light absorption per meter, from 0 to 10. |
| `foam_width` | `0.4` | Nominal local horizontal width of a shore foam band, in meters; 0 disables it. World-space patches vary its reach from 0.85 to 1.15 times this value. |
| `refraction` | `0.035` | Refraction strength, from 0 to 0.1; the default uses water's IOR of 1.333 and 0 keeps the bottom undistorted. |
| `whitecaps` | `0` | How much of the waves' crests break white, from 0 (none) to 1 (a rough sea). Still water only; waves lower than 5 cm (`wave_height`) break none, and they break fully from 25 cm. |

The Blender helper `scene_kit.water_material("Pond", wave_height=0.04, wavelength=2.0)`
creates the material and its custom properties. Optional keyword arguments override the table
above. The material preview has water's IOR and transmission; runtime waves and depth-based
color are applied by the engine after export.

For an open sea, make the waves long: `wavelength` from 20 to 60 meters, `wave_height` about a
twentieth of it. The fine ripples, half a meter long and less on a pond, grow with a `wavelength` of
more than about 4 meters, so there are ripples of every size up to the waves themselves; the finer
ones, not drawn, blur the sky the water mirrors. Those ripples come in groups, strong here and weak
a few crests on, so a wide sea shows no regular weave.

A windy sea breaks white on its crests: `whitecaps` from 0.2 for a fresh breeze to 1 for a gale.
Each crest whitens near its top, in patches of its own about a third of the wavelength across, frayed
by pores a little over a meter wide; as the crests run on, the caps come and go. Seen from far
off, where a pixel spans more of a crest than the caps can be drawn on, the sea takes the caps' mean
whiteness instead, a little paler, so a distant sea never sparkles with them. A pond's ripples stay
clear: waves lower than 5 cm break none, and the caps grow to full from there to 25 cm. They are a
look on the surface: the waves do not curl over or throw spray.

Use a subdivided mesh: vertex spacing at most one tenth of the smallest visible geometric
wavelength avoids angular silhouettes. Three traveling waves displace geometry; finer ripples
change normals. Smooth spatial phase variation curves the crests without changing the maximum height.
The pattern is in world coordinates, so adjacent patches share phase and mesh
scale does not change the wavelength. Wave displacement follows the renderer's clock, including
fixed-step recordings, and the temporal coverage pass uses the same displaced geometry.
Water does not cast an opaque shadow. Objects keep their authored collision shapes.

Dynamic and kinematic physics bodies automatically disturb horizontal water meshes when they
cross the surface or travel through it. Each contact sends a short, outward-moving wave packet;
its strength follows motion and its initial width follows the body's footprint. No script call
is needed. The visual effect displaces vertices and bends the lighting normal with the same
radial wave, so use a subdivided surface when the silhouette needs to move.

Impulses belong to one object and one original mesh primitive. Copies that share a mesh or
material, and other water primitives in that mesh, remain independent. The simulation keeps at
most 16 impulses for three seconds; drawing never advances their ages. Pausing simulation freezes
them, and recording uses the same simulation steps. They reset when the world changes. Temporal
motion uses the last snapshot actually drawn; a newly observed impulse starts with its current
age in both poses to avoid an invented first-frame velocity. These ripples are a visual response:
they do not push physics bodies (buoyancy does, see "Floating") and are not network-synchronized.

Contact detection uses the actual water triangles with a cached spatial tree. It supports rigid,
horizontal planar mesh primitives; skinned or tilted surfaces and Scatter copies do not generate
contacts. Body footprints use conservative world-aligned collider bounds, including spheres and
capsules. A small surface margin, emission cooldown and travel spacing suppress resting jitter.
Scripted position changes of dynamic bodies, characters and vehicles are treated as teleports;
scripted kinematic movement can create entry waves and wakes.

Work is bounded to the first 128 eligible water objects, 128 valid water primitives and
262,144 triangles per world, 256 moving bodies and 1,024 active body/surface pairs. Tilted or
oversized candidates still occupy a water-object slot. A primitive that exceeds the remaining
triangle budget is ignored as a whole. These bounds keep interaction work predictable for large scenes.

This first water material is for views above a lake or sea surface. Refraction samples only
opaque geometry visible on screen; transparent objects and other water layers are absent from
that snapshot. Screen-space reflections miss off-screen and hidden geometry and use the environment capture
when a ray misses. There is no planar reflection pass. Shore foam approximates the horizontal distance
to the intersection of the local water and visible-bottom tangent planes, without breaking-wave simulation.
Its world-space patches and softer pockets form an irregular band
rather than a uniform intersection line. Low-density pockets leave water uncovered; even dense
patches preserve some transmission instead of replacing the whole shallow surface with white.
The water itself fades in where it meets the ground: over its first 10 cm of depth, and, with
shore foam on, over its first 15 cm out from the shore, so it is soft against a steep rock face or
wall too; what shows through it joins the dry ground there with no step. Foam rises with it from
the contact, never a bright line along it. Coverage fades in over a short contact distance and
fades out across the authored horizontal width; larger `foam_width` values broaden the band. The
pattern stays fixed in world space and does not drift with the render clock. Fine pores are filtered
by their projected footprint and converge to expected mean coverage when unresolved. Flat shallow
plateaus with no local shore intersection receive no foam. The local plane estimate uses the primary
opaque depth, not the refracted optical path. Occluded or off-screen bottom geometry, depth discontinuities,
and degenerate or almost parallel tangent planes produce no foam; they do not invent a hidden shore.
Curved terrain is only locally approximated, and rejected curvature can leave gaps. Nearly vertical
bottom walls are supported without dividing by the bottom normal's vertical component.

Traveling waves combine seven non-harmonic scales with distinct phases around one prevailing
direction. Slow spatial envelopes vary crest height; displacement and shading use the same
analytic gradient. Positive amplitude weights sum to one, and the envelopes never exceed one,
so `wave_height` remains the maximum displacement used by visibility bounds. Fragment normals
fade each traveling component when its phase becomes too fine for a pixel; discarded slope
variance adds bounded reflection roughness. Roughness also grows smoothly with the ground a pixel
covers, and the sun's glint is spread as a disc's would be, so it is a broad, soft path of light
rather than single sharp pixels. Screen reflections follow a third of the ripples' slope, so
neighboring ripples do not hit and miss what is on the screen at random. A slope that faces away from
the eye, past a crest, mirrors the sky as if seen edge on. Geometry and motion retain the full wave shape. This is a
procedural surface approximation, without wave interactions or a fluid spectrum simulation.
Refraction traces the visible depth field. When the refracted surface is hidden or outside the screen,
it keeps the undistorted opaque sample instead; this fallback cannot reveal geometry absent from the snapshot.
Depth discontinuities use a guarded, texel-matched color sample. When a ray misses, the visible
bottom's local tangent plane may estimate its absorption distance; this remains an approximation
for hidden or curved geometry.
Absorption filters the transmitted picture, but does not yet attenuate lighting on its way to submerged
objects; a lit bottom can therefore be brighter than in a full participating-medium render.
There is no fluid simulation or wave collision. Use ordinary scene meshes for water surfaces
rather than Scatter copies.

**Floating.** Each water surface fills the world column under its footprint, down to whatever
ground is there (or to the next surface below: a pool on a roof does not flood the lake under it).
Dynamic bodies and vehicles in it are held up with no script: their collider's box is sampled as a
2 × 2 grid of columns running along its axis that points most nearly up, and each column is pushed
up by the weight of the water it displaces (Archimedes) at the middle of its wet part. A tipped
body's lower side is deeper and pushed harder, so a flat one rights itself, and one half over a
shore tips toward the dry side. Water also drags on each column as it moves (more vertically than
horizontally), which settles bobbing in a few seconds. The object's `density` custom property
(kilograms per cubic meter, 500 unless said) sets how deep it floats: the share of its height under
water is its density over water's 1000; denser bodies sink. Scripts change it while the game runs
with `rigidbody.density =` (see [gameplay](scripting/gameplay.md#float-in-water)). The waves carry
floating bodies: each column follows the surface drawn over it, so a crate rides up and down the
swell and tips along its slope, and a long hull spans the short waves. They push up and down only, so nothing
drifts with them. Under the surface the water moves less the deeper it is. Waves wake the bodies they
reach that a script put to sleep; others in the water are left asleep. A river's bodies follow its calm surface.
Kinematic bodies, triggers and characters are not pushed.

**Under the surface.** When the camera is below the water its picture fades with distance into
the water's own color (what its absorption leaves of the light) and wobbles slightly. The look
fades in from 5 cm above the surface, with its waves, to 15 cm under it, so crossing it never
flickers.
The editor's scene camera does not get it. Scripts ask where the water is with `Water.height_at`,
`Water.depth_at` and `Water.under?`; these, and the underwater look, follow the surface with its waves.

The [optical comparison](water-validation.md) records a fixed-camera Cycles reference and
the remaining differences around refraction and incident lighting.

### Rivers and waterfalls (experimental)

Water surfaces from the scene's file are still: they heave with waves but go nowhere. A river
runs. Scripts make one from the middle of its surface, upstream first, and the engine lays the
water along a smooth curve through the points, at their heights: downhill where they go down, and
never uphill between points that only go down. A sudden drop between two close points is a short
steep step, a cascade:

```ruby
class ValleyScene < SceneScript
  def setup
    River.new(points: [Vector3[0, 12, 0], Vector3[2, 11.8, 20], Vector3[6, 9.5, 26], Vector3[6, 9.3, 40]],
              width: [4.0, 4.0, 2.5, 5.0], speed: 1.2, sound: :river)
    Waterfall.new(points: [Vector3[6, 9.3, 40], Vector3[6, 4, 42]], width: 4.5, sound: :waterfall)
    River.new(points: [Vector3[6, 4, 42], Vector3[8, 3.6, 70]], width: 6.0, speed: 0.8)
  end
end
```

`width` is meters, one for all the points or one for each. `speed` is how fast the river runs (m/s)
where it is level and of its usual width: down a slope it runs faster (a 10 % slope 1.6 times as
fast), and through a narrow reach as much faster as it is narrower. Where it is steep (from a 6 %
slope) or fast (from 2.5 m/s) it breaks white, all white down a 40 % slope; `foam:` (0 to 1) adds
white water everywhere. Foam lines both banks, and the shore foam of still water rings the rocks
and logs that break its surface. Ripples and foam scroll with the flow, stretched along it where it
is fast, and white water is rougher. The look: `color:` the deep color (a name or `[r, g, b]`),
`absorption:` `[r, g, b]` per meter as a water material's (more is murkier), and `ripple:` and
`ripple_length:` meters. Lay the river's banks a little above its edges: its surface is a ribbon
`width` wide whose edges slope down 25 cm into the ground past it, so no hard edge shows
where the banks hold it.

A river is water as a lake is: it refracts and reflects what is under and round it, works with
fog, shadows and temporal anti-aliasing, holds up floating bodies and is found by `Water.height_at`,
`Water.depth_at` and `Water.under?`, along its slope too. It does not heave with waves, and its
current does not carry what floats in it.

A waterfall is a sheet of water falling from its lip: give the lip and the foot, and it arcs out as
thrown water does (`speed:` is how fast it leaves the lip); give more points for the curve it falls
along. The points must lead away from the lip (not all straight under it): the sheet starts on the
river just before the lip and bends over it in a round curve, its crest bowed out in the middle.
It is `width` meters wide at the lip and spreads a little, its sides rounded back like thick
water's, reaching in and out down the fall and fraying more the further it falls, so no side is a
straight line.

To make the sheet hug a stepped rock face, give only the lip and the foot as `points:` and a
`profile:`: the steps its middle passes through, each `[down, out]` or `[down, out, width]`, in
meters under the lip, meters out from it (the way the water leaves it, toward the foot) and its
width there (it spreads by itself where a step gives none). The sheet runs straight from one step to
the next, its bends rounded only about 15 cm wide, and lies flat along the rock below its lip
instead of bowing out. Keep each step a little out from the rock (15 to 20 cm) and between the lip and
the foot; each step must be no higher than the one before:

```ruby
Waterfall.new(points: [Vector3[0, 9, 0], Vector3[0, 0, 2.2]], width: 3.0, pool: 2.6, basin: 3.4,
              profile: [[0.3, 0.2], [2.9, 0.2, 3.2], [2.9, 1.2, 2.6], [5.9, 1.2, 3.0], [5.9, 2.2, 3.6]])
```
 It leaves the lip as dark, glassy water of the river's color and takes in air as it falls
faster, turning white, the clear water still showing in the hollows between its ropes; it falls in
ropes and finer strands that scroll down it, fine streaks moving at its speed over them. Its ropes
stand out of it, lit on their sides toward the sun and shaded on the others, the hollows between them
deeper in the water's color, and the whole of it darkened where the rock round it keeps the sky off
(the camera's ambient occlusion). White water scatters the sun's light on through it: seen against
the sun it glows, most where it is thin. It breaks into clumps and drops near its foot. `density:` is how solid it stays down to its foot, from `0` (broken into clumps and drops,
the rock behind showing through) to `1` (whole; `0.8` unless given). `aeration:` is how soon it takes
in air and turns white, from `0` (clear all the way down) to `4` (`1` unless given: white from about
halfway down a fall of a few meters). Its ropes are `rope_spacing:` meters apart across it (`0.42`
unless given, `0.1` to `2`), and each runs `rope_length:` meters down it before it thins and breaks
off (`6.25` unless given, `0.5` to `30`): shorter than the drop, they break off and start again on
the way down instead of running down it as straight stripes. `rope_irregularity:` from `0` (each rope
like the next, unless given) to `1` makes each rope wider or narrower, nearer or farther from the
next, and broken off and started again at heights of its own, the gaps falling with the water. Its spray wets the rock and ground round it, darker and
glossy under a film of water, out to `wet:` meters from its sheet and pool (`1.5` unless given;
`0` keeps them dry, at most `10`), its edge ragged. Drops fly off both sides of
the lip. Where it lands a round, lobed foam pool (`pool:` meters, its width unless given; `0` for
none), clear at its rim and fading out softly, its edge ragged, before rock or a bank that stands
in it (what has a static collider when the waterfall is made: no straight line shows where the rock cuts
it), churns on whatever water is there, boils of white water welling up and
drifting over each other, darker seams between them; mist and spray rise from it, glowing seen
against the sun as droplets do (`scatter:` in the scripting guide's particles). `mist_opacity:` is
how opaque the fine mist rising from its foot is, from `0` (none) to `1` (as usual, unless given).
`mist: false` leaves out the mist, spray and drops: they are particle emitters on its object.
The water lands at a few places across the foot, each throwing droplets high and splashing low,
churning the pool.
The sheet and the pool are layers drawn over the water they fall into, not water to stand in.

Give the waterfall a round basin to land in with `basin:` (its radius in meters): calm water
round its foot, its rim lobed like the pool's and sinking under the bank, that drifts out from the
middle and that you can stand in. Carve the ground round it a little deeper than its rim and start
the river below at its downstream rim. A river started under the waterfall is a straight-sided
ribbon, and its plunge pool then reads as a trough. The basin is drawn as a river is, which costs
much less than a still water surface from the scene's file under a blended sheet.

`sound:` plays a looping sound of the game's `sounds/` folder: along a river, one every 15 meters
(at most eight), heard from 60 meters; at a waterfall's foot, heard from 90. `volume:` sets how
loud. `object` is the object showing the water (at the river's first point, at the waterfall's
lip), and `remove` takes the water, its mist and its sounds away. Rivers and waterfalls are added to
the running scene: make them in a scene script or a behaviour, not in the editor.

A river, a waterfall, its pool and basin seen whole in a 1080p view cost about 1 ms of the
graphics card on a laptop RTX 4050, and about 1.5 ms when the basin, its foam and the sheet fill
the whole view: flowing water's ripples blur what is under and over it, so it takes one guess at
what it refracts and marches what it reflects only where it reflects much (seen low). The sheet
and pool are one blended layer each. See `games/river` for a forested valley with a river and a waterfall.
