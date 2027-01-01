# Changelog

What changed in each release of RedGem. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/spec/v2.0.0.html). Releases before 1.0 were
experimental: any of them could change what games rely on. From 1.0, a stable call of the
scripting API has no breaking change within a 1.x minor release, and an experimental one may
change in any release ([API stability](docs/scripting/stability.md)). What is still missing is in
[KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md).

Each release has these parts, in this order, each only when it has something: **Migrating** (what
to change in a game made with the release before, step by step, for every breaking change; say
when a game needs no change), **Added**, **Changed**, **Fixed**. A release moves the
`[Unreleased]` part under its version and starts a new one with the same headings.

## [Unreleased]

### Added

- `redgem assets` (and MCP `asset_search`) finds a model (a prefab too) by the names of the
  materials, nodes and animations inside it, as it already did by the names of its meshes,
  read from its glTF (a `.gltf` file, or a `.glb` file's JSON chunk) without loading it.
- `redgem assets` (and MCP `asset_search`) also finds a model (a prefab too) by the names of
  the images, skins, cameras and punctual lights inside it, and a script by a constant it
  aliases from another constant on one line (`Helper = Other`, `Helper = Ns::Other`).
- Light through a leaf takes `KHR_materials_diffuse_transmission`'s color factor as its tint, on
  the leaf and on a far tree's impostor alike, even where a custom `translucency_map` wins over
  the extension's texture.
- TLS handshakes are limited per address on a relay, a dedicated server and a hosted game: a
  burst of twice the machines one address may hold (at least 48), then an eighth of that number
  a second (at least 8), so a flood of connections from one address cannot make it spend a key
  exchange and a signature on each. A party behind one address joining or reconnecting together
  stays under it, and raising `--per-address` raises it too.

### Changed

- The menu's controls page has a third cell for a row's keys, beside the two it had (and the two
  for gamepad buttons): a third key a game bound shows in a cell of its own, and rebinding or
  clearing that cell leaves the first two keys in their places. A fourth key still shares the
  third cell, which rebinding replaces whole.
- Scripts run on mruby 4.1.1 (was 3.4.0): the Prism compiler in place of lrama, pattern
  matching (`case`/`in`) and the 4.x language fixes. What a script can reach is unchanged:
  mruby 4.1's new `Regexp`, which its stdlib gembox would have handed to scripts, is left out,
  as a pattern matched in C runs where the script time budget cannot stop it.
- The README opens with how to contribute, shows small clips from the 1.0 demo (linked to the full
  video): the editor's agent at work and a jet over the valley, and no longer calls RedGem experimental (nor
  does CONTRIBUTING.md).
- The ground-painting example in the levels guide uses a neutral game folder name.
- A `Perception`'s hearing is muffled by a static body in the way, as a sound behind a wall is
  heard quieter (`Audio.occlusion`): a noise made with `Perception.noise` behind a wall or a floor
  is heard only 0.4 as far (`Perception::MUFFLED` of its reach) instead of through the wall at
  full reach. Moving bodies and characters do not muffle, and a noise near enough is still heard
  through the wall.
- A scene KTX2 texture's transcoder is opened once, as the scene is read, and kept with the
  picture for its upload, instead of being opened again there (and again for every material
  slot that shows it while reading). Nothing drawn changes.
- The plain fallback of a texture that shows its KTX2 picture (`KHR_texture_basisu`) is no longer
  decoded or uploaded, and no longer counts as decoded memory in the scene memory budget. A
  fallback whose KTX2 picture the engine cannot read is still shown as before.

### Fixed

- The faces of a font chain (`UI.font = [:latin, :cjk, :emoji]`) now line up on the first
  usable face's baseline, instead of each starting at the top of the line, so fallback letters
  no longer sit higher or lower than the letters around them.
- Right-to-left text longer than 64 KB is now put in its order on screen, like shorter text,
  instead of being drawn as written.
- A touch screen's stick and buttons follow the player's interface size (`Settings.ui_scale`),
  as the rest of the interface does, instead of the screen's height alone: bigger or smaller
  controls, further from or closer to the edges they sit by, answering to fingers where they
  are drawn.
- Decals fade into the fog with distance as the surfaces they lie on do, darkening and painted
  (`paint: true`) marks alike; a distant mark no longer stays dark against a fogged wall.
- A damaged or made-up ETC1S KTX2 texture whose Huffman tables hold a single long code no
  longer makes the Basis transcoder read past its decoding tree while transcoding. Nothing
  drawn changes for a sound picture. The input the nightly fuzzer found for it stays in the
  ktx2 fuzz corpus, replayed by every build.

## [1.0.0] - 2026-12-21

### Migrating

