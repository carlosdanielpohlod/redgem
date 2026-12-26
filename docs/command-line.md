---
description: "redgem scene, run, shot and check: read and change scenes as text, play with no window, take pictures, check a game."
---

# The command line

For an MCP client, `redgem mcp <game> --read-only` exposes scene and API inspection over stdio.
See [MCP tools](mcp.md) for editing, headless runs, process events and permission options.

Besides opening the editor (`redgem my_game`), playing (`redgem my_game --play`, with
`--scene <name>` to start on another scene, as a `--record` video can: see
[Recording a video](shipping.md#recording-a-video)), making a game
(`redgem new`) and building one (`redgem build`), `redgem` has tools that answer in a few lines
of text and end: they read and change a scene, play the game with no window, take a picture of
it, look it over, and say what the scripting API has. They are made for scripts, terminals and coding assistants: what they say
is short, and every problem they report says where it is and what to do instead.

Each one says more with `--help`. They end with exit code 0 when everything went well, 1 when
something is wrong with the game, and 2 when the command line was not understood.

## `redgem new`: make a game from a template

```console
$ redgem new games/my_game --template third-person
created games/my_game (third-person). Open it with: redgem games/my_game
```

The templates (the project hub offers the same ones):

| Template | What the game starts with |
|----------|---------------------------|
| `empty` (unless another is asked for) | Ground, sun, camera and a spinning cube |
| `platformer` | A hero that runs, jumps and collects coins, its menus and online play |
| `third-person` | A hero that walks and jumps, the camera behind it orbited by the mouse or the right stick |
| `top-down` | A hero seen from above, walked by the keys or the stick or sent to a spot by a click |
| `menu-only` | A title screen, the engine's settings and controls pages, and rolling credits: no 3D play |
| `multiplayer-levels` | Two levels played together (host, join or a dedicated server), a spawn point per player, a save, an NPC and a quest (see [A game of levels played together](multiplayer-levels.md)) |
| `fps` | First person in a walled yard: a blaster with hit regions (a head shot kills), health, two teams fighting rounds to five wins, a bot, and play online with the host deciding every hit |

The `third-person`, `top-down`, `menu-only`, `multiplayer-levels` and `fps` games come with tests
of their own (`tests/`), which `redgem check --run-tests` runs. Every new game also comes with
`.github/workflows/test.yml`, a GitHub Actions workflow that runs them on pushes and pull requests
(see [Testing your game](testing.md#running-the-tests-on-every-push)).

## `redgem build`: make a standalone game

```bash
redgem build <game_dir> <out_dir> [--target linux|windows|macos|android] [--bundle] [--loose]
```

Makes the game for players in `<out_dir>`: the player named after the game, with the game's files
packed into one archive, `game.rgpak` (for the Mac, an app; for Android, an `.apk`, or with
`--bundle` an App Bundle). `--loose` keeps the files as they are, in a `game/` folder, to look
into a build while debugging it. See [Building and sharing](shipping.md).

## `redgem scene`: read and change a scene

A `scene.glb` is a binary file. `redgem scene` shows it as text, one line per object, and changes
it through the same code the editor saves with, so a scene changed here is saved exactly as the
editor would save it.

```console
$ redgem scene list games/platformer
scene main: 28 objects (#id name, then what differs from the defaults)
#0 Ground pos=0,-0.5,-4 scale=14,1,14 collider=box
#4 MovingPlatform pos=0,1.5,-25 scale=3,0.5,3 scripts=Mover axis=x body=kinematic distance=2.5 speed=1.2
#5 Player pos=0,1.1,0 scripts=Player body=character jump_speed=9 speed=6 tag=player
  #6 Visor pos=0,0.45,-0.35 scale=0.5,0.2,0.12
#7 Coin1 pos=0,1,-4 scripts=Coin tag=coin trigger=true
#24 Camera pos=0,6,9 rot=-28.6,0,0 camera scripts=CameraFollow distance=9 height=5 target=Player
#25 Sun pos=5,12,5 rot=-44.8,24.4,0 light=sun
...
```

A line says only what differs from an object's defaults: its position (`pos`, meters), rotation
(`rot`, degrees about X, Y and Z), scale when it is not 1, the mesh it shows when it is named
otherwise than the object, its light or camera, the classes of its scripts, and its custom
properties. Children are indented under their parent. `--depth 0` lists the top objects alone;
`--limit N` stops after N lines (200 unless said; `--limit 0` lists all).

**Naming an object.** `#12` is a persistent object identity, independent of its place in the
scene file. A path (`Player/Visor`) or a name works too when only one object has it; a name several
objects share is refused, with each of them listed by id and path. Identities survive saves,
renames and reparenting. New objects get hexadecimal identities: take them from `scene list` or
`scene add` and pass them back unchanged.

| Command | What it does |
|---------|--------------|
| `redgem scene list <game>` | every object, a line each |
| `redgem scene get <game> <object>` | everything about one object: its path, parent, placement, mesh and materials, light, camera, scripts, properties and children |
| `redgem scene set <game> <object> key=value...` | changes the object and saves the scene |
| `redgem scene add <game> <name> [--from <object>] [--parent <object>] [key=value...]` | adds an empty object, or a copy of another (with its children), and saves |
| `redgem scene remove <game> <object>` | removes the object and its children, and saves |
| `redgem scene compact <game>` | rewrites the scene with repeated data written once and without data no object uses, and says how many bytes it left out |
| `redgem scene diff <game> --against <before.glb>` | compares the current scene with an earlier save, without changing either file |
| `redgem scene overrides <game> <placement>` | lists what a [prefab placement](prefabs.md#overrides) overrides, a line per field (`lid position=0,3,0`; `.` is the placement itself) |
| `redgem scene override <game> <placement> <part> key=value...` | overrides fields of an inherited part (the keys of `set` but `name` and `parent`; `prop.key=` drops a property the file gives; `removed=true`), and saves |
| `redgem scene revert <game> <placement> [<part> [<field>]]` | drops one overridden field, a part's overrides, or all of them, and saves |
| `redgem scene apply <game> <placement>` | writes the placement's overrides and added children into its prefab file, and takes them off the placement |
| `redgem scene unpack <game> <placement>` | replaces the placement with plain objects from its prefab file, its overrides applied |
| `redgem scene diff <game> --revision <revision>` | compares the current scene with the scene a Git revision saved (`HEAD`, `HEAD~1`, `main`, a commit hash); `--against <revision>` does the same |

Every command takes `--scene <name>` for another scene than `scene.glb`: `--scene level2` is
`scenes/level2.glb`.

For `diff`, save a copy of the scene before editing, then pass that file to `--against`; in a
game kept in Git, pass a revision instead (`--against HEAD` shows what changed since the last
commit). `--against` takes a file that is there, or a name ending in `.glb`, for an earlier save,
and anything else for a revision; `--revision` takes a revision only. A revision is read with
`git rev-parse` and `git show` (so `git` must be on the `PATH`). A revision that is not there, or
a game in no repository, ends with an error that says so. A scene kept in Git LFS is a pointer
file at a revision, and `git show` reads that pointer, not the scene: the diff ends with an error
saying the scene is in Git LFS (an earlier save on disk that is a pointer file says the same of
itself); fetch that scene with Git LFS into a file of its own and compare with that file. Objects
are matched by their persistent identities: a rename or a reordered node array does not create
a new object. The summary counts added, removed and changed objects; details show the fields
that changed, including placement, hierarchy, properties, materials, image bytes, geometry,
cameras, lights, skin bindings and animation keys. Geometry and binary assets show content
fingerprints. Unused assets and glTF data the engine does not load are outside this comparison.
Re-encoding an image changes its fingerprint even if it looks identical.

`--limit N` bounds the detail lines (50 by default, `0` for all); the summary always counts every
object. Numeric object and material fields tolerate float differences up to 0.00001; custom
properties and fingerprinted asset values are compared exactly. Use an earlier save of the same
scene: independently exported scenes without persistent
identities cannot reliably identify the same objects.

What `set` (and `add`) take:

| Word | Effect |
|------|--------|
| `position=x,y,z` (or `pos=`) | where it is, in its parent's space |
| `rotation=x,y,z` (or `rot=`) | its rotation, in degrees |
| `scale=2` or `scale=1,2,1` | its size |
| `name=Gate` | a new name |
| `parent=Level` | moves it under another object, keeping where it is in the world; `parent=` moves it to the top |
| `prop.speed=2.5` | a custom property: `true`/`false`, a number, or a text (`prop.label="Big coin"`); `prop.speed=` removes it. A text that reads as a number is given in quotes that reach redgem: `prop.code='"12"'` (a list shows it as `code="12"`) |
| `script+=Door`, `script-=Door`, `script=Door,Sound` | attaches a behaviour, takes one off, or sets the list (`Door` is `scripts/door.rb`) |
| `light=spot` | a light's kind: `sun`, `point` or `spot` (the object must have a light) |
| `light_color=#ffcc88` or `light_color=1,0.8,0.5` | a light's color, each channel 0 to 1 |
| `light_intensity=500` | watts for a point or spot light, W/m² for a sun |
| `light_range=12` | how far a point or spot light reaches, in meters (0: the engine's default) |
| `spot_cone=15,30` | a spot light's inner and outer cone, in degrees |
| `camera_fov=60`, `camera_near=0.1`, `camera_far=500` | a camera's vertical field of view (5 to 150 degrees) and clipping distances (`camera_far=0`: the engine's own, 1000 m). The game and the editor's view draw as far as `camera_far`; `camera_near` is kept in the scene but not used yet |

```console
$ redgem scene set games/my_game Coin1 position=1,2,3 script+=Spinner
#7 Coin1 pos=1,2,3 scripts=Coin,Spinner tag=coin trigger=true
note: scripts/spinner.rb does not exist yet; it must define class Spinner
$ redgem scene add games/my_game Coin6 --from Coin5 position=3,3,-31
#27 Coin6 pos=3,3,-31 mesh=Coin5 scripts=Coin tag=coin trigger=true
```

A copy made with `--from` of a `prefab = true` template is an object of the scene, not another
template. Names are made unique as the editor makes them (`Wall`, then `Wall.001`), by `add` and
by `name=` alike; a name that starts with `#` or holds a `/` is refused, since it would read as an
id or a path.

The words of a `list` line are what `set` takes back: `pos=`, `rot=`, `scripts=Coin,Spin` (the
list of scripts), and a property as `speed=6` as well as `prop.speed=6`. A key that is a typo of
one of `set`'s (`positon=`) is refused rather than made a property; `prop.` makes any key a
property. `mesh=`, `light=` and `camera` say what an object is: they are taken back as they are,
and not changed.

## `redgem run`: play with no window

```console
$ redgem run games/my_game --seconds 3
error: scripts/coin.rb:12: Coin#update on 'Coin1' (behaviour disabled): undefined method 'spin' (NoMethodError)
ran main for 180 frames (3 s): 1 errors, 0 warnings
```

It plays the game with no window and no sound for a while (5 seconds unless `--seconds N` or
`--frames N` says otherwise), each frame one fixed step of the game (1/60 s, unless its `game.json` sets a
`tick_hz`: see [Tick rate](scripting/gameplay.md#tick-rate)) with nothing pressed, so the same
run gives the same answer every time. It says each warning and error once (with how many times it
came), led by the place in the game's scripts it points at, then one line of summary, and ends
with an error when a script failed. `--scene level2` starts on another scene. What the game saves
goes to a folder of the run's own, deleted afterwards: a run never touches your progress.

`--input plan.json` plays input from a JSON list of events, each at a zero-based frame. An event
holds keys, mouse buttons, gamepads and fingers on the screen until the next one, and may click,
tap or turn the wheel for its frame only:

```json
[
  {"frame": 0, "keys": ["w"], "mouse": {"x": 320, "y": 180, "buttons": ["left"]}},
  {"frame": 30, "mouse": {"click": ["right"], "wheel": 1}},
  {"frame": 45, "pads": [{"pad": 0, "buttons": ["a"], "axes": {"left_x": -1}}]},
  {"frame": 60, "touch": {"x": 0.5, "y": 0.5, "normalized": true}},
  {"frame": 90, "tap": {"x": 100, "y": 200}},
  {"frame": 105, "touches": [{"id": 1, "x": 100, "y": 180}, {"id": 2, "x": 582, "y": 288, "tap": true}]},
  {"frame": 120, "keys": []}
]
```

Points are in screen pixels, or fractions of the screen with `"normalized": true`; a finger is
the pointer, as on a phone. `"touches"` lists every finger at once: the first is the pointer, and
together they work a phone's on-screen controls (the stick and buttons standing in for the first
gamepad). `--seed`, `--assert`, `--until` and `--print` make a run that checks
itself; [Making games with an AI assistant](assistants.md#repeating-a-headless-session) has every field.

`--profile` times each frame and samples the scripts, as `Debug.profiling = true` does in the
game (see [Find the slow scripts](scripting/gameplay.md#find-the-slow-scripts)). After the run it
says where the time went:

```console
$ redgem run games/my_game --frames 120 --profile
profile of the last 120 frames: 812.4 steps a second with no window
  frame 1.23 ms on average, 3.40 ms at most
  update 0.80 ms on average, 2.10 ms at most
  physics 0.31 ms on average, 0.90 ms at most
scripts: 523 samples over the whole run; the methods most often running their own code:
  Enemy#update 41.5% self, 52.0% total
ran main for 120 frames (2.00 s): 0 errors, 0 warnings
```

The times are of the last 120 frames; the script samples are of the whole run, and leave out
the run's own `--assert`, `--until` and `--print`. It lists the 10 methods with the most samples. A run has no
window, so the times are the game's own work (scripts, physics, the scene) as fast as the machine
plays it: nothing is drawn, and nothing waits for the screen.

## `redgem shot`: a picture of a moment

```console
$ redgem shot games/my_game shot.png --at 2
saved shot.png (512x288, scene main at 2 s, quality ultra)
graphics memory: 2310 of 6141 MB used
graphics card: 9.4 ms a frame (prepare 0.2, shadows 2.1, reflection 0.6, surfaces 4.8, motion 0.1, temporal 0.3, occlusion 0.3, post 0.4); the program spent 1.2 ms sending it, in 214 mesh draws of 0.30 million triangles (shadows 0.15, reflection 0.03, surfaces 0.12) (the mean of up to 60 frames before the picture)
frame rate: 106.4 frames a second (the slower of the graphics card and the program sets the pace)
```

It plays the game to that moment (1 second unless `--at` says otherwise; `--frames N` counts fixed
steps instead; at most an hour of the game, as for `run`) the way `run` does, draws
every frame off screen, and saves the picture of the one asked for. Small unless asked otherwise:
`--size 1280x720` for more. `--camera Name` shows the game through the camera of that object
instead of the scene's first camera, and `--from x,y,z --look-at x,y,z` through a still camera of
its own at that point, looking at the other; `--scene` starts on another scene. `--fov degrees`
(5 to 150, vertical, the range `camera_fov` takes) is the lens of whichever camera shows it: the
still camera, the `--camera` one, or the scene's first. Without it the camera keeps its own lens
(the still camera's is the default 45 degrees). It needs a graphics card:
it opens a hidden window to draw with. The same moment gives the same picture.

The last line tells how much of the graphics card's memory the game used, when the driver says
(NVIDIA's tell used and total, AMD's what is free). A shot fails, with a non-zero exit, when the card
ran out of memory, or when the picture came back see-through over much of it (a picture the card did
not draw whole). The picture is still saved, for a look at what went wrong. Too many or too large
textures are the usual cause: use fewer or smaller ones, or a smaller `--size`.

The line after it is what a frame cost, the mean of up to 60 frames before the picture (all of them
for an earlier picture, the first frames' loading included): the graphics card's time on each pass
that took any (timer queries, answered a few frames late, so its frames end a few before the
picture), the program's time sending them, its instanced mesh draws, and the triangles of those draws, in all and pass by
pass (every copy of a mesh counts its own, so the shadow maps count a mesh once per cascade it
falls in; the sky and particles are not counted). The passes are the frame's data and lights (prepare), the sun's shadow maps, the
reflection probe, the lit surfaces (sky, opaque and cut-out objects, terrain, decals; with temporal
smoothing they write their motion too), the motion vectors (a resolve of the lit pass's motion, or,
on OpenGL ES with `msaa`, a second draw of the opaque objects), see-through surfaces (water among them), particles (with the view model and the resolve of
the samples), temporal smoothing, ambient occlusion with contact shadows and the rest of post-processing. Where the card
cannot time (OpenGL ES, or a driver without timer queries), or the shot ends before it answers,
it says so instead.

The last line is how many such frames fit in a second: 1000 over the slower of the card's time and
the program's. It counts drawing only, not the game's scripts and physics, and leaves out waiting
for the screen. A shot draws at the game's own quality (`display.quality` in `game.json`, else the
one picked for the card, or what the game's scripts set it to); the first line names it.
`--quality low` (or `medium`, `high`, `ultra`, or `custom` for the game's own custom settings)
draws it at another one instead, to see what each preset costs on this card.

### Moving: how smooth a walk or a flight is

```console
$ redgem shot games/my_game walk.png --at 6 --from 0,2,40 --look-at 0,2,0 --to 0,2,5
...
moving: 360 frames, 14.2 ms a frame on average, 41.8 ms at the 99th percentile, 96.3 ms at worst; 5 stalls (frames over 28.4 ms, twice the mean) (shader compile 1, texture upload 3, nothing counted 1)
  step 12: 96.3 ms (2.1 of them the game's step, the rest drawing), shader compile
  step 140: 44.0 ms (1.8 of them the game's step, the rest drawing), texture upload
```

`--to x,y,z` moves the camera of `--from` and `--look-at` in a straight line to that point by the
picture's moment, looking the same way all along, and then says how smooth its frames were. A
frame's time runs from the end of the frame before to its own end: its step (scripts, physics),
its drawing and the wait for the graphics card, which is let run at most two frames behind. The
first frame, which sends the scene to the card, is left out. A stall is a frame over twice the
mean. The 10 slowest are listed, each with what most likely held it up, looked for in that frame
and the two before it (the card may still have been on their work): a shader compiled, a scene
streamed in (readied while another was shown, or taken whole), or a texture or a mesh sent to the
card. "Nothing counted" means none of these: the driver, the scripts, physics or another program.
How much of the frame was the game's step (scripts, physics) tells those apart.

## `redgem check`: look a game over

```console
$ redgem check games/my_game
error scripts/coin.rb:5: syntax error, unexpected end of file, expecting "'end'" (SyntaxError)
error scene main #20 Goal: scripts/goal_post.rb is not there; did you mean goal.rb?
error scripts/door.rb does not define class Door (attached in scene main #8 Door)
check: 3 errors, 0 warnings (12 scripts, 2 scenes)
```

Without playing the game it checks that every script compiles, every scene reads (with what the
loader warns of), every script a scene attaches is there and defines the class its name says, and
every `sky_image` is in `images/`. What `game.json` says that cannot be used is said too: a value
the game would silently replace with a default (its script budget, tick rate, body limit, network
rates, prefab budget, `pack_files`) is an error, and a section a build or a part of the game
cannot use (Android, id, servers, navigation, movement validation, interface, textures, physics
layers) is a warning. It lists a screenful of problems (`--all` lists every one).

`--run-tests` then runs the game's own tests (`tests/*_test.rb`, see
[Testing your game](testing.md)) with `redgem-test`, system tests with no window, and adds a line
per failure with the first error it said. The tests are stopped after 120 seconds
(`--tests-timeout <seconds>`, 1 to 600, gives another limit) and the check says so, keeping the
results already said, so a test that never ends holds nobody for good:

```console
$ redgem check games/my_game --run-tests
FAIL tests/score_test.rb: FAIL ScoreTest#test_a_coin_is_worth_ten: RedGemTest::Failure: expected 10, got 1
tests: 3 passed, 1 failed
check: 0 errors, 0 warnings (12 scripts, 2 scenes)
```

## `redgem api`: the scripting API

```console
$ redgem api Transform
Transform: Where an object is, how it is turned and how big it is.
  position -> Vector3             its position in the world (Vector3)
  position = Vector3 vector       moves it; a physics object is teleported
  rotate(Vector3 degrees) -> void turns it by those Euler degrees
  look_at(Vector3 | GameObject target, Vector3 up = Vector3.up) -> void turns it to face a point
  ...
```

`redgem api` alone lists the classes, a line each; `redgem api <Class>` the methods of one, each
with the types of its parameters and of what it returns; `redgem api --search <word>` the methods
that have to do with a word (at most 20). `--json` says the
same as data, for tools. It is the [API reference](scripting/api.md), which `--markdown` writes,
and which is made from `docs/scripting/api.json`. What may change in any release says
`(experimental)`, and has a `"stability": "experimental"` in `--json`; the rest is stable (see
[API stability](scripting/stability.md)).

`--rbs` writes the API as Ruby type signatures (RBS), the file
[`docs/scripting/redgem.rbs`](https://github.com/carlosdanielpohlod/redgem/blob/main/docs/scripting/redgem.rbs)
holds. Every new game has them as `sig/redgem.rbs` (left out of its builds), where an editor's
Ruby language server finds them: completion, the line about each method on hover, and type checks
of the game's scripts. With [Steep](https://github.com/soutaro/steep), a `Steepfile` at the top of
the game is enough:

```ruby
target :game do
  signature "sig"
  check "scripts"
end
```

Each class and method there is annotated `%a{redgem:stable}` or `%a{redgem:experimental}`.
After updating the engine, `redgem api --rbs > sig/redgem.rbs` brings a game's signatures up to
date. Types are written in a small language: `Integer`, `Float`, `Numeric`, `String`, `Symbol`,
`bool`, `nil`, `untyped`, `Color` (a name such as `:orange`, or `[r, g, b]`), the API's classes,
`Array[T]`, `Hash[K, V]`, `Range[T]`, tuples such as `[Integer, Integer]`, unions such as
`GameObject | nil`, and blocks such as `{ (Float) -> void }`; `void` returns nothing to use.

## `redgem assets` and `redgem templates`: find a file or a template

```console
$ redgem assets games/my_game orc
texture images/orc.png
model models/enemies/orc.glb
model models/orc_boss.glb
script scripts/orc_brain.rb
$ redgem assets games/my_game --kind sound --tag ui
sound sounds/ui/click.wav
$ redgem templates jump
platformer: Run, jump and collect coins
third-person: Walk and jump, the camera behind you
```

`redgem assets <game> [words...]` lists the game's assets whose name or folder has every word,
case aside, a line each: its kind and its path inside the game. A script also matches the class
and module names it defines (`redgem assets games/my_game OrcBrain` finds the script defining
`OrcBrain`, assigning it with `OrcBrain = Class.new`, or aliasing it with
`OrcBrain = OtherBrain`), read from its `class` and `module` lines, its `Class.new`,
`Struct.new` and `Module.new` assignments and its one-line aliases of another constant without
running it. A model (a prefab too) also matches the names inside it (its meshes, materials,
nodes, animations, images, skins, cameras and punctual lights), read from its glTF (a `.gltf`
file, or a `.glb` file's JSON chunk) without loading it. An asset's kind is its folder:
`model` (`models/`), `texture` (`images/`), `sound` (`sounds/`), `script` (`scripts/`) and
`prefab` (`prefabs/`); its tags are the subfolders it is in (`models/enemies/orc.glb` is tagged
`enemies`). The best matches come first: a name that is the word, then one that starts with it,
a name inside it that is the word, one that holds it, a name inside it that starts with it, a
tag that is the word, a name inside it that holds it, and last the rest of the path; ties go by
path.
`--kind` and `--tag` keep one kind or one tag, and `--limit N` shows the best N (20 unless said,
`0` for all). No words lists everything. It searches at most 10,000 files of each kind, and says which folder held more. `redgem assets <game> --settings <asset> [field=value...]`
lists or sets a model's, texture's or sound's [import settings](import-settings.md#from-the-command-line). `redgem assets <game> --bake <model> [--out <file>] [--replace] [field=value...]` writes the model with its settings applied and its levels of detail made, as a GLB of its own ([baking](import-settings.md#baking-a-model)). `redgem templates [words...]` does the same for the
templates `redgem new --template` takes, by their names and descriptions. Both are MCP tools too
(`asset_search`, `template_search`, see [MCP tools](mcp.md)).

## `redgem symbolize`: a crash report's functions

```console
$ redgem symbolize crash-20261024-130509.log --symbols redgem-symbols
...
Backtrace:
  Arena.exe+0x1a2b  in redgem::Engine::step() at src/app/engine.cpp:120
  ntdll.dll+0x5000
```

A built game's crash report says where the program was as offsets into it. `redgem symbolize`
finds, in the file or folder `--symbols` names (the current folder unless given), the player
whose build id is the one on the report's `Build:` line, and adds the function, and the file and
line where the symbols have them, to each frame of it. The symbols of a release's players are
its `redgem-symbols-<system>.zip` assets (see [Shipping](shipping.md#crash-reports-and-symbols)).
It ends with 1, saying the builds it found, when none is the report's; with 2 when the line is
not understood. Addresses are looked up with `llvm-addr2line` or `addr2line` from the `PATH`, or
with the program `--tool <program>` names.

Errors that `run` and `shot` report come with a hint when they are common ones: a mistyped method
of one of the engine's classes gets the names near it, a class no script defines the file it is
looked for in, a scene the game lacks the scenes it has.
