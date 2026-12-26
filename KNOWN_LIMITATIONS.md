# Known limitations

This is what is missing or known to be wrong in RedGem today: good places to
start if you want to [contribute](CONTRIBUTING.md). If you fix one, remove it from this list in
the same pull request.

## Platforms

- The editor is developed and tested on Linux. The Windows download is compiled from Linux. On a
  real Windows machine (GitHub's, which has no graphics card) the engine is built with the same
  compiler and its unit, integration and Ruby tests run on every change. Windows are opened there
  only before a release, drawn by Mesa's software renderer (`tools/release/smoke.sh`): the editor
  and a game for a few frames, and one system test. The editor has been used by hand on Windows
  with a graphics card (an NVIDIA GeForce RTX 4050); the games have run there only under Wine.
- The editor has been used by hand on a real Mac. In the continuous integration the macOS
  downloads run on GitHub's virtual Macs, which have no graphics card OpenGL can use: there the
  editor is drawn by Apple's software renderer, some 20 minutes for each editor a test opens, so
  the Mac runs one case of the editor's system test (the window opens, draws and takes clicks)
  and the rest of it, and the games' system tests, run on Linux only. The app is not signed by a
  registered Apple developer nor notarized.
- The editor on a Mac builds games for the Mac only: it carries no players for other systems.
  A built game's Mac app is checked by unit tests on Linux and GitHub's Macs.
- A game's icon is put into a copy of the Windows player by the build; Windows' own loader of
  icons has been seen reading it under Wine only.
- The Linux programs need a processor with AVX2 and glibc 2.35 or newer (Ubuntu 22.04, Debian 12,
  Fedora 36 and later): they are built on Ubuntu 22.04, so no older system runs them (Debian 11,
  RHEL 9 and its kind refuse them). The CI runs them on a bare Ubuntu 22.04 without opening a
  window. The AppImage needs FUSE to start (`--appimage-extract-and-run` without it), and its
  demos are read only inside it. Neither has been tried on a real desktop of another
  distribution, nor on a Steam Deck.
- One check of the render system tests is left out when drawn by Mesa's software renderer
  (llvmpipe), as the CI's Linux runner draws them: in
  `tests/render_system/impostor_fidelity_render_test.cpp`, a far tree's mesh at 240 m, 15 degrees
  up (a crown some 20 pixels across) is drawn about 6 pixels of cover thinner than a graphics
  card draws it, losing a few of its edge pixels, while its impostor is drawn the same as on a
  card, so that one cover check is skipped there and the rest are kept.
- Android games have been run on an emulator only, not on phones. The touch controls have one
  fixed layout (a stick and three buttons). The continuous integration builds the Android player
  but runs nothing on Android.
- Once, right after an emulator cold boot, an Android game stopped in its audio thread. The one
  such stop caught since, with its stack, came from closing the audio device while it played (now
  fixed); whether the first was the same is not known.

## Rendering and animation

- Ambient occlusion and contact shadows are drawn from the camera's depth after a frame and read by
  the next one, where each surface was then. A surface that has just come into view (behind a
  moving edge) is left unshaded for that one frame (or takes the shade of what hid it, when that
  was about as far from the eye), and one a turn of the camera has
  just brought in at the picture's edge takes the shade of the nearest spot on that edge when that
  was about as far from the eye (within a factor of 1.5), and none otherwise: a quick nod over
  ground near the horizon, or a fast move past a wall right beside the eye, can leave that strip
  brighter for a frame. Without temporal anti-aliasing, or where the lit pass does not write its
  own motion (OpenGL ES with `msaa`), the shade is read where the camera saw each point a frame
  before, not where a moving object was: the shade of a moving object trails a frame behind it,
  and the first frame after a camera cut takes the last view's.
- Ambient occlusion darkens the ambient light (the sky's and the reflections'), and dims the sun in
  creases a little as the sun's angle says. Only what rises over a surface at more than about 17°
  shades it: a shallow dip, a gentle ramp meeting the floor and the lowest edge of a wall's crease
  are not darkened. Contact shadows look about 0.6 m toward the sun in the picture: something
  seen in front of that ray, though off to one side of it, can still shadow it
  (at the side of a block standing on the ground). Both stop by about 40 m and 110 m from the
  camera. See-through surfaces, particles and the view model are not shaded by either; a scene
  with `ambient_occlusion` at 0 has no contact shadows. On graphics with fewer than 26 texture units
  (OpenGL ES phones) neither is drawn.
- Skin's (`shading = "skin"`) light spreading in the flesh is worked out at each point from how
  sharply its surface bends there, by the mesh's own normals (a low-poly face's facets show in the
  wrap, and the normal map's bumps do not curve it), not by blurring the lit picture: light does
  not spread across a crease from one surface to the next, nor past the edge of a shadow cast on it
  (the shadow map's texels are wider than the spread). Only the sun shines through thin parts,
  by the depth of its shadow map (which needs shadows on, and is coarser than an ear far from the
  camera: a thin part far off, or anything that casts no shadow, lets none through); point and
  spot lights do not. Skin is taken to curve no tighter than a fingertip: an ear's rim wraps the
  light no farther than a fingertip does. The skin mask (`skin_mask`) reads the base color's UV set
  and its transform (a tiled base color tiles the mask), red only. Where the mask is partly skin,
  the plain part's roughness, metalness and reflectance are already pulled toward skin's.
- The `"textures"` section of `game.json` applies to the game (its window and `redgem shot`), not to
  the editor, which shows every texture at full size. It does not shrink `.ktx2` pictures, which go
  to the card as they are. Compression is BC1 and BC3 on desktop cards and ETC2 on OpenGL ES
  (Android, the web) when a game asks for `"auto"`: no BC5 for normal maps, no BC7 and no ASTC
  encoding (a card taking only ASTC, with neither BC nor ETC2, keeps textures as they are), and
  the engine's own ETC2 encoder makes only the ETC1 modes, not ETC2's T, H and planar ones, so
  its quality is below a KTX2 file made offline. Encoding happens as textures load, on the
  loading thread, so a scene of many large textures loads slower with it on. Gray and
  gray-and-alpha pictures are not compressed.
- The air's haze (`atmosphere`) lies over particles as worked out at their corners, so a very big
  one fades evenly across rather than pixel by pixel. Its clouds are one flat layer, drawn in the sky only (not over the scene between the camera and them) and
  seen from under it only: a camera above `cloud_height` sees none, though their shadows still
  fall. The air's light is not shadowed by hills or trees: haze in the shade glows as in the open.
  A graphics card with fewer than 25 texture units (some phones) gets no air: the sky's colors
  are drawn instead.
  The sky's light takes the clouds over the scene's middle as they were when it was last worked
  out (when the sun, the air or the eye's height changed), not those drifting over the camera.
  An 8K sky picture takes about 650 MB of memory while it loads, and 256 MB on the card.
- Low fog (`fog_falloff`) and `haze` lie over the sky as over a surface 20 km off; fog as thick
  at every height (no `fog_falloff`) leaves the sky clear, and fog thinning slower than by e
  every 100 m up fades off it, so the sky does not turn white as the falloff nears 0. What water
  reflects is fogged as before, as thick at any height. The fog's light is the sky's average, the
  same everywhere. Its sunlight is shadowed by eight looks into the sun's shadow map along the
  first 150 m from the eye of each ray (fog past them, past the shadow map, or in the last meter
  before a surface is all lit): a shaft narrower than a step shows grainy until temporal
  anti-aliasing smooths it. Only fog in front of surfaces is shadowed: fog over the sky,
  particles' fog and decals' fog are lit as in the open, and what water reflects takes
  unshadowed fog between the water and it. Shadows of point and spot lights do not shadow fog.
- Where the air starts (`fog_start`, `fog_ramp`), each ray's air is taken from that point on, but
  over the ramp the share that comes in is spread evenly along the rest of the ray, so low fog
  climbing a slope just past the start is a little off. Setting a start or ramp where both were 0
  (or back) rebuilds the lit shader once, a short hitch: fade a start in from a small value.
- Graphics memory is told only by NVIDIA's drivers (used and total) and AMD's (what is free); Intel's,
  Apple's and Android's drivers tell nothing. Running out of it is noticed only when the driver
  reports GL_OUT_OF_MEMORY: some drivers move textures to the computer's memory instead, and get
  slow without an error. Textures are kept uncompressed unless a game asks for compression
  (`game.json`'s `"textures"` section) or they are imported as KTX2, so a scene of many 4K
  textures can still fill a 6 GB card.
- A kinematic body a script moves less than 5 meters in one `fixed_update` is drawn sliding there
  over the step, even when the script meant it as a jump (further is drawn where it lands). An
  object a script places each `update` from a body's `transform.position` follows the step pose
  (`render_position` is where it is drawn).
- Animation graphs support clip states, one-dimensional blends and two-dimensional blends. State
  fades complete before another transition is evaluated; there are no hierarchical trees.
- Root motion comes from a character's own clips only: the scene's clips (`Animation`) move
  nothing. A graph received from another machine fires no events there. In a blend or a fade, a
  clip shown with less than a quarter of the weight fires no events (the leading one always does).
  At most eight laps of a clip fire per frame.
- The editor's pose preview lists the clips the scene holds, those of its prefabs included. It
  poses one object at a time with one clip: no blends, animation graphs, head aim or root motion.
- Authored markers are read from one string custom property of the action (`redgem_events`):
  Blender's timeline and pose markers are not exported by its glTF exporter.
- Root motion takes the horizontal travel and the yaw of each clip's highest moving node; its
  vertical motion stays in the pose (a jump lifts the mesh, not the character). A clip mixed
  over a character (`mix`) adds none, a clip that moves the character's own object has none, and
  a character controller follows it one frame late. Dynamic rigid bodies and vehicles are moved by
  the physics only: root motion leaves them alone. Root motion is not sent over the network:
  `NetworkSync` sends where the owner's character went, and on the other machines a character
  following a graph received from the owner is not pinned (its root moves in the pose).
- A script that scales an object with a body makes its body (and those under it) anew, on the
  layer and of the type it had, keeping its mass, its gravity scale, a dynamic body's velocity
  and turn, and whether it slept: its contacts and a trigger's overlaps start over (their enter
  events come again), and a joint a script added to it goes. One a joint of the scene holds
  keeps its colliders' size instead (said once). A scale animated every frame remakes the body
  every frame.
- A placed object's impostor (the `impostor_from` property) that starts farther than asked, where
  it is sharp, leaves the object's own last level drawn over the gap; a scattered set's moves out.
- Hit boxes (`Hitboxes.build`) are made at run time only (the editor does not show or place them).
  A hit box whose bone is scaled gets a new body (on the layer and of the type it had): a joint a
  script added to it goes, and a clip that animates the bone's scale rebuilds it every frame.
  The host judges hits against its own pose of another player's character, which follows that
  player's synced animation a moment behind.
- The view model (`view_model = true`) is drawn over the world in one layer: particles, lights
  and debug lines are the world's, drawn with the world's field of view (start them at
  `Camera.from_view_model`), and the weapon is never hidden behind particles. Its see-through parts
  (a scope's glass) write no motion for temporal anti-aliasing. The world's ambient occlusion may
  darken its edges a little. It takes the sun's and the lamps' shadows of the eye, all of it at
  once: a leaf's shadow does not cross it, and its fill light (`Camera.view_model_fill`) always
  shines from the eye.
  `Camera.from_view_model` works from the steady camera: while it shakes, what starts there is
  off the muzzle by as much as the shake moves the picture.
- Scattered copies (`Scatter.place`) are drawn only: they are not objects, so no decal lands on
  them and no raycast hits them. A rock or log that shots should mark is placed or spawned as an
  object, with a collider.
- Decals (`Decals.place`) darken what they lie on (their color multiplies it), so they take its
  light and shade; with `paint: true` a mark is laid over it in its own color instead and can be
  lighter than its surface (white paint on a dark wall), but then it takes none of that light and
  shade: it is as bright in a dark corner as in the sun. Neither kind shines or reflects.
  They are cut from the surfaces' triangles near them when placed, on the machine's main thread, and
  a mark is cut short past 512 triangles. The triangles of a dense mesh (512 or more in a part) are
  sorted for that as the scene loads, about 20 ms for each 130 000 (kept, about 2 MB); a model
  spawned later is sorted at the first mark on it. A mesh reshaped in place while the game runs is
  not sorted again: new marks on what moved may fall short. They are not in reflections. A mesh
  that changes shape after a mark is placed (a sculpted terrain in the editor) leaves the mark as
  it was. Skinned meshes, meshes with shape keys, and see-through or cut-out materials (glass,
  leaves, a fence) take none.
- Particle shadow casting is opt-in sun-facing alpha-cutout sprites (`cast_shadow: true`), not
  volumetric density shadows, from the sun and from point and spot lights that cast shadows (a
  sprite facing each of their views). Lit particles receive filtered scene sun shadows and those
  lights' shadows. A particle that both casts shadows and is lit shades the far half of itself,
  as its own sprite stands in its light. Camera-depth soft fading does not affect the cast shadow
  silhouette.
- Grass and other `Scatter` copies stop at the base template's `visible_to`. Distance meshes
  can be supplied with `lods`, lighter copies of each mesh are made as the game loads, and
  far copies can be impostors (`impostor_from:`). Beyond the final range the ground is still its texture alone, unless the copies
  grow on a ground layer and hand over to it (`cover_from:`).
- Impostors (`impostor_from:`) are pictures taken from above the horizon: a copy seen from below
  shows its side, and near (a few crown widths away) it misses what only the crown's far side
  shows, so its top edge sits a little low. A mirrored copy (a negative scale) shows the unmirrored mesh's pictures, and what
  glows (emission) is not in them. Their shadows are the picture seen from the sun, a little softer
  at its edges than the mesh's; a copy's shadow on itself is cast from the depth that one picture
  shows (a few percent lighter than the mesh's own on a full crown), and a lamp's shadow from its
  card through the crown's middle. Writing that depth costs the sun's shadow pass more than a flat
  card did where many far copies cast (about 5 ms of 20 on a forest at high quality): their own
  pixels get no early depth tests. On a coarse grid (`impostor_views:` 4 or 6), a copy seen from
  between its pictures well over the horizon (about 30 degrees up) still lets a little more of the
  sky through its crown than the mesh does: the nearest pictures are far round it. Its shadow keeps
  the pictures' mean cover (one picture read a pixel), a little lighter there than its fuller crown.
  An impostor's pictures read a cut-out's leaves at the size its far level shows them where the
  impostor takes over with the default atlas and a crown some 20 m across: a much larger atlas, or
  a much smaller or larger tree, comes out fuller or thinner than that level (with the default
  atlas, a 20 m maple's impostor covers within 4% of its far level from 60 to 150 m, 6% more at
  45 m). Their light is that on leaves facing every way round each texel's mean normal, as many
  as its length says: within 5% of the mesh's with the sun behind the eye, overhead, from the side
  (4.8% too dark), behind or low in front. A crown of cut-out leaves under the sun high in front is
  3.1% brighter than its far mesh. A cut-out's smaller copies leave out what lies round its leaves, but a leaf picture with no alpha (its leaves cut by the mesh's own outline) on a
  dark surround, or a KTX2 one with the copies it brought, still mixes that in, so its mesh looks
  darker far away than its impostor; so does a blended leaf or hair card (only a cut-out's copies
  are weighed so), and a picture a cut-out shares with a material drawn whole. A material whose
  alpha mode changes while the game runs keeps the copies its picture was loaded with. Without
  temporal anti-aliasing an impostor is cut out at half cover, and its smaller copies do not keep
  the cut-out's cover, so a far crown thins or fills a little.
  The pictures are baked each time a game starts (about 150 milliseconds a mesh with the usual 2048 atlas
  and 12 by 12 pictures), not kept on disk. Without temporal anti-aliasing or `msaa`, far crowns
  are cut out where half of a texel is covered, not dithered, and thin out from afar.
- Bloom tells the sky by its depth: a bright blended effect drawn in front of the sky without
  writing depth (a particle's flame or flash) needs the sky's higher threshold, 6 EV over middle
  grey instead of 3, to glow there. Against anything solid it glows as before.
- The capture of the surroundings (one cube face a frame, for reflections and ambient light) leaves
  out a scattered copy whose radius is under a twentieth of its distance from the camera: a 0.3 m
  clump of grass past 6 m, a 1 m rock past 20 m, a 5 m tree past 100 m. Past that, a reflection
  shows the ground under the copies, up to where a far meadow (`cover_from:`) starts. The ambient
  light of a dense meadow takes a little less of the grass's color.
- A far meadow (`Scatter.place`'s `cover_from:`) is the copies' mean color laid on their ground
  layer: it has no height, no blades against the sky, and no wind. Its color is measured from the
  copies' mesh and material (base color, picture, cutoff), not from how the sun lights the blades
  among each other. A picture changed in place, under the same image, is not measured again.
  Copies on ground whose terrain has no ground layers drawn
  (phones without the texture units for them) end at `cover_from:` with no meadow beyond.
- Grass blades (`Grass.field`) are shaped by a few numbers, the same for every blade of a field.
  A blade takes one column of its material's picture, not a whole blade cut out of it: the
  blade's outline is its geometry's.
- Ground cover cards (`GroundCover.field`) are flat pictures (crossed in pairs with `crossed:`).
  Each cell's own look (`weights:`, `lies:`) needs an atlas of at most 32 cells. Far off, a cell's
  cut-out thins as its picture's smaller mipmaps blur its alpha.
- Temporal anti-aliasing (`antialias = "temporal"`) softens detail a little while the camera
  moves: the frames before are read between texels each frame, which blurs them. Once a pixel
  moves half a pixel a frame they count for less, so a slow turn keeps about nine tenths of the
  detail, at the cost of a little more shimmer while it moves; fast motion (a chase camera behind
  a fast car) is mostly this frame's, sharp but less smoothed. Local high-motion and opening-edge
  rejection reduces history accumulation. Previous-frame depth rejects history from hidden or
  newly revealed surfaces, with previous skin and object poses included. The depth check accepts a match within a
  texel, so history from a surface that disappeared can survive along its outline for a frame,
  held back only by color clipping. Where a cut-out's edge (a leaf's, partly opaque texels) lies
  over another cut-out's edge, the depth check is looser: the frames before are kept, held to the
  colors around the pixel, so leaves moving fast past other leaves may smear a little. A grass
  blade's sides (all of a blade under a pixel wide, and its tip) count as such an edge, so blades
  swaying past blades may smear a little too; the inside of a blade drawn wide is checked as an
  opaque surface. An opaque surface's history is never taken there: the ground the jitter shows
  between thin blades still drops it and may shimmer a little. Thin cut-outs and fast details can
  trade smear for shimmer when too few valid temporal samples remain.
  It is off in the editor's scene view, and turns itself
  off, with a warning, on graphics cards that cannot draw into float textures. On OpenGL ES with
  `msaa`, the lit pass cannot keep motion per sample, so the scene's opaque objects are drawn a
  second time for their motion, as before.
- Water supports animated horizontal surfaces, depth absorption, screen-space refraction,
  screen-space reflections with an environment fallback, shore foam, whitecaps on an open sea's
  crests and local impact/wake ripples from physical bodies, buoyancy and an underwater camera look.
  It has no fluid simulation or planar reflections, and no cheaper view of coasts far away (both
  follow-ups). Whitecaps are a look on the surface: crests do not curl over or throw spray, flowing
  water takes none, and a moving ship leaves no white wake behind it.
  Buoyancy samples each body's collider box (spheres and capsules too) as 2 × 2 columns against
  the surface with its waves: these lift and tip bodies but do not carry them along, the ripples
  bodies make lift nothing, and a body waves reach cannot be kept asleep. In a network game each machine runs the waves on its own
  clock, so a floating body the host moves rides waves another machine may draw elsewhere (as it sat on the calm
  surface before), and after many hours of play the waves' clock has too little precision for smooth waves. Characters do not swim,
  `density` is a custom property only, and `Water.height_at`, `Water.depth_at`, `Water.under?` and
  the underwater look count the waves but not the ripples bodies make. Water fills a column down to the next surface below or
  forever: a dry tunnel under a lake counts as under water. The underwater look is
  one blend for the whole picture: a camera half through the surface sees no waterline across the
  screen, the surface itself is not drawn from below, and there are no caustics or light shafts. Shore foam estimates horizontal distance
  to the intersection of visible bottom and water tangent planes, with filtered pores and partial transmission.
  It is a local screen-space approximation, not a global shoreline-distance field. Missing geometry,
  depth discontinuities and nearly parallel planes suppress coverage; curved shores can deviate
  from the nearest-shore distance. Its procedural pore pattern is stationary. The water's soft
  fade against a steep rock face uses that same estimate, so with `foam_width = 0` it fades by
  depth alone and meets a wall with a sharp line. Screen reflections follow only a third of the
  ripples' slope, so what water mirrors wobbles less than the ripples would make it.
  It does not accumulate, advect or follow breaking crests.
  Refraction sees opaque geometry on screen
  only; overlapping water layers and transparent objects are not captured. Absorption affects
  the path from the bottom to the camera; incident lighting of submerged objects is not attenuated by water.
- Rivers and waterfalls (`River.new`, `Waterfall.new`) are looks over a path, not a fluid: a river's
  current does not carry what floats in it, and its surface is a ribbon of the given width that the
  level's banks must hold. A river's flow round its rock and its foam are worked out once, when it is
  made, from the meshes then in the scene: rock placed, moved or removed later changes neither (it
  gets no foam round it), so a script lays its rocks before it makes the river. The flow is smooth (no eddies turn behind a rock,
  no wave breaks) and is worked out on texels about a 32nd of the river's mean width (12 to 60 cm):
  stones of fewer than five of them do not part it. Rock is found where the nearest face over a
  point of the water faces up; a mesh open underneath that hangs over the water (a bridge's deck
  drawn as a single sheet) counts as rock there, and rock reaching from bank to bank is taken as
  ground the water runs on under, never as a dam. Only a mesh's finest level of detail parts it. A falling sheet and its foam pool are layers over the water they
  land in: nothing floats or swims in them, objects do not pass through the sheet's water, and the
  sheet is not seen in water reflections. Sheets and pools are sorted with the other see-through
  things by their middle, so a leaf card behind a wide sheet but nearer than its middle shows in
  front of it. A waterfall's spray wets what lies in a box round its sheet and pool (`wet:`
  meters out from it), not by where the drops land: rock under an overhang or on the far side of a
  boulder is wet as much as rock facing the fall, characters and plants standing in it are wet
  too (metal is not), and only the four waterfalls nearest the camera wet anything: passing more,
  the rock round one dries or wets at once as another comes nearer. A waterfall's basin takes the
  look of a river only when that river was made first: made the other way round, the basin keeps
  the fall's own look and can show a seam where the two meet. A sheet given a `profile:` follows its
  steps, not the rock: the script places them off the face, and a sheet whose steps cut into the
  rock is hidden there, and steps out past the foot make the sheet fold back to it. A foam pool fades
  out before rock and banks that have static colliders when the waterfall is made, along 48 ways out
  from its middle at its own height: what has none, what comes later or moves, rock its middle is
  inside, and ground that rises gently through it still cut it with a hard edge. A thin post met by
  one way cuts a narrow wedge out of the pool behind it, out to its rim. Removing a river or a
  waterfall keeps its material and mesh until the scene loads again. They are made by scripts
  while the game runs, not placed in the editor.
- KTX2 pictures that bring their own smaller copies keep them as made; deeper than 8-bit pictures
  get the card's, averaged as stored. A picture is sorted as color or data when it is first sent to
  the card: one that a material starts reading as a color later (in the editor) keeps its copies
  until the scene loads again. A scene that is not decoded ahead makes these copies on the main
  thread, after decoding the picture there.
- Images support PNG, JPEG and static WebP, at most 8192 pixels a side (a sky picture may also
  be Radiance `.hdr`). Animated WebP is not read. WebP is decoded on the CPU and uploaded as
  ordinary pixels. Scene textures may also be KTX2 (Basis Universal ETC1S or UASTC, through
  `KHR_texture_basisu`): they stay compressed on the card (BC1/BC3, ASTC 4x4 or ETC1/ETC2) only
  when the file carries its mipmaps; one without goes up as RGBA8. BC7 is not used (the
  higher-quality desktop target for UASTC: BC3 is used instead), nor are HDR Basis data, KTX2
  arrays and cube maps, or KTX2 files that hold other formats than Basis data. KTX2 is
  transcoded on the main thread as the scene's textures are uploaded. A KTX2 picture added in
  the Inspector has no plain fallback (the saved file requires `KHR_texture_basisu`), and one
  bigger than its import settings' `max_size` is refused there, as it cannot be scaled down.
  Elsewhere (`UI.image`, particle and sky pictures) a `.ktx2` file is decoded to RGBA8. A scene
  still lists and reads every image it names, but the fallback of a texture that shows its KTX2
  picture is not decoded or uploaded, and does not count as decoded memory in the scene memory
  budget; its file's bytes still count toward loading the scene. The scene memory budget counts
  a KTX2 picture that goes up compressed at the largest compressed format's size over its levels
  (an opaque one on BC1 or ETC1 takes half that on the card), and
  one on a card that takes no compressed format still counts compressed though it goes up as
  RGBA8. A PNG, JPEG or WebP picture a game compresses automatically still counts at its decoded
  RGBA8 size in that budget: it is decoded on the CPU before it is encoded, so the budget counts
  the memory loading it takes, not what it keeps on the card. A scene KTX2 picture's transcoder
  is opened once, as the scene is read (to fall back when it refuses the data), and kept with the
  picture for its upload, so its tables stay in memory until the picture's bytes are let go; a
  KTX2 picture decoded outside a scene (a UI, particle or sky picture) is opened for that decode
  alone.
- Point and spot lights cast shadows only when their object sets `cast_shadow = true`, at most
  four a frame (fewer under lower quality presets) and at most two of them point lights, each in
  512-texel tiles of one atlas: a large room lit by one point light gets coarse shadow edges, and
  the filter does not blend across a point light's cube faces, so a faint seam can show where two
  faces meet. A light that drops out of the budget as the camera moves loses its shadow at once
  (no fade), and every shadowed light is drawn again each frame, moving or not. Lights beyond the
  budget, and every light on a card that cannot make the atlas, light through walls.
- A skinned mesh is taken as mirrored by its first bone: a skeleton whose bones mirror only some
  of the mesh (one negative bone scale) draws that part inside out.
- Shape keys (glTF morph targets) move positions and turn normals and tangents. A key's tangent
  deltas turn the tangents the file gives the mesh; on a mesh without tangents of its own a normal
  map's frame comes from screen-space derivatives of the morphed surface instead, so it follows
  the keys but not a tangent direction the file meant. A copy of a mesh shows its eight heaviest
  keys at once, and is culled by where its keys can take it, weights past whole included. Their
  weights are not sent to the other machines of a network game.
- A played scene's meshes are welded: corners at one place whose normals turn less than 15
  degrees from their mean share that normal. A model meant to look faceted at finer angles than
  that is drawn smoothed there; nothing turns the welding off yet. It happens on every load (no
  cache of welded meshes). The editor keeps the file's vertices (it writes them back), so its
  views, and the first scene of a Play run from the editor, draw unwelded meshes, more slowly. A material changed to `blend` while the game runs
  keeps the triangle order welding gave it, not the file's.
- Of glTF's material extensions the engine reads clearcoat, emissive strength, specular, IOR,
  WebP textures and texture transforms. A material takes one texture transform, its base color's
  (or its first slot's that has one), for every picture read through the base color's UV set;
  pictures on the other set are not moved, and far trees' impostor pictures ignore it.
  Diffuse transmission is read for foliage only (see leaves lit from behind); transmission, sheen,
  anisotropy and volume are ignored.
- Indirect light comes from the sky and one live capture around the camera. What hides the sky
  from a surface (a roof, a canopy, a wall) is seen from sixteen directions over the sky, each a
  view 160 m across round the camera, and read with the ambient occlusion (with
  `ambient_occlusion` above 0, where it is drawn, and as it is: a frame late, at half the
  picture's size, with the same gaps where a surface has just come into view, and weighed by the
  normal of the depth, not of the normal map; the reflections it shades are dimmed as much as the
  light around, whichever way they look). The sky lower than 10 degrees, and what lies past those
  views (80 m off where they were drawn) or looks small from the camera (grass, a pebble, a tree
  past 100 m), hide nothing; past 40 m from the camera the sun's shadow stands in for cover far
  from the eye, as before. The light bounced between a covered surface and what covers it is taken
  from the surface's own color, not from what is around it: no lightmaps or light probes, so a
  sunlit floor does not light a room's ceiling, nor a red wall tint what stands beside it. The
  views are drawn again, one every 4 frames, as the camera moves 24 m (about a second behind it),
  and one of them every 30 frames: something built, moved or taken away changes the sky it covers
  within about 8 seconds. What moves (a
  character, a car) covers none of it, nor does what casts no shadow (`cast_shadow` off).
  See-through surfaces, particles, water and what the reflections capture take the whole sky's
  light, as before. A new scene's views are drawn, one a frame, once its objects have stood still
  for half a second: for about its first second it is lit as in the open.
- Auto exposure (`auto_exposure = true`) meters a 32 x 32 grid of the picture, its middle counting
  about seven times as much as its corners, leaving out the darkest 5% and brightest 2%; the weights
  and shares are fixed, and there is no exposure for a part of the screen (a minimap). It samples a 256 x 256
  grid of the picture rather than every pixel, so at high resolutions a small, very bright spot
  (a glint, a distant lamp) can fall between samples as the camera moves; the slow adaptation
  hides most of it. Its state is one per
  renderer: a game drawn through two cameras in the same frame (a split screen) shares one
  exposure, which starts anew whenever the camera drawn changes. It has been seen on desktop
  OpenGL only.
- Leaves lit from behind (`foliage_translucency`) let light through by a translucency map
  (`translucency_map`, or `KHR_materials_diffuse_transmission`'s texture) only up close: a far
  tree's impostor lets the map's average through all over its leaves. There is no thickness from
  the mesh itself: without a map, a leaf's veins and its thin edge glow alike.
- Leaves darkened inside their crown (`foliage_occlusion`) are shaded by where they sit in the box
  round the mesh's leaves, not by the leaves really between them and the sky: a crown of two
  clumps is shaded as one, and a tree whose leaves and bark share a material takes its whole
  mesh's box (the trunk lowers the crown's middle). Bark inside the crown is not darkened on the
  mesh; on its impostor it is (only what lies below the crown is left alone), a small change at
  the switch where the trunk shows through the leaves.
- With `msaa`, the camera's view draws each opaque or cut-out triangle twice: once for its depth,
  then for its light. Far, dense grass that covers few pixels pays for its triangles twice and saves little
  light, and so does a level whose surfaces seldom hide each other.
- Thin cut-out blades and leaves a few meters away keep their share of each pixel only with
  `msaa`. With one sample a pixel they are cut at the alpha cutoff and break into dots wherever
  they fall between two pixels; temporal anti-aliasing smooths them while the view is still, not
  while it moves fast. With two samples a pixel (the high quality's, whatever the level asks) the
  card covers a partly covered pixel by halves in a fixed checkered pattern (NVIDIA's alpha to
  coverage), which shows on thin blades in motion; four samples (ultra) show about half as much.
  Grass blades the graphics card grows (`Grass.field`) are triangles, not cut-outs: their seed
  heads' spikelets and their tips, thinner than a pixel past a few meters, are caught only by the
  samples they fall on and crawl as dots in motion.
  A cut-out's pixels a few meters away that its alpha covers only in part, drawn by the lit pass,
  are still left out of the shadows (cut at the cutoff) and, on OpenGL ES with `msaa`, of the
  separate motion pass.
- The graphics card's tier has been seen on Linux with an NVIDIA card only. A Windows driver
  that reports OpenGL 4.3 but lacks one of the compute tier's functions draws at the basic tier.
  A Mac is always the basic tier (its OpenGL stops at 4.1), and so is a phone, even one with
  OpenGL ES 3.1.
- Each shadow cascade covers the ground all around the camera, behind it too, so that turning
  changes no shadow. Its texels are about a third wider than those of a cascade fitted to the view
  alone (at a 60 degree view, 16:9; more for a wider view). The single map of one cascade reaches
  45 m every way, where it reached about 70 m ahead.
- The first two shadow cascades (the first, of two) draw only the casters whose shadows can fall
  on what the camera sees. The reflections, which look all around, read the shadows from the next
  cascade on: in them, shadows near the camera are as coarse as that cascade's texels and not
  softened by the sun's size. The next cascade holds the casters the first two hold, so a moving
  camera draws it with more of them.
- With three or four shadow cascades, the ones after the second are kept from frame to frame.
  Their foliage keeps the sway it had when they were drawn, until they are drawn again: in a wind
  that sways it by two of their texels or more, that is every few frames, and its shadow there
  sways up to four frames late. A moving camera sees them drawn a few frames before.
- Drawn smaller than the window (`medium` and `low`, see `scene_resolution`), the scene
  is rebuilt from the frames before: fine detail that moves (swaying grass and leaves, a moving
  camera) is a little softer than at `ultra`, and a surface newly revealed shows the smaller
  picture for a few frames. A scene that costs its triangles more than its pixels (a dense island)
  gains little from it: on an RTX 4050 at 1080p, about a tenth of a frame. Textures are read
  sharper by a level bias on every pass, so the shadow maps and the reflections read finer levels
  too. On OpenGL ES there is no such bias: textures are read as the smaller picture's pixels pick
  them. What is drawn into the picture afterwards against the scene's depth (an output target's
  overlays) meets that depth stretched, a few pixels blocky along silhouettes. A frame with debug
  shapes is drawn at full size, so turning them on and off makes the frame's targets again.
- A sky picture, shadow cascades, `msaa` and temporal anti-aliasing have been seen on desktop
  OpenGL only, not on a phone.
  On OpenGL ES 3 they rely on what the engine already needs there (half-float textures that can
  be drawn into): a phone that cannot draw several samples a pixel draws one, and says so.
- `Material.set_emission` changes every material of that name at once; one object's glow apart
  from the others is only a multiple of it (`GameObject#glow=`, kept in a checkpoint), not
  another color. Each machine keeps its own glow, so a networked game sets it on every machine.

## Multiplayer

- A dedicated server runs each room on a thread of its own, up to `--threads` (the machine's
  cores by default). With more rooms open than threads, rooms share them, and a level loading in
  one holds up the others on its thread for that moment.
- Messages travel over TCP: a packet lost on the way holds up the ones after it. Poses and input
  commands go over UDP instead while it gets through. What others
  move is shown a moment behind them (interpolated). The host can judge a hit where its shooter
  saw the target (`Physics.rewind`, experimental), for what a `NetworkSync` keeps in step only,
  and no further back than `network.max_rewind_ms`. In a room on a relay the host does not stamp
  its poses: its handlers get no view time, and shots are judged where things are now.
- Players behind one shared address (a campus, some mobile networks) count as one address: by
  default a relay or a dedicated server lets it connect 24 machines (a relay, open 8 rooms), and a
  game hosted directly lets 4 of them be joining at once. Whoever runs the relay, the server or
  the game has to raise these (`--per-address`, `--rooms-per-address`,
  `Network.host(waiting_per_address:)`).
- Reconnecting (`Network.reconnect_window`) works in games hosted directly, on a dedicated
  server and in rooms on a relay (there the relay holds the places, the host's included, and a
  new host is elected only once the host's window is over). Messages sent to a player while it
  was away are lost, not replayed,
  and objects spawned and removed meanwhile are set right only for `Network.spawn`'s own: other
  state the game keeps has to be sent again by the game. A drop that neither side hears (no
  reset arrives, the other side just goes silent) is noticed only after 45 seconds of silence,
  so a shorter window covers only the drops that are heard (a network that changes, a router
  that restarts). Each side counts the window from when it noticed the drop: when the host
  noticed long before the player did, the place may be gone by the time the player calls back
  (it is turned away, and hears `on_lost`). A player who quits while reconnecting cannot say
  goodbye (between two calls nobody hears it, and a call on its way is not a goodbye): its place
  stays held until the window is over. There is no
  transport resumption below TCP: each return is a new connection and a new TLS handshake.
- Host migration works only in rooms on a relay: when the host leaves, or drops and does not
  come back within the reconnect window, the relay elects the guest that has been there longest
  as the new host, with the host's id, and the game goes on from the state every machine already
  holds (the level, spawned objects where they are, the variables and quest state the old host
  had told everyone; `Network.on_host_change` says who it was). What only the old host knew does
  not move: its scripts' own state, who it had let in, a conversation it was deciding, a level
  change half done, and the input commands it had applied but not acked. A spawned copy the new
  host only watched has no physics body of its own there until the level changes, so it moves as
  its scripts move it. In a game hosted directly there is no migration: when the player hosting
  leaves or drops, the game ends for everyone (the others cannot reach each other, and nobody
  is left to elect). Hosting on a dedicated server, or in a room on a relay, avoids it. None of
  this has been tried over a real network: the tests cut connections on one machine, so NAT,
  a relay far away and a host whose network dies silently (noticed only after 45 seconds of
  silence, as above) are unproven.

## Web requests (HTTP)

- There is no streaming and no uploads of files. The game's cookie jar (`keep_cookies: true`)
  lives while the game runs and is never written to disk, so a game that keeps a login past a
  restart stores the cookie itself (`response.set_cookies`) and sends it with `cookies:`; it holds
  64 cookies at most, and `HttpOnly` and `SameSite` mean nothing to it (there are no page scripts
  and no other sites). A request and its answer are each held whole in memory (at most 8 MB, decompressed).
  Answers compressed with anything but gzip or deflate (br, zstd) are not decompressed (the
  engine does not ask for them).
- Redirects stop after 10, or after as many as `redirects:` says (a whole number up to 50).
  Pass `redirects: false` to see the redirect and decide.
- Looking a name up cannot be cut short: a request to a name the network takes long to answer
  for can outlast its timeout by that long. A game that ends gives its requests up, hangs up
  their connections and joins their threads, 2 seconds at most: a request still looking its name
  up then is left behind, its thread ending on its own once the lookup does.
- On Windows the certificates come from the system's ROOT store, which Windows fills on demand:
  an authority no program on the machine has used yet may be missing. Not tried on a real Windows
  machine, nor on a real Android device (whose system certificates the engine reads).
- `http://` names are checked once connected: a public address is never sent anything, but the
  connection to it is made.

## Scripting

- Scripts run on mruby, not on the Ruby you install on your machine: no gems, no `require`, no
  files, sockets or `eval` (on purpose: a game cannot touch the player's machine), and no
  `Regexp`: mruby 4.1's stdlib gembox carries one, and it is left out because a pattern matched
  in C runs where the script time budget cannot stop it.
- All text the engine and editor show is English. Games translate their own texts.
- `Environment` changes the scene's look on one machine only: a game played together changes it
  on every machine. Changing `sky_image` to a picture that has not been drawn yet reads it from
  disk and works out its light, which holds up that frame: first swap to a new sky at a moment
  the player will not notice. Skies drawn before are kept on the graphics card (a few, within a
  memory budget; the one most recently swapped away from is always kept), so swapping back to
  one costs nothing. A sky whose file changed since it was drawn is read anew when swapped back
  to; a change made while its sky is being drawn is noticed only then, and a rewrite that keeps
  the file's size and written time is not told apart.
- A menu theme's backdrop blur (`Camera.backdrop_blur`) is a small even blur of the lit scene:
  bloom is added after it, sharp. A button's border is drawn under its fill, so a translucent
  fill shows the border's color through it. A transition fades or slides the menu's content,
  never the scene behind it.
- `Camera.cut_to` fades through black, dissolves or wipes, and a wipe goes one way only: an edge
  crossing from the left, with no choice of direction or edge. A dissolve or a wipe leaves a still
  picture of the old view (the renderer draws one camera a frame), not the old camera moving on.
  The black, the dissolve and the wipe cover the world, never the UI.
- The choice of camera (`Camera.main =`) belongs to the scene: a scene loaded anew is seen
  through its own first camera, and a cut in progress stops with the scene it played in.
- The sound listener follows `Camera.main`'s place, its shake (`Camera.shake`) included, but its
  velocity (for the Doppler effect) is worked out from how far the camera itself went since the
  last frame, so a shake is not heard as a rush toward and away from every sound.
- Only kinematic bodies and triggers ride with a moving parent. A dynamic body, a character and
  a vehicle are simulated in the world and keep their own motion; a static collider stays where
  it was made (a script setting its position moves it). A vehicle's wheels cannot change parent,
  and an object put under a vehicle does not become a wheel.
- A character passes through every kinematic body under it, so it cannot stand on one it carries
  (a board under its feet): make such a board the parent, or keep it out of the character.
- An object that an animation clip poses keeps being posed by it under a new parent; a part taken
  out of a spawned copy is no longer posed by that copy's clip.
- An object checkpoint (`Save`) of an object that hung from a spawned copy does not restore once
  the object has another parent: copies of one template cannot be told apart in it.
- Custom properties that are lists or objects in the scene file are dropped with a warning: a
  property is a number, a text or true/false.
- Limits a game can reach: 65,536 physics bodies a scene (`max_bodies`), 64 hits per physics query, 4096 live particles and 256 emitters, 4096
  `Debug` shapes and 256 `Debug` labels a frame, 262,144 scattered copies, 16 collision layers, 64 named save slots
  opened in one run, 1024 bones a skeleton, a 4 GB memory estimate per scene.

## Editor

- The Changes panel (version control) never merges a model, scene, picture or sound that you and
  someone else both changed: one of the two copies is kept whole (Keep mine or Keep theirs).
  It publishes to GitHub only, and has no branches or experiments yet. Its sign-in uses GitHub's
  device flow only once the engine has a registered OAuth app; until then it signs in with the
  GitHub CLI's login (`gh auth login`). A push or a pull cannot be stopped from the panel while it
  runs, only the wait for the sign-in can (a stalled one gives up after a minute). On Linux without Git's
  libsecret helper (and no helper of the user's own), the sign-in is kept in memory for 8 hours
  only, and the user signs in again after that. A game
  folder inside another Git repository gets a repository of its own. The panel and the
  `vcs_commit` MCP tool do not wait for each other: git refuses one of the two when both run at
  once.
- Undo keeps at most 200 steps and 256 MB, and lets go of the vertices, pictures and file data of
  what no step can bring back. What an imported model put on the graphics card, its skeletons and
  animations, and a few hundred bytes of description per object still stay until the editor is
  closed.
- In Docker the editor has no sound.
- The editor draws a scene script's `scenery` (`SceneScript#scenery`), but not its `Grass.field`
  and `GroundCover.field` blades: their meshes are made for them, and the editor's scenery adds
  nothing to the scene. They show in Play. The scenery is laid again when the scene is read again,
  a script changes or an object or mesh is added or removed, on the editor's main thread (a
  second or so for a large forest). Moving or sculpting the ground does not lay it again: the
  copies stay where they stood until one of those happens.
- A pasted object carries its own copy of its meshes and pictures in memory, even in the scene it
  was copied from (Duplicate shares them); the saved file stores the repeated data once. A copy
  bigger than 64 MB pastes only in the editor window it was copied in.
- Repeated data is merged when the scene is saved, not when it is imported: a model imported
  twice holds two copies in the editor's memory (and on the graphics card) until the scene is
  opened again. Only identical bytes, accessors, pictures, samplers and textures are merged;
  materials and meshes stay one per import, so the Inspector edits each import apart. A scene whose
  glTF uses extensions that point at its data in ways of their own (compressed meshes, GPU
  instancing) is saved whole: neither merged nor cleaned of unused data.
- A model whose glTF keeps its data in several buffers cannot be imported or pasted: export a
  single `.glb` from Blender.
- Import settings (experimental): a model's settings apply only when the editor imports it, and
  only Apply in the editor imports it again; a change made with `redgem assets --settings` or by
  hand shows at the next import. `redgem assets --bake` writes a new file each time it runs: a
  placement of the baked prefab follows it, a scene that imported it does not. Importing again
  replaces everything under the model's object, objects you added there and scripts on its parts
  included; it is imported again in the open scene only. Extracted pictures are copies: the imported model keeps its own. Texture
  compression `"auto"` applies only when the game loads the picture by name (`UI.image`,
  particles): a picture put on a material is carried in the scene as it is, and scene textures
  follow `game.json`'s `"textures"` section; the engine has no KTX2 encoder, so nothing is
  written compressed to disk. A texture's color space and
  normal map flag only bring warnings in the Inspector: the material slot still decides how a
  picture is read. A sound's settings are read once per name while a game runs; the editor's
  Project panel preview plays sounds as recorded. `mipmaps` needs a picture whose sides are powers
  of two on graphics that only take OpenGL ES 2 (some phones): other pictures get none there.
- Levels of detail made on import (experimental): each level is a mesh of its own when the game
  loads, so the vertices it shares with the full mesh in the file are held once per level in
  memory. Meshes moved by a skeleton or by shape keys get no levels. A level is chosen by its
  bounding sphere and the view's field of view: the shadow map and reflection captures switch at
  half the camera's distances, not by their own views. Each level copies its mesh object's tint,
  shadow, sway and visibility props when it is made, and a later change to them on the object
  reaches its levels in the same edit.
  Where two parts of a mesh (two materials) meet, their vertices stay put, so no crack opens;
  separate meshes are simplified apart and may part a little where they touch.
- Levels of detail made as a game loads: the first load of a scene with many heavy meshes takes
  longer while they are made (they are read from the user's cache folder afterwards). Each made
  level is a mesh of its own in memory. A mesh whose blades or cards are all edges (grass) cannot
  keep its outline still while simplified: its levels keep at least four fifths of what it covers,
  and a mesh that cannot is left whole. Levels are chosen by a whole mesh's size on screen, so one
  very large mesh (a terrain) stays at its full detail wherever the camera stands near it.
  Scattered copies' levels are placed for the set's largest copy: smaller copies switch later
  than they could, and for the field of view of the frame they were laid out in: zooming in
  does not draw them finer (objects' levels do follow the view's field of view). Below ultra, a
  shadow, which switches sooner than the picture, may show a lighter level a little nearer than
  the object's `visible_from`; a farther shadow cascade switches sooner still (as many times as
  its texels are coarser than the nearest one's), at every quality, so where it is read, a tree
  may be shaded by its lighter level's crown. A prefab spawned while the game runs gets its levels
  as it spawns: the first spawn of a heavy prefab on a machine without them in its cache holds
  that frame while they are made, and its levels are objects beyond the prefab's node limit. A small plant's weak
  `lods` mesh gives way by triangles alone, even where the made level replacing it starts a little
  later than it did.
- Terrain is one 100 m square with vertex tint painting, no holes cut through it, and no joining of
  several terrains. A terrain re-exported from Blender is an ordinary mesh.
- The editor's layer brush paints only terrains made in the editor (a ground mesh from Blender is
  painted by rules or by editing its splat pictures). An undo step of a stroke keeps a whole copy of
  the terrain's weights (8 MB for a 1024 map), so long painting sessions keep fewer undo steps.
  Painted weights are not in the editor's crash recovery copy: save to keep them. When two objects
  name the same layers file, the editor draws and paints its layers on the first one only. Rules see
  the terrain mesh's own heights, not its object's scale or place. The layers' textures are three
  texture arrays in slots 17 to 19: a graphics card with fewer than 20 texture units for the
  fragment shader (most phones) draws the terrain without them. A terrain's mesh must be its own: a
  mesh another object also draws gets no layers. Changed layer pictures show after the scene is
  loaded again. Each layer's pictures are sampled even where the layer is covered by others with a
  sharp height blend. `Terrain` and `Scatter.place(layer:)` find the layers of objects of the
  scene's own file (and their copies): a terrain from a scene loaded later, or spawned, has none
  for them. `layer:` compares the painted weight, not the sharpened blend that is drawn, and
  follows the layers even of a terrain whose mesh is shared (which draws none).

- Voice input in the Agent panel turns speech into text after the recording ends, not while you
  speak. It takes a minute of speech at most. It runs on the processor only (no graphics card),
  and on x86-64 it needs a processor with AVX2 (2013 or newer). Its model's checksum is checked
  as it is downloaded and again before it is first used, and whenever the file's size or written
  time has changed since: a model changed on disk is offered for download again instead of being
  used. It uses the system's default microphone; there is no list to pick another.

## Tools

- Recording a video (`redgem <game> --record out.mp4`) needs `ffmpeg` on the PATH, is only on the
  development program `redgem` (not on a built game's `redgem-player`), and cannot start on
  Android. While it records the sound, nothing is heard, and after `Game.stop_recording` the game
  stays silent for the rest of the run.

- The Blender scene builders write each exported `.glb` in a canonical byte form
  (`tools/blender/glb_canonical.py`): vertices, triangles, accessors and buffer views are
  ordered by content, so the same scene regenerates to the same bytes. The first
  regeneration of a scene committed before that rewrites its `scene.glb` once. What is
  not made byte-stable: the `.blend` saved beside it, the order of nodes, meshes and
  materials (the exporter's, kept as it comes), and anything Blender itself computes or
  encodes differently between runs (a decimated scan, a re-encoded picture). A `.glb`
  the canonical form does not follow (sparse accessors, Draco and its kind) is left
  exactly as exported.
- The showcase demo is built from downloaded assets that may not be passed on, so it is not in
  the downloads and its tests are skipped without it.
- The scripts that record the site's video are not part of the repository.
- The CI example every new game gets (`.github/workflows/test.yml`) is for GitHub Actions on
  Linux only, and downloads the latest release: a game made from templates newer than that
  release (the `third-person`, `top-down`, `menu-only`, `multiplayer-levels` and `fps` ones, until the
  next release) may use scripting the release does not have yet. Its system tests run with no
  window: they take no pictures, and a click lands on no screen (a template's own tests call
  `walk_to` instead of clicking).
- The template scenes are written by `tools/templates/build_template_scenes.py` from the editor's
  primitives in the `empty` and `platformer` templates: a template is not yet made from the
  editor's own primitive code.

## Gaps by area

Each line is a gap, not a promise of how it will be closed.

### Editor

- A picture put on a material from the editor goes inside the scene's `.glb`: changing the file in
  `images/` afterwards does not change the scene (pick it again). The Inspector does not set a
  texture's sampler or UV set.
- [Prefab file](docs/prefabs.md) instance overrides are listed, reverted, applied and unpacked
  from the command line and the Inspector's Prefab card. The card lists fields as text, names a part by its path
  of identities (not its name), and has no per-part "revert part" button (revert each field, or
  all). Applying cannot be undone in the
  prefab file (only in the scene). Overrides do not reach materials (shared by every
  instance; use `tint`). Scripted prefab imports are synchronous and support rigid hierarchies
  only, and a running scene does not see a changed prefab file until reloaded. Export needs
  complete skeletons and descendant-only animation; it does not replace the original selection
  with a reference or overwrite an existing source file. The editor reads `game.json`'s
  `prefab_budget_mb` when it opens the game (reopen it after a change), and applying or unpacking
  overrides still reads one prefab file of at most 256 MiB.
- [Live script reload](docs/scripting/live_reload.md) updates plain behaviour methods and literal
  constants during editor Play, preserving instance fields. Executable setup, computed constants,
  class methods/mixins, changed inheritance and initially failed scripts still require a restart;
  existing blocks keep their old code. The script editor has no autocomplete.
- The editor can show actual collider wireframes during Play/Pause; it does not yet draw
  contacts, joints or velocities, or preview colliders before Play.
- Scene recovery writes a separate copy at safe editing boundaries about once a minute. It is
  synchronous, limited to 64 MiB and embedded GLB buffers, and needs the original scene to remain
  loadable when reopening. Linked images keep their existing paths; scripts and external assets
  are not backed up. See [scene recovery](docs/editor.md#scene-recovery).
- Only fly camera movement keys can be rebound; dark theme only.
- The scene preview renders at logical viewport resolution. The editor has a manual interface
  scale, while the project hub uses automatic monitor scaling.

### What a shipped game offers its players

- The menu theme (fonts, colors, buttons, layout, the title screen's background and logo,
  transitions, sounds and music, from `game.json`, Ruby or the editor's Menu panel) is in, but
  marked experimental: its keys may still change. The Menu panel's preview runs in the game played
  (Play): a script's `GameMenu.theme =` or `screen.theme =` goes over the panel's keys there, and
  what a game draws itself (`on_draw_button`, `on_draw_background`) the panel cannot change.
- The menu's controls page has three cells of keys and two of buttons on a row: a fourth key (or a
  third button) for one action comes only from a game's script (`Input.bind`), and shows in the
  row's last cell of its kind, which rebinding replaces whole. Keys are listed before mouse
  buttons, whatever cell caught them. It lists every action and axis the game declared. Gamepads
  cannot rumble (raylib 5.5 has no vibration on desktops nor on Android): `Input.rumble` is a hook
  that does nothing and `Input.rumble?` is false. A capture catches keys, mouse buttons, the wheel
  and gamepad buttons, not sticks, triggers or mouse movement. Keys are named for their place
  on a US keyboard, and the page shows them by those names whatever the layout types.
- A text field shows an input method's composition (its pre-edit text, underlined) while a word
  is being composed, and the committed text joins the field's. On Windows the composition is read
  from the window through IMM32 while a field is drawn, with the candidate window by the field's
  caret. On Linux and macOS only the committed text arrives, as typed letters through GLFW's own
  input method handling: the pre-edit text is not shown, since raylib 5.5 and the GLFW 3.4 inside
  it expose none, so a composition there is invisible until it commits. The editor's own fields
  show no composition.
- `UI` lays texts out a line at a time: word wrap breaks at spaces, after a hyphen or a slash,
  and between the letters of a script written without spaces, with closing punctuation hanging
  rather than starting a line (no hyphenation of a word at a syllable, and none of the finer
  line-breaking rules). Sizes scale with the
  screen from one reference screen (game.json's `"ui"`) and one player multiplier
  (`Settings.ui_scale`): there are no per-screen layouts (a phone held upright gets the same
  layout, only its height matched). There is no layout engine (rows, columns, stacks) and no
  scroll region for anything other than rows of one height.
- On Android the on-screen keyboard types the letters that have a key of their own on it (with
  Shift, digits and signs). Letters a keyboard sends as a whole text (some accented letters, emoji,
  words written by swiping or picked from suggestions on some keyboards) do not arrive.
  `UI.keyboard_visible?` says whether the engine asked for the keyboard: when the system closes it
  by its own means (the back key, the keyboard's own key to hide it), the game does not hear of it,
  and it stays true until the field goes, is tapped, or the back key is pressed again. The
  keyboard covers the bottom of the screen and nothing moves out of its way: a game keeps its
  fields above it.

### Audio

- At most 128 sounds with ids play at once, flat and positional together; past that, the weakest
  (by priority, then loudness) stops for a new one, and there are no virtual voices that come
  back later. Positional sound provides stereo panning and distance falloff; games update source
  positions and the listener explicitly. There is no HRTF: a light one for headphones did not fit
  the stereo mixer, since it needs per-ear delay and filtering of each sound, which a later
  backend can add. The Doppler effect needs velocities from the game (nothing follows a body by
  itself), and a pitch times its shift stops at the backend's highest pitch (8). Occlusion is a ray
  each way between the listener and each sound, every frame, through the static bodies: a wall is in
  the way or not (no thickness, no sound going round it), and moving bodies never muffle. A solid
  collider that the listener or the sound is touching or inside does not muffle (a sound buried in a
  thick wall is heard through it); walls of a mesh past it still do. A sound played while an
  overlapped physics step runs is heard open for its first frame.
- One music track at a time, two while they crossfade. A game adds at most 13 mix groups of its
  own. A group's effects are a one-pole low-pass and one fixed reverb (no room size, delay or EQ);
  they are on sounds, not on the music's tracks. Only the music group ducks, and only under the
  voice group. Fades and ducking are linear in volume, and only the music fades by itself; a
  sound's levels change at once.

### Text

- Text is shaped with HarfBuzz, by each face's own OpenType rules: Arabic letters join, Indic
  conjuncts form and their vowels move to where they are drawn, and ligatures and kerning apply.
  Right-to-left text is put in its order on screen (the Unicode Bidirectional Algorithm, with
  SheenBidi) one line at a time; the line breaks `UI.wrap` chooses are made before that ordering
  and shaping, and each wrapped line goes the way of its own first strong letter, so a line of a
  right-to-left paragraph that starts with a number or a Latin word is laid out left to right. A
  right-to-left line is still placed by its left edge (use `align: :right`). A mark is shaped
  with its letter, by its letter's face, even when another face of the chain has the mark and
  that one does not (it then shows the face's fallback glyph). There is no vertical text, and
  the editor's own interface text is drawn without shaping.
- The built-in font supports its own glyphs; other scripts, such as CJK, need a game-provided font,
  and a fallback chain (`UI.font = [:latin, :cjk, :emoji]`) of at most four game faces, then the
  built-in one, draws each letter with the first face that has it. Color emoji faces (bitmap or
  color tables) are not drawn: only outline (monochrome) emoji faces. Each face caches at most 2048
  glyphs; four named game fonts can be cached at once, with at most 32 MB per font file. The
  faces of a chain are lined up on the first usable face's baseline, so a face with a taller
  ascent or a deeper descent than that one's can draw above or below the line.
  A letter no face of the chain has shows as the built-in face's question mark, and a shaped
  glyph a full face has no room for as its own face's question mark.

### Gameplay API

- [Quest markers](docs/scripting/quests.md#markers-and-pointers) show only where the tracked quest's
  objectives happen. `collect` and `check` objectives have no place unless the game says where
  (`QuestMarkers.locate`).
- The editor's [Story panel](docs/editor.md#story-panel) runs dialogues and quests without the
  scene: `check` objectives never pass, `talk_to` objectives have no speaker, and voices are silent.
- [NPC gizmos](docs/editor.md#npc-gizmos) show, while editing, only the parts an object's
  properties name (a part a script adds shows once the game runs).
- A dialogue's texts fill their placeholders from GameVariables and the game's placeholder source
  (`Dialogue.placeholder_source`, a Hash or a callable asked by name for what GameVariables has no
  value for); the source is each machine's own, so over the network a placeholder it fills can
  differ per player, and conditions and effects still read GameVariables only. GameVariables hold
  only nil, true, false, numbers and texts (at most 1024 of them), which a game saves itself. A
  machine has one conversation at a time (two local players cannot talk at once), and over the
  network a speaker without a NetworkSync is found on the client by its name. The DialogueBox has
  one look (a game that wants another draws its own from `Dialogue.current`) and does not stop the
  hero while it shows. A line's voice is heard only on the machine of the player in the
  conversation, and voice clips are files (no text-to-speech). A mouth follows a voice's loudness,
  not its sounds (no visemes or lip sync); the raylib backend measures at most 8 voices at once
  (another one waits for a meter to be free, its mouth shut until then), and a jaw turns about its
  own X axis only.
- Quests share the 1024 GameVariables entries. Each quest uses one entry and each objective
  with progress uses another. The host accepts reports of collection, delivery, defeats and
  arrival from its clients. Custom checks run where a `QuestTracker` is active.
- NPCs have a state machine (`Brain`) and senses (`Perception`, see
  [NPCs](docs/scripting/npcs.md)), daily schedules on a `GameClock` and head look-at, and can be
  used and talked to through [interaction](docs/scripting/interaction.md). Head look-at turns one
  bone (no spine or eyes), its forward is guessed from the way the character faces when it starts
  to look, and it does not avoid turning through the body when the target is behind. Each machine
  keeps its own `GameClock`; `Save.checkpoint` keeps the clock of the machine that made it and
  `Save.restore_checkpoint` puts it back, but a game that saves its own way still saves the clock
  itself. A Perception's sight is one ray from its eyes to a point on each watched object (a body
  mostly behind a low wall is hidden, and a thin gap shows it whole), and it looks every frame for
  every watched object. Its hearing is muffled by a static body in the way (heard 0.4 as far, as a
  sound behind a wall is heard quieter), by one ray each way from its eyes to the noise: the share
  is the same whatever the wall is made of or how thick it is, a noise round a corner is judged by
  the straight line through the wall, and moving bodies and characters do not muffle. Brains and
  Perceptions work on the host only: a noise made on a client is heard by nobody, so a client's
  footsteps reach the host's NPCs only through the game's own messages. A brain's state is not
  saved with `Save`. An Interactor's line of sight is one ray between the actor's and the target's
  positions (a target whose position is inside the ground or a wall is never in sight, and a thin
  gap can show something mostly hidden), there is no use of an object's part, and its prompt is one
  line at a fixed place on the screen, which names the key
  bound even on a phone (the engine cannot tell a touch screen from the on-screen controls being
  turned on). Over the network the host runs every use, checking sight from the hero's late pose:
  a client hears of what it did only through the game's own messages, and the host does not check
  that a hold-to-use (`hold_seconds`) was held for its time, so a modified client can ask for that
  use at once. The built-in `:interact` takes E and a gamepad's Y in every game: a game that binds
  them to an action of its own rebinds one.
- A scene's joints (the editor's Joint card) find the object at their other end by its stable id:
  one whose other end is in another scene, or was deleted, is not made (the log says so). The
  editor's Joint card has no drag handles in the Scene view: its anchor and axis are typed in.
- Inverse kinematics (`Animator#reach`) puts a hand or a foot on a point by the two bones right over
  it: a rig with twist bones between them is not bent rightly, joints have no limits to their
  angles, and neither the spine nor the hips lean to help a limb reach.
- Feet that find the ground (`Animator#plant_feet`) each take one ray under the ankle: a foot half
  over an edge stands as if all of it were on what is under the ankle. A foot is not held in place
  while its clip moves it, so a walk that slides on flat ground slides on a ramp too.
- Navigation (`Navigation.path`) walks a 2.5D grid baked from the scene's static bodies, at most
  262,144 columns (a larger level gets larger cells), and a search looks at no more than 16,384
  cells (a longer way gives `nil`). Moving bodies, characters and triggers are not in the grid: a
  path goes around those it is told to `avoid:` (at most 64, each a disc around its box seen from
  above), and a `NavAgent` steers around the rest. Agents find each other in Ruby, each looking at
  every other one each frame, so a large crowd costs more as it grows; there are no formations or
  queues. A level a script changes needs `Navigation.bake`; there are no off-grid links (jumps,
  ladders, teleporters), no navigation areas with costs and no bake preview in the editor
  while editing (`Navigation.draw` shows the grid while playing). A bake runs on the main thread as
  the scene loads.
- A vehicle steers its front wheels and takes the hand brake on its rear ones, whatever its
  `drive`. Its gears are spaced evenly between `first_gear_ratio` and `top_gear_ratio`, so one
  gear's ratio cannot be set on its own, and reverse follows first; its engine's torque curve
  is three points (`low_rpm_torque`, the peak at `torque_peak_at`, `high_rpm_torque`), it idles
  at 1000 revs a minute whatever its `redline_rpm`, and it shifts at the same revs
  (`shift_up_rpm`, `shift_down_rpm`) in every gear. Its tires' grip is one number for the whole
  car (`tire_grip`), the same along and across the wheel.
- `Save` supports named slots, per-object pose/appearance checkpoints, save versions with
  migration hooks, and checkpoints of spawned objects whose behaviours `persist` fields. There is
  no whole-world snapshot: objects of the scene file, a behaviour's other fields, velocities,
  timers and spawned copies under other spawned copies are not saved by a checkpoint. A migration
  hook gets the whole slot in memory at once. Slot selection and storage calls are synchronous.
- On a dedicated server, rooms serialize migrations of the same slot, but ordinary writes to
  other keys can still run while a migration is preparing its replacement. Those writes may be
  overwritten. Migrate a shared slot before letting other rooms write to it.
- A scene holds at most as many physics bodies as game.json's `"physics": {"max_bodies": N}` says
  (64 to 65,536; 4096 by default), set for the whole game, not per scene. An object spawned past
  that gets no body: no collisions, and raycasts miss it. The engine logs one error when that
  first happens. A game that keeps spawning (bullets, debris) has to destroy what it no longer
  needs.
- `Game.load_scene` is synchronous. `Game.load_scene_async` reads, parses and decodes pictures in
  a bounded shared worker and makes the scene ready over frames within a per-frame budget (its
  bodies, then its navigation grid when game.json bakes one on load, then its uploads), but
  creating the scene's objects, its water and the broad-phase pass before its navigation bake
  still take one frame each, and the editor's Play view uploads the new scene's textures and
  meshes in the frame it first shows it. Old and new scenes, their physics worlds and navigation
  grids included, coexist in memory until the swap, and the new one's decoded pictures are all
  held at once until they are on the graphics card. Offline fixed-step runs intentionally wait for
  the reader and activate all at once, for reproducible activation frames.
- `Debug` supports an opt-in foreground phase profiler, FPS/frame-time overlay, immediate
  world-space lines/wire boxes and labels, GPU pass timings and a sampling profiler of the scripts.
  GPU timings need desktop OpenGL 3.3 timer queries and the game's own window: OpenGL ES
  (Android) and the editor's Play show none. GPU time is
  split into ten passes (those `redgem shot` names), not per shadow cascade, object or effect
  inside them; bloom, exposure, tone mapping and anti-aliasing count as one post pass. Mesh draws
  count the instanced mesh draws, not the sky, decals, particles or full-screen passes. Timing adds
  a flush of raylib's batch at each pass boundary. A frame counts once the card has answered for
  all its passes: a driver four or more frames behind is never measured. The
  script sampler only samples while Ruby runs instructions: time inside the engine's own
  functions counts for the Ruby method that called them, and Ruby blocks count for the method
  that made them. It samples the running fiber's stack only (its innermost 64 frames) and keeps
  at most 1024 distinct methods. A class collected while profiling whose memory is reused by a
  new class can lend it its name until profiling starts again. Labels are not drawn without a main camera, and are not
  hidden behind objects.

### Safety

- Running out of memory is handled only where it reaches the top of a built game (a clear message
  and a report): memory running out inside a library that does not throw (the graphics driver,
  the physics, the interpreter's own allocations, which a script sees as `NoMemoryError`) can
  still end the game with only a crash report, or none.
- A crash report's backtrace is offsets into each program (`Arena.exe+0x1a2b`): function names
  need `redgem symbolize` with the release's `redgem-symbols-<system>.zip` and an addr2line on the
  developer's machine. The symbols name functions; file and line only where the player was built
  with debugging information, which the release's are not. Mac reports name no build id, so
  `redgem symbolize` cannot read them, and no Mac symbols are kept.
- A built game for Android shows its player no message when it crashes: the report is written to
  the app's files and to `adb logcat`, and the next run only says so in its log. The report's
  backtrace on Android is what the unwinder could walk from the signal handler, after the address
  the crash happened at.
- The scripts' time budget counts the time spent in the engine's functions, but it stops Ruby
  code only: one call of the engine's own that takes long (a huge `Array#sort`, a request to the
  engine for millions of things) runs to its end, and the script is stopped right after it. The
  budget is wall time: a call paused in a debugger for longer than it is stopped when it resumes.

### Security

- The TLS private key of a relay, a server or a hosted game, once read, is held by Mbed TLS as
  it holds any key, and the system may have kept the private key file's pages in its own cache.
- On a dedicated server, a game's plain `http://` reaches anything on the server's own private
  networks (only the clouds' known metadata addresses are refused).
- On Windows a server's save database takes its folder's permissions: it is kept to its owner
  only on Linux and macOS.
- A script that sets one of the engine's constants, at the top level or inside its classes and
  modules (`Vector3 = 5`, `Input.const_set(:PLAYERS, 5)`), to something else or removes it gets
  an error and the constant is put back, but only once its code has run: the file's top-level
  code, the console line, or (for a method that does it) the frame's updates. Until then, the
  engine's calls that use the name fail with Ruby errors.
- The socket layer and the web requests' TLS stream are tested on their own only over loopback
  sockets on this machine, as game connections' TLS is: no unit test covers a real network or
  another machine's stack.

### Shipping

- The packed Android app played on the emulator (see Platforms: not yet on a phone): a packed game
  (Proving Ground, 0.6.1) unpacked, showed its title screen and played a level with the
  computer's graphics card. On a computer whose C library is glibc 2.39 (Ubuntu 24.04) the
  emulator itself crashes as soon as a game draws (emulators 37.1.11 and 37.3.10): with the
  graphics card, its bundled memory allocator (`emulator/lib64/libtcmalloc_minimal.so.4`) calls
  itself without end while glibc makes room for a new thread's storage, an emulator bug, not the
  engine's; the run above swapped in tools/android/emulator_tcmalloc_stand_in.c (how, in it).
  With SwiftShader graphics it crashed in SwiftShader's compiled drawing code, and has not been
  tried with the stand-in. The continuous integration only builds the player.
- The splash picture shows once the window is open: reading the first level's file, before
  that, shows nothing. The Linux menu entry is for a package to install: the build does not add
  it to a menu.
- A built game's archive (`game.rgpak`) is checked (every size bounded, every file's CRC32) and
  obfuscated with the game's key (`.archive_key`), which keeps casual extraction out. It is neither
  encrypted nor signed: the key is in the archive, so someone who reads the format can still
  extract it, and anyone can make another valid one. Its scripts are Ruby source, compressed, not
  compiled. Every file's CRC32 is checked when the archive opens, so a game whose archive has one
  damaged picture does not start, and the refusal names it; opening therefore reads the whole
  archive once, in pieces, before the first level. Names in it are
  matched case included, even on Windows and macOS, whose own folders ignore case. A file read out
  of it is held twice for a moment (the archive's copy and the one handed to raylib or cgltf), and
  each read opens the archive file anew. A file that did not change keeps its bytes from one build
  to the next, but the table changes whenever a file does. A game that loses its `.archive_key`
  gets a new one, and its next build differs in every byte.
- Music in a built game's archive is read whole into memory (up to 256 MB a piece) before it plays:
  raylib streams music only from a file on the disk. On Android the archive is copied out of the
  APK into the app's storage on the first run (and after each update), so it takes its room twice
  on the phone.
- The installers are built but not signed: a Windows installer beside the zip, a Flatpak bundle
  beside the tarball and AppImage, and a disk image beside each Mac zip, all made and checked by
  the CI on every release. There is no Windows code signing yet, and a game's Mac app (and the
  editor's) is signed ad hoc only, with no Developer ID nor notarization: SmartScreen and a Mac
  that downloads it warn that their developer cannot be verified. The pipeline signs and
  notarizes once the accounts and secrets in `docs/release-signing.md` exist; until then it
  packs unsigned and says so on the run. None of the installers has been tried on a real
  desktop of its system.
- An App Bundle (`--bundle`) needs Google's bundletool installed apart. Bundles have been checked
  with bundletool, never uploaded to Google Play. Whether an app asks for the network, when
  `game.json` does not say, is guessed from its scripts' text (`Network.` or `HTTP.`): a script
  that reaches them some other way is not seen.
- A game's folder is named after its studio and title: a game renamed in an update starts with no
  save, in a new folder, and nothing moves the old one. Two games of the same studio and title
  share it.
- Saves, settings and bindings are plain JSON with no integrity check: a player can edit them.
- The downloads are built and packed by the continuous integration, on GitHub's runners. Before
  a release gets them, the Linux and Windows ones open the editor and a built demo for a few
  frames and run one system test in a window (`tools/release/smoke.sh`), drawn by Mesa's software
  renderer, as the runners have no graphics card: what only a real card shows is not seen there.
  On a machine with one, run `tools/release/smoke.sh` by hand. The Mac's downloads open no window
  that is checked.

### Engineering

- Rendering and scripts run on one thread. Physics does too unless game.json's `physics.threads`
  asks for more: then Jolt's thread pool solves each step, and each frame's last fixed step runs on
  a thread of its own while the frame is drawn (scripts never run during it). There is no separate
  render thread yet: drawing a frame while the next one's scripts run is a later step, as is a
  thread count chosen from the player's machine (the setting is the game's, fixed, not "auto").
- With `physics.threads` above 1, the frame drawn is one physics step behind the world, and
  contact callbacks and `Time.elapsed` reach scripts at the start of the next frame. Anything that
  asks the world something between frames (the editor's physics view, a tool) waits for the step
  under way. The equality of results with one thread and with several is tested on the CI's Linux
  runners; it rests on Jolt's determinism, not on a promise of the engine's across platforms.
- The profiler's Physics phase counts only the time a frame waits for its overlapped step, not the
  step itself on the physics thread. Every scene gets a new thread pool, made when it loads.
  A dedicated server's rooms ignore `physics.threads`.
- Textures are kept uncompressed on the graphics card unless a game asks for compression
  (`game.json`'s `"textures"` section, a texture's import settings) or a scene gives them as
  KTX2 (see Rendering and animation): nothing compresses them by default, and the compressed
  formats made are BC1, BC3 and ETC2 only, with no ASTC, BC5 or BC7 encoding.
- The continuous integration has no real graphics card. The sanitizers (ASan, UBSan, TSan) run the tests
  that open no window, not the system tests; the coverage report is of those tests too, and no
  share of it is required. The load test and the benchmarks print numbers but fail on none.
- UBSan finds a read before a table in raylib's bundled `stb_image_resize2` (scaling icons),
  listed in `tools/sanitizers/ubsan.supp`. LeakSanitizer finds 161 bytes mruby allocated still
  held when the unit tests end; mruby is not built with the sanitizers, so whose they are is
  unknown, and every leak of mruby's memory is listed as known.
- On a dedicated server, `Save.update`'s block holds its key's lock: a slow block holds up the
  other rooms' writes of that key (not of others). A block that writes a second key another room
  is updating waits for it at most 250 ms, whether or not the two rooms wait for each other, and
  then raises an error instead of writing. `Save.clear` waits for the updates running in its slot
  (and writes starting meanwhile wait for the clear), so a slow block holds a clear up too; a clear
  from inside an update block waits at most 250 ms for other rooms' updates, then raises instead
  of clearing.
- A web request still busy 2 seconds after its game ended is left behind: one looking its
  server's name up (the system's lookup cannot be interrupted), or, on a slow device, loading the
  system's certificates or decompressing a large answer. If the program exits meanwhile, its
  thread may outlive the program's static objects. Ending the game waits those 2 seconds then,
  which on a dedicated server holds up the other rooms of its thread. Every request that is
  waiting on the network ends at once.
- Water is expensive in coastal views: when refraction's 8-step estimate is rejected near
  shorelines and rocks it falls back to a 16-step screen search refined by 9 halvings,
  reflections march up to 32 steps, and the shore foam's distance is computed for every water
  pixel.

### Multiplayer

- A dropped player can reconnect only when the host holds places (`Network.reconnect_window`),
  and when the host of a game hosted directly leaves or drops, the game ends for everyone (host
  migration is a room on a relay electing a new host; dedicated servers do not have this problem).
- Game connections are encrypted, but who answers is checked only when the game gives its
  fingerprint (`fingerprint:`, or `"servers"` in `game.json`): without one, someone who can
  redirect the players' traffic can stand in for the host, the relay or the server. Nothing
  remembers a fingerprint seen once (no trust on first use).
- A player hosting is checked by a 10-digit code (40 bits of its fingerprint), not the whole
  fingerprint (64 digits, too long to read out loud): an attacker who can redirect the traffic
  and spends about 2^40 certificate generations while that game is open could match it. A short
  code is taken for any address joined directly, a dedicated server's too, where an attacker has
  all the time it wants: give a server its whole fingerprint (a room takes nothing less).
- Through a relay, the connections are encrypted to the relay, not from player to player: the
  relay reads what the players of its rooms say.
- No certificate rotation or revocation: a relay or server that loses its data folder (or its key)
  gets a new fingerprint, and games that pinned the old one refuse it until they are updated.
  Its certificate is self-signed, valid until 2099, and not checked against any authority.
- A TLS handshake costs the relay, the server and a hosted game some CPU (an ECDHE key exchange
  and an ECDSA signature): one address may start a burst of twice the machines it may hold (at
  least 48), then an eighth of that number a second (at least 8), and connections past that are
  hung up on before their handshake. A flood spread over many addresses is still bounded only
  by the connections each may hold and the machines served at once.
- Finding games on the local network (`Network.search`) is not authenticated: any machine there
  can announce a game.
- Plaintext is kept only inside the engine, for its own tests of the protocol: a game, the relay
  and the server have no way to turn encryption off.
- Clients own the positions of their objects and decide their own collisions. Movement
  validation (`Network.validate_movement`, game.json's `"movement_validation"`, off by default)
  lets the host or a dedicated server refuse moves faster or further than the game's limits, but
  it checks positions only: not rotations, animations, collisions (walking through a wall within
  the speed limit is believed), nor objects the host moves itself. For up to two seconds after the host places an
  object (`Network.teleport`), its poses from away from the placed spot are not used. One top speed and one
  teleport distance hold for every object of the game. In a room on a relay, nothing is checked
  (the relay passes poses on). An object destroyed and made again under the same key is checked
  from where it was until the host makes its copy again, so a pose of it that arrives first is
  corrected (a spawned object gets a new key, and is not). A violation is counted once a second
  at most, so a connection slower than that may count one correction twice. A correction moves
  the owner's transform; a physics body or character controller on it follows only if it follows
  the transform.
- Players who are not on the same network need a relay or a dedicated server: there is no direct
  connection through home routers yet. The engine has the pieces, not the path through them: the
  relay answers STUN on its UDP port (a game can learn the public address its router gives it),
  and a joining machine can try direct routes before the relay (`RouteChooser`), but no game asks
  either yet: the relay does not pass a host's public address to who joins its room, and
  `Network` does not use them. The ceiling, even once wired: game connections are TCP, and STUN
  maps a UDP port (routers map TCP apart), so what STUN finds is the host's public address, not
  a TCP port anyone can reach. A direct route only connects where the host's router lets
  connections in (a forwarded port, UPnP done by hand). TCP hole punching (simultaneous open) is
  not done: routers handle it unevenly, and both ends would have to agree on which is the TLS
  client. Everyone else plays through the relay, as now.
- The relay's STUN answers are IPv4 only and unauthenticated (no MESSAGE-INTEGRITY: there is no
  key to sign with). Requests and answers carry a FINGERPRINT, checked when one arrives with it,
  but a CRC anyone can compute proves nothing about who sent a datagram. Its UDP port is read 64
  datagrams a poll at most, STUN and rooms together: a flood of forged datagrams there crowds
  out the real ones for that poll, whose machines then go on over TCP. STUN answers themselves
  are limited per address (a burst of 32, then 8 a second), so one address, forged or not,
  cannot draw them faster; a flood spread over many forged addresses is still read at the
  port's bound. An answer
  is 40 bytes for a request of at least 20, and none goes to a broadcast or multicast address,
  little to bounce traffic with. Behind something that proxies UDP (Docker's userland proxy,
  rootless Docker), the relay sees the proxy's address and names that instead of the player's.
- A change of level is the host's alone, one at a time, and waits for every machine
  (`Network.level_timeout`) before anyone plays: there is no streaming of levels or seamless
  travel, and the players load the whole level. A game's own messages (`Network.emit`) are not
  held across a change: one sent as it starts reaches handlers of whichever level the receiver has
  by then.
- A room holds at most 64 machines (a game's `network.max_players` and a dedicated server's
  `--max-players` stop at 63). Without interest management (`network.interest_radius`) every
  pose goes to every other machine, so traffic grows with the square of the room; with it, a
  machine with no synced object of its own is still told of everything, and the host hears
  every pose itself. Reach is judged from a machine's own synced objects only: a game whose
  players watch from somewhere their objects are not (a free camera far from the character)
  hears of what is near the character, not the camera.
- A dedicated server's status (`--status-port`) carries the totals and peaks since the server
  started (rooms opened, players joined, newcomers turned away) as one JSON document, and the
  same as Prometheus metrics at `/metrics`; it keeps no history over time of its own (a
  Prometheus server scraping it keeps that).

### Documentation

- Migration notes start with the release after 0.5.0: CHANGELOG.md's earlier releases say what
  changed, not how to move a game across. The stability marks of the API reference are set by
  hand: nothing checks that a stable call really kept its shape between two releases.
- The API reference (`docs/scripting/api.json`, made into `docs/scripting/api.md`, `redgem api`
  and the type signatures `sig/redgem.rbs`) is checked against the engine's classes, methods and
  the parameters of its Ruby methods, but its types are written by hand: what the C++ methods take
  and what any method returns is not checked against the engine, nor are the names of keywords.
  The signatures cover the engine's API only: a game's own classes need signatures of their own
  for a type checker, and a game made before them gets them with `redgem api --rbs`.

### Working with AI assistants

What is there today is the command line (`redgem scene`, `run`, `shot`, `check`, `api`,
`assets`, `templates`), the MCP
tools (`redgem mcp`), the editor's Agent panel, the `AGENTS.md` guide of new games and `llms.txt`;
see [docs/assistants.md](docs/assistants.md) and [docs/mcp.md](docs/mcp.md). Not there yet:

- `redgem run --profile` (and MCP `game_run` `profile`) times a run with no window: nothing is
  drawn, so it says nothing of the graphics card or of drawing. Time what a scene costs to draw in
  a window, with `Debug.stats_visible = true`.
- Reading history from an unrelated running game: MCP's `events` tool reads its own process or
  its connected editor, using a process-local `since` cursor.
- `redgem scene diff` compares loaded object content against an earlier scene file or the scene
  a Git revision saved (`--against HEAD~1`), but does not compare unused assets or unsupported
  glTF data. A revision is read with `git show`, so it needs `git` on the `PATH`; a scene kept in
  Git LFS is a pointer file there, not the scene, so the diff fails saying the scene is in Git
  LFS (and an earlier save that is a pointer file on disk says the same of itself): fetch that
  scene with Git LFS into a file of its own and compare with that file. A revision is a branch,
  tag or commit with `~N`, `^N` or `@{N}`; ranges and `rev:path` forms are refused. A connected
  editor runs `git` while it answers MCP's `scene_diff` with a `revision`, so a slow repository
  holds its frame for that long.
- The asset search (`redgem assets`, MCP `asset_search`) knows an asset's kind by its folder and
  its tags by the subfolders it sits in: a game has no tag files or other metadata. A script is
  also found by the class and module names it defines with `class`/`module` lines, assigns
  from `Class.new`, `Struct.new` or `Module.new` on one line, or aliases from another constant
  on one line (`Helper = Other`, `Helper = Ns::Other`), read from the first 256 KiB of each
  `.rb` file under `scripts/` without running it; a name made another way (`const_set`, an
  alias with anything after the constant (`Helper = Other.freeze`,
  `Helper = Other || Fallback`), an assignment split over lines) is not searched. A model (a
  prefab too) is also found by the names inside it (its meshes, its materials, its nodes, its
  animations, its images, its skins, its cameras, its punctual lights), read from its glTF (a
  `.gltf` file whole, or a `.glb` file's JSON chunk, at most 8 MiB of it) without loading it;
  what else is inside it (its textures, its scenes, its accessors) is not searched, and a
  model whose glTF is past that size is known by its file name alone. It reads at most 10,000
  files of each kind (and says which folder had more). `api` covers the engine's classes only,
  not the game's own behaviours: read the game's scripts for those.
- The opt-in MCP editor bridge ([docs/mcp.md](docs/mcp.md)) supports live inspection, atomic node
  edits (set, add of the GameObject menu's kinds, copies, groups and removals of several objects),
  selection of several objects and framing, undo/redo, save, play controls, single stepping,
  bounded viewport images, runtime queries, event history and prefab placements' overrides.
  Model importing, saving an object as a prefab, materials and terrain brushes still use files or
  the editor UI. Native
  calls run serially and cannot be interrupted by a cancellation notification. The bridge cannot
  answer the editor's dialogs: `status` says when the editor offers to recover an earlier
  session's edits (`recovery_pending`), and while that dialog is open changes are refused (try
  again once someone answered it in the editor).
- MCP's `terrain` works on the saved files: `paint` and `brush` use the saved mesh and weights,
  and an open editor shows the new weights once it reads the scene's files again.
- MCP's `game_record` records the saved files, never an open editor's unsaved edits.
  `crash_reports` reads the reports of this machine's players' folder only: a player's report
  must be copied there, or read by hand.
- MCP's `build` runs in the MCP server's process, from the files on disk: an open editor's
  unsaved edits are not in it, and its progress is not shown in the editor. A build cannot be
  cancelled, and a server asked to quit waits for its build to end.
- MCP's `import_settings` `apply` needs a connected editor, and it reaches only the open scene:
  other scenes keep their old import until they are opened and applied too. It finds only the
  objects the editor imported (they carry `model_file`).
- MCP's `game_net` plays in real time, so 600 frames take ten seconds. Its lag and jitter are
  in whole frames (a 100 ms link at 60 Hz holds what it carries six frames, give or take the
  jitter), and they hold the datagrams too, each way on a guest's link: poses and input
  commands are held that link's lag, varying by its jitter from datagram to datagram, and drop
  at its `drop_percent`, whichever machine sent them. What goes over TCP is never dropped, as
  a retransmission would deliver it in the end. While it plays, the
  host's or the server's port listens on every network of the computer, as a hosted game's does.
  Its dedicated server opens one room, so `players` past the game's `network.max_players` are
  turned away, not given a room of their own.
- Why a game turned a guest away, or let one go, is in the language of the machine that did it
  (the host, the relay or the dedicated server), not in the guest's.
- MCP's `game_query` `path` finds the way the grid has: bodies that move are not in it, as for
  `Navigation.path`. `animation` tells one character's clip at a time, not the layers mixed over
  it.
- A script that makes a camera of its own while the game plays can still take a `game_shot`
  picture over, lens and all.
- MCP's `project` tool checks a write as `redgem check` does: what `game.json` says that cannot
  be used (its physics, network, textures, servers, navigation, movement validation, interface,
  Android and id sections, its script budget, input and menu), and what the locales, dialogues
  and quests name of each other. Items no quest names are written as given. It edits files only:
  an open editor
  sees a new scene once it rescans its files, and a game must be restarted to read changed
  settings.
- The Agent panel ([docs/assistants.md](docs/assistants.md#the-agent-panel)) sends and shows text
  only: no pictures in the chat, and no terminal of the editor's for the agent (the adapters run
  commands themselves). Logging in to an agent happens in a terminal, with the agent's own CLI.
  Slash commands and session modes are not offered, and answers are not selectable as text (code
  blocks have a Copy button). Past conversations are reopened through the agent (`session/load`): an
  agent that cannot do that starts anew, and a conversation the agent no longer keeps is gone.
  The login shell's PATH is read once per editor run, and only when a program is not on the
  editor's PATH: restart the editor after installing Node.js elsewhere. A shell slower than 3 seconds
  to start is not waited for. On Windows, only PATH is searched.
- The opt-in Ruby eval (`game_eval`, [docs/mcp.md](docs/mcp.md#ruby-eval-in-the-playing-game))
  runs in the game an editor plays, only: not in a game played with `--play`, a built game or a
  dedicated server. It needs an editor started with `--ruby-eval` and its token, which the editor
  prints to its terminal (the Agent panel's agent is not handed it). It is in development builds
  only; the downloads are release builds, so they do not have it. The game waits while a snippet
  runs: a snippet has 0.4 seconds of Ruby (less when the game's script budget is shorter), and the
  engine's own work inside it, such as spawning, is not counted up to four times that. An answer is
  cut at 8 KiB, as any tool's text.
  Classes a snippet defines or reopens are tracked by hot reload as coming from `(game_eval)`, so
  hot reloading their script files may not go cleanly afterwards: stop and play again.
- Objects made since a scene was first saved get 16-character hexadecimal ids, longer to read
  and pass back than the numeric ids of older objects.
- `game_shot` needs a display (Xvfb works on a server).
- External exporters that drop the private `REDGEM_object_id` glTF extension also drop persistent
  scene object identities.