- An object hidden only so its own mesh is not drawn, with visible objects under it (an invisible
  character capsule holding the body and the camera's weapon), now hides them too. Give it
  `collider_only = true` in place of `visible = false`: its mesh still sizes the collider and is not
  drawn, and what is under it is. The fps template's `Player` and `Bot` do so. Games that hide no
  such parent need no change.
- `Water.height_at`, `Water.depth_at` and `Water.under?` answer with the waves on, and waves now lift and
  tip what floats. A game that adds its own bobbing to what these gave takes it out; one that wants the
  flat surface back sets the water's `wave_height` to 0.
- A script that sets a bone `look_at` turns to a rotation of its own calls `look_away` first.
- A texture given to MCP's `material` has to be in the game's `images/` folder: move it there.

### Added

- `keep_cookies: true` on an HTTP request: the game's cookie jar, as a browser keeps one. Its
  cookies for the address go with the request and the cookies the answers set are kept for the
  next one; `HTTP.cookies_for(url)` and `HTTP.forget_cookies`.
- `Camera.cut_to(camera, dissolve: seconds)`: a cut that dissolves, the old view (held still)
  fading out over the new camera's, under the UI, also while paused. A cut started during another
  goes on from what that one showed, with no jump.
- `Camera.cut_to(camera, wipe: seconds)`: a cut that wipes, an edge crossing the old view (held
  still) from the left over the wipe's seconds, the new camera's view showing where it has passed,
  under the UI, also while paused. A cut started during another goes on from what that one showed,
  as wiped as it was, with no jump.
- Leaves lit from behind follow a translucency map: the material's custom property
  `translucency_map` (a texture whose red says where light comes through) or
  `KHR_materials_diffuse_transmission`'s texture and factor, so veins and thick parts glow less.
  Far trees' impostors let the map's average over the leaves through.
- An open sea breaks white on its crests: a water material's `whitecaps` (0 to 1, none by default)
  whitens the top of each crest in patches of its own that come and go as the crests run on, frayed
  by pores. Far off it fades to the caps' mean whiteness, so a distant sea does not sparkle; waves
  under 5 cm (a pond's) break none, and the caps grow to full by 25 cm. The
  editor's assistant sets it with the material tool, and the Blender kit's water material takes it.
- `blend_2d` takes clips at points laid out any way, not only on a rectangular grid: an idle in
  the middle with walks round it, say. Off a grid, the three clips of the triangle round the
  parameters mix (the triangles are worked out once, as the graph is installed), and outside
  them the two ends of the nearest outer edge.

- Feet that find the ground by themselves: `animation.plant_feet` puts each foot of a character on
  the ramp, the stairs or the rock under it, leaning to the slope, and lowers the hips so that both
  get there ([npcs.md](docs/scripting/npcs.md#feet-on-uneven-ground)).
- Inverse kinematics of a limb: `animation.reach(target, bone: "LeftHand")` puts a hand or a foot on
  a point, or on an object it then follows (a rifle's grip, a steering wheel), by bending the two
  bones over it on top of the clips' pose. `pole:` says where the elbow or knee points, `rotation:`
  how the hand is turned and `weight:` how far it goes; `let_go` eases it back and `reaching?` tells.
  See [Hands and feet on a point](docs/scripting/npcs.md#hands-and-feet-on-a-point).
- MCP's `game_net` takes `guest_links`: a list in guest order, an entry a guest at most, each
  entry any of `latency_ms`, `jitter_ms` and `drop_percent` in place of the run's settings (a
  field left out, and a guest past the list, keep the run's), so a far, lossy guest can play
  beside a near, clean one. A guest's settings are its link's, each way: its `drop_percent`
  drops the datagrams that guest sends and the ones the host or the server sends that guest
  alike. The answer says what each guest's link did.
- `redgem assets` (and MCP `asset_search`) finds a script by a constant it assigns from
  `Class.new`, `Struct.new` or `Module.new` (`Point = Struct.new(:x, :y)`), as it already did
  by its `class` and `module` lines, still without running the script.
- A KTX2 (Basis Universal) picture in the game's `images/` folder can be picked in a material's
  texture slot in the Inspector (or dropped on the editor, then picked), as a PNG, JPEG or WebP
  one can: the scene carries it as it is, through `KHR_texture_basisu` with no plain fallback.
  One bigger than its import settings' `max_size` is refused, since it cannot be scaled down.
- A dialogue's `{placeholders}` can show the game's own values besides `GameVariables`:
  `Dialogue.placeholder_source` is a Hash by name or something callable with a placeholder's name,
  asked only for a name `GameVariables` has no value for (the hero's name, an inventory count, the
  time of day). It is each machine's own over the network, and lasts until the next level is
  loaded.
- `redirects:` in `HTTP.get` and its kin says how many redirects to follow, a whole number up to
  50 (`redirects: 20` for a longer chain than the usual 10, `redirects: 2` to stop sooner);
  `true` and `false` say what they said, and anything else is refused at once.
- `UI` word wrap fills its lines better: a word breaks after a hyphen or a slash, a script
  written without spaces (Japanese, Chinese, Korean) breaks between its letters, no line starts
  with closing punctuation or a small kana (those hang past the width instead), and an opening
  bracket moves to the line it opens.
- A vehicle's tires hold the road as hard as its `tire_grip` property says, times the usual
  car's (0 is ice, 1 the usual, up to 4 a racing slick), along and across the wheel alike.
- A vehicle's gears and torque curve come from its properties: `gear_count` (1 to 10, 5 by
  default), `first_gear_ratio` and `top_gear_ratio` (2.66 and 0.74 by default, the gears
  between spaced evenly, reverse following first), and `low_rpm_torque`, `torque_peak_at` and
  `high_rpm_torque` (the share of `engine_torque` at low revs and at the redline, and where
  between them it peaks).
- A vehicle's engine revs come from its properties, in revs a minute: `redline_rpm` (1500 to
  30000, 6000 by default), and `shift_up_rpm` and `shift_down_rpm` (1100 to 30000, 4000 and 2000
  by default), the revs it shifts at in every gear. Shift down must be under shift up, and
  shift up at most the redline, or all three go back to the defaults with a warning.
- A relay's STUN answers are limited per address (a burst of 32, then 8 a second): a probe asks
  a few times over five seconds, so an honest address never meets the limit, and a flood from
  one address, forged or not, is answered at that rate while other addresses are answered as
  before.
- A cookie a redirect sets now travels on to where the redirect sends the request, as a browser
  sends it, heeding its `Path`, `Domain`, `Secure` and expiry: a login that answers with a
  redirect and a `Set-Cookie` reaches the page it sends the game to signed in. Between requests
  there is still no cookie jar: `response.set_cookies` is the game's to keep and send back with
  `cookies:`.
- A dedicated server's status port answers `/metrics` with the same status as Prometheus
  metrics text (gauges for the moment, counters since the server started, no label naming a
  room or a player), so a Prometheus server can scrape it for history and alerts. Every other
  path still answers the JSON document, as a bare connection does.
- `Network::MAX_PEERS`: the machines one game holds, the host included, as a script can now read
  it. `Dialogue::MAX_NODE_SIZE` likewise: the bytes in the id of a dialogue's node.
- A mesh's own tangents (glTF's `TANGENT`) are read and a normal map is lit in their frame, and a
  shape key's tangent deltas turn them with the key, as its normal deltas turn the normals. A mesh
  whose file gives no tangents keeps the frame built from screen-space derivatives, which follows
  its shape keys through the moved surface.
- `paint: true` in `Decals.place`: the mark is laid over its surface in its own color instead of
  darkening it, so it can be lighter than what it lies on (white paint on a dark wall, a chalk line
  on asphalt). The picture's own colors show, tinted by `color:`, and `alpha:` says how much of the
  surface it covers; a painted mark takes none of the surface's light and shade.
- MCP's `terrain` brushes one layer into a terrain's saved weights (`action: "brush"`), as the
  editor's layer brush does: the `layer` by name, a `center` of `[x, z]` in the scene in meters,
  and a `radius`, `strength` and `falloff`. It keeps the weights that are there (so it goes after
  `paint`), writes them beside the layers file, and says how many texels changed.
- `HTTP` sends cookies: `cookies: { "session" => "7" }` on any verb, refused at once when a name
  is not one word or a value holds `;` or a line break. An answer's cookies come back one by one
  as `response.set_cookies`, each `Set-Cookie` as it came (a redirect's own included), instead of
  only joined into `headers["set-cookie"]`, where an `Expires` date's comma hides where one
  cookie ends. The engine keeps no cookie jar: a game stores what it wants and sends it back
  itself.
- A dedicated server's status (`--status-port`, and its log line) now also carries what it has
  seen since it started: `rooms.opened_total` and `rooms.peak_open`, `players.joined_total` and
  `players.peak_total`, and `turned_away_total` (newcomers refused a full room or server, or a
  room code nobody has), beside the counts of the moment it already had.
- `upright: true` in `Particles.burst` and `Particles.emitter`: each picture starts as it was drawn,
  as a flame's must, instead of turned any which way.
- MCP `scene_edit` takes `object_assignments` (`[{"object": ..., "assignments": [...]}]`) for `set`
  and `duplicate`: words of their own per object, set after the shared `assignments`. For
  `duplicate` an entry names the object copied and its words land on the copy, so a row of copies
  at different places takes one call instead of a `set` per copy after the `duplicate`.
- `--input plan.json` works with `--record` and `--play`: the game is played in its window with the
  keys, mouse, gamepads and touches of the file `redgem run --input` reads, so a recorded take of
  real play can be shot again exactly.
- Input replay plays every finger at once: an event's `"touches"` lists them (each with an `id`
  that stays the same while it is down, and `"tap": true` for one frame only), the first of them
  the pointer and together they work a phone's on-screen controls — the stick under the left
  thumb, A, B and Start under the right — standing in for the first gamepad, as on a phone. The
  one-finger `"touch"` and `"tap"` read as before.
- The sunlight in fog is shadowed (and the glow `fog_sun_scatter` adds): with shadows on, fog in the shade of a roof,
  a hill or a wood's crowns takes no sunlight, so shafts of light fall between trunks and through
  windows.
- `rigidbody.density` and `rigidbody.density =` read and change a body's density (kilograms per
  cubic meter, 500 unless said) while the game runs, so a script can make a floating crate sink
  (denser than water's 1000) or a sunk one float back up. Changing it wakes a settled body.
- MCP's `material` sets a normal map's strength (`normal_scale`, 0 to 100) and the occlusion's
  (`occlusion_strength`, 0 to 1), and `list` shows them. Each is kept only with a picture in its
  slot, given in the same call or already there; without one the call is refused whole, as an
  `alpha_cutoff` without `mask` is. Saving writes them into the scene's file (glTF's
  `normalTexture` scale and `occlusionTexture` strength), so a material made or changed in the
  editor keeps them too.
- MCP's `material` sets the dithered see-through of hair cards (`dithered`), and `list` shows it.
  `true` is for `alpha_mode` `blend` only, given in the same call or already there; without it
  the call is refused whole, as an `alpha_cutoff` without `mask` is. Saving writes the material's
  custom property `transparency = "dithered"` into the scene's file, and `false` takes it out,
  leaving its other custom properties as they are.
- MCP's `material` sets water (`water`) and its tuning (`wave_height`, `wavelength`,
  `wave_speed`, `absorption_red`, `absorption_green`, `absorption_blue`, `foam_width`,
  `refraction`), and `list` shows them. The tuning is for water only, given in the same call or
  already there; without it the call is refused whole, as an `alpha_cutoff` without `mask` is.
  Saving writes the material's water custom properties into the scene's file, and `false` keeps
  the tuning there for when water is turned back on.
- **The editor's Menu panel.** A tab beside the Story tab sets how the game's menus look, key by
  key: game.json's `"menu"` theme for every screen, or one screen's own. Each field shows what the
  screen is drawn with now; × gives a key back to the layer under it. Fonts, pictures and sounds
  are picked from the game's folders. Every change is written to game.json and can be undone
  (Ctrl+Z while the panel has the keyboard). **Preview** plays the game with that screen of its
  menu open, and shows every change as it is made. What the game would not take is listed under
  the buttons.
- The editor's toolbar has a Fullscreen button beside Play and Pause: when it is on, Play shows the
  game alone over the whole screen, with no menus, panels or bars, until Esc stops it. Ctrl+F11
  switches it, also while the game runs. The editor remembers it.
- Interiors and deep shade take the sky's light only from the sky they see. With
  `ambient_occlusion` above 0, the scene is seen from sixteen directions over the sky, round the
  camera, and each surface keeps the sky's light (and the reflections of it) only from the
  directions nothing covers: the floor of a barn, the ground under a wood's canopy or beside a
  cliff go dark as they should, instead of glowing as in the open. What bounces between a covered
  surface and what covers it is added back, from the surface's own color.

- `collider_only = true` on an object: its mesh only sizes its collider and is never drawn (nor
  clicked in the editor), while the objects under it still are.

- Quest markers see walls: a marker with something solid between the camera and its place is
  dimmed (`QuestMarkers.style(walls: :dim | :hide | :show)`, and `Mark#hidden`). A `defeat`
  objective's foe is its place, as a `talk_to`'s speaker is; when no object has that very name,
  the nearest of its numbered copies (`Wolf.001`) is.
- A game's tests run by `redgem check --run-tests` (and MCP `game_check` with `run_tests: true`)
  are stopped after 120 seconds, and the result says so, keeping the results already said: a test
  that never ends no longer holds the check, or the MCP server, for good. `--tests-timeout
  <seconds>` (MCP `tests_timeout`, 1 to 600) gives a suite that needs longer its time.
- `redgem shot --fov degrees` (MCP `game_shot`'s `fov`, vertical, 5 to 150): the lens of
  whichever camera shows the picture — the still camera of `--from` and `--look-at`, the
  `--camera` one, or the scene's first — in place of its own. Without it nothing changes; the
  still camera's own lens is the default 45 degrees.
- A dedicated server's status port can listen on an IPv6 address: `--status-bind` takes one in
  numbers, like `::1` for this machine over IPv6 or `::` for every address (`::` takes IPv4
  connections too where the system allows). The default stays `127.0.0.1`.
- A recording can start on another scene than the one the game starts on: MCP `game_record`
  takes `scene`, as `game_run` and `game_shot` do, and `redgem <game> --record out.mp4` takes
  `--scene <name>` (which also starts `--play` on that scene). A scene the game lacks is
  refused, with the scenes there are; without it, nothing changes.

- Skin scatters light in its flesh by how sharply it curves: round a nose, an ear or a finger the
  light wraps past the shadow edge, red the farthest, and a broad stretch shows no red band. The sun
  shines through thin parts (ears, fingers) and the normal map's fine detail is softened. New
  material custom properties: `scatter` (how far light spreads), `scatter_color` (by channel) and
  `skin_mask` (a texture saying where the material is skin).
- Hold-to-use: an `Interactable` with `hold_seconds` (a setting, or a Blender property of the
  object; 0, a press, unless said) is used only once `:interact`, or its prompt, has been held that
  long. The prompt says "Hold [E] …" over a bar that fills as it is held; letting go, or losing the
  focus, starts the hold over, and a finished hold uses it once, however long it goes on being
  held, until it is let go. A game that draws its own prompt reads `Interactor#hold_progress`.
  Over the network a finished hold asks the host as any use does; the host checks range, angle and
  sight again, but not that the hold was held for its time.
- MCP's `game_net` varies its lag and drops datagrams: `jitter_ms` (0 to 500) varies each guest
  link's hold by up to so much either way around `latency_ms`, from chunk to chunk and guest to
  guest, and `drop_percent` (0 to 100) drops about that share of the datagrams every machine
  sends, a dedicated server's room included, so poses and input commands are lost on the way as
  a real network loses them. What goes over TCP still gets through, and the answer says what the
  links did; past their limits, `latency_ms` included, the call is refused before anything plays.
- A machine let go for too many moves the host did not believe (`kick_after`, movement
  validation) is told why before its connection closes: its `Network.on_disconnect` handlers get
  the reason (`|reason|`, nil when the host said none, as before), and its log says it too.
- `Save.checkpoint` keeps the `GameClock` too, and `Save.restore_checkpoint` puts its time and
  speed back, so loading a checkpoint restores the hour an NPC's schedule follows. A checkpoint
  made before this has no clock in it and loads as it did, leaving the clock as it is.
- `redgem assets` (and MCP `asset_search`) finds a script by the class and module names it
  defines: searching `OrcBrain` finds the script with `class OrcBrain`, read from its
  `class`/`module` lines without running it.
- MCP's `game_query` `physics` counts every joint, whoever made it: the scene's objects' and
  the ones scripts made with `Physics.joint`, how many broke, and how many of the scene's
  objects' scripts removed.
- MCP's `game_net` holds the datagrams too, each way on a guest's link: poses and input
  commands are held that link's `latency_ms`, varying by its `jitter_ms` from datagram to
  datagram (its `guest_links` settings, when given), whichever machine sent them, as their
  `drop_percent` already was. The answer says what each guest's link did.
- `redgem assets` (and MCP `asset_search`) finds a model (a prefab too) by the names of the
  meshes inside it, read from its glTF (a `.gltf` file, or a `.glb` file's JSON chunk) without
  loading it, as it already found a script by the classes it defines.
- A machine let go from a game is told why before its connection closes, for every reason, not
  only its moves: a flood, a message that is not the game's, saying nothing to the game for too
  long on a dedicated server, or sent away by the game, in a room on a relay as hosted directly.
  Its `Network.on_disconnect` handlers get the reason and its log says it too. One gone silent
  is not told: its place may be held for it to come back to.
- `UI` text is shaped by each face's own OpenType rules (HarfBuzz): Arabic letters join,
  Indic scripts form their conjuncts and put their vowels where they are drawn, and ligatures
  and kerning apply in every script, with right-to-left runs ordered as before. A mark is
  shaped with its letter, by its letter's face, and `UI.text_width` measures the shaped text.
- Host migration and reconnecting in rooms on a relay. `Network.reconnect_window` now holds a
  dropped player's place there too (the relay holds it, the host's included, with the token its
  welcome gave it), and when a room's host leaves, or drops and does not come back within the
  window, the relay elects the guest that has been there longest as the new host, with the
  host's id: the room keeps its code, size, approval, reconnect window and interest radius, what
  the old host owned is the new host's to move, and the game goes on from the state every machine already
  holds. `Network.on_host_change { |was| ... }` says who was elected (its id before). What only
  the old host knew does not move, as KNOWN_LIMITATIONS.md says. The network protocol is version
  6: every machine, the relay and the dedicated server must run this version to play together.
- A release carries installers beside the plain downloads: a Windows installer (Program
  Files, a Start Menu entry, an uninstaller), a Flatpak bundle beside the Linux tarball and
  AppImage, and a disk image beside each Mac zip. The release pipeline also signs and
  notarizes once the accounts and secrets in `docs/release-signing.md` exist — the Windows
  programs, installer and shipped Windows player, and the Mac app under a Developer ID with
  its notarization ticket stapled to the disk image — and until then ships unsigned, saying
  so on the run.
- A text field shows what an input method is composing (its pre-edit text, underlined, also
  `Input.composition`) until it is committed and joins the field's text, so languages typed
  through a composition window can be entered. On Windows the composition is read from the
  window while a field is drawn, with the candidate window by the field's caret; on Linux and
  macOS the committed text arrives as typed letters and the pre-edit text is not shown.
- Interest management: `"network": {"interest_radius": 60}` in game.json, or
  `Network.interest_radius = 60` on the host, sends a pose only to the machines with a synced
  object of their own within that many meters of the object posed, instead of to every machine
  in the room — where a player hosts directly, on a dedicated server, and in a room on a relay,
  whose opener tells the relay the radius (a relay too old to know of it passes every pose to
  everyone, as before). Leaving takes a quarter more room than entering, and an object coming
  back in reach is sent whole for its first poses. A machine with no synced object of its own
  hears of everything, the host hears every pose itself, and `Network.emit` messages are never
  filtered. 0, the default, changes nothing.
- `"textures": {"compression": "auto"}` in `game.json` (experimental) compresses a game's scene
  textures for the graphics card on every platform that takes them, with no KTX2 file to make
  first: by the driver on desktop cards (BC1 for a picture with no alpha in it, BC3 with it) and
  with the engine's own encoder where the driver cannot, which is OpenGL ES (Android, the web),
  where PNG, JPEG and WebP textures become ETC2 as they load, at a quarter to an eighth of the
  memory. `"driver"` still asks only the driver. A texture's import settings take
  `"compression": "auto"` too, for a picture the game loads by name (`UI.image`, particles).
- Interest management for a game a player hosts directly or a dedicated server hosts:
  `"network": {"interest_radius": 60}` in game.json, or `Network.interest_radius = 60` on the
  host, sends a pose only to the machines with a synced object of their own within that many
  meters of the object posed, instead of to every machine in the room. Leaving takes a quarter
  more room than entering, and an object coming back in reach is sent whole for its first
  poses. A machine with no synced object of its own hears of everything, the host hears every
  pose itself, and `Network.emit` messages are never filtered. 0, the default, changes
  nothing. In a room on a relay every pose still goes to every machine.

### Changed

- 1.0: from this release a stable call of the scripting API has no breaking change within
  1.x ([API stability](docs/scripting/stability.md)); experimental ones may still change.
- `Water.height_at`, `Water.depth_at` and `Water.under?` answer with the waves on, as the bodies float on
  them, where they gave the calm surface; the underwater look follows the waves too, so a camera in a
  trough is under water, and it is whole 15 cm under the surface instead of as deep as the waves are tall.
- Waves lift what floats: dynamic bodies and vehicles ride up and down on the waves drawn under them
  and tip along their slope, where they sat in a flat surface the waves passed through. Waves do not
  carry them along, and they wake a body a script put to sleep. A `wave_height` of 0 keeps the old
  flat surface. Water's waves now run on the game's clock, so they stop while it is paused.
- An open sea (water whose `wavelength` is over about 4 meters) looks like one: its fine ripples grow
  with its waves and ride on each other, where they were half a meter long at most and wove a regular
  grid in the sun, and they blur the sky it mirrors, whose clouds cut it into flat patches. The ripples
  come in groups, as a real sea's do, and the captured surroundings it mirrors are blurred as the sky is.
- A wave's slope that faces away from the eye mirrors the sky, where it showed the color under the water
  as a brown spot past the crest.
- A far open sea does not take the color of the ground under the horizon.
- Steep waves seen from low down mirror the sky, not the color of the ground under the horizon, which
  showed as bands along their crests.
- A bone that `look_at` turns keeps what a script does to it from `fixed_update` or a callback on top
  of the turn, as it already did from `update`: before, the turned rotation became its new pose.
  Call `look_away` before setting such a bone to a rotation of the script's own.
- MCP's `material` puts only a picture of the game's `images/` folder in a texture slot, as
  the Inspector offers: one kept elsewhere in the game is refused, with nothing set, instead of
  going into the scene's file. Move the picture into `images/` and name it from there.
- A scene's memory budget counts a KTX2 picture that brought its mipmaps at its compressed size
  (every level, at the largest compressed format's 16 bytes a 4x4 block) instead of its RGBA8
  size, so a scene of compressed textures is no longer refused for memory it never takes. A KTX2
  picture without mipmaps still counts as RGBA8, as it goes up.
- Swapping `sky_image` back to a sky drawn before no longer reads its picture from disk or works
  out its light again: the last few skies are kept on the graphics card (within a memory budget,
  the most recently swapped away from always among them), so a day sky and a night sky can be
  swapped between freely once each has been drawn. A sky whose file changed since it was drawn
  is read anew when swapped back to. The first swap to a new sky still holds up that frame.
- STUN Binding requests and the relay's answers now end with a FINGERPRINT (RFC 8489), and a
  request or answer that arrives with a wrong one is ignored; one with none is still taken, as
  older servers send none. There is still no MESSAGE-INTEGRITY, so answers stay unauthenticated:
  the fingerprint tells a STUN message from other traffic and from a damaged copy of itself, not
  who sent it.

- Each farther cascade of the sun's shadows draws its casters' lighter levels of detail, as many
  times as far as its texels are coarser than the nearest cascade's. A dense forest's shadows cost
  about a third less (11.7 to 8.3 ms in a forest interior at high, 1280x720), with no change seen.

- Hiding an object (`visible = false`) hides everything under it too: a hidden weapon's parts, a
  prefab copy's children. Each object keeps its own flag (`visible` reads it), and is drawn only
  while it and every object above it are visible. Lights, water surfaces, decals and the editor's
  click and rectangle selection follow the same rule: a light under a hidden object (or hidden
  itself) no longer shines.
- Rivers (`River.new`) part round the rock in them. When a river is made, the engine finds what stands
  out of its water among the scene's still, solid meshes (colliders or not) and works out how its
  water runs: round each rock, faster beside it, piling up before it and dipping beside it. Its
  ripples ride that flow, steeper on fast water and in churning water, calmer on slow water. Foam is
  made where the water breaks on rock (most where it runs straight into it), in rapids and along the
  banks, and is carried down with the flow, fading: streaks trail behind each rock and rapids spread
  out downstream. It lies as a fine lace of threads drawn out along the flow (thin threads where
  there is little, sheets with holes where there is much, a grain of bubbles through it), not as
  broad white streaks or scattered flecks. Rock joined to a bank turns the water as the bank does,
  and foams only thinly along it. A river's foam round rock no longer comes from the screen's depths.

- Skin no longer reddens every shadow and crease on it, nor wraps the light the same way however
  broad it is.

- Irregular waterfall ropes (`rope_irregularity:`) meander down the fall, a bend every two meters or
  so whatever their `rope_length:`, instead of each running straight at its own offset. Ropes spaced
  wider (`rope_spacing:`) get as much wider streaks, not as many fine ones between them as before;
  ropes spaced closer keep the usual streaks.

- Animation keys with cubic-spline interpolation (glTF's `CUBICSPLINE`) are played on their exact
  Hermite curve, in- and out-tangents and all, instead of as eight linear keys laid along the curve
  between each pair of keys. A pose between two keys is now the authored one; the keys themselves,
  and linear keys, play as before.

### Fixed

- The release check of the Windows installer reads the installed editor's version: the windowed
  editor is now waited for and its output read from a file, where before it was always empty.
- A model imported into a scene in the editor keeps its skin mask (and translucency map): the
  texture its custom property names by number now moves with the model's textures.
- See-through objects (glass, leaves, hair cards) under clear water are seen through it, bent and
  tinted as the bottom is, in place of vanishing at its surface.
- So are particles under clear water (bubbles, sparks, glowing ones too).
- A river's water no longer runs through a rock along the line where two of its faces meet, as it
  could at some points (more of them on Apple Silicon).
- A Mac that draws with no graphics card ("Apple Software Renderer") starts a game at low quality, as
  other software renderers do, unless one is chosen.
- A game archive (`game.rgpak`) damaged so that a file's data goes on after its deflate stream
  ended is refused, naming the file. The player hung on it instead, reading the same bytes
  forever as the archive opened.
- A script that scales an object with a body no longer stops it or puts back what a script set
  on it: the body made anew at its new size keeps its mass, its gravity scale, a dynamic body's
  velocity and turn, and whether it slept, on the layer and of the type it had.
- A socket read now takes at most the bytes its caller asked for (the rest waits for the next
  read), instead of up to a whole chunk past that limit; a plain web-request stream likewise
  no longer reports an arrival when nothing arrived.
- A built game whose archive (`game.rgpak`) has one damaged file no longer starts and then
  fails when that file is first read: every file's CRC32 is checked when the archive opens,
  and the refusal names the damaged file. Opening reads the whole archive once, in pieces.
- A mesh whose shape key is weighted past whole (`face.morph(:Smile, 2.5)`) is no longer culled
  where the key takes it: its culling bounds grow by the excess share of the keys' reach.
- The sound listener shakes with `Camera.main`: a `Camera.shake` moves and turns the ears with the
  picture, instead of leaving them where the unshaken camera is. Their speed for the Doppler
  effect is still the camera's own travel, so the shake is not heard as a rush.
- A speech model file changed on disk after its download is no longer used as it is: voice input
  checks its checksum again before first use (and when the file changes), and offers to download
  it again instead.
- Changing a mesh object's tint, shadow, sway or visibility in the editor now reaches the levels
  of detail made for it on import, instead of leaving each level with the props it was made with.
- `redgem check` (and MCP's `project` write check with it) now says what is wrong with the rest of
  `game.json`: a `script_budget_ms` that cannot be used is an error, and an unusable Android, id,
  servers, navigation, movement validation or interface section is a warning, instead of passing
  as written.
- A camera's far limit (`camera_far`, the inspector's Far, a glTF camera's `zfar`) is used: the view
  stopped at 1000 m whatever it said, which cut far hills off. A camera that names none still sees
  1000 m. One set nearer than that now hides what is past it: raise it if a scene loses its distance.
- A half-seen panel of the interface (the shade behind a menu) no longer makes the picture
  see-through: `redgem shot` of a game with its menu open no longer fails, saying the graphics card
  did not draw the picture whole.
- A bright outline no longer runs along a first-person weapon (a view model) over ground the ambient
  occlusion darkens, such as grass in a wood's shade: what the weapon hides no longer counts as open
  sky, and what a turn of the camera uncovers from behind it is shaded at once.
- A web server sending interim (1xx) answers without end no longer keeps a request reading until
  its timeout: once they together outgrow 64 KiB, the request fails with an error, as an answer
  whose headers are too long does. A few interim answers before the real one are still passed
  over, as before.

- A `go_to` quest objective counts reaching a numbered copy of its place (`Mill.001` for
  `"Mill"`), as `defeat` already did: the `QuestTracker` looks for the nearest object of that
  name or a copy's, and tells the host the name of the copy reached. Before, only an object
  with the exact target name counted, so a place left as copies alone could never be reached.

- Adding, copying or removing an object in a scene with prefab files no longer stalls the editor: it keeps
  the files it has read and what it sent to the graphics card, and reads again only a file that is new to the
  scene or changed on disk. Edits made by an assistant through the editor's tools no longer time out for that.
  The scene's scattered plants are laid again before the next picture, so they do not blink out.
- Two edits in a row that add or remove objects no longer make a scene's scattered plants vanish from the
  editor until it is opened again: they are laid again after the last one.
- A `.flac` sound plays. The manual and the editor took such files, but the engine could not read
  them: the sound was silent, with only a warning in the log.
- A script that sets a constant inside one of the engine's classes or modules to something else
  (`Input.const_set(:PLAYERS, 5)`) or removes it now gets the same error as one that sets a
  top-level constant, and the constant is put back. Before, only the top level was watched, so
  the engine went on with the script's value.

- A connection sending something large no longer copies what is left of it on every partial
  send, and the memory a large send took is given back afterwards, down to 64 KiB, as a
  connection's receive buffer already gave its back.

- Cut-out grass and leaves a few meters away no longer break into dots and dashes with `msaa`. Where
  a cut-out's picture is read from its smaller copies, its alpha already says how much of a pixel a
  thin blade covers; its edge was still sharpened at the cutoff as a near one is, so a blade
  thinner than a pixel was cut away wherever it fell between two pixels and crawled as the view or
  the wind moved it. Such pixels are now covered by the alpha's share, and a blade stays a line (a
  blade's light varies from row to row less than half as much as before, with two or four samples
  a pixel).
  Up close, edges are sharpened as before.

- On a dedicated server, `Save.clear` no longer lets an update whose block was running while
  another room cleared the save write its key back afterwards: the clear waits for the updates
  running in its slot, and writes starting meanwhile wait for the clear. A clear from inside an
  update block waits at most a quarter of a second for other rooms' updates, then raises an error
  instead of clearing, as a nested write of a busy key does.

- The editor no longer looks frozen while a game starts or a scene opens: the toolbar's Play
  button, Ctrl+P, the Open scene menu and the Project panel first show a note saying what is
  coming, then do it.
- A positional sound's Doppler shift is smoothed over time instead of changing at once, so a sound
  passing right through the listener glides down in pitch instead of jumping from high to low in
  one frame. A sound still starts at the shift its velocity calls for, and a steady shift is
  heard as before.
- Water foam, waterfall ropes and foam pools look the same on every graphics card. Their noise was
  hashed through a sine, which each card and driver rounds its own way, so the pattern (how much
  foam a pool showed on dry ground, how hard a sheet's sides were) changed from one card to the
  next. The pattern is new, the same everywhere.
- MCP's `environment` tool refuses a `sky_image` that names no picture in the game's `images/`
  folder (as the renderer looks for it there, with or without its extension), instead of setting
  it and leaving the gradient sky to show. The call is refused whole, as for a setting of the
  wrong kind or out of its range; `""` and `null` still take the picture away.
- A far tree's impostor is lit as its mesh with the sun from the side: its averaged normal stands
  for leaves facing every way, some of which turn toward a sun its mean is across from (about 12%
  too dark before, under 5% now), as it does for the lamps, for every impostor alike (a crown of
  leaves that let no light through too; a crown's edge is no longer dimmed by the empty texels
  round it).
- A far crown's impostor shades itself as its mesh does: each pixel of its shadow is cast from a
  depth through the crown as deep as the sun's light gets before that share of the crown stops it,
  instead of from the crown's surface toward the sun, which shaded a leaf just inside the sunlit
  side by all of the crown (a dense crown 30 m out kept 0.79 of its light against its mesh's 0.83).
- An impostor's texels a pixel or two across are no longer sharpened about half covered, which made
  a crown denser than its mesh where the impostor takes over (some 6% at 45 m).
- A far crown of cut-out leaves is as thin as its mesh's far level where the impostor takes over:
  the pictures read the leaves at about the size that level shows them, instead of at full size
  (about a quarter denser before).
- Through the cross-fade from a mesh to its impostor, the tree keeps its pixels on every renderer.
  A fading copy's pixels were left out before its texels were read, so the pictures' smaller copy,
  picked by how their reads change across each 2 x 2 pixels, was undefined next to a pixel left out:
  Mesa's software renderer read the impostor from the wrong copies there and lost a share of the
  tree (about 23% at the middle of the fade, 9% once the dithers below were apart). The pixels go
  once read, in the lit, motion and shadow passes. The impostor's own dither, of how much a texel
  covers, also picks among the pixels the fade gives it, instead of against the same noise, which
  left out the pixels the pictures covered less than all of.
- The soft shadows' and the water's tables are uniforms on the desktop, which the engine sets once
  each program links (their numbers are kept once, in `shader_tables.hpp`; OpenGL ES gets them
  written in as constants): a lit shader with every feature, grown a little, no longer copies them
  into slow memory for every pixel (NVIDIA stops unrolling the loops over them in a large shader),
  and no driver is left to honour a uniform's initializer.
- A cut-out's smaller copies, and the picture itself, give the texels round its edges the cut-out's
  colors, so no filter mixes in what lies round it (a far mesh of leaves on black darkened on
  software renderers).

- The sun's shadow map is faster where far trees are impostors: only the impostors write each
  pixel's depth from their pictures, in a shadow program of their own drawn after the other
  casters, so every other caster keeps the card's early depth test, and an impostor reads that
  depth only for the pixels it casts from.
- A scene with every lit feature at once (water, the atmosphere, a terrain's layers, a coating,
  soft shadows and a sky picture) and the air starting away from the eye (`fog_start` or
  `fog_ramp`) no longer draws about 4 times slower: the sky picture's light is summed without a
  table the card kept in slow memory for every pixel.
- Regenerating a demo scene with the Blender builders (`tools/blender/run.sh`) writes the
  same `scene.glb` bytes for the same scene: the export is rewritten in a canonical form,
  with vertices, triangles, accessors and buffer views ordered by content instead of in
  whatever order the exporter produced them. The first regeneration of a scene committed
  before this rewrites its `scene.glb` once (and usually smaller: repeated geometry is
  written once); after that, a regeneration shows up as a change only where the scene
  itself changed.
- A mix group's low-pass and reverb mean the same on every sound device. They were tuned for
  48 kHz, so a device mixing at 44.1 kHz heard a cutoff about 8% lower and a reverb about 9%
  longer; now both are set from the device's own sample rate, and a cutoff in Hz and the
  reverb's length are the same either way.
- While the game runs in the editor, the selected NPCs' gizmos show their texts too (an
  Interactable's prompt, a Schedule's plan), written over the game where its camera shows them,
  also with the game fullscreen. Only their lines were drawn.
- `redgem scene diff` (and MCP's `scene_diff`) says when the scene it would compare with is kept
  in Git LFS: at a Git revision `git show` reads the pointer file Git keeps there, not the scene,
  and an earlier save on disk can be that pointer too. Both now fail saying so, instead of
  reading the pointer as a scene; fetch that scene with Git LFS into a file of its own and
  compare with that file.
- Vector math in scripts is about 50 times faster in a large game (adding two `Vector3` took some 11
  microseconds, now 0.2): each result looked its class up by name among every symbol the game had
  made. Scripts that move many objects gain the most.

## [0.9.0] - 2026-12-12

### Migrating

- A water material's `foam_width` now defaults to 0.4 m (it was 0.12 m), so still water gets a
  soft foam band round its rocks and banks. A game that wants the old thin line sets
  `foam_width = 0.12`; `0` still turns the foam off.
- Impostors now default to a 2048 atlas with 12 by 12 pictures (it was 1024 with 8 by 8). A game
  that wants the old, lighter ones passes `impostor_atlas: 1024, impostor_views: 8` (or sets the
  `impostor_atlas` and `impostor_views` properties).
- The sound listener now follows `Camera.main` by itself. A game that moved `Audio.listener` with
  the camera every frame can stop; one that places the ears elsewhere keeps doing so (its first
  `Audio.listener` call takes them over).
- A redirect to another origin no longer carries a game's own headers (an `X-Api-Key`): only
  the standard ones (`Accept`, `Content-Type`, `Range`, `If-None-Match`, `User-Agent` and their
  kind) go along. Send them again to the new
  address when it should have them.
- Normal maps now bend the light the way glTF says (see Fixed): bumps that showed as dents show
  as bumps. A game whose normal maps are OpenGL style (green up, as glTF and most tools export)
  needs no change. A game that worked around the dents must undo the workaround, or its bumps
  now show as dents: give back the green it flipped in a normal map (an object's or a ground
  layer's), and make a negative glTF `normalTexture.scale` positive again.
- A lit particle effect (`lit: true`) is about a third as bright in direct sun and lamp light as
  it was (see Fixed). A game that tuned its lit smoke or dust against the old brightness raises
  its `color` or `alpha` back; the engine's own (a waterfall's) are retuned.
- A hand-placed plant whose leaves are blended by their texture (not cut out) no longer sways or
  lets the sun through unless its material says `foliage = true` (see Changed).
- The screen now shows light with the sRGB curve, not a 2.2 power (see Fixed). A game needs no
  change: a picture's colors still show as painted, and the overall brightness is the same (within
  one level of 255 on average in the city showcase and a forest scene). Lit shadows and dim light
  show a few levels darker (the darkest twentieth of a forest picture by 5 to 7 levels) and bright
  light a little brighter. A game tuned by eye in deep shade may want to raise its `ambient` or
  `exposure` a little.
- An object checkpoint (`capture_state`) now also says whether its parent was a spawned copy: one
  saved by the release before is refused on `restore_state`. Capture it again.
- Animation events (`Animator#on`) now also fire from the scene's clips (`Animation`) that pose a
  character, and from every clip of a blend or a fade shown with at least a quarter of the weight
  (a moment two of them pass in one frame is heard once). A script that only expected the leading
  clip's events may hear more.

### Added

- The air can start away from the eye: the environment's `fog_start` (meters with no fog, haze or
  atmosphere haze at all) and `fog_ramp` (meters past it over which the air comes in evenly). Both
  are 0 by default, which keeps the look as it was. Surfaces, far impostors, water, particles and
  the sky meet the same air.
- `spacing:`, `apart_from:` and `clumps:` for `Scatter.place`: `spacing` keeps any two copies of a
  set at least that many meters apart on the ground's plane, so trunks no longer touch nor crowns
  grow through crowns; `apart_from: [sets]` keeps that spacing from sets placed before, so a forest
  of several species placed one call each shares one spacing; `clumps: {size:, share:}` gathers the
  copies in patches about `size` meters across covering about `share` of the area. A try that would
  break them places nothing, so `count` stays the number of tries. Without them copies are placed
  exactly as before ([Levels](docs/levels.md#spacing-mixed-species-and-clumps)).
- The environment's `foliage_occlusion` (0 to 1, off unless given) darkens a tree's leaves toward
  the heart and the underside of its crown, where other leaves hide the sky: the sky's light most,
  the sun's a little. A crown is then bright on its sunlit top shell and dark inside, instead of
  lit evenly. Every copy is shaded alike: placed or scattered, near as its mesh or far as its
  impostor ([Levels](docs/levels.md)).
- `--editor-bridge-address <address>` enables the editor's bridge listening at a private IPv4
  address instead of loopback, such as the Docker bridge's `172.17.0.1`, so MCP clients in a
  container or a virtual machine can reach it. Its connection file names the address; one
  without it is taken for loopback, as before ([MCP tools](docs/mcp.md#live-editor)).
- `rope_spacing:`, `rope_length:` and `rope_irregularity:` for `Waterfall.new`: how far apart its
  ropes of water are across the sheet, how long each runs down it before it breaks off, and how
  uneven they are (each wider or narrower, nearer or farther, and broken off and started again at
  heights of its own). Ropes shorter than the drop break off on the way down, so a sheet no longer has to read
  as straight stripes. A sheet's ropes now get their relief from how they change from pixel to
  pixel, not from a second look at their pattern: with the defaults a sheet looks as before and
  costs less, which leaves the lit shader room for the new options.
- `profile:` for `Waterfall.new`: the steps a sheet passes through from its lip to its foot, each
  `[down, out]` or `[down, out, width]`. The sheet runs straight from one to the next, its bends
  rounded only a little, and lies flat along the rock below its lip, so it hugs a stepped rock face
  and changes width along its fall.
- `impostor_views:` for `Scatter.place` (and the `impostor_views` property): how many pictures along
  each side of an impostor's grid, 4 to 32. `impostor_atlas` now goes up to 4096.
- Dedicated servers send poses and input commands over UDP, as games hosted directly and relays
  do: every room's players have their channels on the server's one UDP port (the number of its TCP
  port, `--port`), and fall back to TCP when UDP does not get through. Open UDP 7777 beside TCP
  7777 (the Docker image and `compose.yaml` publish both).
- `mist_opacity:` for waterfalls (`Waterfall.new`): how opaque the fine mist rising from the foot
  is, from `0` (none, and no mist emitter) to `1` (as usual, unless given).
- Waterfalls wet the rock and ground round them: darker, and glossy under a film of water, out to
  `wet:` meters from the sheet and its pool (`Waterfall.new`, `1.5` unless given; `0` keeps them
  dry), the edge of the wet ragged. The four waterfalls nearest the camera wet what is round them.
- `Transform#yaw`: the heading an object faces, in degrees, whatever Euler angles `rotation` reads
  back as (past a quarter turn, `rotation.y` reads as `180 - yaw` with x and z at 180).
- `scatter:` for particles (`Particles.burst`, `Particles.emitter`): how much of the sun's light a
  lit particle sends on forward, as droplets do. Mist and spray glow seen against the sun and are a
  faint veil with the sun behind the eye. A waterfall's mist, spray and drops scatter.
- Particles and the shadows of point and spot lights: a particle that casts shadows
  (`cast_shadow: true`) casts them from a lamp whose object casts shadows too, as it does from the
  sun, and lit particles are darkened where such a lamp's shadow falls on them.
- The `fps` template (`redgem new my_game --template fps`): first person in a walled yard of CC0
  concrete, with a blaster whose hit regions do their own damage (a head shot kills), health, two
  teams fighting rounds to five wins, a bot that patrols, sees and shoots, a HUD, and online play
  where the host judges each shot back at the moment the shooter saw. Its tests win a round,
  lose one to the bot and check the damage of each region. Both teams wear the same uniform, dyed
  maroon or navy, so a blue soldier no longer wears a red helmet.
- The `arena` demo (`games/arena`, built from CC0 downloads by `tools/assets/fetch_arena.py` and
  `tools/blender/build_arena.py`): the `fps` template's rounds in a brick-walled asphalt yard under
  a late afternoon sky, the sun low and warm and the shadows long, with scanned cars, road barriers,
  barrels, crates, a hydrant, a stove, a generator and gas tanks for cover. The yard is worn: grime
  in soot, mud and green damp up the foot of its walls, soot and rust streaks down from their
  tops, rain-run stains between, puddles of still water mirroring the walls and the sky on patches
  of damp asphalt, and power lines slung across it. Its test walks, checks that the cover stops
  shots, that both soldiers face the way they look, that every wall is worn and that puddles lie on
  both halves, and wins a round against the bot. Its soldiers are realistic people (MakeHuman's
  CC0 bodies, weathered skins lit as skin, with pores, cropped hair and lashes, sweater, cargo
  pants, M1 helmet, boots and gloves, built with MPFB at build time), one team's man light-skinned
  and the other's dark, holding an AKM in both hands through every clip; the first-person gun is the
  same AKM, with a recorded rifle shot. Its look is photographic: filmic tone, soft four-cascade
  shadows, auto exposure, light haze, grain and a slight vignette.
- The `fps` template's shots land with a hole, hot sparks, stone chips and a lit puff of dust,
  and leave the gun with a short flash and a wisp of smoke at an object named `Muzzle` in the view
  gun (placed through the view gun's own lens), if it has one.
- A vehicle's `drive` (`all`, `front` or `rear`), `engine_torque`, `suspension_travel`,
  `suspension_frequency` and `suspension_damping` properties tune how it drives.
- `Audio.follow_camera` (and `=`): whether the sound listener follows `Camera.main`.
- `GameObject#glow=` and the object property `glow`: multiply one object's glow apart from the
  others sharing its material, so one window of a street lights up while the rest stay dark (0
  dark, 1 as the material says).
- glTF texture transforms (KHR_texture_transform) are read: a material's pictures are moved,
  turned and stretched as its base color's transform says.

- A dialogue's line, speaker name and choices fill their `{placeholders}` from GameVariables
  (`"Bread costs {price}"` shows `GameVariables[:price]`); `Dialogue.placeholders` lists them.
- `redgem assets` (and MCP `asset_search`) says which asset folder held more than the 10,000
  files it searches.
- Low fog (`fog_falloff`) and `haze` lie over the sky too, lit as they are over the ground, so a
  thick low fog fades into the horizon instead of standing out against it. Fog as thick at every
  height leaves the sky clear, as before.
- Fog, haze and the atmosphere's haze lie over particles: smoke far off fades into the air as the
  hill behind it does. Glowing particles keep only the light that gets through.
- Leaves lit from behind take the light of point and spot lights too, held back by their shadows,
  not only the sun's. A material's custom property `translucency` (0 to 1) says how much of that
  light it lets through: less for thick leaves, 0 for a fence cut out as leaves are.
- `GroundCover.field` takes `weights:` (how often each cell of the atlas shows), `lies:` (how each
  cell leans: lying litter and standing sprouts in one field) and `crossed: true` (standing cards
  in crossed pairs, so one seen edge on still shows the other).

- A scene script's `scenery` (`SceneScript#scenery`, experimental): what the level only draws,
  such as `Scatter.place`'s trees, ferns and stones. It runs just before `setup` in the game, and
  the editor runs it too as the scene opens, so the scattered copies show before Play, stay after
  Stop and are laid again when a script changes. In the editor only the scenery runs, on a copy of
  the scene: `setup` never runs, nothing is spawned, the physics world is only searched by the
  copies' rays and never steps, and the copies are not saved in the scene. The river showcase
  lays its forest there.
- `Camera.view_model_fill` sets the view model's own fill light from the eye: a brightness of
  white, or a color times its brightness (0 turns it off).
- Impostors for far trees and large props (`impostor_from:` and `impostor_atlas:` on
  `Scatter.place`, and the `impostor_from` / `impostor_atlas` properties of an object): past that
  distance each copy is one quad showing pictures of its mesh, taken from 64 directions above it the
  first time it is drawn (about 60 milliseconds, about 7 MB for a 1024 atlas). The three nearest
  pictures are blended, shifted by their depth so they do not swim, and lit by their normals; the
  copy casts its shadow as its picture seen from the sun, and cross-fades with the mesh through the
  same dither as the levels of detail. A far forest costs two triangles a tree.
- Rivers and waterfalls (`River.new`, `Waterfall.new`, experimental): water that flows. A river
  follows a path of points down the land (a sudden drop between two points is a cascade), runs
  faster down slopes and through narrows, and breaks white where it is steep or fast, with foam
  along its banks and round its rocks. Its ripples and foam scroll with the flow in two phases, so
  they never stretch, turned against each other and rougher or calmer from place to place, so no
  grid or repeat shows. It refracts, reflects, floats bodies and answers `Water.height_at` along its
  slope as a lake does. A waterfall is a sheet that bends over its lip in a round curve and falls on
  the arc thrown water follows, streaked and whiter as it falls, frayed to nothing at its edges,
  with a round foam pool, mist and spray where it lands. Both can play a looping sound (`sound:`).
  See "Rivers and waterfalls" in the level guide, and `games/river`.
- A loading screen while a scene loads in the background (`Game.load_scene_async`, and the
  menu's Restart, which now loads that way): the scene's name, a bar that fills with the load's
  real progress and moving dots, in the menus' theme. Games style it with game.json's menu screen
  `loading`, `GameMenu::LoadingScreen.theme =` and the theme's new `loading` section, or draw
  their own with `Game.on_loading`. `Game.loading_progress` says how far the load has come, from
  0.0 to 1.0: the file read and its pictures decoded, then its bodies, navigation grid and
  textures and meshes made ready.
- Ground cover (`GroundCover.field`, experimental): dense, low cover for a forest's floor, so its
  ground picture no longer shows flat between the plants at eye level. It is a grass field whose
  blades are cards, each showing one cell of the template material's picture, an atlas of fallen
  leaves, clover, moss or small ferns. The graphics card lays every card from a hash of where its
  patch stands: a card is two triangles a segment and needs no memory of its own. Cards lie flat,
  arch over or stand (`lie:`), curl down or up at the tip (`curl:`), and take the field's layers,
  lighter levels, fade, wind, shadows and hand-over to the ground layer's color (`cover_from:`).
  See [Ground cover](docs/levels.md#ground-cover-experimental).

### Changed

- A waterfall's sides reach in and out down the fall and fray more the further it falls, instead of
  running down in straight lines.
- A lit particle's forward scatter (`scatter:`) is held to at most two and a half times as bright
  as with none, seen straight into the sun: a waterfall's mist backlit by a low sun stays a bright
  veil instead of adding up to a white glow. Spray and drops glow less straight into the sun too.
- A mesh too large for one draw (a scanned tree of hundreds of thousands of triangles) is cut
  into small pieces of what lies together, and each piece is drawn only where a view sees it: the
  crowns of the trees the camera stands under, above the picture, are no longer drawn. On a dense
  forest view standing among such trees, a tenth fewer frames' time.
- The first two sun shadow cascades, drawn every frame, leave out the casters whose shadows
  cannot fall on what the camera sees (along the sun's light, behind the camera too); reflections
  read the shadows from the next cascade on. On `high`, shadows (the sun's and the lamps') switch
  every level of detail at five eighths of the camera's distance, where it was seven tenths. A dense forest view draws its shadows about 30% faster (about a tenth of
  the frame); the shadows look the same.
- A waterfall's sheet looks more like falling water. Its ropes stand out of it, lit on their sides
  toward the sun and shaded on the others, the hollows between them deeper in the water's color.
  Fine streaks and packets of air move down it at its speed. Seen against the sun it glows with the
  light coming through it, most where it is thin. Its foam pool churns: boils of white water well
  up and drift over each other, with darker seams between them, lit on their sides. Its mist is
  thicker.
- With `msaa`, the camera's view draws the depth of its opaque surfaces first too, not only of its
  cut-outs: a surface hidden by a rock or trunk drawn after it is no longer shaded for nothing. A
  dense forest view draws about a twentieth faster; the picture is the same.
- Auto exposure meters the middle of the picture about seven times as much as its corners, and
  leaves out its darkest 5% and brightest 2%: a bright sky at the top or a black corner no longer
  swings the exposure of what the camera looks at.

- Impostors' shadows cost much less: the shadow map reads only their cut-out, from one of the
  pictures nearest the sun (each square of pixels picks one by its weight, so a shadow still
  changes smoothly as the sun moves), instead of blending three pictures' colors, normals and
  depths. In a dense forest whose ridge trees are impostors, the shadow passes went from 8.8 to
  6.3 ms on one view (43.7 to 49.7 frames a second), close to the 5.9 ms of the same trees drawn
  with their far meshes.
- An 8K sky picture goes to the graphics card in strips, each waited for, instead of whole: the
  driver no longer holds a 268 MB copy of it on top of the decoded picture while a scene loads. A
  scene with an 8K sky peaks about 150 MB lower.
- A running game no longer keeps its scene's picture files in memory once the graphics card has
  them: a big scene with about 320 MB of pictures settles about 180 MB lower once loaded (its
  peak, while the pictures go up, stays where it was), and the river showcase peaks at 300 MB
  instead of 520 MB. A spawned prefab's assets join the scene on the card instead of sending the whole
  scene again, and `Grass.field` reads a picture whose file is gone back from the card. The
  editor keeps its own copy for saving and for sending the scene again after Stop.
- Waterfalls read as heavy water: the sheet hides what is behind it, dark and glassy at the lip,
  white from about halfway down with clear water in the hollows between its ropes, its sides
  rounded back like thick water's, and darkened by the ambient occlusion of the rock it falls down
  instead of lit by the whole sky. `Waterfall.new` takes `density:` (how solid it stays to its foot)
  and `aeration:` (how soon it whitens). Its mist is fainter, a haze it shows through.
- Foam where flowing water meets rocks and banks is broken into patches that drift with the flow,
  narrow where the water runs into a rock and trailing on behind it in a turning eddy, instead of
  one thin line round it.
- Water costs about half as much a pixel: the sun's shadow is looked up once a pixel, not three
  times; reflections march 8 steps with 8 halvings instead of 32 with 5; flowing water takes one
  guess at what it refracts, marches reflections only where it reflects much, and ripples with
  half its waves in each flow phase. A waterfall's basin filling a 1080p view went from 3.4 to
  about 1.6 ms. Water fades in over its first few centimeters where it meets the ground, so its
  edge is soft, not the ground's triangles, and shore foam is smooth noise with no square cells.
- Waterfalls: the sheet melts into the river where it starts, its crest rounded down at the
  sides; the basin is drawn under the sheet and the foam pool (it hid the pool); the impact is
  spray and splashes at a few places across the foot, round the engine's mist.
- Waterfalls look like falling water: clear green water at the lip that turns white as it takes in
  air, ropes and strands that scroll down the sheet, sunlit with shaded hollows, broken into
  clumps and drops at the sides and foot with the rock showing through, and drops flying off the
  lip's sides. `Waterfall.new(basin:)` lays a round basin of calm water round the foot, lobed and
  sunk under its bank, much cheaper than still water from the scene file. `games/river` has scanned rock faces round the falls, rock-textured cliffs, a round
  plunge basin, green banks with grass, ferns and shrubs, and ground darkened wet by the water.

- A scattered set's lighter levels (`lods:` of `Scatter.place`, `Grass.field` and
  `GroundCover.field`) take nothing of the scene's budget of 262,144 scattered copies: every
  level draws the same copies over its own distances, and a copy counts once. Before, each level
  counted every copy again, so a field with two lighter levels used three times its cells, and a
  forest floor covered with ground cover ran out halfway. Error messages say "scattered copies"
  instead of "scatter drawing records, including LODs".
- Foliage (it sways in the wind, is drawn on both sides and is lit through from behind) is told
  apart from other see-through materials. A material's custom property `foliage` says it; unsaid,
  a material cut out by its texture is foliage unless a skeleton moves what it is on, and one
  blended by its texture is foliage only when copies are scattered with it (`Scatter.place`,
  `Grass.field`). Before, every textured cut-out or blended material was foliage: a deer's fur
  glowed with the sun behind it, and window glass swayed and glowed. Cut-out trees and plants,
  scattered or placed by hand, are foliage as before. A cut-out that is no plant (a net, a grille) can say
  `foliage = false`.
- A particle's size, color and alpha may each go through up to 8 values over its life (were 4),
  for slower fades in and out and smoother growth.
- A waterfall's mist is the engine's own now: big, faint puffs that fade in, grow and thin out as
  they drift up, fading where they meet the water and the rocks, so many over each other make a
  haze, not a white blob. Its spray is a little fainter.
- `Scatter.place`'s first `lods` level may take over at any distance when the template has no
  `visible_from` (it had to be more than `fade` meters out). The gap of more than `fade` meters
  between later levels stays, and its error now says why: a level fades in over `fade` meters,
  and the next one taking over before that ends would cross-fade three levels at once, which the
  dither cannot do without holes. `Grass.field`'s error for its levels says the same.

### Fixed

- A far tree's impostor no longer shades itself as a flat card through its crown's middle, which
  left its near half unshaded and cut a hard-edged dark patch along the middle: its shadow is cast
  from the depth its picture seen from the sun shows, so it shades itself about as its mesh does.
- Water fades in softly where it meets the ground: over its depth, and over its horizontal distance
  from a steep rock face or wall, which was a hard cut. Shore foam rises from the contact with it
  instead of drawing a bright line along it, and what shows through the water joins the dry ground
  with no step.
- The sun's glint on water is a broad, soft path of light, not a scatter of hard-edged little
  plates: the water's roughness grows smoothly with distance, and the sun is spread like a disc.
- Water's screen reflections no longer break into hard-edged patches where neighboring ripples hit
  and miss what is on the screen.
- A waterfall is streaked, see-through water with soft sides: its sides no longer zigzag down the
  fall as one even, cut-out wave, its white water lets the rock behind show, and the foam at its
  foot is thinner between its boils.
- Far trees with cut-out leaves no longer darken as their meshes shrink with distance, nor look
  darker than their impostors: the smaller copies of a cut-out material's base color weigh each
  texel by its alpha, so the black (or any color) round the leaves no longer bleeds into them.
- Far impostor crowns drawn with `msaa` no longer show a fixed stipple: they are dithered for the
  temporal anti-aliasing to soften, as without `msaa`. An impostor's crown is no longer paler than
  its mesh: the sun and the lamps light its averaged leaf normals by how much they agree, as they
  light the leaves themselves.
- Far trees drawn as impostors no longer show pale blotches of sky inside their crowns with fewer
  `impostor_views` than the default 12 (8, 6 or 4, with any `impostor_atlas`, 4096 too). Of the
  three pictures a copy blends, one
  taken from farther round often shows a gap where another shows a leaf, and their mean thinned the
  crown out. Inside a crown, a copy's cover is now lifted toward the most covering of them (each
  counted in full from a third of the weight); at its edges it stays near their mean. This also
  fills the default grid's crowns a little more. Shadows keep the mean.
- A scattered set of one copy shows below ultra quality again: drawing only a share of a set's
  copies always dropped its first one, so a lone rock or tree placed with `Scatter` was never drawn.
  The first copy is now kept at every quality, and many copies keep the same share.
- A waterfall's foam pool no longer shows a straight hard edge where rock or a bank cuts it: it
  fades out softly before what stands in it (found by the physics when the waterfall is made), its
  edge ragged. This costs the shader nothing: a first version that read the depth behind each pool
  pixel made every surface of a scene with water and terrain draw several times slower.
- A scattered set whose impostor starts farther than asked (where its pictures are sharp) no
  longer shows its last, lightest level over the gap: that level moves out as far, keeping the
  length it was given, and the level before it holds till then. A tree whose far level has a few
  leaves no longer looks bare between where its impostor was asked for and where it starts.
- A script that scales an object with a body (`transform.scale =`) now gives it, and the bodies
  under it, colliders of the new size, instead of keeping the ones made when the scene loaded
  and warning once for every such object. A body is made anew only when the scale changes.
- Far trees drawn as impostors are no longer blocky, holey cut-outs: each texel of their pictures
  keeps the share of it the mesh covered, and they are drawn dithered by it (smoothed by temporal
  anti-aliasing, or by the picture's samples with `msaa`), so a far crown is soft, keeps its holes
  and hides as much of the sky as its mesh. Near, their edges stay about a pixel wide.
- A tree cross-fading to its impostor no longer shows a larger, lighter ghost of its crown round
  the mesh: each pixel of an impostor now follows its own ray from the eye (seen in perspective, as
  the mesh is), its pictures' depth is followed in two steps instead of one, and the three pictures
  blended cover no more than one. An impostor also starts no nearer than where a pixel of its
  pictures covers at most two of the screen's, whatever `impostor_from` says: nearer, its crown
  is blurred and rounder than the mesh's, and a cross-fade shows the mesh's leaf tips as pale
  cards round it. A larger `impostor_atlas` lets it start nearer.
- Bloom no longer spreads a bright sky over the dark leaves in front of it as a pale, crown-shaped
  glow (a photographed sky, `sky_image`, is often several times brighter than white, more so
  with auto exposure adapted to shade). The sky glows only from 6 EV above middle grey: the sun's disc still does. The
  threshold also takes the environment's `exposure` into account, and each glow texel gathers
  every pixel under it, so a thin highlight no longer flickers.
- Temporal anti-aliasing no longer smears detail while the camera turns slowly: the frames before,
  read between texels each frame, blurred a little more every frame (a fifth of a striped wall's
  detail was gone). They now count for less (seven tenths) once a pixel moves half a pixel a
  frame; where nothing moves the picture is as before.
- Sunlit ground seen at a low angle no longer shows straight-edged dark bands that come and go as
  the camera turns. Ambient occlusion counted the ground's own gentle rise a step beyond each spot
  as cover, more on the faces the camera looked along, and the sun is dimmed in creases by it. Only
  a surface that rises over the spot's plane at more than about 17° covers it now.
- Contact shadows and ambient occlusion no longer slide while the camera turns or moves without
  temporal anti-aliasing (and wherever the lit pass does not write motion). They are drawn from the
  frame before and were read at the same spot on the screen, so each frame darkened open ground
  beside what cast them, as far off as the camera had turned. They are now read where each point
  was seen that frame. The strip a quick turn brings in at the picture's edge borrows the shade of
  the nearest spot on the last picture's edge, not of the spot it is at now (the dark foot of a
  rock the turn had moved inward).
- A waterfall's sheet no longer ends in square-cut sides and a flat slab at its lip: its sides fray
  into strands over a wider band that wanders in and out down the fall, each side its own way, and
  its crest breaks along its ropes where it starts. A waterfall's basin landing in a river made
  before it takes the river's look (not the falling water's color) and lies 3 cm under its
  surface: the two no longer meet in a hard seam of pale and dark water, nor flicker where they
  overlap.
- The fps template's soldiers face the way their fighter looks: they stood turned around, so they
  ran backwards and fought with their backs to their foes. A new template test checks it.
- `tools/blender/run.sh` fails when its scene builder raises an error, instead of passing with
  the scene half written (Blender ends a script that raised with success unless told otherwise).
- The host no longer drops a player's input command that arrives after a newer one (the network
  delivered them out of order): it takes its place in line. Only repeats, and commands older than
  one already taken or skipped, count as `old` in `Network.input_stats`.
- Characters with clips of their own (animation graphs, `play_on`) no longer slow a scene with many
  animated objects: each is posed through its own nodes' channels, not every channel of every
  scene clip. In a forest scene with 52 clips and 24 characters, posing went from 14 ms a frame
  to under 2 ms.
- Small plants and other small objects no longer pop in as the camera walks toward them: a part
  shrinking toward the smallest size a frame draws fades out through dithered pixels before it is
  left out.
- Glass and leaf cards in front of a waterfall's sheet or foam pool show over it, not behind it: a
  lake's or river's water is drawn before every other see-through thing, and sheets and pools are
  sorted with the rest by distance.
- A game's `tests/` folder is no longer shipped in its builds.
- A relay's, a server's or a hosted game's TLS private key is wiped from memory once it is read:
  its PEM text is read and written past the file streams' buffers and zeroed before it is freed.
- Gray pictures, ground layers' color pictures, and UI and particle pictures whose import settings
  ask for mipmaps get their smaller copies made in linear light, as 8-bit color pictures did: a
  fine light and dark pattern on them no longer darkens from afar.
- An impostor blends its pictures in linear light, not as stored sRGB values: no darker seams
  where two pictures meet.
- Grass blades that shrink away toward a lighter level tell temporal anti-aliasing where they were
  the frame before, so they no longer smear while the camera moves.
- A removed `Grass.field` or `GroundCover.field` lets its blade meshes go at once, not when the
  scene changes.

- Animation keys with cubic-spline interpolation are played along their curve instead of skipped,
  and a node's own glTF `weights` set where its shape keys start.
- A kinematic body a script moves in `fixed_update` (a moving platform) is drawn between its
  steps, as a dynamic body is, and what rides it with it: it no longer moves in jerks at high frame
  rates.
- Hit boxes (`Hitboxes.build`) meet a bone where `Animator#look_at` turned it, as the frame shows
  it, not where the clips put it; and a hit box whose bone is scaled gets a body of its new size
  (keeping the layer and the type a script gave it). A script that turns a head `look_at` aims (a
  nod) turns it on top of the aim.
- The view model writes where it moved from for temporal anti-aliasing: its edges are smoothed as
  the world's are. The lamps' shadows fall on it as they fall on the eye (a lamp behind a wall no
  longer lights it).
- A negative scale (a mirror) can be set in the Inspector (one side or the group's) and with
  `redgem scene set`; a skinned mesh its skeleton mirrors and the copies of a mirrored template
  (`Scatter.place`) are drawn the right way out.
- An object checkpoint restores an object that changed parent since: it goes back under the parent
  it had.
- Foam where water meets rocks and banks no longer draws hard white triangles and straight bands.
  The shore's distance came from the bottom's plane under one pixel, so it jumped from one of the
  ground's or a rock's triangles to the next, and the creases between them were left without foam;
  it now comes from the bottom's plane across a span of about half a meter, and is never less than
  the water is deep. A river's skirt, where it slopes down into its bank, flows the same way as the
  water beside it, so its foam no longer follows its triangles in a saw-tooth. Shore foam is porous
  and fades out where the water meets the ground, instead of being cut off there.
- Far ground and water under trees no longer read as white snow. Far from the eye the camera's
  ambient occlusion cannot see the canopy over a surface, so it was lit by, and water mirrored, the
  whole sky: from about 15 to 45 meters out, a surface in the sun's shadow in daylight now sees a
  fifth of the sky.
- The camera's ambient occlusion no longer cuts creases and banks into a comb of dark square bars
  in a 1920 by 1080 picture (the river showcase's banks showed black ones, which looked like the
  shadows of the grass and shrubs around them). Its picture is half the depth's size, so each of
  its pixels fell between two of the depth's texels, and rounding took the depth from one or the
  other, column by column: the surface it worked out from them came out tilted in some columns,
  and the sun it lets into a crease turned those columns into bars. It now reads the world's
  depth between the four texels around each point, as a flat surface has it there; across an
  edge, and for the view model, it still reads the nearest texel. The plants' shadows were not
  the cause: the bars showed with no plant planted.
- `Water.height_at`, `Water.depth_at` and `Water.under?` find a River's and a Waterfall basin's
  water the moment `River.new` or `Waterfall.new` returns. In a scene that already had water,
  the new surface was only found at the next physics step, so a script asking at once (or a
  splash, a float or the underwater look in the same step) missed it.
- Lit particles (`lit: true`) send back the sun's and the lights' light as a matte surface does
  (their color over pi, as everything else is lit): they were pi times too bright in direct light,
  so white smoke and mist blew out to white.
- A character (`body = "character"`) left standing on a slope it can walk on no longer slides
  slowly down it. Each step, the ground took only the part of gravity that went into the slope
  and let the part along it through: about 0.1 m a second on a 20 degree slope. The ground now
  takes the part along the slope too, so the character stays put. Walking up and down slopes,
  falling, and sliding down slopes too steep to walk on are unchanged.
- With auto exposure, a bright sky seen through a dark forest turned into a white blur. The
  exposure followed the picture's average alone, which the dark trees pull down, so the sky and its
  clouds were shown far past what the tone curve keeps detail in, and bloom spread their glow over
  the leaves. Auto exposure now also measures the brightest twentieth of the picture, and when
  that is more than 2.5 EV brighter than the average it darkens the picture by most of the
  difference. Bloom now glows only from what shows more than 3 EV over middle grey (it started
  at 2.5 EV), so a bright sky no longer veils what is in front of it.
- Sun shadows changed as the camera turned in place. Each shadow cascade was fitted around the
  stretch of the view ahead of the camera, so turning handed a spot of ground from one cascade to
  another (soft to sharp, fine to coarse), and its shadow popped; the far cascades were also drawn
  again every frame of a turn. Each cascade now covers the ground all around the camera, which only
  moving the camera changes, and near its border a point blends into the next cascade instead of
  switching to it at a seam. A cascade's texels are about a third wider than before (at a 60
  degree 16:9 view), and the single map of one cascade reaches 45 m every way instead of about
  70 m ahead.
- Normal maps lit their bumps as dents: their green (up the picture, as glTF and OpenGL lay it)
  was read as down it. Objects' normal maps and ground layers' now light as they do in the
  modeling tools they were made in. On the island's rocks, stumps and logs, the engine's shading
  now follows the reference renders more closely.
- Close-up blade grass (`Grass.field`) no longer looks jagged and shimmers with temporal
  anti-aliasing on. Its blades, thinner than a pixel, were checked as opaque surfaces: as the
  jitter moved a blade on and off a pixel, the pixel's last depth seldom matched, so about one
  grass pixel in thirty threw the frames before away each frame and showed a single sample. A
  blade's sides (all of a thin blade) now count as covering a pixel only in some frames, as a
  cut-out's edge does, and keep their history; the inside of a blade drawn wide is still checked
  as an opaque surface.
- Colors follow the sRGB curve both ways. Color pictures (base color, emission, specular color,
  ground layers, particles) and picked colors (`#rrggbb`, a light's or a glow's color) decode with
  it, as image editors and offline renderers do, and the finished picture is sent to the screen
  with it. Before, both used a plain 2.2 power, which made the darkest picked colors several levels
  too dark. A material's color pictures of 8-bit RGB or RGBA (base color, emission, specular color)
  get their smaller copies made in linear light (on the loading thread when the scene is decoded
  ahead): a fine pattern of dark and light texels seen from afar shows the grey it averages to, not
  a darker one.
- Materials now reflect as their `KHR_materials_specular` and `KHR_materials_ior` say: the
  specular factor (and its map) scales all a dielectric reflects, and the index of refraction and
  the specular color (and its map) set what it reflects head-on. Before, every dielectric reflected
  4 % head-on: smooth leaves exported with no specular showed a grey, bluish sheen of the sky.
- A texture slot reads the UV set its glTF material says (`texCoord`): `TEXCOORD_1` as well as
  `TEXCOORD_0`, for the base color, metallic-roughness, normal, occlusion and emissive maps.
  Before, every map read `TEXCOORD_0`: a bark whose roughness map is laid out on the second set
  showed the wrong part of it. A part keeps its second set only when its material reads it.

## [0.8.1] - 2026-12-06

### Migrating

- Normal maps now show (see Fixed). A game needs no change; one tuned against the flat look may
  want to check its normal maps' strength (glTF `normalTexture.scale`).
- A game whose `game.json` names no `"quality"` no longer starts at `ultra`: it starts at the
  quality picked for the player's graphics card (`high` on most cards of their own). To keep
  `ultra` as the game's start, add `"quality": "ultra"` to `game.json`.
- `fog_color` is now the fog's tint, not its color: the sky and the sun light the fog. A scene
  that set `fog_color` to its horizon's color will see a tinted fog: set it to white (`#ffffff`,
  the default) or a pale tint. A dark `fog_color` makes a dark fog.

### Added

- `Grass.field(..., dry_tips: 0.3)`: green blades dry toward their tips, each up to that share of its
  length turning to `dry_tint`, as meadow grass does in summer. Without it, blades look as before.
- Grass blades the graphics card grows (experimental): `Grass.field("GrassTuft", area: ..., ground: ...,
  spacing: 0.9, blades: 60, length: 0.3..0.8, lods: [[0.5, 2, 18.0]])` lays a patch of blades in
  each cell of a grid over the ground. Each blade is a few triangles the vertex shader shapes from
  the field's look (length, width, lean, curl) and where its patch stands, drawn with one blade of
  the template material's picture. They sway, are lit through, cast shadows and take part in
  temporal anti-aliasing as scattered copies do. Lighter levels draw fewer, wider blades, and
  nothing pops where one takes over: the blades it leaves out shrink away one by one before it, and
  at the field's end all do, as the ground layer takes their color. Blades can grow in arching
  tufts of differing heights, darker at the heart (`tufts:`), with seed stems carrying tinted
  heads that branch into spikelets (`stems:`, `spikelets:`), some dry and each brighter or darker (`dry:`, `brightness:`). A field costs a fraction of the scanned clumps it replaces. See [Grass blades](docs/levels.md#grass-blades-experimental).
- Contact shadows: where something stands within about 0.6 m in the sun's way (a boot on the
  ground, grass at the foot of a rock), the sun is shadowed, as the shadow map is too coarse to
  show. They come with `ambient_occlusion` above 0.
- Skin shading. A material with the custom property `shading = "skin"` lets light wrap past its
  shadow edge, red the farthest, reddens the edges of shadows and creases on it, and shines with
  two soft highlights as weak as skin's (a head-on reflectance of 0.028), its roughness kept
  between 0.3 and 0.7. First-person hands and faces no longer look like plastic.
- The engine finds the graphics card's tier when its window opens: a desktop card with OpenGL 4.3
  or later (compute shaders, and draws whose counts the card writes) is the compute tier; a Mac
  (OpenGL 4.1 at most), a phone (OpenGL ES 3) and older cards are the basic tier. Games choose
  nothing. The tier is the ground for drawing work the card can take over; for now both tiers
  draw the same. The log and `redgem shot` say what draws the frame ("drawn with OpenGL 4.6
  (...), compute tier"). `REDGEM_GPU_TIER=basic` holds a card to the basic tier.
- `redgem shot --from A --look-at B --to C` moves the camera from A to C by the picture, looking
  the same way all along, and says how smooth the frames of that walk or flight were. It gives
  their mean, 99th percentile and worst time, and counts the stalls (frames over twice the mean).
  The slowest are listed with what likely held them up: a shader compiled, a scene streamed in, or
  a texture or a mesh sent to the graphics card.
- `redgem shot --quality low` (or `medium`, `high`, `ultra`, `custom`) draws the picture at that
  quality instead of the game's own, and a shot says how many frames a second its frames fit.
- `redgem shot` tells how many triangles a frame drew, in all and pass by pass, after its mesh
  draws.
- `Scatter.place(..., layer: "grass", cover_from: 40.0)` ends the copies 40 meters away and
  hands over to their ground layer there: past it the layer takes the copies' mean color, measured
  from their mesh as it is seen from afar, and blended in step with their fade. A meadow stays
  green to the horizon instead of ending in bare ground, and the far grass is not drawn.
- Levels of detail made as a game loads: each opaque mesh of 128 triangles or more gets up to
  three lighter copies (about a half, a quarter and a tenth of its triangles), cross-faded like
  other levels. The quality sets where they switch: ultra once a copy looks no more than a
  quarter of a pixel off at 1080p, with shadows and reflections drawing the picture's own levels;
  high a little nearer, with shadows switching a little sooner; medium and low once it looks a pixel off, with shadows and reflections switching at half
  the distance (`level_detail` in a custom quality). Plain objects and `Scatter.place` copies (and
  their `lods`) both use them; levels a model already has are kept, and the made ones only fill
  their gaps, except that a small plant's `lods` mesh keeping more than 60% of the triangles of the
  one before gives way to the lighter made ones. The levels are kept in the user's cache folder
  (`~/.cache/redgem/lods` on Linux), by the mesh's content, so a game loads them instead of making
  them again.

- Temporal upscaling: at `medium` and `low`, the 3D scene is drawn smaller than the window and
  rebuilt at full size from the frames before, with the jittered views and the motion temporal
  anti-aliasing already has. `medium` draws two thirds of the window's sides, `low` half
  (stretched, as it has no temporal anti-aliasing); `ultra` and `high` draw the window's size, as
  before. (At three quarters, `high` ran 8% to 14% faster on the island test scene at 1080p on an
  RTX 4050, but its swaying grass came out softer.) The interface stays at the window's size. A custom quality's `scene_resolution` (0.5 to
  1, also in `Settings.quality_details`) sets it. Textures are read as sharp as at full size.
- `Settings.quality_details` takes `level_detail` too: it was kept in the settings file but
  refused by the script call.

### Changed

- The editor's layout finds you the Agent and the Inspector. An activity rail down the left side
  has Scene, Assets, Changes (with a badge counting the changed files), Agent and Inspect buttons.
  The right panel has two big tabs, Agent (open first, marked NEW until used) and Inspect, the
  chosen one underlined in ruby. Before a conversation the Agent says what it does and offers
  three example prompts that fill its message box, and shows the selected object and scene it
  works on. A one-time callout points at the Agent tab (Got it closes it for good), and the
  Inspector's Ask the Agent button switches to the Agent with the object attached. The title bar
  shows RedGem's ruby mark and wordmark, and the panels are near-black grays around the ruby
  accent.
- The distance fog is lit by the sky and the sun, as the air is. It no longer glows at one fixed
  color: it darkens at dusk, in a dim scene and on a dull day, and its far trees no longer turn
  milky. `fog_color` tints it, white by default, and no longer follows `sky_horizon`.
- Textures are sharper on the ground and on walls seen at a slant: they are filtered sixteen
  times along the slant, up from eight, or as many as the graphics card takes (it no longer logs
  a warning for each texture where it takes fewer).
- Leaves let the sky's light through as well as the sun's (`foliage_translucency`): seen from
  under a canopy they glow green instead of going grey. Light through a leaf takes a deeper,
  more saturated tint than the leaf's color.
- Ambient occlusion darkens only the ambient light (the sky's and the reflections'), as the lit
  surfaces are drawn, instead of the whole finished picture. Sunlit grass and leaves keep their
  light, and fog and haze are no longer darkened. In a crease, the sun is dimmed a little more the
  more slanted it shines in. Auto exposure now sees the occlusion, so a scene with much of it is
  exposed a little brighter.
- The occlusion's blur keeps to one surface, and its normals are of the surface each pixel is on:
  no dark halo spills past an edge.
- Reflections leave out scattered copies whose radius is under a twentieth of their distance: grass
  past a few meters, small plants and rocks farther out. They were most of the reflection's
  triangles and changed next to nothing in the 256-pixel capture. On the island test scene at
  `high`, the reflection pass takes about 3 ms less a frame (11 ms to 7.7 ms where it is costliest).
- The editor's Play draws the game at the quality its own window would use: the one picked for
  the graphics card, or the one `game.json` or the game's scripts (`Settings.quality`) name, with
  its smoothed edges. Before, Play drew everything the level asked for (`ultra`) without them, and a
  heavy level stuttered in the editor though it ran in its window. The edited scene is still drawn
  with all its level asks for.
- The `high` quality draws 2 samples a pixel (`msaa`), not 4: on a dense island scene a frame is
  about 11% faster, and the picture differs from `ultra`'s by 0.03 on average. `ultra` still draws
  what the level asks for; `low` and `medium` are unchanged. A level that turns temporal smoothing
  off shows its edges a little more at `high`.
- A desktop window asks for the newest OpenGL its driver has (4.6, 4.5, 4.4, then 4.3), and for
  3.3 as before when it has none of them. Some drivers gave exactly the 3.3 asked for.
- Until the player chooses a quality, and when `game.json` names none, a game draws at the one
  picked for its graphics card from what the driver says of it (its name, its memory, its OpenGL
  version): `low` or `medium` on a computer's own graphics chip or a phone, `low` on a driver
  drawing without a card (a virtual machine's too); `medium` on a card of its own under 4 GB or
  from before OpenGL 4.0; `high` on the others, and when nothing is known. Before, every game started at `ultra`: on a laptop's RTX 4050
  (6 GB) a dense island scene opened at 6.7 frames a second. The log says what was picked, and
  `Settings.save` keeps a quality only once it was chosen. `redgem shot` without `--quality` draws
  at the card's quality too.

- With `msaa`, the camera's view draws the depth of cut-out surfaces (grass, leaves, a blended
  material's core) first, then lights each pixel once, for the surface in front. Before, every
  layer of grass and leaves behind it was lit too. A dense forest scene draws a frame 7 to 27%
  faster, with the same picture. Cut-out triangles are drawn twice.
- With temporal anti-aliasing, a scattered copy's place the frame before is read from this frame's
  own record (scattered copies stay put), not worked out again from the last frame's. A dense
  forest scene draws a frame 1 to 2% faster, with the same picture.
- With three or four shadow cascades, the ones after the second are kept as they were drawn for
  as long as the camera, the sun and what stands still in them stay where they were: a still view
  draws them once. What moves (a character, a car, particles) is drawn over a copy of them every
  frame, so its shadow is never late. An object is held in them once it has stood still for 30
  frames. Once the camera has moved a quarter of a meter, the next of each is drawn aside a
  quarter of its casters a frame while the kept one is still shown, and takes its place when
  whole: a moving camera no longer makes every other frame slow. Foliage keeps the sway it had
  when they were drawn; in a wind that sways it by two of their texels or more, their next is
  drawn aside all the time, in halves. A turning sun, a new setting or scene, a camera that jumps
  more than a meter and a half, and an object they hold that moves, goes or comes to rest draw
  them again at once. The copies take 32 MB of graphics memory with three cascades, 64 MB with
  four.
- The sun's farther shadow cascades leave out the casters whose shadows fall only where a nearer
  cascade is looked up: the shadow pass draws about a quarter fewer triangles on a dense forest
  scene, with the same picture.
- With temporal anti-aliasing, the lit pass writes where each pixel moved from as it draws, into a
  second color: the opaque objects are no longer drawn a second time for their motion. A dense
  forest scene draws about a quarter fewer triangles a frame. With `msaa`, each pixel takes the
  motion of its nearest sample. OpenGL ES with `msaa` keeps the second draw.
- A played scene's meshes are welded as it loads: corners at the same place, with the same
  texture coordinates, color, skin and shape keys, whose normals turn less than 15 degrees from
  their mean and the first of them become one, with that mean normal (hard edges stay sharp). The
  triangles are then ordered so that the graphics card reuses the corners it just shaded (blended
  and water surfaces keep their order). A file that gives each triangle its own corners, as many
  grass and plant models do, is shaded about three times fewer corners: a dense forest scene draws
  a frame about a sixth faster, with the same picture.
- A cell of scattered copies (grass, plants) that is near enough to draw leaves out the copies on
  its far side that look too small to see from there, as single objects are left out. The
  reflections draw about a sixth fewer triangles on a dense forest scene, and a frame is 2 to 3%
  faster, with the same picture.
- The lit shader finds where a direction falls on the surroundings' picture with short
  polynomials in place of the built-in arc tangent and arc sine (off by less than a sixtieth of a
  degree): a dense forest scene draws a frame 2 to 3% faster, with the same picture.

### Fixed

- A quick look down from a tree's crown no longer lays hard-edged dark rectangles on the ground for
  a frame: the wide strip the turn brought in took the ambient occlusion and contact shadows of
  what was at its spot of the last picture (the leaves and branches, deep in shade). It now takes
  them only from a surface as far from the eye, and none otherwise.
- The strip a turn of the camera brings in at the picture's edge no longer flashes bright for a
  frame with temporal anti-aliasing on: it was left with no ambient occlusion and no contact
  shadows (it was not on the last frame's picture they are read from), so looking around grass
  flickered along the edge. It now takes the shade at its spot of that picture.
- A character stops walking when the behaviour that last told it to walk fails (and is disabled):
  `character.move` is kept until set again, so a hero whose script stopped running went on walking
  the last way it was told.
- Playing in the editor, a first-person view no longer jumps when the Scene view gets the focus: the
  mouse moves the game only while the view has the focus, the jump of the pointer to the window's
  middle as the game captures it is no motion, and the click that gives the view the focus is not
  the game's (it no longer fires a gun).
- Leaves and grass speckle less with temporal anti-aliasing. Where a leaf's edge lay over another
  layer of leaves, the frames before were thrown away, and that pixel showed one raw sample: a
  bright or dark dot. Those pixels now keep the frames before, held to the colors around them.
  On the island's views the dots drop by about half (a quarter over water).
- Normal maps bend the light again. The tangent frame built from a pixel's derivatives was
  floored far above its usual size, so almost every normal map lit its surface as a flat one.
  Bumps, grooves, folds in cloth and grain in leather now show. A surface whose UV does not change
  across a pixel keeps its own normal.

## [0.8.0] - 2026-12-03

### Migrating

- The network protocol is version 4: machines of 0.7.0 or older cannot join a game of this
  release, nor it theirs. Games need no change.
- The AppImage is now `RedGem-x86_64.AppImage` (it was `redgem-linux-x86_64.AppImage`), as the
  AppImage catalog asks. Update links and scripts that download it by name. The other downloads keep
  their names. Games need no change.
- A dedicated server started without `--max-players` now holds the game's `network.max_players`
  (16 unless the game sets it) in each room; it held 8. Pass `--max-players 8` to keep rooms of 8.
- `redgem shot` now exits non-zero when the graphics card runs out of memory (it warned and exited
  0). Scripts that run it see a failure there.

### Added

- **What a frame costs, pass by pass.** `redgem shot` adds a line with the graphics card's time per
  frame and per pass (shadows, reflection, surfaces, motion, see-through, particles, temporal
  smoothing, ambient occlusion, post), the program's time sending them, and the mesh draws: the
  mean of up to 60 frames before the picture. The statistics overlay shows the same for the last
  frame, in place of its three coarse passes.
- **Poses and input commands go over UDP.** In a game hosted directly, `NetworkSync`'s poses and
  `Network.input`'s commands (and their acks) also travel over UDP, encrypted with keys the host
  gives over the connection, so a lost packet no longer holds up the ones after it. Each packet
  repeats a player's three newest commands; a pose older than one shown is dropped. Where UDP does
  not get through, the game goes on over TCP as before. The host's port is forwarded for UDP as
  well as TCP. In a room on a relay, they go through the relay over UDP on its own port number
  (open UDP 7778 as well as TCP), beside its STUN answers. A dedicated server still uses TCP for
  everything. The protocol
  is now version 5: machines of an older version are turned away.

- **Prediction** (experimental). `PredictedCharacter` moves a player's own character at once on
  its machine, from the same input commands the host moves it by (`NetworkSync`
  `authority: :host`). When the host's pose comes, it puts the character where the host had it,
  replays the commands the host had not applied yet, and smooths a difference out over 0.1 s (or
  jumps over one past 0.5 m). `corrections` and `snaps` count them. `Network.spawn(..., authority:
  :host)` now gives the owner's machine a body too.
- **A character's moves gone over again** (experimental). `CharacterController#state` gives
  `{position:, velocity:, grounded:}`, and `state=` puts the character back there.
  `simulate(seconds)` steps that one character alone, with nothing it meets pushed and no contact
  told. This is what prediction replays a player's moves with.
- **A sky made of air.** The environment's new `atmosphere` (on by default) draws the sky from how
  sunlight scatters in the air: blue overhead, pale and hazy at the horizon, orange at sunset,
  with the sun's disc. The sun's light is reddened as it crosses the air, surfaces are lit by that
  sky (worked out again on another thread when the sun moves), and far things fade into it
  (`atmosphere_haze`, `aerial_perspective`). With a `sky_image`, the picture draws the sky and
  lights the scene, and the air still hazes far things. A layer of clouds lit by the sun, whose
  shadows drift over the ground, is there when asked for (`clouds`, `cloud_height`; none by
  default).
- Sky pictures are kept up to 8192 pixels across at high quality (an 8K sky), 4096 before.
- **Property words are checked.** `scene_edit` and `redgem scene set` check the properties the
  engine reads (`prop.body`, `prop.mass`, `prop.joint_damping`, `prop.tint`...) and refuse a wrong
  value with what the property takes, instead of leaving it for the game to read as a default.
  An environment object's settings are checked as the `environment` tool checks them. The docs
  list every property word, the ones the editor writes too.

- **Agents ask how things move.** MCP's `game_query` takes four more actions on the playing game:
  `path` (the walkable way between two points, with its length, or the nearest walkable points
  when there is none), `navigation` (the grid's size, cells and bake time, and its settings),
  `animation` (the scene's clips, and what a character plays now) and `physics` (the bodies by
  type, those asleep, and the scene's joints).
- **Agents change materials.** MCP's new `material` tool lists the scene's materials, with how many
  objects show each one, their fields and their pictures. It sets a material's color, opacity,
  metallic, roughness, emission and its strength, blending, sides, coat and texture slots, all
  checked first and as one undo step in a live editor. A material's blending (`alpha_mode`,
  `alpha_cutoff`) and sides (`double_sided`) are now saved from what the editor holds.

- **A full game says why.** A guest turned away from a game with no place left now hears why,
  through `Network.on_fail`: "the game is full: no place is left of the 16 it has", in the
  language of the machine that turned it away. A host, a relay and a dedicated server all say it
  before they hang up. A dedicated server whose rooms are all full says the server is full (with
  one room, that the game is). MCP's `game_net` shows the reason, and its dedicated server opens
  one room, for the guests to play together.
- **Agents test multiplayer.** MCP's new `game_net` tool plays the saved game as a host and up to
  seven guests at once, over this computer's own network, with lag on each guest's link. A
  dedicated server can host in place of a player. It says which machines are in the game, what
  their links carried, the server's rooms and frame times, and when the lag takes a guest past
  `network.max_rewind_ms`. `print` and `assert` read every machine.
- **Input commands** (experimental). `Network.input(command)` numbers what the player asked for
  in each fixed step and sends it to the host. There, `Network.take_input(peer)` gives the
  commands in order and acks them; `Network.input_acked` and `Network.pending_inputs` tell the
  player's machine what is still to replay. The host keeps half a second of steps for a machine,
  skips the oldest when more than 3 wait, refuses commands over 512 bytes, and counts what it
  dropped (`Network.input_stats`, and `inputs_dropped` per room in a dedicated server's status).
- **Characters the host moves** (experimental). `add_component(NetworkSync, authority: :host)`:
  the host moves a player's object from that player's input commands, and every machine follows
  the host's poses. Each pose carries the number of the owner's last command the host applied
  (`NetworkSync#acked_input`). `NetworkSync#moves?` says whether this machine is the one moving it.
  `Network.spawn(..., authority: :host)` spawns such an object, with its physics on the host.
- **A cap on the size of a game's textures, and textures compressed by the driver** (experimental).
  `game.json`'s `"textures": {"max_size": 2048}` scales down every texture of a scene, those inside
  `.glb` models included, as it loads. `"compression": "driver"` has the graphics driver compress
  them (BC1 without alpha, BC3 with it) as they go to the card. Both are off unless given.
- **Save a game to GitHub from the editor, without knowing Git.** The new Changes panel sets the
  game's folder up as a repository (a `.gitignore` for build output and recovery files, Git LFS for
  models, pictures and sounds, a first version), publishes it to a new GitHub repository (private by
  default; the sign-in is a code confirmed on GitHub), lists what changed, saves versions and
  pushes them, gets others' changes, restores a file as an earlier version had it, and settles a
  conflict on a binary file with Keep mine or Keep theirs. It uses the system's `git` and
  `git-lfs`, and says how to install them when they are missing. The MCP tools `vcs_status`,
  `vcs_history` and `vcs_commit` do the same for coding assistants. See
  [Saving your game to GitHub](docs/version-control.md).
- **Obfuscated game archives.** A build's `game.rgpak` is mixed with the game's key, so an archive
  tool or a hex viewer sees noise instead of the game's models, pictures, sounds and scripts. This
  keeps casual extraction out, as store and asset licences ask of a shipped game. It is
  obfuscation, not encryption: the key is in the archive. The first packed build keeps the key in
  the game's folder (`.archive_key`, never shipped), and a file that did not change keeps the same
  bytes from one build to the next, so store delta patches stay small. `"pack_files": false` in
  `game.json` makes a game's builds loose, as `--loose` does for one build; any other value than
  true or false is an error of `redgem check`.
- **Agents read crash reports and record videos.** MCP's new `crash_reports` tool lists and reads
  the reports a built game wrote when it crashed, and symbolizes one, as `redgem symbolize`
  does. The new `game_record` tool plays the saved game into a video next to it, as
  `redgem <game> --record` does.
- **Agents change a level's look.** MCP's new `environment` tool lists every sky, fog, light and
  effect setting of a scene with its value or default, and sets them, each checked for its kind
  and range, as one undo step in the editor. It covers the height fog (`fog_density`,
  `fog_height`, `fog_falloff`, `fog_sun_scatter`) and `haze`. `game_shot` takes `from` and
  `look_at` to see a level from any point, as `redgem shot --from x,y,z --look-at x,y,z` does.
- Voice input in the editor's Agent panel. Click the microphone beside the message box, or hold
  Ctrl+Space, and speak: the text goes into the box at the cursor, unsent, so you can edit it.
  Esc drops a recording. Speech is turned into text on your own computer, offline, with
  whisper.cpp (a pinned dependency, editor builds only); the audio stays in memory and is never
  sent anywhere. The language is detected by itself (Portuguese, English and many more), or set in
  the panel's settings. The speech model is not in the download: the first time you dictate, the
  panel offers it (190 MB, or 60 MB for the faster one), downloads it into your RedGem data
  folder with a progress bar, and checks its SHA-256. The settings can remove it. See
  [Voice input](docs/assistants.md#voice-input).
- **How much graphics memory a game uses.** `redgem shot` ends with a line such as `graphics
  memory: 2310 of 6141 MB used`, and the statistics overlay shows the same line under the graphics
  card's passes. NVIDIA's drivers tell used and total, AMD's what is free, the others nothing.

- **Fog that lies low, fog lit by the sun, and haze far away** (experimental). The environment's
  `fog_height` and `fog_falloff` make fog that is `fog_density` thick at a height and thins going
  up: a valley holds mist that the hills rise out of. `fog_sun_scatter` lets the fog glow looking
  toward the sun. `haze` is the thin air of long distances: far hills turn pale and blue. All are 0
  unless given, so scenes look as before.
- **Lag compensation** (experimental). The host stamps the poses it passes on with its network
  clock (`Network.time`); a guest's `Network.view_time` is the time it shows the others at, and
  every message it sends carries it, so a host's `Network.on` handler gets it as a third argument.
  `Physics.rewind(view_time) { Physics.raycast(...) }` puts every `NetworkSync` object and the
  bodies under it (hit boxes posed on their bones too) where the shooter saw them, runs the
  block, and puts them back. It never goes past now, nor further back than `game.json`'s
  `"network": {"max_rewind_ms": 350}` (up to 1000; `Physics.max_rewind`). The default leaves
  room for a 100 ms round trip, which puts a guest's view about 210 ms behind the host.
- **Baking a model from the command line.** `redgem assets <game> --bake models/oak.glb
  [--out file.glb] [--replace] [field=value...]` applies the model's import settings and makes its levels of
  detail outside the editor, the same levels an import makes, and writes them as a GLB of its own
  (`prefabs/oak.glb` unless `--out` says; an existing file only with `--replace`). Fields on the
  line change the settings for that bake only.
- **Profile a run with no window.** `redgem run --profile` times each frame and samples the
  scripts, then lists each phase's mean and largest time and the 10 script methods most often
  running their own code. MCP's `game_run` takes `profile: true`, and `game_check` takes
  `run_tests: true` to run the game's tests, as `redgem check --run-tests` does.
- **The Inspector's Prefab card.** A prefab placement shows its file and every field it
  overrides. Each field has a revert button, and the card has Revert all, Apply to prefab and
  Unpack (the last two ask first). Each is one undo step. `prefab_file` and `prefab_overrides` no
  longer show as raw properties.
- **Rooms of up to 64 machines.** A game sets how many machines a room holds with
  `"network": {"max_players": 32}` in `game.json` (2 to 63, 16 by default). A hosted game, a
  relay room and a dedicated server's rooms all take it. A machine sends what it has to say once a
  frame, in one write, instead of one write per message. Experimental.
- The AppImage updates itself with AppImageUpdate. It carries update information for this
  repository's latest release, and each release has its `RedGem-x86_64.AppImage.zsync` beside it.
  The release checks refuse an AppImage without that information, and a `.zsync` made of another
  AppImage.

### Changed

- **The view model lies in the world's shade.** A first-person weapon and arms take the sun's
  shadow where the eye is: under a tree or a roof they are shaded as the world around them, not lit
  as if pasted on. The world's nearest point and spot lights light them too, so they match a lamp-lit
  room. The fill light from the eye still keeps them readable in the dark.
- **Tone curves that keep hues** (experimental). `tone_mapping = "filmic"` takes the curve by each
  pixel's brightest channel and scales the others with it, then pales highlights toward white, as
  film does: sunlit greens stay green instead of sliding to yellow-lime, as they do through the
  standard curve (still the default). `tone_mapping = "agx"` picks AgX, flatter and paler. Middle
  grey comes out alike through all three. `contrast` and `saturation` now grade the scene's light
  before any curve, contrast around middle grey: a scene that set them may want them nearer 1.

- **Which prefab pieces take decals, said plainly.** The docs said prefabs take no decals. Only
  templates (`prefab = true` objects, never drawn) take none: pieces placed from prefab files and
  copies made by `Scene.spawn` or `Scene.spawn_prefab` take bullet holes like any object, and carry
  them as they move. Tests now hold this. A shot marks what its raycast hits, so a piece needs a
  collider to be marked; scattered copies take none.
- **A level's navigation grid bakes over its loading frames.** `Game.load_scene_async` used to
  bake a game's navigation grid in the frame the new scene took over, a long hitch on a big level.
  It now bakes it a share at a time, within the loading frames' budget, after the bodies and
  before the uploads; the scene starts with its grid ready. The log says how many frames the bake
  took. `Game.load_scene` and offline fixed-step runs still bake at once.

- **Which prefab pieces take decals, said plainly.** The docs said prefabs take no decals. Only
  templates (`prefab = true` objects, never drawn) take none: pieces placed from prefab files and
  copies made by `Scene.spawn` or `Scene.spawn_prefab` take bullet holes like any object, and carry
  them as they move. Tests now hold this. A shot marks what its raycast hits, so a piece needs a
  collider to be marked; scattered copies take none.
- **A level's navigation grid bakes over its loading frames.** `Game.load_scene_async` used to
  bake a game's navigation grid in the frame the new scene took over, a long hitch on a big level.
  It now bakes it a share at a time, within the loading frames' budget, after the bodies and
  before the uploads; the scene starts with its grid ready. The log says how many frames the bake
  took. `Game.load_scene` and offline fixed-step runs still bake at once.
- A dedicated server's `--max-players` is the game's `network.max_players` (16) unless given, and
  may be up to 63 (it was 8, up to 15).
- The README starts with a heading that names the engine, and its Quick start says what the Agent
  panel needs (Node.js 18 or newer, with npm and npx).

### Fixed

- **No more dark streaks on deep water.** Ambient occlusion was worked out from the depth of the
  bottom under the water, so the creases of a bottom you cannot see showed as soft dark bands on
  the surface. Water now keeps its own depth: ambient occlusion, and whatever else reads the depth
  after it, sees the surface.
- **A graphics card that runs out of memory no longer fails silently.** It drops what it cannot hold,
  and frames come out black, as noise, or with missing textures. The game now logs an error the
  first time the card reports it, and `redgem shot` fails with a non-zero exit, as it also does when
  its picture comes back see-through over much of it. Before, the shot warned and exited 0.

- **No more dark streaks on deep water.** Ambient occlusion was worked out from the depth of the
  bottom under the water, so the creases of a bottom you cannot see showed as soft dark bands on
  the surface. Water now keeps its own depth: ambient occlusion, and whatever else reads the depth
  after it, sees the surface.
- **A graphics card that runs out of memory no longer fails silently.** It drops what it cannot hold,
  and frames come out black, as noise, or with missing textures. The game now logs an error the
  first time the card reports it, and `redgem shot` fails with a non-zero exit, as it also does when
  its picture comes back see-through over much of it. Before, the shot warned and exited 0.
- The Agent panel now finds Node.js (and `npx`) for an editor started from a desktop launcher or an
  AppImage. On Linux and macOS, a program not on the editor's PATH is also looked for on the login
  shell's PATH, and in the folders of nvm, asdf, Volta, fnm, npm and Homebrew. The agent then runs
  with that folder on its PATH. When Node.js is missing, the panel says that it is needed, how to
  install it on Ubuntu or Debian, and that a full command path can be set in the agent's settings.
  The docs list the steps the panel needs.

## [0.7.0] - 2026-11-22

### Migrating

Games made with 0.6.1 need no change: their scenes, saves and scripts keep working, and the
network protocol is the same.

### Added

- **Pose preview in the editor.** The Inspector's new Pose preview card picks a clip that moves the
  selected model and a time in it, and the Scene view shows the model posed that far into the clip
  without running the game. The scene keeps its rest pose: saves and undo never see the preview,
  and selecting another object or pressing Play brings the model back to rest. See
  [Pose preview](docs/editor.md#pose-preview).
- **Agents change import settings.** MCP's new `import_settings` tool lists and sets an asset's
  import settings, as `redgem assets --settings` does. With an editor connected, `apply` imports a
  model again wherever the open scene holds it, one undo step an object.
- **Agents paint terrains.** MCP's new `terrain` tool reads and writes a terrain's layers file
  (terrains/<name>.json: its ground layers and the rules that paint them), refusing one the game
  could not read, and paints an object's layers by those rules as `redgem scene paint` does.
- **Agents change prefab placements.** MCP's new `scene_prefab` tool lists a placement's
  overrides and overrides fields of its inherited parts, reverts them, applies them to the prefab
  file or unpacks the placement, as `redgem scene override` and the Inspector do. In a live editor
  each change is one undo step.
- **Hit boxes on animated characters** (experimental). `Hitboxes.build(character, { "Head" =>
  { region: :head, size: 0.25 }, ... }, layer: "hitbox")` makes a kinematic box, capsule or sphere
  under each named bone, kept where the bone is in every frame (a ray cast by a script meets the
  pose of that frame), on a dedicated server too. `Hitboxes.region(hit)` says which part of the body
  a raycast met.
- **Grass grows on the grass layer (experimental).** `Scatter.place(..., ground: island, layer: "grass",
  least: 0.5)` places copies only where that ground layer's painted weight is at least `least`: no
  grass on the painted roads, trees only on the forest floor. Games with no ground layers need no
  change.

- **Decals: bullet holes and other marks** (experimental). `Decals.place(hit)`, or
  `Decals.place(point, normal, size:, image:, color:, alpha:, spin:)`, projects a mark onto the
  meshes and terrain under it, straight from a raycast hit. A mark darkens what it lies on, so it
  takes the surface's light and shade; without an image it is a soft round spot. It stays on the
  object it fell on as that moves. Marks are kept up to `Decals.limit` (256 unless set): past it the
  oldest goes. They are local looks: never sent over the network, and none on a dedicated server.
  A mark is cut only from the triangles near it: the triangles of dense meshes are sorted as the
  scene loads, so a mark on a 130 000-triangle terrain costs a few microseconds, fit for automatic
  fire.
- **Import settings for models, textures and sounds.** A sidecar next to an asset
  (`models/oak.glb.import.json`) sets a model's scale, up axis, colliders and picture
  extraction, a texture's color space, normal map flag, largest size and mipmaps, and a sound's
  streaming, loop, volume and stereo in 3D. The Inspector edits them for the file clicked in the
  Project panel, and applying a model's settings imports it again in the open scene.
  `redgem assets <game> --settings <asset> [field=value...]` shows and sets them. Experimental.
  See [Import settings](docs/import-settings.md).
- **Levels of detail made on import.** A model's import settings (`lod_levels`, `lod_ratio`,
  `lod_screen_size`, `lod_fade`) make lighter copies of each of its meshes with meshoptimizer when
  the editor imports it. The game draws one level at a time by how big the mesh looks on screen,
  and two levels cross-fade with a dither near each switch. The editor log and the Inspector's
  mesh card show the triangles of each level. Experimental. See
  [Levels of detail](docs/import-settings.md#levels-of-detail).
- **Agents build the game.** MCP's new `build` tool makes a standalone game for Linux, Windows,
  Android (an APK or an App Bundle) or the Mac, as the editor's Build menu does, on a thread of its
  own: `start` returns at once and `status` (with `wait`) says the step, then what it made or why
  not. Its log reaches `events`.
- **A large world raises its prefab budgets.** `"prefab_budget_mb": {"source": 1024, "decoded": 2048}`
  in `game.json` lets a scene's prefab files take more than 256 MiB as read and 512 MiB decoded, up
  to a scene's own 4096 MiB. When a scene's prefabs pass a budget, the error (and `redgem check`)
  names the one to raise. A big level split into prefabs could not load before.

- **Prefab overrides can be reverted, applied to the prefab file, or unpacked.**
  `redgem scene overrides`, `override`, `revert`, `apply` and `unpack` list and change a prefab
  placement's overrides from the command line, each change one undo step in the editor's
  document. Apply writes them into the file for every placement; unpack turns the placement into
  plain objects. See [prefab overrides](docs/prefabs.md#revert-apply-and-unpack).

- **Agents change the whole game, not only its scenes.** MCP's new `project` tool reads and
  writes `game.json` (`set_settings` merges changes, input and the menu theme included), the locales' texts, and the
  dialogues, quests and items, and lists and makes scenes and new games from a template. Each
  write is checked as `redgem check` checks the game, and refused, the file kept, when it brings a
  new problem. `--read-only` keeps its reading actions. The editor tool gains `open_scene` (with
  `discard: true` to drop unsaved edits) and `save_as`.
- **A prefab instance can change the parts it inherits.** A placement's `prefab_overrides`
  property records, per inherited part, its position, rotation or scale, properties set or
  dropped, its light or camera, or that the part is removed. A child added under the placement
  can hang from an inherited part with `prefab_parent`. Editing the prefab file updates every
  instance except the fields it overrides, also inside nested prefabs. See
  [prefab overrides](docs/prefabs.md#overrides).

- **Terrains have ground layers (experimental).** An object with `terrain_layers = "island"` takes
  up to eight ground materials from the game's `terrains/island.json`, each with its color, normal,
  roughness, occlusion and height pictures, and their weights from a splat map saved beside it as
  `terrains/island.splat0.png` (and `.splat1.png` past four layers). The map has its own resolution,
  1024 texels across by default, whatever the mesh's vertices. A dedicated server reads the weights
  alone.
- **Ground layers are drawn, blended (experimental).** Layers meet by weight or, with `sharpness`,
  by height: sand fills the cracks between rocks. Each layer has its own `tiling`, large patches of
  `variation`, and can break up its repeats (`stochastic`) or project along three axes on cliffs
  (`triplanar`). A scene without a layered terrain draws as before, with no extra cost.
- **Ground layers painted by rules (experimental).** A layers file's `"rules"` paint each layer by
  height, slope and noise, with soft edges: `redgem scene paint <game> <object>` writes the
  weights, and `Terrain.paint_by_rules` repaints them while the game runs.
  `Terrain.layer_at(ground, position)` and `Terrain.weights_at` say which ground is under a point
  (footsteps).
- **Ground layers painted by hand in the editor (experimental).** The editor draws a terrain's
  ground layers, and its Paint brush paints the chosen layer into the weights, with a strength and
  a soft falloff. Each stroke is one undo step; Save writes the weights beside the layers file, and
  Play shows them. See [painting ground layers by hand](docs/levels.md#painting-ground-layers-by-hand-experimental).
- **A scene's look changes while the game runs.** `Environment[:sky_intensity] = 0.2`,
  `Environment.set(sky_image: "night_sky", fog_color: [20, 26, 40])`: a script changes the sky,
  fog, light and effects of the environment object, and the next frame shows them. A day that
  turns to night needed a scene of its own for every hour.
- **Menu and interface themes (experimental).** A game gives its menus its own look in
  game.json's `"menu": {"theme": {...}, "screens": {...}}`, or from a script with `UI.theme=`,
  `GameMenu.theme=` and `screen.theme=`. A theme sets the fonts (body and heading), sizes, colors
  (text, buttons in each state, border, focus ring, accent, the shade or none), buttons (radius,
  border, padding, width, a 9-slice skin, an icon per option), the layout (align, top, gap,
  margins, where the heading goes), the title's background (the scene, a color, a gradient, a
  picture that fits or covers, or the live scene blurred, with a camera path), a logo and a
  footer, a fade or slide between screens, and sounds and music through the audio groups. A game
  that sets no theme looks as before. `on_draw_button { |label, box, state| }` and
  `on_draw_background` let a game draw the buttons or the background itself, on the menu or one
  screen. An option can have an `id:` and an `enabled:` lookup (grayed while it is false). The
  settings rows, the controls cells and the journal take the theme too. `redgem check` names an
  unknown theme key, a wrong value, and a font or picture the game does not have. New calls:
  `UI.gradient`, `UI.image(part:, tint:)`, `UI.image_size`, `UI.draw_button`, `UI.shifted` and
  `Camera.backdrop_blur`. `GameMenu.open?` lets a game's HUD hide while a menu is open. The
  platformer template has a theme of its own: a logo, a footer, and the level seen through a blur
  as the camera flies over it, with its HUD hidden behind the menus. The manual's gameplay page has
  "Giving the menu your game's look".
- **Agents edit objects as the Inspector and the GameObject menu do.** MCP `scene_edit` gains
  `duplicate` (copies with their children), `group` (a new parent, keeping where the objects are)
  and `objects`, so one call sets, copies or removes several objects as one undo step. `add` takes
  a `kind` (cube, sphere, plane, cylinder, capsule, sun, point_light, spot_light, camera, terrain,
  environment) and, in the live editor too, `from` to copy an object. `redgem scene set` and
  `scene_edit` change lights and cameras: `light=spot`, `light_color=#ffcc88`, `light_intensity`,
  `light_range`, `camera_fov`, `camera_near` and `camera_far`. The editor tool's `select` takes
  `objects`. An agent could place only empty objects live and edit one object a call.
- **A game's tick rate.** `game.json`'s `"tick_hz"` (30 to 128, 60 by default) sets how many
  fixed steps the game takes a second: the physics, `fixed_update` and `Time.fixed_delta` follow
  it, and so do the tools that play a step a frame (`redgem run`, `redgem shot`, `redgem-test`,
  the editor's Step, the MCP game tools). A game without it plays as before. `redgem check`
  refuses a number out of bounds. A competitive shooter needs a 64 or 128 Hz step; RedGem had a
  fixed 60.
- **Characters crouch: `character.resize(height:, radius:)`** (experimental). It makes a
  character's collider an upright capsule of that size, with its feet where they were. Growing
  into something is refused: standing up under a low ceiling returns false and changes nothing,
  so a crouching player stays crouched until there is room. Call it in `fixed_update`. A
  character's shape was fixed when it was made, so a crouch could only lower the camera.
- **The host can put a player's object anywhere, with no movement violation.**
  `Network.teleport(object, position)` (experimental) is for a respawn, a spawn point, or a level's
  entry. It moves the object on every machine, its owner's included, and the host checks its
  moves from there. The owner's poses from before it heard are not used.

- **Materials glow from scripts.** `Material.set_emission("window_glass", [255, 190, 120],
  strength: 4.0)` lights every material of that name, in every object, spawned copies and later
  scenes too, until `Material.reset_emission`. A village's windows could not light up at night.
- **A first-person weapon: the view model** (experimental). `view_model = true` on an object
  (in the Inspector, or `weapon.view_model = true`) draws it, and everything under it, after the
  world, in front of all of it: pressed against a wall, the weapon no longer goes into it. It has a
  field of view of its own (`Camera.view_model_fov`, 50 degrees unless set), apart from
  `Camera.fov`. It is lit by the sun without the world's shadows and by a fill light from the eye,
  so it reads indoors; it casts no shadow on the world, and no frustum culls it. A muzzle socket
  is an object under the weapon: a flash mesh there is drawn with it, and
  `Camera.from_view_model(point)` says where the socket shows in the world, where particles and
  tracers start. The editor's own view draws the weapon where it stands.
- **Recorded videos have the game's sound.** `redgem <game> --record out.mp4` now puts the game's
  mix in the video as AAC. It is mixed by the engine's own mixer, not taken from the sound card,
  in step with the fixed-step frames: exactly 48000/fps samples a frame, with the fraction carried
  over, so the sound never drifts. Positional sounds, music, effects, ducking, Doppler and occlusion
  are all in it. `--record-audio off` records the pictures alone.
- **A camera follows where a body is drawn.** `transform.render_position` and
  `render_rotation` (experimental) say where an object is drawn this frame, between its body's
  last two steps; `Camera.follow` and `Camera.orbit` follow it, so at 240 fps a following camera
  moves as evenly as its target. A system test plays at a frame rate of its own with
  `t.frame_rate = 240`.
- **Bodies are drawn between physics steps.** A game drawn more often than it ticks draws its
  dynamic bodies, characters and vehicles (and what rides on them, a camera parented to a
  character included) between their last two steps, as far as the frame is into the next one, so
  at 144 or 240 fps they move smoothly instead of in 60 Hz steps. Scripts still read the physics
  pose. Runs that take a step a frame (tests, `redgem run`, `redgem shot`) draw as before.
- **A game's send rate.** `game.json`'s `"network": {"send_hz": N}` (1 to 128, 20 by default)
  sets how many poses a second `NetworkSync` sends of an object, and an object's own `send_hz:`
  setting overrides it (`Network.send_hz`, `NetworkSync#send_hz`, experimental). The watchers'
  interpolation expects poses at that rate. A `"network"` object also says the game plays
  online. An owner no longer loses the part of a frame past its send time, so its rate is the
  one asked for whatever the frame rate.
- **A dedicated server keeps to the game's tick.** `redgem-server` takes its lobby's turns and
  its rooms' frames at the game's `tick_hz`, and its status budget (`frame_ms.budget`, the
  status line's "of N ms") is a step of it. The start line says the rate.
- **The host says why it lets a machine go.** A machine let go for too many moves the host did
  not believe (movement validation), a flood of bytes or messages, a message that is not the
  game's, silence, not taking what it is sent, `Network.dismiss`, or a held place that ran out is
  named in a warning in the host's log, and the host's `Network.on_leave { |peer, why| }` gets the
  reason (nil for a machine that left by itself, and on the other machines). A
  load test lost a player on a dedicated server with nothing in the log to say why.
- **`redgem-test --wait-limit <seconds>`.** A system test may wait for other programs
  (`t.wait_for`) longer than five minutes in all, up to a day: a load test whose bots play for
  five minutes and more on a dedicated server ran out of waits before the end. The limit is in
  real seconds, measured by the clock: frames that run slow on a busy machine count for the time
  they take.
- **A quest journal and objective markers.** The pause menu of a game with quest files has a
  Journal page: the quests under way, each with the text of its stage and its objectives (a filled
  box once done), then the quests completed. Its lines scroll and take the focus, so the keyboard,
  a gamepad, the mouse and taps all work it; picking a quest tracks it (`Quests.track`,
  `Quests.tracked`). This machine's `QuestTracker` shows where the tracked quest's objectives happen:
  a marker over each place the camera sees, with the meters to it, and a pointer at the edge of the
  screen toward one it does not, behind the camera too. The places are those a `go_to`, `talk_to`
  or `deliver` names. `QuestMarkers` (experimental) turns them off, restyles them, says where any
  objective happens, or draws them as the game wants. In a game played together each player sees
  the party's quests (the host's) and tracks their own. `GameMenu`'s setting `journal: false`
  leaves the page out.
- **A manual page for the `multiplayer-levels` template**, "A game of levels played together":
  what it plays like, its scripts, its levels, playing together, its save and its tests. The
  first-game, command-line and testing pages and the README list the template.
- **A `multiplayer-levels` template**: `redgem new my_game --template multiplayer-levels` makes a
  game of two levels played together. The title screen offers Play (alone, from the save) and Play
  together: host a game, join one by its address, or join the game's dedicated server. Each
  player's hero starts on a spawn point of its own, and a door takes the whole party to the other
  level. A guide (an NPC with a short dialogue) gives a quest that goes through both levels. The
  host keeps the save (the level and the quest), which lasts across each change of level. It is
  built from the editor's primitives only, and each part is a small script of its own. Its own
  tests play the quest alone; the engine's tests play it with two players, hosted and on a
  dedicated server. The project hub shows it with an icon of its own.
- **Doppler effect**: `Audio.play_at(..., velocity:)`, `Audio.move(id, position, velocity)` and
  `Audio.listener(position, forward, up, velocity)` give the sounds and the ears a velocity, and a
  positional sound plays higher coming nearer and lower going away. `Audio.doppler = scale` makes
  it stronger or turns it off (0 to 10, 1 by default).
- **NPC gizmos in the Scene view**: for the selected objects, an Interactable's range and prompt, a
  Perception's sight cone and hearing ring, a Schedule's plan, and the path and destination of a
  NavAgent. While editing they come from the objects' properties; during Play and Pause, from the
  parts the scripts gave them. **View > NPC gizmos** turns them off.
- **File > Check Game** in the editor: what `redgem check` finds goes to the Console, each error
  and warning a line, then the summary. An error at a script's line links to it.
- **Story panel** in the editor: steps through a dialogue's lines and choices, and moves a quest from
  stage to stage, without Play. It shows each choice's conditions and effects and whether they
  hold, on scratch GameVariables that Play never sees.

### Fixed

- **`redgem shot` of a heavy scene no longer comes out black.** A shot draws its frames off
  screen, and nothing held them back: on a scene with tens of thousands of scattered copies the
  commands of hundreds of frames piled up ahead of the graphics card, the driver dropped work, and
  a picture taken about four seconds in was black (or garbage). Water in view at 1920x1080 did the
  same with no scattered copies at all. The shot now waits for the card once more than two frames
  are in flight, and warns when a picture still comes back see-through over much of it.
- **The engine's tests can run side by side.** Each C++ test run writes in a temporary folder of its
  own, removed when it ends, so two runs on one machine no longer read each other's temporary files (one
  failed with "scene.glb file not found" while another worktree's run was going on).
  `REDGEM_KEEP_TEST_DIRS=1` keeps the folders.
- **The API reference says `GameObject#props` and `Behaviour#props` have Symbol keys**, which is
  what they return (`props[:damage]`). It said String keys, and `props["damage"]` is nil.
- **A character that picks up the body it stands on stays on the ground.** A courier standing on
  a parcel and taking it in hand (made kinematic, put under its hand) took the parcel's rise to the
  hand as its ground's, rose with it, lifted the parcel on, and flew 60 to 90 m up. A body a
  character carries is no longer its ground.
- **The relay approval test of a reused id no longer fails on a slow machine**: it counted on the
  relay hearing a goodbye and a newcomer's hello in one poll, but a Mac can hand the relay the
  newcomer before its hello. The relay then rightly tells the room of the leave first, and may give
  the id again. The test now has the relay take the newcomer in first, and waits until both the
  goodbye and the hello are there to read before the relay polls.
- **An Android game no longer aborts when it is closed while it plays sound**: closing the audio
  device (raylib's `CloseAudioDevice`) destroyed the lock the device's playing thread takes before
  it stopped the device, so a sound asked for in that moment locked a destroyed lock. Android
  ends the app for that ("pthread_mutex_lock called on a destroyed mutex", seen when the system
  closed Proving Ground on the emulator). raylib's sources are now patched when they are fetched
  (`cmake/PatchRaylibAudioClose.cmake`) to stop the device first, and a test checks the raylib
  built has it. The fetch caches in CI are keyed on every patch script, not only the Mac one.
- **An Android game cut off on its first start no longer stays broken**: the app copies its game
  out of the APK on the first start, then writes a stamp so that later starts skip the copy. The
  stamp could reach the storage before the game did, so a phone switched off (or an emulator
  stopped) in the next seconds kept an empty `game.rgpak` and its stamp, and the game said its
  archive was damaged on every start until its data was cleared. Each file copied is now flushed
  to the storage with its folder before the stamp is written, whole, the same way
  (`durable::flush_file`).
- **Network tests count rounds, not real time**: the tests of connections, sessions, relays,
  lobbies, approvals, reconnecting and multiplayer games no longer sleep between rounds. A round
  waits for one of its sockets to be ready (a millisecond at most), and the machines' networks
  count the seconds each round tells them, so a timeout depends on rounds, not on how fast the
  computer is. `NetworkSession::watched`, `RelayServer::watched`, `Datagrams::wait` and
  `SocketDialer::watched` say what such a wait watches.
- **Scene loading and dedicated server tests wait for what they need, not for a time**: a test
  waits for the background reader with `Engine::wait_for_scene_read` (and
  `SceneLoad::wait_until_ready_for`), then counts frames. The dedicated server's rounds wait on the
  players' sockets, and a closed room is seen closed instead of half a second being slept.
- **HTTP, editor bridge and agent tests wait for what they need, not for a time**:
  `HttpClient::wait`, `AgentConnection::wait` and `Engine::http` let a test sleep until an answer or
  a message waits to be taken; the test web server says when it heard a request or a hang-up. A
  stuck evaluation over the bridge is timed on a test's clock.
- **Save database, build job and agent tests no longer sleep or poll the clock**: two rooms'
  updates meet on a signal they wait for, a build still runs as its job goes because the job says
  so, and the fake agent numbers its sessions.
- **Sound occlusion**: a sound played from inside its own static collider is no longer muffled
  from every side. A pile of moving bodies in front of a wall no longer hides the wall. A listener
  touching a building made as one mesh still hears its inner walls, and a wall of one quad, or a
  terrain over a cave, muffles from both sides. `Audio.play_at` no longer waits for an overlapped physics step: the sound's walls
  are looked for on the next frame.

## [0.6.1] - 2026-11-15

### Migrating

Games made with 0.6.0 can keep their scenes and saves. If a positional sound should keep playing
at full clarity behind walls, pass `occlusion: false` to `Audio.play_at`. If a game handles failed
save writes, handle errors from `Save.delete` and `Save.clear` as well.

### Added

- **`t.wait_for(seconds:)` in system tests**: waits until a block is true, or fails, in real
  seconds. A headless test runs its frames as fast as it can, so its limit of 3600 frames could
  be gone in about a second while another program (a game joining, a proxy, a server) had yet to
  act. The frames of such a wait go at the game's pace and do not count toward the limit.
- **Quests**: quest files in `quests/<name>.json`, stages of objectives (`go_to`, `talk_to`,
  `deliver`, `collect`, `defeat`, and a `check` of the game's own in Ruby) that go on to the next
  stage once they are all done, until one that ends the quest. `Quests.start`, `set_stage`,
  `collected`, `delivered`, `defeated` and `Quests[name]` (its stage, texts and objectives with
  their progress); `Quests.on(:start/:stage/:objective/:complete/:change)` on every machine. A
  `QuestTracker` behaviour on the hero finds the places it reaches and asks the checks. Dialogue
  conditions and effects read and move these quests. The state lives in GameVariables, so the party
  shares it and the host owns it: a client's player's progress is told to the host, which counts
  it. `Quests.save` and `Quests.restore` keep it with `Save` (and its migrations). `redgem check`
  reads every quest: stages that are not there, objectives that could never be done, dialogues,
  nodes and items that are not there, and missing texts; and every stage a dialogue names. See the
  manual's Quests page.
- **Sound occlusion**: a positional sound behind one of the level's static bodies is heard quieter
  (40%) and through a low-pass (1000 Hz), fading in and out over 0.2 seconds; a ray from the
  listener to each sound in reach checks it every frame. `Audio.occlusion(volume:, low_pass:,
  fade:)` changes it, and `Audio.play_at(..., occlusion: false)` keeps a sound out of it.

### Changed

- The first-game guide covers creating a project, testing it in the editor and exporting a build.

### Fixed

- A failed save deletion or clear can be retried without losing the in-memory data. Migration
  hooks can no longer switch slots or change saved values outside the migration.
- KTX2 decoding handles unaligned input, and glTF import rejects accessors with non-finite values.
- The CI suite checks quest translations, and the release smoke test accepts Homebrew's
  `gtimeout` on macOS.

## [0.6.0] - 2026-11-15

### Migrating

From a game made with 0.5.0:

- **`game.json`**: add `"studio"`. A game's save, settings, bindings and crash reports now live in
  `<studio>/<title>/` in the player's data folder, and nothing is moved there: to keep a player's
  save, copy their old `redgem/saves` file to `save.json` in the new folder.
- **`Audio.play`** returns an id or `nil`: a script that compares its result with `true` or
  `false` tests it for `nil` instead.
- **`Game.load_scene` in a network game** returns `false` on a machine that is not the host: load
  levels on the host, and every machine follows. Drop any use of `Network::RESEND`.
- **Network games** are encrypted: players of this version cannot join hosts, relays or servers of
  an earlier one. Update the relay and the server with the game.
- **Leaves**: a scene that wants its foliage as before sets `foliage_translucency` to 0.
- The stability marks below change no game: every class and method is now stable or
  experimental, and what came in the last two releases is experimental (see
  [API stability](docs/scripting/stability.md)).

### Added

- **Voice**: a dialogue line's `voice` plays its clip as the line is shown, in the `:voice` group
  (the music ducks under it), from the speaker's head bone (or the speaker) as it moves. The line
  shows while the clip plays and goes on when it ends, unless the player skips it; a line with
  choices waits for one. A `VoiceMouth` behaviour opens a speaker's mouth with the clip's loudness,
  through a shape key (`morph:`) or a jaw bone (`jaw:`, `angle:`). The engine follows a voice's
  loudness as it plays (`Audio.loudness(handle)`), `conversation.speaking?` says whether its clip
  plays, and `Transform#local_rotation` reads and sets a rotation relative to the parent.
  `redgem check` warns of a voice whose sound is not in `sounds/`. A voice is now named as
  `Audio.play` names a sound, without its extension.
- **Mix groups of a game's own, with effects**: `Audio.group(:cave, parent: :effects, volume:)`
  adds a group under another (13 at most, ending with the game), and sounds play in it by name.
  `Audio.effects(group, low_pass:, reverb:)` muffles the sounds of a group and of the groups under
  it with a low-pass (20 to 20000 Hz) and sends them to the group's reverb (0 to 1). A voice under a
  game's group of `:voice` ducks the music too.
- **Crowds**: `NavAgent`, a behaviour that walks a character where it is sent (`go_to`,
  `arrived?`, `stop`) along `Navigation.path`, steering clear of other agents and of the bodies
  that move, and finding another way when something stands in its way for a second. Steering is a
  sampled reciprocal velocity obstacle in C++ (`Navigation.steer`): two agents share the
  avoidance and both keep to their right, a moving body is avoided whole, and no velocity leaves
  walkable ground. `Navigation.path(from, to, avoid: objects)` goes around the bodies of those
  objects.
- **Music ducking**: while a sound of the `:voice` group plays, the music and the sounds of the
  `:music` group go down to 40% over 0.15 seconds, and come back over 0.6 seconds once no voice
  plays. `Audio.ducking(volume:, attack:, release:)` changes it; `volume: 1` turns it off. It ends
  with the game.
- **Dialogue**: conversations written in `dialogues/<name>.json`, nodes of I18n lines that lead to
  one another by `next`, by branches with conditions, or by the player's choices, with conditions
  on variables and quest stages and effects that set or add to variables, move quests and tell the
  game (`Dialogue.on(:event)`). Each line can name a `voice`. A `Talkable`
  behaviour starts its dialogue from `on_interact`; `Dialogue.current` is the player's conversation
  (`continue`, `choices`, `choose`, `stop`) and `Dialogue.on(:start/:line/:end)` follows it. New
  `GameVariables` hold the values every player shares. Over the network each player has a
  conversation of their own, the host follows it step by step and its effects happen there.
  `redgem check` reads every dialogue: dead ends, nodes and quests that are not there, misspelt
  keys and texts missing from `locales/`. Quest stages are variables until a game sets
  `Dialogue.quests`. See the manual's Dialogue page.
- **A dialogue box**: `DialogueBox` shows the player's conversation at the bottom of the screen,
  the speaker and the line, which appears letter by letter, and its choices, worked by keyboard,
  gamepad and touch. A press shows the whole line and the next goes on; Backspace, a gamepad's B
  or the Skip button leaves.
- **NPC schedules and head look-at**: `GameClock` is the time of day in the game's world (game
  time, a game minute each second unless `GameClock.speed` says, with days, `set`, and `state` and
  `restore` for saving). A `Schedule` behaviour gives an NPC its day (`"06:00 bake, 12:30 sell"`):
  its object hears `on_schedule(activity)`, its Brain the `:schedule` event, and a transition
  `to: :scheduled` goes to the state of the activity it is time for. `animation.look_at(target)`
  turns a character's head bone toward a point or an object in engine C++, on top of its clips'
  pose, within a largest angle and easing in and out (`look_away`, `looking?`, `bone`). A
  `HeadLook` behaviour looks at the nearest hero in range and in front, or at a target.
- **NPC behaviour**: a `Brain` behaviour is a state machine for NPCs. A game's NPC declares its
  states (with `enter`, `update` and `exit` hooks, or `enter_<state>` methods and the like) and
  transitions between them, each from a state, a list or `:any`, taken every frame or `on:` an
  event, `after:` seconds in the state, and when its `if:` and `unless:` guards agree (a guard
  block may take the event's payload). A `Perception` behaviour gives it senses: a sight cone out to
  a range, checked by a line-of-sight ray, that watches the players' heroes (or a tag), and a
  hearing radius that `Perception.noise(at:, loudness:)` reaches. Its object's behaviours hear
  `on_see`, `on_lose_sight` and `on_hear`, and a Brain gets them, and a use of its Interactable, as
  the `:see`, `:lose_sight`, `:hear` and `:interact` events. Over the network only the host thinks
  and perceives. `LineOfSight` is the ray check Interactors and Perceptions share, and
  `Interactor.all` lists the heroes. See the manual's NPCs page.
- **Sound priorities and voice stealing**: 128 sounds with ids play at once instead of 64. Past
  that, a new sound takes the place of the weakest one playing (the lowest `priority:`, then the
  quietest as heard, then the oldest) when its priority is at least that one's; the one it replaces
  stops. `Audio.play` and `Audio.play_at` take `priority:`, a whole number from 0 to 255 (128 by
  default).
- **Physics on more than one thread**: `"physics": {"threads": 4}` in game.json solves each
  physics step with Jolt's thread pool and overlaps each frame's last fixed step with the drawing
  of that frame: the main thread draws frame N while a physics thread steps frame N+1 from what the
  scripts left it, and the next frame starts by waiting for it. Scripts never run during a step and
  see the scene's transforms, a copy of the bodies taken at that sync point; what `update` does to
  bodies acts one step sooner, and contacts are told a frame later. 1 thread, the default, keeps
  every step exactly as before, and a dedicated server's rooms always use it.
- **Auto exposure**: an environment with `auto_exposure = true` adapts the picture to how bright
  the scene is, as eyes do: the graphics card measures the picture's average brightness every
  frame and the exposure moves toward it over time, faster toward light than toward the dark.
  `exposure_min_ev`, `exposure_max_ev`, `exposure_speed_up`, `exposure_speed_down` and
  `exposure_compensation` tune it; a cut to another camera or a new scene starts it settled.
  Scripts change it for the game's camera with `Camera.auto_exposure`,
  `Camera.exposure_compensation`, `Camera.exposure_range` and `Camera.exposure_speed` (nil gives
  each back to the scene). Off unless a scene turns it on.

- **Leaves lit from behind**: foliage (textured cut-out and blended materials) between the camera
  and the sun lets some of its light through, tinted by the leaf, brightest looking into the sun
  and held back where the leaf is shaded. The environment's `foliage_translucency` (0 to 1) sets
  how much.
- **Font fallback chains and right-to-left text**: `UI.font = [:latin, :cjk, :emoji]` draws each
  letter of a UI text with the first face in `fonts/` that has it, then the built-in face, so one
  text can mix scripts; `UI.font` returns the list, and a chain holds at most four faces. Arabic and
  Hebrew are drawn in their order on screen by the Unicode Bidirectional Algorithm (SheenBidi 2.9,
  Apache 2.0, a new dependency), with mixed left-to-right words and numbers, mirrored brackets and
  vowel marks kept on their letters; `UI.text_width` measures the same layout. Arabic letters are
  not joined yet (no shaping).
- **Stable and experimental calls**: every class and method of the API reference is marked
  `stable` or `experimental`, in `docs/scripting/api.json`, the manual's API page (a Stability
  column, and *Experimental.* after what may change), `redgem api` (`(experimental)`, and a
  `"stability"` in `--json`) and the type signatures (`%a{redgem:stable}`). From 1.0, a stable call
  has no breaking change within a 1.x minor release. A test fails when a class or method has no
  mark. What came in 0.4.1, 0.5.0 and since is experimental for now, and so are the NPC classes
  (Interactable, Interactor, Interaction, Brain, Perception, LineOfSight, Talkable, HeadLook,
  Schedule, NavAgent) and dialogue (Dialogue, DialogueBox, GameVariables, GameClock): the cameras' follow, orbit and shake, joints,
  navigation, water, scroll lists, emitters, the debug drawing and profiling calls, save slots,
  asynchronous scene loading, prefab spawning and movement validation, among others.

- **Changing level together in a network game**: on the host (a player's or a dedicated server's
  room), `Game.load_scene` and `Game.load_scene_async` change the level of every machine, over the
  connection that stays up. Each machine loads it in the background and waits, frozen, until all
  have it; a machine still loading after `Network.level_timeout` seconds (30) is let go. The
  objects of the old level, spawned ones included, are gone everywhere, and nothing said about
  them on the way reaches the new level. `Network.on_level_loading` and `Network.on_level_ready`
  tell every machine, and `Network.changing_level?` says a change is going on. A machine that joins
  loads the level the game plays. Only the host changes the level: elsewhere `Game.load_scene`
  returns `false`. A room's opener on a relay can now have the relay let a machine go.

- **Interaction**: an `Interactable` behaviour makes an object something the player can use or talk
  to (an I18n prompt, a range, a priority, an enabled flag and an optional facing angle), and an
  `Interactor` on the hero picks the best one in reach every frame (in range, in front, in line of
  sight; the highest priority, then the nearest), shows its prompt with the key or button bound to
  the new built-in `:interact` action (E, a gamepad's Y; rebindable), and uses it on that action or
  a tap on the prompt. The target's behaviours hear `on_interact(actor)`, `on_focus(actor)` and
  `on_blur(actor)`, and the game `Interaction.on(:interact) { |actor, target| }`. Over the network
  a client's use is asked of the host, which checks range and line of sight again and runs it there.
  See the manual's Interaction page.
- **Loading a level without a freeze**: after `Game.load_scene_async` reads a level, the engine
  makes it ready over the next frames while the loading screen keeps drawing: pictures are
  decoded on the background reader, physics bodies are made in batches of about 4 ms a frame,
  and textures and meshes go to the graphics card about 8 MiB a frame. The swap happens once all
  of it is ready, and every script of the new level starts in that frame, so each sees the whole
  level on its first update. Offline fixed-step runs (`--record`, `redgem run`) still make the
  level ready all at once, in the same frame as before.

- **Joints set up in the editor**: Add Component > Joint gives an object a fixed, hinge, slider,
  point or distance joint to another object (picked by name) or to the world, with its anchor,
  axis, limits, motor, lengths, spring and break force, saved in the scene as the object's `joint`
  properties (Blender can set them too). The joint is made as the scene loads, like one from
  `Physics.joint`, and `GameObject#joint` returns it. The Scene view draws its anchor, its axis and
  its limits as an arc. Undo, copy and paste, duplication, prefabs and `Scene.spawn` keep it, a
  copy made with its other end holding to that end's copy.
- **An interface that scales with the screen**: every size, position, margin and font size `UI`
  takes is in units of a reference screen the game names in `game.json`
  (`"ui": {"reference": [1920, 1080], "match": "height"}`, or `"width"` or `"fit"`; the game's own
  window, its height matched, when it names none). `UI.scale` says how many pixels a unit takes,
  so a HUD keeps its share of the screen at 720p, at 4K and in a small window, and texts are
  drawn sharp from letters made near the pixels they take (a few raster sizes per face) instead of
  being stretched. `UI.width` and `UI.height` are in units; `UI.pixel_width`, `UI.pixel_height`,
  `UI.reference`, `UI.mouse_x` and `UI.mouse_y` are new, clicks and taps land on what is drawn at
  any size, and `Camera.world_to_screen` and `Camera.screen_ray` are in units too. Players make
  the interface bigger or smaller with `Settings.ui_scale` (0.5 to 2, the settings screen's
  "Interface size"), kept with the other settings. `GameMenu` uses the same scale instead of its
  own, so it now grows on large screens; it already takes the screen's height, so a larger
  interface size grows a game's HUD, and the menu shrinks to fit a short or narrow screen.
- **Asset and template search** for assistants: `redgem assets <game> [words] [--kind
  model|texture|sound|script|prefab] [--tag name] [--limit N]` lists the game's assets whose name
  or folder has every word, best match first (a name that is the word, then one that starts with
  it, holds it, a subfolder tag of that name, and the rest of the path); `redgem templates
  [words]` does the same for the templates new games start from. MCP has both as the read-only
  tools `asset_search` and `template_search`.
- **Scene diff against Git**: `redgem scene diff <game> --against <revision>` (or `--revision`;
  `HEAD`, `HEAD~1`, `main`, a commit hash) compares the scene with the one that commit saved,
  read through `git show`; MCP's `scene_diff` takes the same as `revision`, and a connected editor compares
  its open, unsaved document with it. A missing revision, or a game in no Git repository, is an
  error that says so.
- **Reconnecting after a drop**: `Network.reconnect_window = seconds` on the machine hosting
  (directly, or a dedicated server's room) holds the place and id of a player whose connection
  drops. That player stays in the game (`Network.reconnecting?`) and calls back every second with
  a secret token from its welcome, single use, getting the same id back; a token that holds no
  place, an old one, or one past the window is turned away. New events: `on_reconnecting`,
  `on_reconnected` (on the host and on the machine that dropped) and `on_lost` (it could not get
  back in time). The others hear the player left only once the window is over, and on its return
  the host shows it the spawned objects as they are now. A player who leaves, and a host that
  leaves, now say goodbye, so no place is held for them. Not in rooms on a relay, and there is
  no host migration (see KNOWN_LIMITATIONS.md).
- **A second key or button per action on the controls page**: each row of the menu's controls
  page has two cells of keys and two of gamepad buttons, so a player binds W and Up both to
  "Move up". A key caught for the second cell is added beside the first, one caught for the first
  keeps the second in its place, Delete, Backspace or a gamepad's Y clears the focused cell, and a
  key the row already has changes nothing. Both are kept for the next runs.
- **`Input.rumble(pad, strength, seconds)` and `Input.rumble?`**: a hook for gamepad vibration
  that does nothing yet (raylib 5.5 has none on desktops or Android) and says so: `rumble?` is
  false and `rumble` returns false, checking its arguments all the same.
- **Save versions and migrations**: `Save.version = N` says which version of its saved data a
  game writes, and `Save.migrate(from: n) { |data| ... }` how a slot of version n becomes n + 1.
  An older slot goes through its hooks in order on its first use and is written back at once
  (one file write, or one database transaction), so each hook runs once; a slot from a newer game,
  or one a hook raised on, is refused and left as it was.
- **Spawned objects in the save**: `persist :field, ...` in a behaviour has `Save.checkpoint` keep
  the spawned objects that carry it (template, name, pose, look and those fields), and
  `Save.restore_checkpoint` spawn them again with their fields, before they start.
- **Compressed textures (KTX2)**: a scene's textures may be KTX2 pictures of Basis Universal data
  (`KHR_texture_basisu`, ETC1S or UASTC). They are transcoded as the scene loads into the best
  format the graphics card takes, read from its OpenGL extensions: BC1/BC3 on desktop cards,
  ASTC 4x4 or ETC1/ETC2 on OpenGL ES (phones), RGBA8 otherwise, and uploaded compressed with the
  file's own mipmaps. The official Basis Universal transcoder (Apache 2.0) is built in, without its
  encoder. A new fuzz target, `ktx2`, feeds made-up files to the header checks and the transcoder.

- **Floating in water**: dynamic bodies and vehicles float in water surfaces with no script. Each
  body's collider box is sampled as a 2 × 2 grid of columns that water pushes up by what they
  displace and drags as they move, so bodies bob, settle and flat ones right themselves. The new
  `density` custom property (kilograms per cubic meter, 500 unless said) sets how deep a body
  floats; denser than water's 1000, it sinks.
- **Underwater camera**: under a water surface the picture fades with distance into the water's
  color and wobbles slightly, fading in as the camera goes under the waves so crossing the surface
  never flickers.
- **`Water` in scripts**: `Water.height_at(x, z)`, `Water.depth_at(point)` and
  `Water.under?(point)` say where the scene's water is.
- **Ruby eval in the playing game, for development builds**: `redgem <game> --ruby-eval` starts the
  editor with its local bridge and prints a random token; the MCP tool `game_eval` then evaluates a
  Ruby snippet in the game the editor plays, given that token, and answers with the result's
  `inspect` or the exception and its backtrace. It runs on the game's script budget (at most 0.4
  seconds) and takes at most 16 KiB of code. Release builds leave it
  out (the CMake option `REDGEM_RUBY_EVAL` follows `REDGEM_BUILD_TESTS`), and
  `tests/ships_no_ruby_eval.sh` checks that their programs have none of it (see docs/mcp.md).
- **Animation events**: `animation.on(:Attack, at: 0.4) { |event| ... }` (or `seconds:`) calls a
  block when a character's clip passes a moment, and `animation.on_marker(:footstep)` when it
  passes a marker authored with the clip (a `redgem_events = "footstep@0.25, footstep@0.75"`
  custom property on the Blender action, exported as the animation's extras). Each moment fires
  once on every pass: across loop wraps, several in order on a long frame, backwards, on clips
  played once; in blends from the clip with the most weight, and from a new graph state from its
  first frame. Blocks run in the scripts' update, before the behaviours'. `animation.off` stops one.
- **Root motion**: `animation.root_motion = true`, or `animation.play(:Lunge, root_motion: true)`
  for one clip, moves the character by its clip's root (horizontal travel and yaw, weighted
  across blends) and keeps the root over it; a `CharacterController` goes there through the
  physics, so walls stop it.
- **A release opens its windows before it is published**: the release workflow unpacks the Linux
  and Windows downloads and, with `tools/release/smoke.sh`, builds and plays a demo with the
  download's player, runs a new game's tests (`redgem check --run-tests`), plays one system test
  in a window and opens the editor on a demo, on Xvfb with Mesa's llvmpipe on Linux and with
  Mesa's `opengl32.dll` on Windows. The draft release gets no download unless it passes. On a
  machine with a graphics card, `tools/release/smoke.sh <download>` does the same by hand.
- **`REDGEM_CLOSE_AFTER_FRAMES=<n>`**: every window of the engine (the editor, the project hub,
  a game, a built game's player) closes itself once it has shown that many frames, as its close
  button would.
- **The Windows download has `redgem-test.exe`**, so `redgem check --run-tests` runs a game's tests
  on Windows too.
- **A physics body limit per game**: `"physics": {"max_bodies": 16384}` in `game.json` sizes every
  scene's physics world, from 64 to 65,536 bodies (4096 by default); the body pairs, contacts and
  scratch memory of a step grow with it. `redgem check` refuses a value out of bounds, and the
  game keeps the default for it. Spawning past the limit still logs one error.
- **Movement validation**, an anti-cheat on the host and on a dedicated server's rooms: the poses
  of the others' objects (NetworkSync) are checked against a top speed and a teleport distance per
  pose, with a tolerance and a short burst that absorb jitter. A move past them is cut down to what
  was allowed (or undone with `undo: true`), everyone sees the object where the host believes it
  is, its owner is told and puts it back (`Network::CORRECT`), and the violation counts against its
  machine, let go after `kick_after` of them. Off by default; turned on by game.json's
  `"movement_validation"` section or `Network.validate_movement`, with `Network.movement_rules`
  and `Network.movement_violations(peer)`.
- **STUN on the relay, and the first pieces of NAT traversal**: `redgem-relay` answers STUN
  Binding requests (RFC 8489, IPv4) on its own port number over UDP, so a machine can learn the
  public address and port its router gives it from the relay it already uses, with no third
  party (`compose.yaml` publishes UDP 7778 too). Inside the engine, `net/stun/` reads and writes
  those messages (with a fuzz target, `stun`), probes a STUN server without ever waiting, and
  chooses a route to a host: its direct addresses first, each for three seconds, then the relay.
  No game uses these yet: KNOWN_LIMITATIONS.md says what is left and where the ceiling is.

- **GPU and script profiling in the statistics overlay**: with `Debug.stats_visible = true`, the
  overlay also shows how long the graphics card spent on the frame's prepare, scene and post
  passes (timer queries read back a frame late, so the game never waits for the card; hidden
  where the card cannot time, such as OpenGL ES), and the five script methods a sampling profiler
  caught most often. The profiler reads the Ruby call stack about every millisecond while
  profiling is on; `Debug.script_profile` returns its methods and `Debug.export_script_profile`
  writes the whole profile to `script_profile.tsv` in the game's data folder.
- **`Debug.label(text, at:)`**: text pinned to a world position for one frame, centered where the
  main camera shows it, with `color:`, `alpha:` and `size:` like `UI.text`.

- **Benchmarks and a server load test with thresholds**: `redgem_bench` times the hot paths that
  need no window (script updates, the physics step, loading a `.glb`, the network frame, JSON
  saves, HTTP parsing) and reports each one's median and 95th percentile; `redgem_server_load` fills
  a dedicated server's rooms with bots and reads its status port for its frame time, bytes a second
  and dropped clients. A new `Benchmarks` CI workflow runs both on Linux, keeps the results as an
  artifact, and fails only when a result clearly passes its ceiling in `tests/bench/thresholds.json`
  (see the contributing guide).

- **Mirrored objects**: an object placed with a negative scale on one axis (or three), as
  Blender's mirror leaves it, is drawn the right way out in every pass (the lit picture, the
  sun's shadow cascades, the point and spot shadow atlas, motion vectors and see-through
  surfaces). Mirrored copies of a mesh are batched apart, so the winding changes only between
  runs of them. A node given as a mirroring matrix is read with a negative x scale.

- **Duplicated characters animate**: duplicating an object in the editor copies the channels of
  every clip that moves it onto the copy, so a duplicated character plays the original's clips
  (Wave, Walk...) instead of standing in the pose it was copied in; the copy itself stays where
  it is put. Undoing the duplicate drops them again.

- **Shape keys (morph targets)**: a mesh's shape keys are read from glTF with their names, starting
  weights, position and normal deltas, and clips' `weights` channels play them. The vertex shader
  applies them as it does bones: every part's deltas in one float texture and, per drawn copy,
  its eight heaviest keys in the frame's texels, so copies drawn in one call each show their own
  weights (lit, shadow, motion and see-through passes alike, desktop and OpenGL ES). Scripts set
  them by name: `face.morph(:Smile, 0.7)`, `face.morph(:Smile)`, `face.morph_names`. Imported
  models keep their shape keys in the editor.

- **Smaller scene files**: saving writes repeated data once (a model imported or pasted twice
  stores its vertices, pictures and textures once, found by content) and leaves out what no object
  uses, including a deleted import's meshes and materials. Only the written file changes: undo
  after a save still brings back everything. Each save that leaves something out logs how many
  bytes, and `redgem scene compact <game>` rewrites a scene that way from the command line.

- **Dedicated server status**: `redgem-server --status-port <port>` answers a local HTTP GET, or
  a bare TCP connection, with one JSON document: rooms open and the limit, players per room and
  in total, frame time (average and worst over the last five seconds, and the budget), bytes a
  second in and out, the threads, uptime and the engine's version. It listens on `127.0.0.1`
  unless `--status-bind` names another address, holds counts only (no room codes or players),
  and never holds up the server: few connections, small requests, short deadlines.
  `--status-log <seconds>`, and `SIGUSR1` on Linux and macOS, write the same summary to the log.
- **Three more templates** for `redgem new --template` and the project hub: `third-person` (a hero
  that walks the way the camera looks and jumps, the camera orbiting behind it with the right
  mouse button or the right stick), `top-down` (a hero under a tilted camera, walked by WASD or the
  left stick, or sent to a spot by a left click) and `menu-only` (a title screen, the engine's
  settings screen and controls page, and credits that roll in a scroll list; no 3D play). Each
  comes with its own tests in `tests/`, which `redgem check --run-tests` runs and which pass as
  the game is made.
- **A CI example for games**: every new game comes with `.github/workflows/test.yml`, a GitHub
  Actions workflow that downloads the latest RedGem for Linux and runs `redgem check --run-tests`
  on pushes to main and on pull requests (see docs/testing.md). The files every new game gets live in
  `templates/_shared/`.

- **Replaying the mouse, gamepads and touch**: an event of `redgem run --input` (and MCP
  `game_run`'s `input`) may now move the mouse, hold, click and release its buttons and turn its
  wheel (`mouse`), hold buttons and push sticks and triggers of gamepads 0 to 3 (`pads`), and put
  a finger down, move it and lift it, or tap (`touch`, `tap`). Points are in screen pixels, or
  fractions of the screen with `normalized`. It all goes through the input the game reads, so
  `Input.mouse_*`, actions bound to `mouse:left` or `pad:a`, and gamepad reads see it as a
  player's.
- **Navigation**: `Navigation.path(from, to)` finds the way around walls, along floors and up
  stairs and gentle slopes: Vector3 waypoints pulled straight, or nil when there is no way there.
  `Navigation.nearest(point)`, `Navigation.walkable?(point)`, `Navigation.draw` (the walkable cells
  around a point, for a frame), `Navigation.bake` and `Navigation.stats`. The walkable area is a
  2.5D grid baked from the scene's static bodies as each scene loads (or when a script first asks),
  sized by game.json's `navigation` section (`cell_size`, `agent_radius`, `agent_height`,
  `max_step`, `max_slope`). Bakes and searches are bounded; moving bodies are not obstacles yet
  (see [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md)).
- **A typed scripting API, and type signatures for editors**: every method of
  `docs/scripting/api.json` gives each parameter a type (with whether it is a keyword, optional,
  its default, a rest or a block) and the type it returns, in a small closed language (`Integer`,
  `Float`, `Numeric`, `String`, `Symbol`, `bool`, `nil`, `Color`, the API's classes, `Array[T]`,
  `Hash[K, V]`, `Range[T]`, tuples, unions and blocks); the file is refused when it holds a type
  not in it or a parameter out of place. `redgem api <Class>`, its search, the MCP `api` tool and
  the [API reference](docs/scripting/api.md) show the types (`Input.axis(Symbol name, pad: Integer
  = 0) -> Float`). `redgem api --rbs` writes them as Ruby type signatures (RBS), which new games
  get as `sig/redgem.rbs` (kept out of builds), so editors with a Ruby language server (Steep,
  Solargraph and the like) complete and type-check game scripts. The tests now also check that
  each class is the class or module the engine has, and that the methods written in Ruby take the
  parameters the reference says. `Behaviour::Timer`, what `after`, `every` and `tween` return, is
  in the reference (`cancel`, `cancelled?`), and so are the keywords some methods took without
  saying: `pad:` of `Input.axis`, `action?`, `action_pressed?` and the gamepad's, `alpha:` of
  `UI.image`, the colors, `size:`, `focused:` and `confirm:` of `UI.button`, and more.

- **Camera switching**: `Camera.main = camera` sees the game through another camera object of the
  scene (security cameras, a car's cameras, a cutscene's shots), and `Camera.main = nil` goes back
  to the scene's first. `Camera.cut_to(camera, fade: seconds)` cuts through black: the picture
  darkens over the first half, the cut happens at the darkest frame, and it comes back over the
  second half, also while the game is paused, under the UI; `Camera.cutting?` says whether one is
  playing. A camera switched away from keeps its follow or orbit for when it is back. The
  view natives (`screen_ray`, `world_to_screen`, `fov`) and the helpers (`follow`, `orbit`,
  `shake`) act on the camera switched to. A scene loaded anew starts at its own first camera.
  Temporal anti-aliasing and motion blur take any switch for a cut, however near the cameras are,
  so nothing of the last shot smears into the next.
- **Parents from scripts**: `Scene.spawn(..., name:, parent:)` names the copy (so `Scene.find`
  finds it) and puts it under an object, keeping its place in the world. `GameObject#parent =`
  moves an object under another one at runtime, keeping its place in the world, or at the root
  with `nil`; `set_parent(object, keep_world: false)` keeps its local transform instead. An object
  never goes under itself or what it carries, nor under a template, and a vehicle's wheel stays on
  it; a part taken out of a spawned copy leaves that copy's animation. A kinematic body under a parent
  goes where it takes it; a dynamic one keeps its own motion, and is taken to its new place
  (stopped, as when a script sets its position) when `keep_world: false` moves it.
- **Packed games**: `redgem build` packs a game's scripts, scenes, pictures, sounds, music, fonts,
  `game.json` and translations into one file, `game.rgpak`, beside the executable (inside the Mac
  app, and as one asset of the Android app), compressed where that makes a file smaller. The
  player reads every file of the game out of it (raylib's own loaders and music streams included)
  and refuses a damaged or tampered archive with a reason (a file's checksum is checked when it
  is read). `--loose` keeps the files loose in a
  `game/` folder, as before, to look into a build. The editor's Play and `redgem run` still read
  the project folder. The format is documented in `docs/shipping.md`, and the reader is fuzzed.

- **Typing on Android**: while a `UI.text_field` is drawn, the phone's on-screen keyboard is up;
  it goes when no field is drawn (the field or its menu closed, the scene changed) or when the
  back key puts it away, and a tap on the field brings it back. What it types reaches `Input.text`
  and the text field like a desktop keyboard's letters, and its Backspace and Enter reach
  `Input.pressed?`. `UI.keyboard_visible?` says whether it covers the bottom of the screen, for a
  layout that moves the field above it.

- **Inspector collision layers**: assign a body or trigger to a layer defined in `game.json`
  from the Physics card.

- **UI at any screen size**: `anchor:` on `UI.text`, `rect`, `image`, `button`, `text_field`,
  `toggle`, `choice` and `slider` (`:top_left`, `:top`, `:top_right`, `:left`, `:center`,
  `:right`, `:bottom_left`, `:bottom`, `:bottom_right`) makes x and y offsets from that point of
  the screen, with the matching corner of what is drawn there, so a HUD keeps to its corner at
  every resolution. `UI.anchored` gives the box's top-left corner for a layout of a game's own.
- **Word wrap**: `UI.text(..., width:)` wraps at word boundaries (a word longer than a line is cut
  between whole UTF-8 letters), and every text breaks at its own `"\n"`; `UI.text_height`,
  `UI.wrap` and `UI.line_height` measure and lay out dialog boxes and credits.
- **Scroll lists and clipping**: `UI::ScrollList` draws rows in a box that scrolls with the mouse
  wheel, Page Up and Page Down, a gamepad's bumpers and right stick, and follows a `UI::Focus` to
  keep the focused row in view. `UI.clip { }` cuts what its block draws to a box (and the pointer
  outside it is over nothing in it). The menu's controls page scrolls with the wheel too.

- **Sound handles**: `Audio.play(name, loop:, volume:, pitch:, group:)` returns the sound's id (or
  `nil`), in the same id space as `Audio.play_at`, so `Audio.stop(id)`, `Audio.playing?(id)` and the
  new `Audio.set(id, volume:, pitch:)` work on flat sounds too: a looping hum, an alarm that stops.
  Each play is a voice of its own, so plays of one sound overlap instead of restarting it.

- **Music crossfade**: `Audio.music(name, fade: seconds)` fades the new track in while the one
  playing fades out, and `Audio.stop_music(fade:)` fades it out.

- **Mix groups**: every sound plays in `:music`, `:effects` (the default) or `:voice`
  (`group:` on `Audio.play` and `Audio.play_at`). `Settings.music_volume`, `effects_volume` and
  `voice_volume` are the player's volume of each, kept with the master volume, and the settings
  screen has a slider for each.

- **Editor display scaling**: monitor-aware text and interface spacing, native Retina windows,
  and stable font handles while moving between monitors.

- **The whole keyboard**: F1-F12, Insert, Delete, Home, End, Page Up and Page Down, the keypad
  (`:kp_0` to `:kp_9`, `:kp_enter`, `:kp_add`...), Caps, Scroll and Num Lock, Print Screen, Pause,
  Menu, Right Alt, the Super keys, and `;` `=` `[` `]` `\` and the grave key, for games and for
  players rebinding, each with a label on the controls page.

- **Mouse bindings**: `mouse:left`, `mouse:right`, `mouse:middle`, the side buttons (`mouse:side`,
  `mouse:extra`) and the wheel (`mouse:wheel_up`, `mouse:wheel_down`, a press on each frame it
  turns) trigger actions and axes from `game.json`, `Input.define_action(..., mouse: [...])` and
  `Input.bind(..., mouse: ...)`. `Input.capture_next` and the controls page catch them too; the
  click that starts a capture is never taken for the binding, and the click caught clicks nothing
  else. `mouse: false` leaves the mouse out of a capture.

- **Live script reload**: saved plain behaviour classes update during editor Play while retaining
  instance fields and physics state; unsupported setup keeps its previous code until a restart.
- **Physics collider view**: inspect actual collision shapes during editor Play/Pause, with
  colored wireframes, trigger and character shapes, and bounded geometry collection.

- **Scene recovery**: periodic durable copies of unsaved editor scenes, with a recovery prompt,
  original-file conflict detection and cleanup on Save or Discard.

- **Prefab creation**: save a selected hierarchy as a reusable GLB from the Project panel,
  preserving complete skeletons and nested references while validating dependencies before publication.

- **Prefab placement**: double-click or drag files from the Project panel into the scene or
  hierarchy to create linked instances, with dependency validation and undo/redo.

- **Prefab previews in the editor**: inherited geometry and components appear while editing,
  with reference selection, cached placement edits and preserved links on save.

- **Release downloads from CI**: a `release-*` pull request, a pushed `v*` tag or a manual run
  builds all four downloads on pinned toolchains and checks each one (contents, and its programs
  run on its own system). A tag's run attaches them to the tag's draft release, all four or none.

- **Spot cones**: spot lights shine within their glTF inner and outer cone angles, fading
  smoothly between them, on surfaces and on lit particles (they used to light every way).
- **Spot light editing**: adjust the inner and outer beam angles in the Light card and save them
  with the scene.
- **Shadows from point and spot lights**: a light whose object sets `cast_shadow = true` casts
  shadows (off unless said, so existing scenes draw as fast as before). Of those, the ones that
  matter most to the camera cast them each frame, up to the environment's `local_shadows` (0 to
  4, at most two of them point lights): a spot draws one perspective view, a point light the six
  faces of a cube, all into one depth atlas, filtered like the sun's with a normal offset and a bias that follows the texel size. The
  quality presets cap them (ultra 4, high 2, medium 1, low 0; `local_shadows` in a custom quality
  and `Settings.quality_details`), and a graphics card that cannot make the atlas draws none.
- **Web requests follow redirects**: `HTTP` follows 301, 302, 303, 307 and 308, up to 10 of them,
  reading a relative `Location` against the address that sent it. A 303, and a 301 or 302 to a
  POST, go on as a GET without the body; 307 and 308 keep both. A redirect from `https://` to
  `http://` is refused, every hop is checked as the first address was (`http://` only nearby, no
  metadata address), and a hop to another origin drops `Authorization`, `Cookie` and
  `Proxy-Authorization`. A `Location` with spaces or UTF-8 is percent-encoded. `response.url` is
  where the answer came from; `redirects: false` returns the redirect itself.
- **Compressed web answers**: requests send `Accept-Encoding: gzip, deflate`, and gzip or deflate
  answers (chunked or not) reach the block decompressed with zlib 1.3.2, the 8 MB limit applying
  to the decompressed body (a decompression bomb is refused). A corrupt or cut body is an `error`,
  with the answer's status and headers kept.

- **Linux AppImage**: `redgem-linux-x86_64.AppImage`, a fifth download beside the tarball, holds
  the same editor, tools, players and demos in one file with the RedGem menu entry and icon. Run
  it as `bin/redgem`; name another program first (`redgem-server --help`) to run that one.
- **Crash reports on Android**: a built game for Android writes its crash report in `crashes/` of
  the app's files and in `adb logcat` (tag `redgem`), and hands the crash on to the system, which
  keeps its own tombstone too. The next run of any built game says in its log that the run
  before crashed, naming the report.
- **`redgem symbolize <report> [--symbols <dir>]`**: a crash report's frames with their functions
  (and file:line where the symbols have them), looked up with `llvm-addr2line` or `addr2line`.
  Every report now names the build of the player that crashed (`Build: <id> <program>`, the
  linker's build id on Linux, Windows and Android), and the symbols of that very build are found
  by it; a report of another build is said to be so, with the builds found. Each release carries
  the players as they were linked, before stripping, as `redgem-symbols-linux.zip`,
  `redgem-symbols-windows.zip` and `redgem-symbols-android.zip`, apart from the downloads.

### Changed

- **Foliage glows against the sun** unless a scene says otherwise: `foliage_translucency` is 0.5
  when not given. A scene that wants its leaves as they were sets it to 0.
- In a network game, a machine that is not the host can no longer load a level on its own
  (`Game.load_scene` returns `false`), and loading a level no longer asks the host for the spawned
  objects again: every machine changes level with the host. (`Network::RESEND` is gone.)
- **The site and the manual moved to https://www.redgem-engine.org**: the README, the manual's
  links and `llms.txt`, the `AGENTS.md` of new games and the downloads' READMEs point there.
- **`Save.update` on a dedicated server locks only its key**: rooms updating different keys run
  side by side instead of waiting for each other's blocks, and writes of the same key still wait,
  so no change is lost. A block that writes a second key another room is updating waits at most
  250 ms, then raises an error instead of writing, so two rooms can never wait for each other
  forever.
- **A connection's receive buffer gives memory back** after a large message, down to 64 KiB, once
  what it holds uses less than a quarter of it.
- **Game connections are encrypted** (TLS 1.2 or 1.3, no renegotiation), to a player hosting, a
  relay or a dedicated server alike, and a machine that talks in the clear is let go: games of
  this version cannot play with earlier ones, nor use an earlier relay or server. A handshake not
  over in 3 seconds is let go without holding up anyone else. The relay and the server make a TLS
  identity the first time they start and keep it in their data folder (`redgem-relay --data`,
  `./redgem-relay-data` by default; the server's `--data`), print its fingerprint when they start,
  and show it with `--fingerprint`. A game pins it with `fingerprint:` on `Network.join` and
  `Network.host(room: true)`, or for every join with `"servers"` in `game.json`, and refuses any
  other machine. A player hosting proves itself with an identity made for the game, whose short
  code `Network.host_code` (and whole `Network.fingerprint`) the others join with. Without a
  fingerprint the connection is encrypted but whoever answers is believed. `docker compose up
  relay` keeps the relay's identity in a volume.

- **The Linux download runs on glibc 2.35 or newer** (Ubuntu 22.04, Debian 12, Fedora 36 and
  later) instead of 2.39: it is built on Ubuntu 22.04 with libstdc++ linked in, and so are the
  players inside it, so games built for Linux run on those systems too. The release workflow
  measures the floor and runs both Linux downloads on a bare Ubuntu 22.04.
- **Crash report backtraces on Linux and Android are offsets into each program**
  (`Arena+0x1a2b`), as on Windows, so that `redgem symbolize` reads them; where the loader knows
  a frame's symbol, it follows in brackets.
- **Each game keeps its data in a folder of its own, named after its studio and title**:
  `game.json` gains `"studio"`, and a game's save, settings, bindings and crash reports are kept
  together in `<studio>/<title>/` where the player's system keeps programs' data
  (`$XDG_DATA_HOME` or `~/.local/share` on Linux, `%APPDATA%` on Windows,
  `~/Library/Application Support` on macOS, the app's files folder on Android), as `save.json`,
  `settings.json`, `bindings.json` and `crashes/`. The names are made safe folder names on every
  system; a game with no studio goes under `RedGem Games`, and a build warns of a game with no
  studio, no title or the `"My Studio"` every new game starts with. `redgem new`
  writes `"studio": "My Studio"`. The editor's Play and `redgem play` keep theirs in
  `game-data/<studio>/<title>/` of the RedGem folder and `redgem-test` in `test-saves/`, never in
  the players' folder; a built game no longer reads RedGem's own `settings.json`. **Saves,
  bindings and display settings kept under `redgem/saves`, `redgem/bindings` and RedGem's
  `settings.json` are not moved**: a game starts from nothing in its new folder, and the old
  files stay where they were. The `id` no longer names the save.
- **`Audio.play` returns an id or `nil`** instead of `true` or `false`; a call that ignores it, or
  only tests it, works as before. Its pitch must be from 0.01 to 8, as `play_at`'s.
- **`Audio.music` with a missing file** leaves the track playing as it was, instead of stopping it.
- **`Audio.stop_sources`** stops every sound with an id, flat ones included. A game's sounds stop
  when it ends (the editor's Stop included), and so do its player's group volumes.
- **The network tests no longer time the real clock**: the relay, a dedicated server's turns and
  rooms, and HTTP timeouts read time from a small `Clock` (`core/clock.hpp`, the steady clock by
  default), which tests replace with a fake one they move by hand. A server room thread now stops
  within one turn's wait instead of at once.

### Fixed

- **The editor bridge says when a recovery waits**: after an editor closed without saving, the
  next one offers to recover its edits, and that dialog made every live change fail with "editor
  is busy" while `status` showed nothing. `status` now has `recovery_pending`, and a change refused
  while it waits names the recovery prompt.
- **Behaviour updates are about three times faster**: each call the engine made into Ruby (every
  behaviour's update, every frame) and each binding on a GameObject looked up a name (the method's,
  `@id`, `@serial`) among all of the interpreter's symbols, and that lookup can scan every one of
  them. The prelude's growth made it most of the scripts' frame. The engine now looks each name up
  once: a frame of 1000 behaviours takes about 0.65 ms instead of 2.
- **A character is not pushed by what it carries**: a kinematic body under a character (a box in
  its hand) that touched its capsule pushed it, and the character, moving, took the body on with
  it: a courier standing still drifted away, and one teleported with a parcel in hand was shoved
  meters past where it was put. A character now passes through the kinematic bodies under it.
- **Perception resets with each scene**: loading a scene logged "resetting the handlers of
  Perception: undefined method '__scene_reset' for NilClass", because the engine looked up only
  modules by name and Perception is a class. It now finds classes too, so a new scene starts with
  no senses left from the one before.
- **Web requests end with their game**: their threads used to be detached, so one still running
  at exit could outlive the program's static objects. A game that ends (or an editor play session
  that stops) now gives every request on its way up, hangs up its connection so its wait ends at
  once, and joins its thread, 2 seconds at most; only a request still busy past that (looking
  its server's name up, most likely) is left behind, with a warning.
- **A program on Linux opens as many windows, one after another, as it likes**: closing a window
  unloaded the OpenGL library and Mesa's driver, and glibc does not take back the thread-local
  storage of a library loaded again, so after about a hundred windows in one process the driver
  no longer loaded and the next window crashed. The libraries opening a window loads now stay
  loaded until the program ends. A system test opens, draws in and closes 300 windows in one
  process.
- **A script can no longer break the engine by setting its constants**: `Vector3 = 5`, or
  removing `Scene`, gives the script an `EngineConstantError` and the constant is put back (after
  the file or console line runs, or at the end of the frame for a change made inside a method).
- **A slow disk no longer stops the script that saves**: reading and writing the save with `Save`
  and its slots, and `Settings.save`, are the engine's time, not the call's, like spawning
  (forgiven up to four budgets in one call); the block of `Save.update` still counts as the call's.
  A save that took more than a second (another program scanning the file, a slow CI
  machine) ended the call with a `ScriptTimeout`. The scripts' budget can be timed on a test's
  clock (`ScriptBudget::set_clock`), and its tests no longer depend on how fast the machine is.
- **Android build staging** uses a private per-user cache. Existing folders next to the APK or AAB
  stay intact, and interrupted builds are cleaned up by later builds.
- **Adding a vehicle takes the physics locks in the order a step takes them**: the chassis's lock
  is released before the vehicle joins the simulation, so ThreadSanitizer no longer finds a
  lock-order inversion there and its suppression is gone (the ground for physics on several
  threads). The largest port, the bits in a byte and the byte mask are each defined once, and
  the port errors of `Network` and of HTTP addresses say the range from that one definition.
- **A very long script name no longer crashes `redgem run`, `shot` and the MCP server**: the
  error hints read at most the first 512 bytes of a message, so the standard library's matcher
  no longer runs out of stack on a 100 000-character name. A line number too big for a file no
  longer throws.
- **`Game.load_scene` with a name too long for the system** raises `no scene named ...` instead
  of throwing a C++ exception through the interpreter and ending the game (or the editor's Play).
- **Past 4096 physics bodies** an object gets no body, as before, but the engine now logs one
  error naming the limit instead of saying nothing. The limit is listed in KNOWN_LIMITATIONS.md.
- **A game that spawned tens of thousands of objects with bodies no longer hangs on close**: the
  script budget did stop the spawning loop, but taking the physics world apart looked at every
  object for each object destroyed. Destroying an object now only looks at the triggers.
- **`redgem scene set` and MCP `scene_edit` refuse placements a scene cannot hold**: a position,
  rotation or scale past ±1 000 000 (the same reach as `game_query` points) is refused with the
  range. Before, `1e40` was saved as `null`, which is not valid glTF, and the object moved to the
  origin. A scale below 0.001 (the Inspector's smallest), zero or negative is refused too.
- **Usage errors exit with 2 everywhere**: `redgem mcp` with no game, a folder that is not there
  or an unknown `--allow` tool exited 1. `redgem <word>` naming no folder (a mistyped command)
  now says so, with the usage, instead of failing to parse `<word>/scene.glb`.
- **The editor bridge names a pending external change**: once the scene changed on disk while
  the editor had unsaved edits, every MCP action said "editor is busy". It now says the scene
  changed on disk and has to be resolved in the editor.
- **Saves no longer write through a planted link**: a game folder carrying a symbolic link named
  like a file being written (`scene.glb.tmp`, `*.redgem-writing`, `*.part`) made the editor's Save,
  `redgem scene set|add|remove`, MCP `scene_edit` and the agent's file writes overwrite the file
  the link pointed to, anywhere on the disk. Every write-then-rename now makes its temporary file
  new (`O_CREAT|O_EXCL|O_NOFOLLOW`; `CREATE_NEW` on Windows) and removes a link in its way instead
  of following it.

## [0.5.0] - 2026-10-31

### Added

- **Agent panel**: a chat with a coding agent in the editor, through the Agent Client Protocol.
  Claude Code and Codex come as presets, run by their open-source adapters
  (`@agentclientprotocol/claude-agent-acp`, `@agentclientprotocol/codex-acp`), and you can add your
  own agents. The panel streams the answer as markdown and shows tool calls with their diffs, the
  agent's plan, permission questions (allow once, allow always, reject) and a Stop button. The
  selected objects can be attached as context. The agent works in the game's folder: the editor
  reads and writes files for it only there. It also gets the editor's live MCP tools, so it can
  list and move objects, play, read errors and look at the viewport. Each game's past conversations
  are listed, and the last one comes back when the editor opens the game again.
- **MCP `game_query` and `game_shot`**: inspect an object's live state (world pose, body,
  velocity, grounded, props changed while playing), raycast between two points or overlap a
  sphere, in the editor's running game or after headless frames; and a small PNG picture of the
  saved game, returned as MCP image content.
- **MCP editor discovery**: `redgem mcp <game> --editor auto` finds this game's running editor on
  every call, skipping stale connection files, and works on the files when none is open. The
  `editor` tool gains `frame`.
- **Ruby colors in the script tabs**: keywords, strings and their `#{}` interpolations, symbols,
  comments, numbers, constants and instance variables are colored while typing, heredocs,
  `%w[]`, regexes and `=begin` blocks included.
- **Builds in the background**: Build in the editor no longer freezes the window while it works
  (a build for Android takes minutes). A box in the Scene view shows what is being built, for how
  long, and the step it is at (copying the game's files, packing the app, signing it), then how
  it ended: the folder it filled, with an Open folder button, or the error. One build runs at a
  time, and closing the editor during one waits for it to end, saying so.
- **Camera helpers**: `Camera.follow` (an offset in the world's or the target's axes, smoothing
  by half-life, look-at, a dead zone, and pulled in front of walls with a raycast),
  `Camera.orbit` (yaw, pitch and distance turned by the right mouse button or the right stick and
  zoomed by the wheel, within limits; `Camera::Orbit#turn` and `#zoom` for scripts) and
  `Camera.shake` (trauma that stacks up to 1 and fades over its duration, along seeded noise, on
  top of either without drifting the camera). The same at any frame rate; a destroyed target is
  let go; a camera with a parent is placed in the world.
- **`Camera.world_to_screen`**: where a point of the world is in the pixels the interface draws
  in, at any window shape and render scale (nil behind the camera), the inverse of
  `Camera.screen_ray`.
- **`Time.unscaled_delta`**: the frame's seconds whatever `Time.scale`, for what moves while the
  game is paused or slowed (an orbit the player turns goes by it).
- The platformer follows its hero with `Camera.follow`, shakes the camera when the hero falls off,
  and marks the coin nearest the camera with `Camera.world_to_screen`.
- **Named save slots**: `Save.slot` selects isolated progress while the default keeps the existing
  save; `Save.slots` lists known names. Local slots reuse durable files and backups, server rooms
  select their own SQLite views, and game-test restarts copy/reset named slots too.
- **Object checkpoints**: capture and restore local pose, tint and visibility through Save,
  with complete validation before writes and consistent physics teleports for moved hierarchies.
- **Persistent object lookup**: `GameObject.stable_id` and `Scene.find_by_id` reconnect saved
  references to scene-file nodes after renames or reordering, without aliasing live copies.
- **Immediate world diagnostics**: `Debug.line` and `Debug.box` draw bounded, frame-local wire
  primitives with scene depth or explicit x-ray, across player, editor Play and recordings.
- **Foreground frame profiler and statistics overlay**: opt-in real-clock phase timings, a bounded
  rolling summary and FPS panel shared by player, editor Play and recorded frames.
- **Prefab file loading**: reusable GLB references with nested instances, root property overrides,
  persistent descendant identities and shared geometry, available at runtime and in editor Play.
- **Asynchronous scene reads**: `Game.load_scene_async`, a shared bounded background parser,
  cancellation, last-error inspection and an immediate-mode loading-screen callback. The old
  world survives failed reads, while other rooms can keep ticking. Fixed-step offline runs have
  deterministic activation. Physics creation, script setup and GPU upload still happen on the
  owning thread and may hitch at activation.

### Changed

- MCP argument errors are tool results naming the argument and its range, so models can
  correct them; unknown tools stay protocol errors. Tool descriptions say what expressions and
  assignments look like, and `scene_edit`'s lists the words its assignments take (`tint=#rrggbb`
  among them).
- MCP events read as one line each, `#id level scripts/file.rb:line: message`, after the next
  cursor, instead of a JSON dump with absolute backtraces.
- MCP `events` answers in text alone, its cursor first.
- MCP `scene_list` shows 50 objects by default in file mode too, and `limit: 0` shows all.
- The editor bridge's wire version is 2: before a client sends the credential or a request, the
  editor proves with an HMAC of a client nonce that it holds the credential. Discovery deletes
  connection files whose port refuses and skips unproven listeners for a minute.
- A viewport capture is sized against what the bridge carries (the whole reply, the PNG as base64
  text included), drops the alpha channel the viewport does not use, and shrinks a quarter at a
  time from the original picture, so a 512-pixel request no longer comes back 256 wide.
- A script calling `puts`, `print` or `p` is told to use `Debug.log`.
- `Camera.screen_ray` follows the world's picture as the window shows it, render scale and
  recording included (presenters say the size they draw the world at).

### Fixed

- **The Agent panel's tools with a game opened by a relative path**: the editor keeps the game's
  folder absolute, so the agent's MCP server, started in the game's folder, finds it.
- **The agent's scene edits refused as "editor is busy"** while the cursor sat in the Agent
  panel's message box: typing to the agent no longer counts as using the editor.
- **Play pressed by an agent took the keyboard** from the message box the user was typing in:
  the Scene view gets the keyboard only when nobody is typing in a text field.
- **The Agent panel's transcript stopped following** an answer that kept growing after its first
  turn; it now follows while its very end is in view, and a view scrolled up stays where it is.
- **An agent command that is a missing file** was reported as "not found on PATH" (and run through
  `npx` when it named a package); it is now reported as a file that does not exist.
- **"Conflicting ID" warning on the toolbar**: the Hierarchy and Inspector toggles share an icon
  and no longer share an ImGui ID.
- `redgem shot` and MCP `game_shot` crashed when no display was available; they now report it.
  `game_shot` draws in a child process, so a renderer crash cannot stop the MCP server.
- MCP initialization answered `2025-06-18` and `2025-03-26` clients with an unrequested version.
- A missing game folder for `redgem mcp` is reported plainly instead of as a filesystem error.

## [0.4.1] - 2026-10-28

### Added

- **Complete editor MCP controls**: create empty objects and remove subtrees with atomic undo,
  play/pause/resume/stop, advance paused games one fixed frame, and return bounded PNG viewport
  images directly as MCP image content.
- **Live editor tooling**: `--editor-bridge` enables an authenticated loopback endpoint; connect
  with `redgem mcp --editor`. Read unsaved scene state, set existing objects atomically as one
  undo step, select, undo, redo, save explicitly and read the editor's event history. File edits
  remain the default when no editor connection is requested.
- **MCP stdio tools**: `redgem mcp <game>` exposes scene inspection, editing and comparison,
  headless runs, checks, API lookup and cursor-based process events. It supports read-only and
  allow-list options, bounded messages and results, modern per-request metadata and legacy
  initialization. Add `--editor` to attach to the opt-in live bridge.
- **Cursor event history for tools**: process logs can be read from an increasing cursor, with
  bounded pages, level filters and explicit reports of overwritten messages. Custom console
  sinks keep working alongside the history.

- **Reproducible headless runs**: `redgem run` seeds Ruby and particle randomness before scripts
  load, replays keyboard state from a JSON file, checks assertions and stop conditions every frame,
  and prints selected state at a chosen frame interval.

- **Scene comparison**: `redgem scene diff --against` reports added, removed and changed objects
  by persistent identity, including placement, hierarchy, properties, materials and asset content,
  without rewriting either scene file.
- **Stable scene object identities**: command-line object IDs survive saves, renames, reparenting
  and deletion of other objects. New objects, duplicates, pasted objects and imported models get
  their own identities, persisted in the scene file and restored by undo and redo.

- **Several objects at once in the editor**: Ctrl+click and Shift+click in the Hierarchy, Ctrl or
  Shift + click and rectangle selection in the Scene view. The gizmo moves, turns and scales the
  whole selection around its middle or its first object; the Inspector edits what they have in
  common (a dash where they differ); Duplicate and Delete act on all of it, each one undo step.
- **Material pictures in the Inspector**: the color, surface (metallic-roughness), normal,
  occlusion and glow maps of a material are picked from the game's `images/` folder, swapped or
  cleared, and saved inside the scene's `.glb`.
- **Pictures dropped on the editor**: PNG, JPEG and WebP files are copied into the game's
  `images/` folder, which the Project panel lists.
- **Cut, copy and paste** of objects with everything under them, their scripts, properties,
  meshes, materials and pictures: in the same scene, into another scene, or into another editor
  window through the system's clipboard. Paste puts them next to the selection, Paste as Child
  under it.
- **Continuous particle emitters**: attach local emitters to scene objects, with fair shared
  capacity, interpolated movement, teleport resets and correctly aged births. Lit particles can
  receive the sun's shadows.
- **Two-dimensional animation blending**: rectangular blend grids mix clips across two runtime
  parameters, including synchronized normalized playback and networked blend poses.
- **Collision layers**: up to 16 named layers in `game.json`'s `physics` section, with what each
  collides with; a body or trigger goes on one with the `layer` property or `rigidbody.layer =`.
- **Physics queries**: `Physics.raycast_all`, `sphere_cast`, `box_cast`, `capsule_cast`,
  `overlap_sphere`, `overlap_box` and `overlap_capsule`; every query, `raycast` included, takes
  `layers:` and a list of objects to `ignore:`.
- **Forces and body state**: `Rigidbody#add_force` (at a point too), `add_torque`,
  `angular_velocity`, `mass`, `gravity_scale`, `sleep`/`wake`, and switching a body between
  dynamic and kinematic while the game runs.
- **Joints**: `Physics.joint` makes fixed, hinge (limits and a motor), slider, point and distance
  (a rope, or a spring) joints between two bodies or a body and the world; a joint can break past
  a force, be disabled or removed, and goes with its objects.
- **Android in the continuous integration**: every pull request builds the Android player for
  arm64-v8a and x86_64 with the pinned NDK, so an Android-only compile break fails it.
- **Sanitizers in the continuous integration**: the unit, integration, Ruby and command line
  tests run in a build with AddressSanitizer, LeakSanitizer and UndefinedBehaviorSanitizer and in
  one with ThreadSanitizer (`REDGEM_SANITIZERS`, `tools/sanitizers/`), and a third build reports
  the coverage of `src/` as an artifact.
- **Fuzzing**: libFuzzer targets for the glTF loader, picture headers, MessagePack messages, HTTP
  answers and the JSON of glTF extras (`tests/fuzz/`, `REDGEM_FUZZ`), run for a minute each on
  every pull request and longer every night; every build replays their corpora as tests.
- **Warnings as errors**: every workflow builds with `REDGEM_WARNINGS_AS_ERRORS=ON`, so a compiler
  warning in the engine's own code or tests fails it. The dependencies' headers are included as
  system headers.
- **License notices check**: `tools/licenses/collect_notices.py --check` (run by ctest as
  `tools.license_notices_are_up_to_date`) fails when `THIRD_PARTY_LICENSES.md` is not what the
  fetched dependencies make.

### Changed

- The JSON library (`nlohmann_json`) is downloaded with a pinned SHA-256 checksum, as every other
  fetched archive is.

## [0.4.0] - 2026-10-25

### Added

- **Scatter distance LODs**: a scattered model can name simpler versions of itself for the
  distance, drawn in its place farther away.
- **Clearcoat materials**: the glTF clearcoat layer, with its coating maps, imported, edited and
  saved.
- **Animated water**: a horizontal water material with moving waves, depth absorption,
  screen-space refraction and reflections, and foam along the shore.
- **Water ripples**: bodies falling into, leaving or moving along water make ripples by
  themselves, with no splash call or water collider.
- **Animation state graphs**: clip states and one-dimensional blend trees declared in a script,
  each character's graph its own, with the blended pose sent over the network.
- **Particle sun shadows**: particles can cast the sun's shadow (opt-in), following their fading
  and flipbook cells.
- **Several scenes in the editor**: open a scene from the Scenes folder or File > Open Scene,
  make one with File > New Scene, save it under another name with File > Save Scene As. Play
  starts from the open scene.
- **Input actions and rebinding**: a game declares its actions and axes in `game.json` or with
  `Input.define_action` and `Input.define_axis`; players rebind them (`Input.bind`,
  `Input.capture_next`), and their changes are kept per game. Up to four gamepads, each action
  and axis read per pad.
- **Positional audio**: `Audio.play_at` places a sound in the world, panned and fading with its
  distance from the listener (`Audio.listener`), moved with `Audio.move`.
- **Unicode text and game fonts**: UI text draws letters beyond Latin-1 (the euro sign, Polish,
  Turkish, Greek, Cyrillic), and a game can use its own font from `fonts/` with `UI.font`.
- **WebP images** in scene materials, the HUD, particles and sky pictures, including glTF's
  `EXT_texture_webp`.
- **Runaway scripts are stopped**: a script call that runs longer than `script_budget_ms` (from
  `game.json`, 1 s by default) is stopped with a `ScriptTimeout`, and the game goes on.
- **Crash reports**: when a built game crashes, it writes a report beside its save
  (`<id>-crashes/`).
- **Display settings for players**: windowed, fullscreen and borderless modes, a resolution from
  the monitor's sizes, a render scale (50% to 200%), vsync and a frame-rate cap, quality presets
  (low to ultra, and custom) that cap what a level's environment asks for, and a master volume.
  `game.json` gives the defaults; the `Settings` module reads and changes them, and the built
  game keeps them per game (the editor's Play, servers and tests keep nothing). The player's
  volume multiplies the game's own.
- **Settings screen and widgets**: `GameMenu` has a settings screen reached from its title and
  pause screens, built from the new `UI.toggle`, `UI.choice` and `UI.slider`. The keyboard and a
  gamepad move a focus between widgets and buttons (`UI::Focus`).
- **Controls page**: the settings screen leads to each player's keys and gamepad buttons for
  every action and axis, rebound by pressing the new one, with keys bound twice marked and a
  reset to the game's. `Input.axis_stick` says which stick moves an axis; `redgem-test --after`
  starts a game again after an earlier test's run, with what that run kept.
- **Game icon, version and splash picture**: `game.json` can give a game an `icon`, a `version`
  (read by scripts as `Game.version`) and a `splash` picture shown while it loads. Builds turn the
  icon into each system's own: inside the Windows `.exe`, a menu entry and icon on Linux, an
  `.icns` in the Mac app, launcher icons on Android.
- **Mac apps**: a build for the Mac is an `.app` with the game, its icon and its description
  inside, signed ad hoc.
- **Android App Bundles**: `redgem build ... --target android --bundle` makes an `.aab` for Google
  Play (with Google's bundletool).
- **`redgem --version`** says which version of RedGem it is.
- **`redgem scene list|get|set|add|remove`**: a scene read and changed from the command line as
  short text, one line per object, objects named by a short id (`#12`), a path or a name; saved
  as the editor saves it.
- **`redgem run`** plays a game with no window for a while and says each script error once, with
  its file and line; **`redgem shot`** saves a picture of a game at a moment.
- **`redgem check`** looks a game over (scripts compile, scenes read, attached scripts are there
  and define their class) and, with `--run-tests`, runs its tests: **`redgem-test --all`** runs
  every test of a game, a line per file.
- **`redgem api`**: the scripting API as an index, a class or a search, and as JSON for tools,
  from `docs/scripting/api.json`, which tests keep in step with the engine; the manual's API page
  is made from it, a section per class.
- **A guide in every new game**: `AGENTS.md` (layout, commands, conventions, the 25 calls used
  most) and a `CLAUDE.md` that points at it; see "Making games with an AI assistant".
- **Hints with common errors**: a mistyped method of an engine class, a class no script defines,
  a scene the game lacks.
- **`llms.txt` and `llms-full.txt`**: the manual for coding assistants, written by the docs build.
- **CHANGELOG.md**: this file.

### Changed

- **An Android app asks for the network only when its game goes online**: when its `game.json`
  says `"network": true`, or says nothing and its scripts call `Network` or `HTTP` (the build then
  warns to say so). The platformer demo and template say it.
- **Saves are flushed to the disk** before they replace the previous one, and the previous save is
  kept beside it as `<name>.bak`. A damaged save is moved aside to `<name>.damaged` (never written
  over), the backup is loaded and put back in its place, and the log names both files. A save that
  cannot be read is left alone, and the game runs without saving.
- **A missing or unreadable image** shows as a magenta-and-black checkerboard, with one warning,
  instead of disappearing.
- **Water looks closer to real water**: shore foam measured along the surface, broader fine
  detail on the waves, smoother highlights, and better refraction and wave filtering.
- **KNOWN_LIMITATIONS.md** lists what stands between the engine and a 1.0.
- **A gamepad's A picks the focused option** of a menu, not always the first one.
- **What the graphics card cannot do** (several samples a pixel, temporal anti-aliasing) is dropped
  in one place, as a quality that does not allow it would drop it.

### Fixed

- **Water refraction on sloped floors**: the bottom seen through water is traced along the
  refracted ray, so a slope or a nearby rock is no longer sampled in the wrong place.
- **Temporal anti-aliasing under fast motion**: history that no longer matches is dropped when the
  camera moves fast or an edge opens up, instead of smearing.
- **Temporal anti-aliasing when an object goes away**: history is checked against the previous
  frame's depth, so a removed object no longer leaves a ghost behind.
- **Security fixes from an audit**: scripts can no longer free objects the engine still uses; a
  build refuses to replace a folder that holds the game, and never ships signing keys; vectors
  out of range from the network arrive as plain hashes; `Network.authenticate` is asked about a
  server room's first player too; every host limits floods of messages; the relay finds a room's
  members without scanning every connection; a cut HTTPS answer is no longer taken as whole;
  login tokens are hidden in message logs; the server's save database is readable only by its
  owner.
- **A guest that keeps playing while its host stalls** is no longer dropped as a flood when its
  backlog arrives late.

## [0.3.0] - 2026-10-18

### Added

- **Dedicated server**: `redgem-server` runs a game with no display, for players to join. Each
  room runs on its own thread, and the server's `Save` is a SQLite database. A game can approve
  each player who joins (after a login, for example), in relay rooms too.
- **Big outdoor worlds**: skeletons of up to 1024 bones (no more fixed shader limit), thousands of
  copies of a model drawn at once with `Scatter.place`, and animations kept in step across
  machines.
- **Texts in translation files**: every text the editor and games show lives in a locale file
  (English for now), so a game can be translated.
- **Effects and materials**: particles that change size, color and transparency over their life,
  flipbook particles, soft and lit particles, lights whose color and brightness scripts change,
  and blended or dithered (see-through) materials.
- **Outdoor lighting**: the sky picture (HDR) lights the scene, cascaded soft shadows from the
  sun, MSAA, and Scatter copies with tints, fading in the distance and normals that follow the
  ground.
- **Temporal anti-aliasing**: `antialias = "temporal"` smooths edges and shimmering foliage.
- **Record a game to a video**: `redgem <game> --record out.mp4` plays the game frame by frame
  into a video, at any size (needs ffmpeg).
- **macOS 11** is the oldest macOS the downloads run on.

### Changed

- **Multiplayer messages in a compact binary format**: smaller and faster than before, with
  positions sent as compact changes. Games of 0.2.0 and 0.3.0 do not play together, and say so.
- **The Linux download** needs glibc 2.38 with GCC 13's libstdc++ or newer (Ubuntu 24.04 and
  later).

### Fixed

- **Many fixes** from reviews of the work above, of multiplayer and the dedicated server, and of
  the engine's correctness (object identity, handles, number rules, a native `Vector3`).

## [0.2.0] - 2026-10-15

### Added

- **The editor on macOS**, Apple Silicon and Intel (built and tested on machines without a
  graphics card, not yet on a real Mac).
- **Your own models and sounds**: drop `.glb` files and sounds from your file manager onto the
  editor window.
- **A game has an `id`** in `game.json`, so its save survives moving the folder.

### Changed

- **Terrain is easier to find and use**: new ground comes with the brush on, and the Scene view
  says how to sculpt.
- **Templates are plain folders**, and the title, pause and end screens exist once (`GameMenu`).
- **A built game is `redgem-player`**, the small program that plays a game and nothing else; the
  relay is its own program, `redgem-relay`.
- **The engine's code was reorganised** into small files with one job each, with many new tests
  (783 unit cases). Games written for 0.1.0 work unchanged.

### Fixed

- **Multiplayer**: a spawned object its owner destroys is gone on every machine; messages that
  arrive just before a disconnect are delivered; resend requests are rationed.

## [0.1.0] - 2026-10-12

First experimental release.

### Added

- **Linux (x86_64)**: unpack and run `bin/redgem`. Needs OpenGL 3.3, a processor with AVX2 and
  glibc 2.39 or newer (Ubuntu 24.04 and later). Builds games for Linux, Windows and Android.
- **Windows (x86_64)**: unpack and run `redgem.exe`. Compiled from Linux and only tried under
  Wine so far. Builds games for Windows.
- The platformer, driving and city demos.

[Unreleased]: https://github.com/carlosdanielpohlod/redgem/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.9.0...v1.0.0
[0.9.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.8.1...v0.9.0
[0.8.1]: https://github.com/carlosdanielpohlod/redgem/compare/v0.8.0...v0.8.1
[0.8.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.7.0...v0.8.0
[0.7.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.6.1...v0.7.0
[0.6.1]: https://github.com/carlosdanielpohlod/redgem/compare/v0.6.0...v0.6.1
[0.6.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.4.1...v0.5.0
[0.4.1]: https://github.com/carlosdanielpohlod/redgem/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/carlosdanielpohlod/redgem/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/carlosdanielpohlod/redgem/releases/tag/v0.1.0
