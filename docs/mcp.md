---
description: "redgem mcp: MCP over stdio for one game, with scene tools, asset and template search, scene diffs against Git, headless runs with input replay, game_query, game_shot and game_eval, the live editor, bounded events and explicit permissions."
---

# MCP tools

Start a local MCP server for one game:

```sh
redgem mcp /path/to/game --read-only
```

Configure your MCP client to launch the `redgem` executable with those arguments. It reads
newline-delimited JSON-RPC from standard input and writes only protocol responses to standard
output. Native library output goes to standard error. Closing input stops the server.
By default it opens no listening socket and works on files. Add `--editor` to connect to an
editor that explicitly enabled its local bridge (see below).

The server supports the MCP `2026-07-28` per-request metadata protocol and the `2025-11-25`,
`2025-06-18` and `2025-03-26` initialization handshakes (a client asking for one of them gets it). Modern clients can discover capabilities with `server/discover` and
must supply their protocol version and client capabilities in each request's `params._meta`.
Legacy clients send `initialize`, then `notifications/initialized`, before using tools.

## Tools and permissions

| Tool | What it does |
|------|--------------|
| `scene_list` | Lists objects, taking optional `scene`, `limit` (default 50, `0` for all) and `depth`. |
| `scene_get` | Reads one `object` by persistent `#id`, unique name or hierarchy path. |
| `scene_edit` | Changes objects (see [Editing objects](#editing-objects)): `action` `set`, `add`, `duplicate`, `group` or `remove`, on `object` or several `objects`, with `assignments` (`key=value` strings) and `object_assignments` (words of their own per object, for `set` and `duplicate`), `kind`, `from`, `parent`, `scene`. Removal requires `confirm: true`. Saves the scene file. |
| `scene_prefab` | A [prefab placement](prefabs.md#overrides)'s overrides (see [Prefab placements](#prefab-placements)): `action` `overrides`, `override`, `revert`, `apply` or `unpack`, on `object`. |
| `scene_diff` | Compares with an earlier scene file named by `against` (a `.glb` inside the game), or with the scene as a Git `revision` saved it (`HEAD`, `HEAD~1`, `main`, a commit hash). Takes one of the two. A scene kept in Git LFS is a pointer file at a revision (and an `against` file can be one too): that fails saying the scene is in Git LFS, instead of reading the pointer as a scene. |
| `asset_search` | Finds the game's assets by the words of `query` in their name or folder (a script also by the class and module names it defines or aliases, a model by the names inside it: its meshes, materials, nodes, animations, images, skins, cameras and punctual lights), best match first: a line each with the kind and the path. `kind` keeps one kind (`model`, `texture`, `sound`, `script`, `prefab`: the folders `models/`, `images/`, `sounds/`, `scripts/`, `prefabs/`), `tag` the assets inside a subfolder of that name; `limit` defaults to 20 (`0` for all). It searches at most 10,000 files of each kind and says which folder held more. |
| `template_search` | Finds the templates new games start from by the words of `query` in their name or description. |
| `game_run` | Plays headlessly with `frames` (default 60, maximum 600), `seed`, `input`, `assert`, `until`, `print`, `every`, `scene`. `input` replays keys, the mouse, gamepads and touch (see [Repeating a headless session](assistants.md#repeating-a-headless-session)). `profile: true` adds where the frames' time went and the script methods that took it, as `redgem run --profile` does. |
| `game_check` | Checks scripts, scenes and assets. `run_tests: true` then runs the game's own tests (`tests/*_test.rb`) once the check finds no error, as `redgem check --run-tests` does, with a `FAIL` line per failing file. The tests are stopped after `tests_timeout` seconds (default 120, at most 600) and the result says so, keeping the results already said, so a test that never ends cannot hold the server. |
| `game_shot` | Returns a PNG picture of the saved game at `at` seconds (default 1), `width` pixels wide (default 512, 16:9), optionally through another `camera`, or from any point: `from` and `look_at` (`[x, y, z]` in meters, both) place a still camera of its own there. `fov` (vertical degrees, 5 to 150) is the lens of whichever camera shows it. |
| `game_query` | Asks the playing game: `inspect` an `object`, `raycast` `from` one point `to` another, `overlap` a sphere `at` a point with a `radius`, the walkable `path` `from` one point `to` another, its `navigation` grid, an `object`'s `animation`, or its `physics` world. |
| `project` | Reads and changes the game beyond its scenes, as files (see [The project](#the-project)): `action` `settings`, `set_settings`, `texts`, `set_texts`, `story`, `set_story`, `scenes`, `new_scene` or `new_game`. |
| `build` | Makes a standalone game from the saved files, on a thread of its own (see [Building the game](#building-the-game)): `action` `start` or `status`. |
| `terrain` | A terrain's ground layers and the rules that paint them, as files (see [Terrain layers](#terrain-layers)): `action` `layers`, `set_layers`, `paint` or `brush`. |
| `import_settings` | How the engine takes in one `asset` (see [Import settings](#import-settings)): `action` `settings`, `set` or `apply`. |
| `environment` | The scene's sky, fog, light and effects (see [Environment](#environment)): `action` `settings` or `set`. |
| `material` | The materials the scene's objects are drawn with (see [Materials](#materials)): `action` `list` or `set`. |
| `vcs_status` | The game's version control: its branch, what is not pushed or pulled yet, and the changed files (see [Version control](#version-control)). Reads only. |
| `vcs_history` | The last versions (`limit`, default 20), of one `file` when given. Reads only. |
| `vcs_commit` | Saves every change as a version with `message`, and pushes it when the game is published. |
| `crash_reports` | The reports a built game wrote when it crashed (see [Crash reports and videos](#crash-reports-and-videos)): `action` `list`, `read` or `symbolize`. Read-only. |
| `game_net` | Plays the saved game as a host and guests at once, over this computer's own network, with lag, jitter and dropped datagrams on the guests' links (see [Multiplayer](#multiplayer)). |
| `game_record` | Plays the saved game into a video next to it, as `redgem <game> --record` does (see [Crash reports and videos](#crash-reports-and-videos)). |
| `api` | Reads the API index, a `class`, or a `search`. |
| `events` | Reads this server's log history with `since`, `limit` (default 20, maximum 32), `level`. |

`game_run` expressions run in the game after each frame and can use anything scripts can, for
example `print: "Scene.find('Player').transform.position"` or
`assert: "Physics.raycast(Vector3.new(0, 5, 0), Vector3.down)"`.

`game_query` answers in short lines with rounded numbers. `inspect` gives the object's world
position and rotation, its body, velocity and whether a character is grounded, and only those
props that scripts changed since the scene loaded. Points are `x,y,z` strings in meters. Without
an editor in Play, it plays the saved game for `frames` (default 60) first, as `game_run` does:

```json
{"action": "inspect", "object": "Player"}
{"action": "raycast", "from": "0,5,0", "to": "0,-5,0"}
{"action": "overlap", "at": "4,1,-3", "radius": 1.5}
```

```text
after 60 frames: #5 Player pos=0,0.8,0 body=character vel=0,-0.33,0 grounded
after 60 frames: 2 hits, nearest first:
#5 Player at 0,1.62,0 normal=0,1,0 dist=3.38
#0 Ground at 0,0,0 normal=0,1,0 dist=5
```

Four more actions ask how things move. `path` is the way `from` one point `to` another on the
navigation grid, as `Navigation.path` finds it: its points (at most 32 listed) and its length, or,
when there is none, the walkable point nearest each end. `navigation` is the grid: its columns,
cell size, walkable cells and bake time, and the settings it was baked with. Both bake the grid
first when no bake happened yet, as a script's first question does, and say so. `animation` lists
the scene's clips with their lengths (at most 32), and with `object`, what that character plays:
its clip, the time in it, its graph's state and whether root motion is on. `physics` counts the
bodies by type and those asleep, and the joints: how many there are, whoever made them (the
scene's objects or a script), how many broke, how many are the scene's objects', and how many
of those scripts removed.

```json
{"action": "path", "from": "0,1,0", "to": "6,1,-4"}
{"action": "animation", "object": "Hero"}
```

`game_shot` draws in a separate `redgem shot` process with a hidden window. A graphics driver
that crashes takes only that process down, and the call reports it. It needs a display. Without one (no `DISPLAY` on Linux)
it returns a tool error that says so, and the server keeps answering. Some MCP clients start
servers with only a few environment variables; pass `DISPLAY` in the server's configuration
if pictures are wanted. Prefer `game_run` to find out whether something works and use pictures
for how it looks. To see a level from anywhere, give `from` and `look_at`: the scene's
own cameras are left out, and the still camera carries no script. `fov` is the vertical field of
view in degrees (5 to 150, the range `camera_fov` takes) of whichever camera shows the picture:
the still camera of `from` and `look_at`, the named `camera`, or the scene's first camera.
Without it the camera keeps its own lens; the still camera's is the default 45 degrees. A scene
with no camera and no `from` and `look_at` has nothing to put the lens on, and the call says so.

```json
{"from": [0, 12, 20], "look_at": [0, 0, 0], "fov": 90, "width": 1024}
```

Invalid arguments come back as tool errors (`isError: true`) naming the argument and what it
accepts, such as `frames: must be at most 600, not 601`, so the model can correct the call.
Unknown or disabled tools remain JSON-RPC errors.

`--read-only` exposes only `scene_list`, `scene_get`, `scene_diff`, `asset_search`,
`template_search`, `api`, `events` and `project` with its reading actions (`settings`, `texts`,
`story`, `scenes`); the
`game_*` tools execute the game's scripts and are disabled. It also
rejects calls to disabled tools, even if the client remembers an earlier tool list. For a smaller
surface, add an exact comma-separated allow list:

```sh
redgem mcp /path/to/game --read-only --allow scene_list,scene_get,api,events
```

Without `--read-only`, the tools can save edits and execute the configured game's Ruby scripts.
Run only games you trust. A run expression can mutate state or use networking; read-only mode
disables execution entirely. The configured game directory stays fixed for the life of the
process. Input replay and comparison files must be regular files inside it, without symbolic
links. These restrictions protect tooling paths; they do not sandbox native game code.

Without `--editor`, edits go through the file-based scene commands. Close the editor while
editing its files this way. Keep an earlier save and inspect `scene_diff` after an edit, or, in a
game kept in Git, compare with the last commit (`revision: "HEAD"`).
`from` is available only in file mode; `parent` also works when adding a live empty object.
With `--editor auto`, check `editor` `status` to know whether calls reach an editor.

## Editing objects

`scene_edit` changes the scene the same way on the files and in a live editor:

| Action | What it does |
|--------|--------------|
| `set` | Sets `assignments` on `object`, or on each of `objects`; `object_assignments` sets words of their own on the objects it names. |
| `add` | Makes one object named `object`: empty, of a `kind`, or a copy of `from` (with its mesh, children, scripts and properties; a copy of a template is no template), under `parent` when given. |
| `duplicate` | Copies `object` or `objects`, each with its children, named apart (`Crate.001`); `assignments` are set on each copy, and an `object_assignments` entry's words on the copy of the object it names. |
| `group` | Makes an empty object named `object` (under `parent`, else where the first member is) and moves `objects` under it, keeping where they are in the world. |
| `remove` | Removes `object` or `objects` with their children. Needs `confirm: true`. |

`kind` is one of the GameObject menu's objects: `empty`, `cube`, `sphere`, `plane`, `cylinder`,
`capsule` (shapes with colliders), `sun`, `point_light`, `spot_light`, `camera`, `terrain` and
`environment` (one a scene; a second is refused). A name already taken gets a number.

The assignments are those of `redgem scene set` (see [the command line](command-line.md)):
`position`, `rotation` (degrees), `scale`, `name`, `parent`, `script+=`, `script-=`, `tint`, and
`prop.<key>`. The Inspector's cards are properties too: `prop.visible=false` hides an object,
`prop.tag`, `prop.prefab=true` (a template), `prop.body`, `prop.collider`, `prop.trigger`,
`prop.mass`, `prop.layer` and `prop.cast_shadow`. A light takes `light=sun|point|spot`,
`light_color=#rrggbb` (or `r,g,b`, each 0 to 1), `light_intensity` (watts, W/m² for a sun),
`light_range` (meters, 0 for the engine's own) and `spot_cone=inner,outer`; a camera takes
`camera_fov` (degrees, 5 to 150), `camera_near` and `camera_far` (0 for the engine's own, 1000 m).

`object_assignments` is a list of `{"object": ..., "assignments": [...]}` entries, for `set` and
`duplicate` only, one entry per object. Its words are set after the shared `assignments`, so they
win where both give a key: a shared `prop.tag` with a `position` of its own per copy. The entries
name their objects, which need not repeat in `object` or `objects`; the shared `assignments` go
on every object named either way. For `duplicate` an entry names the object copied and its words land on the copy, so a
row of copies takes its places in the one call instead of a `set` per copy after it. An object
copied with the one above it has no copy of its own, so it cannot have an entry: give its words to
that object, or copy it on its own.

```json
{"action": "add", "object": "Lamp", "kind": "point_light", "parent": "Hall", "assignments": ["position=0,3,0", "light_color=#ffcc88"]}
{"action": "duplicate", "objects": ["Crate1", "Crate2"], "assignments": ["prop.tag=spare"]}
{"action": "duplicate", "assignments": ["prop.tag=row"], "object_assignments": [{"object": "Crate1", "assignments": ["position=0,0,0"]}, {"object": "Crate2", "assignments": ["position=2,0,0"]}]}
{"action": "group", "object": "Crates", "objects": ["Crate1", "Crate2", "Crate1.001", "Crate2.001"]}
```

Objects are named as `scene_get` names them. Each answer gives a line per object it made or
changed, with its id, so the next call can name it by `#id`.

### Property words

The properties the engine reads (see [Custom properties](levels.md#custom-properties)) are
checked when `set` gives them, and a wrong value refuses the call with what the property takes.
A property of any other name is the game's own and takes anything (`prop.speed=2.5`). On an
environment object, its [settings](#environment) are checked as `environment` checks them.

| Takes | Properties |
|-------|------------|
| one of its words | `body` (`static`, `dynamic`, `kinematic`, `character`, `vehicle`), `collider` (`box`, `sphere`, `capsule`, `mesh`), `joint` (`fixed`, `hinge`, `slider`, `point`, `distance`), `drive` (`all`, `front`, `rear`) |
| `true` or `false` (or 0 or 1) | `trigger`, `wheel`, `visible`, `collider_only`, `cast_shadow`, `sway`, `view_model`, `prefab`, `hitbox`, `environment` |
| a text | `layer`, `tag`, `script`, `prefab_file`, `region`, `joint_to` |
| `"#rrggbb"` | `tint` |
| times its materials' glow, 0 to 1000 | `glow` |
| kilograms, 0.001 to 1000000 | `mass` |
| kg/m³, 0.001 to 100000 | `density` |
| meters, 0 or more | `visible_from`, `visible_to`, `lod_radius`, `impostor_from`, `joint_min`, `joint_max` |
| a share of the view's height, 0 to 100 | `screen_size_from`, `screen_size_to` |
| 0 to 1 | `lod_fade`, `joint_damping`, `suspension_damping` |
| newton meters, 0.001 to 100000 | `engine_torque` |
| meters, 0.001 to 2 | `suspension_travel` |
| bounces a second, 0.001 to 20 | `suspension_frequency` |
| times the usual car's grip, 0 to 4 | `tire_grip` |
| a whole number, 1 to 10 | `gear_count` |
| a gear ratio, 0.1 to 10 | `first_gear_ratio`, `top_gear_ratio` |
| a share of `engine_torque`, 0 to 1 | `low_rpm_torque`, `high_rpm_torque` |
| a share of the redline, 0.01 to 0.99 | `torque_peak_at` |
| revs a minute, 1500 to 30000 | `redline_rpm` |
| revs a minute, 1100 to 30000 | `shift_up_rpm`, `shift_down_rpm` |
| a whole number, 1 to 16 | `lod_level` |
| pixels, a power of two from 256 to 4096 | `impostor_atlas` |
| a whole number, 4 to 32 | `impostor_views` |
| any number of meters or degrees | `joint_anchor_x`, `joint_anchor_y`, `joint_anchor_z`, `joint_other_anchor_x`, `joint_other_anchor_y`, `joint_other_anchor_z`, `joint_axis_x`, `joint_axis_y`, `joint_axis_z`, `joint_low`, `joint_high` |
| degrees per second, -100000 to 100000 | `joint_motor_speed` |
| hertz, 0 to 1000 | `joint_spring` |
| newtons or newton meters, 0 or more | `joint_motor_torque`, `joint_break_force` |

The editor writes a few more itself, and they are best left to it: `terrain`, `terrain_size`,
`terrain_cells` and `terrain_layers` (a terrain and its ground layers), `model_file` (the model an
imported object came from), `prefab_overrides` and `prefab_parent` (a prefab placement's
changes), and `lod_level` with the screen sizes (levels of detail it made).

## The project

`project` works on the game's files, with or without an editor:

| Action | Result |
|--------|--------|
| `settings` | `game.json`, or only its `section` (such as `menu`), then the problems the game would have with it. |
| `set_settings` | Merges `changes` into `game.json`: a key replaces the file's, an object merges into its object, `null` removes a key. |
| `texts` | The texts of `locales/<language>.json` (`language` defaults to `en`) whose keys start with `prefix`, `limit` of them (default 50). |
| `set_texts` | Sets `texts` (`{"key": "text"}`) in that language; `null` removes one. |
| `story` | Lists the files of `kind` (`dialogue`, `quest`, `item`), or reads one by `name` (`npcs/baker`). |
| `set_story` | Writes `content` as the whole file of `kind` and `name`. Replacing a file needs `confirm: true`. |
| `scenes` | The names of the game's scenes (`main` is `scene.glb`). |
| `new_scene` | Makes `scenes/<scene>.glb` with a ground, a sun and a camera. |
| `new_game` | Makes a game from `template` (default `empty`) in a new folder `path`, next to this game's folder. |

```json
{"action": "set_settings", "changes": {"window": {"title": "Coast"}, "input": {"actions": {"jump": ["key:space", "pad:a"]}}}}
{"action": "set_settings", "changes": {"menu": {"theme": {"colors": {"button": "#203040"}, "transition": {"kind": "fade", "seconds": 0.25}}}}}
{"action": "set_texts", "language": "pt-BR", "texts": {"hud.coins": "Moedas {coins}/{total}"}}
{"action": "set_story", "kind": "dialogue", "name": "npcs/baker", "content": {"start": "hi", "nodes": {"hi": {"speaker": "baker.name", "text": "baker.hi", "end": true}}}}
```

Every write is checked as `game_check` checks the game: `game.json` for its physics, input and
menu sections (the menu theme's keys and values, and the fonts, pictures and sounds it names; see
[Giving the menu your game's look](scripting/gameplay.md#giving-the-menu-your-games-look)), the locales, dialogues and quests for what they name of each other. A write that brings an
error the game did not have is refused, with the errors, and the file stays as it was. The
warnings it brings, such as texts a new language still lacks, come with the answer. An item is
checked only through the quests that name it. The
`changes`, `texts` and `content` objects are free-form; the checks, not the schema, judge them.

## Terrain layers

A terrain object blends up to eight ground layers when it has `prop.terrain_layers=<name>`: the
layers file `terrains/<name>.json` (see [Terrain](levels.md#terrain)). `terrain` reads and writes
those files and paints them:

| Action | Result |
|--------|--------|
| `layers` | The game's layers files; with `name`, that file; with `object`, the file the object names. |
| `set_layers` | Writes `content` as `terrains/<name>.json`. A file the game could not read is refused, and nothing is written. Replacing a file needs `confirm: true`. |
| `paint` | Paints the `object`'s layers by the rules of its file, on its saved mesh, and writes the weights beside the file (`terrains/<name>.splat0.png`), as `redgem scene paint` does. |
| `brush` | Paints one `layer` (its name) into the `object`'s saved weights with a round brush, as the editor's layer brush does, and writes the weights beside the file. `center` is `[x, z]` in the scene, in meters; `radius` is in meters (default 6), `strength` 0 to 1 is how far toward the layer the middle goes (default 1), and `falloff` 0 to 1 is the share of the radius at the rim over which it fades (default 0.5). It says how many texels changed; a brush that changes none writes nothing and is refused. |

```json
{"action": "set_layers", "name": "beach", "content": {"layers": [{"name": "sand", "albedo": "textures/sand/Color.jpg"}, {"name": "grass"}], "rules": [{"layer": "sand"}, {"layer": "grass", "height": {"min": 2, "soft": 1.5}}]}}
{"action": "paint", "object": "Ground"}
{"action": "brush", "object": "Ground", "layer": "sand", "center": [4, -2], "radius": 3, "strength": 0.8}
```

Name the layers with `scene_edit` (`prop.terrain_layers=beach`) and save the scene before `paint`
and `brush`: they work on the saved files. `brush` keeps the weights that are there, so brush after
painting by the rules; painting by the rules again replaces brushed weights. `--read-only` keeps
`layers`.

## Prefab placements

`scene_prefab` works on one placement of a prefab file, named by `object`:

| Action | Result |
|--------|--------|
| `overrides` | What it overrides, a line per field: `lid position=0,3,0`, `lid props.tag=unset`; `.` is the placement itself. |
| `override` | Sets fields of the inherited `part` (`lid`, `load/wheel`) with `assignments`: the keys of `scene_edit` `set` but `name` and `parent`. `prop.key=` drops a property the file gives, `removed=true` leaves the part out (`revert` brings it back). A field set back to the file's value is no longer overridden. The placement's own fields are set with `scene_edit` `set`. |
| `revert` | Drops one `field` of a `part` (`part` `.` with a `field`: the placement's own, such as `props.tag`), every override of a `part`, or, with neither, all of them. Added children stay. |
| `apply` | Writes the overrides and added children into the prefab file, which every placement of it then has. Needs `confirm: true`. |
| `unpack` | Replaces the placement with plain objects from its file, its overrides applied. Needs `confirm: true`. |

```json
{"action": "override", "object": "Crate1", "part": "lid", "assignments": ["position=0,3,0", "prop.tag="]}
{"action": "revert", "object": "Crate1", "part": "lid", "field": "props.tag"}
```

In a live editor each change is one undo step and stays unsaved until `save`; `apply` writes the
prefab file at once (undo gives the placement its overrides and added children back, while the
file keeps them too: apply again, or revert, rather than undo). On
files, the scene is saved after each change. `--read-only` keeps `overrides`.

## Building the game

`build` makes the game a player can run, as the editor's Build menu does: `start` returns at once,
and `status` says how it goes.

```json
{"action": "start", "target": "android", "format": "bundle"}
{"action": "status", "wait": 25}
```

| Argument | Meaning |
|----------|---------|
| `target` | `linux`, `windows`, `android` or `macos` (default: this system; a Mac build only on a Mac). |
| `format` | `apk` (default) or `bundle` (an App Bundle for Google Play), for Android. |
| `loose` | `true` keeps the game's files in a `game/` folder instead of `game.rgpak`, to look into a build. |
| `folder` | The folder next to the game it goes into; default `<game>-build`, or `<game>-build-<target>` for another system. |
| `wait` | For `status`: how many seconds to wait for the build to end first (up to 25; call it again for a longer build). |

`status` gives the build's step and time while it runs. Once it ended, it gives what it made (the
executable, the app, the APK or bundle) or why not, with the last lines the build logged; these
also reach `events`. A build works from the files on disk: save the editor's edits first. It
replaces only what an earlier build wrote in that folder. One build runs at a time.

## Import settings

`import_settings` reads and sets the [import settings](import-settings.md) of one model, texture
or sound, named by `asset`, its path inside the game:

| Action | Result |
|--------|--------|
| `settings` | Its fields, a line each with the value and the choices: `up_axis = y (y, z)`. A file without a sidecar shows the defaults. |
| `set` | Writes `fields` into its sidecar (`<asset>.import.json`). Every field is set, or none is: an unknown field or a value out of range refuses the call. `null` puts a field back to its default. |
| `apply` | Imports a model of `models/` again wherever the editor's open scene holds it. Only a connected editor does this. |

```json
{"action": "set", "asset": "models/oak.glb", "fields": {"scale": 0.01, "up_axis": "z", "lod_levels": 2}}
{"action": "apply", "asset": "models/oak.glb"}
```

A texture or a sound takes its new settings the next time it is loaded, and a model the next time
it is imported. `apply` finds the objects the editor imported from that model (their
`model_file` property). Each one keeps its name, place, properties and scripts, and what it held
is replaced by the new import. Each object is one undo step, unsaved until `save`. Without an
editor, `apply` is refused: the settings are saved, and the editor uses them when it imports the
model. `--read-only` keeps `settings`.

## Environment

`environment` reads and sets the look of a scene beyond its objects: the settings of its
environment object (the one with `environment = true`; see
[Look of a scene](levels.md#look-of-a-scene-environment-lights-and-effects)).

| Action | Result |
|--------|--------|
| `settings` | Every setting, a line each: its value as the renderer reads it, `(set)` by the scene or its `(default)`, and what it does. A value the renderer reads otherwise than given (held to its range) says `(set as 3)`. Then the scene's lights, at most 16. |
| `set` | Sets `settings`. Each is checked first, for its kind and range, and the call is refused whole when one is wrong. A `sky_image` must name a picture in the game's `images/` folder, as the renderer looks for it there (with or without its extension: `.hdr`, `.png`, `.jpg`, `.jpeg`, `.webp` or `.ktx2`; `""` or `null` for none). `null` gives a setting back to its default. A scene with no environment object gets one, holding only these settings. |

```json
{"action": "set", "settings": {"fog_density": 0.03, "fog_height": 4, "fog_falloff": 0.25, "fog_sun_scatter": 0.5, "haze": 0.0005}}
```

The height fog is `fog_density` (per meter, at `fog_height`), `fog_height` (meters, any sign),
`fog_falloff` (how fast it thins per meter up; 0 is as thick at every height) and
`fog_sun_scatter` (sunlight the fog throws toward the eye). The sky and the sun light the fog;
`fog_color` only tints it (white is the default). `haze` is the thin air of long
distances. `fog_start` keeps the first meters from the eye clear of fog, haze and the
atmosphere, and `fog_ramp` eases them in over the meters after it (both 0 by default). In a live editor, `set` is one undo step and selects the environment object, unsaved
until `save`. On files the scene is saved at once. Lights are objects: change them with
`scene_edit` (`light_color`, `light_intensity`), then look with `game_shot`. `--read-only`
keeps `settings`.

## Materials

`material` reads and changes the materials of a scene, as the Inspector's mesh card does. A
material is shared: every object drawn with it changes with it.

| Action | Result |
|--------|--------|
| `list` | The scene's materials, or those `object` is drawn with, `limit` of them (default 32, at most 256). Each has its number (`#3`), its name, how many objects show it, its fields and the pictures of its texture slots. |
| `set` | Sets `fields` and `textures` on one material: the one `material` names (its name, or `#3` when several share a name), or the only one `object` is drawn with. Each value is checked first, and the call is refused whole when one is wrong. |

```json
{"action": "set", "object": "Crate", "fields": {"roughness": 0.35, "base_color": "#8a5a32"}, "textures": {"normal": "images/crate_normal.png"}}
```

| Field | Values |
|-------|--------|
| `name` | The material's name. Scripts find it by it (`Material.set_emission`). |
| `base_color` | `"#rrggbb"` as color pickers show it, or `[r, g, b]` or `[r, g, b, a]` in linear 0 to 1. A texture in the slot is tinted by it. |
| `opacity` | The base color's alpha, 0 to 1. It shows with `alpha_mode` `blend` or `mask`. |
| `metallic`, `roughness` | 0 to 1. |
| `emission` | `"#rrggbb"`: the color it glows in. `emission_strength` is how bright, from 0 (none) to 1000, as `Material.set_emission` takes it; above 1 it glows through bloom. `list` shows the color with its brightest channel full, and the strength apart. |
| `alpha_mode` | `opaque`, `mask` (texels less opaque than `alpha_cutoff` are left out) or `blend` (see-through). |
| `alpha_cutoff` | 0 to 1, for `mask`. |
| `dithered` | `true` leaves a blended material's texels out by a fine pattern of their alpha instead of mixing them with what is behind it, so many layers of hair cards or fur need no sorting (the material's custom property `transparency = "dithered"`). For `alpha_mode` `blend` only: give that too, or the call is refused. `false` mixes it as usual. |
| `double_sided` | `true` draws both faces. |
| `clearcoat`, `clearcoat_roughness` | The polished coat above it, 0 to 1 (see [Coated materials](levels.md#coated-materials)). |
| `normal_scale` | How strongly the normal picture bumps the surface, 0 to 100 (1 is as drawn). Kept only with a picture in the `normal` slot: give one in `textures` too, or the call is refused. |
| `occlusion_strength` | How strongly the occlusion picture darkens the surface, 0 to 1. Kept only with a picture in the `occlusion` slot, as `normal_scale` is. |
| `water` | `true` draws the material as a water surface (see [Water surfaces](levels.md#water-surfaces)): the base color is its deep-water color and `roughness` controls its reflections. `false` draws it as usual, and the file keeps its water tuning below for when it is turned back on. |
| `wave_height`, `wavelength`, `wave_speed` | The waves: how high they rise (0 to 10 meters), how long they are (0.05 to 1000 meters) and how fast they run (0, still, to 10). For `water` only: give `water` `true` too, or the call is refused. |
| `absorption_red`, `absorption_green`, `absorption_blue` | How much of each color the water absorbs per meter of depth, 0 to 10. For `water` only, as above. |
| `foam_width`, `refraction` | How wide the foam band at the shore is (0 to 10 meters; 0 is none) and how strongly the bottom is bent through the surface (0 to 0.1). For `water` only, as above. |
| `whitecaps` | How much of the waves' crests break white, from 0 (none) to 1 (a rough sea). For `water` only, as above. |

`textures` puts a picture of the game's `images/` folder (`"images/bark.png"`; a subfolder of
`images/` is fine) in a slot: `base_color`, `metallic_roughness`, `normal`, `occlusion` or
`emission`. A picture kept elsewhere in the game is refused, and nothing is set. `null` takes
the picture off. The picture goes into the scene's file, as the Inspector puts it there. When its
[import settings](import-settings.md) say it is a normal map, or read it in another color space
than the slot, the answer says so, and it goes in all the same. In a live editor `set` is one undo
step, unsaved until `save`. On files the scene is saved at once. See the result with `game_shot`.
`--read-only` keeps `list`.

## Version control

`vcs_status`, `vcs_history` and `vcs_commit` work on the game's folder as the editor's
[Changes panel](version-control.md) does. They read and save the files on disk: save the editor's
edits first. Setting the folder up and publishing it to GitHub are the editor's, because they
need a person to sign in; on a game without version control, the tools say so.

```text
branch main (1 to push, 0 to pull)
changed scripts/player.rb
new scenes/cave.glb
```

`vcs_commit` is refused, with nothing saved, when nothing changed, a conflict is open, or a file
over 100 MB does not go through Git LFS. `--read-only` keeps `vcs_status` and `vcs_history`.

## Multiplayer

`game_net` plays the saved game as several machines at once, in the MCP server's process, over
this computer's own network (see [Multiplayer](scripting/multiplayer.md)). One machine hosts and
plays (`host: "player"`, the default), or a [dedicated server](dedicated-server.md) hosts
(`host: "server"`) and the guests join its rooms. `players` guests join (default 1, at most 7).
Each joins through a link of its own that holds what it carries `latency_ms` each way (default 0,
at most 500), as a network far away would. `jitter_ms` (default 0, at most 500) varies that hold
by up to so much either way, from chunk to chunk and guest to guest, as a real link's lag does,
in whole frames of the game, as the lag is. `drop_percent`
(default 0, at most 100) drops about that share of the datagrams each machine sends — the host's
and a server room's too — so poses and input commands are lost on the way as a real network
loses them, while what goes over TCP still gets through, as it would once sent again.
`guest_links` gives guests settings of their own in place of those: a list in guest order, an
entry a guest at most (more entries than `players` is refused), each entry any of `latency_ms`,
`jitter_ms` and `drop_percent` — a field left out, and a guest past the end of the list, keep the
run's setting, so a far, lossy guest can play beside a near, clean one
(`"guest_links": [{"latency_ms": 150, "jitter_ms": 40, "drop_percent": 10}, {"latency_ms": 10}]`).
A guest's own `drop_percent` drops the datagrams that guest sends; what the host or the server
sends keeps the run's `drop_percent`, the same to every guest. The lag
and jitter hold the datagrams too: a guest's poses and input commands are held its link's lag,
varying by its jitter from datagram to datagram, and the host's or the server's are held the
run's lag and jitter, the same to every guest, as their drop is. The run plays `frames` frames (default 180, at most
600) in real time, because the network's timers keep to the real clock: 180 frames take three
seconds at the default tick.

```json
{"players": 2, "latency_ms": 80, "jitter_ms": 30, "drop_percent": 5, "frames": 300, "print": "Network.peers", "assert": "Network.online?"}
```

The answer has a line for each machine: in the game with its id, its peers and its room, or why
not, with the reason the host gave (a game that is full says so, and how many it holds); and the bytes its link carried each way. A server's
line is its [status](dedicated-server.md#status): rooms, players and frame times. The server
opens one room, so the guests play one game together. The host, and
each room of a server, says what it dropped of the guests'
[input commands](scripting/multiplayer.md#input-commands), as `Network.input_stats` counts them. `print` is
read on every machine at the end, the server's game too, and `assert` must be true on every one,
or the call fails and names those where it is not. The answer then says what the game's
`game.json` makes of a match: `network.max_players` and `network.max_rewind_ms`, and what the
links did: the lag, how far it varied, and the share of datagrams dropped — with `guest_links`,
a guest at a time, and what the host's or the server's datagrams met after them. When a guest's lag, at its
worst with the jitter, takes a guest past what [`Physics.rewind`](scripting/multiplayer.md) goes
back, it says so: that guest's shots are judged at the limit. A server plays the game's first scene, so `scene` is
refused with `host: "server"`. Each machine saves into a folder of its own that goes with the
run, never into the players' save.

## Crash reports and videos

A built game that crashes writes a report in the `crashes` folder of its players' folder, beside
its save (see [Crash reports and symbols](shipping.md#crash-reports-and-symbols)).
`crash_reports` reads them:

| Action | Result |
|--------|--------|
| `list` | The reports, newest first, a line each with its name and size. `limit` defaults to 10. |
| `read` | One report by `name`, as `list` gives it: the game, the engine version, the system, the build id, the cause and the backtrace. |
| `symbolize` | The report with the function and the file and line of each frame of the game's program, as `redgem symbolize` does. The symbols are looked for in `symbols`, a folder next to the game: by default its build folder, `<game>-build`. For a release, unzip its `redgem-symbols-<system>.zip` into a folder there. It needs `llvm-addr2line` or `addr2line` on the `PATH`. |

```json
{"action": "list"}
{"action": "symbolize", "name": "crash-20261024-130509.log"}
```

`game_record` plays the saved game into a video, in a window of its own, as
[`redgem <game> --record`](shipping.md#recording-a-video) does. It needs a display, and `ffmpeg`
on the `PATH`. Each frame moves the game on by exactly `1/fps` seconds.

| Argument | Meaning |
|----------|---------|
| `scene` | The scene it starts on (`scenes/<scene>.glb`, or `main` for `scene.glb`): the scene the game starts on unless given, as in `game_run` and `game_shot`. A scene the game lacks is refused, with the scenes there are. |
| `seconds` | How long the video is: 5 unless given, at most 30. |
| `size` | The size the game is drawn at: `1280x720` unless given, at most `3840x2160`. |
| `fps` | Frames a second: 30 unless given, at most 60. |
| `audio` | `true` puts the game's sound in the video. |
| `name` | The video's name: it goes into `<game>-recordings/<name>.mp4`, next to the game (`recording` unless given). One already there is replaced only with `confirm: true`. |

The call waits for the video to be made, then says its path and size. A recording that has not
ended 20 seconds after its own length is taken for a hung game: it is stopped, the call says so,
and what it wrote of the video is kept.

## Live editor

Start the editor with its bridge explicitly enabled:

```sh
redgem /path/to/game --editor-bridge
```

The terminal prints the path of a private `connection.json` in the user's RedGem data folder.
Let the MCP server find it on every call, so one client configuration survives editor restarts:

```sh
redgem mcp /path/to/game --editor auto
```

With `auto`, each call uses the newest running editor of that game. When none answers, the
scene tools, `game_query` and `events` work on the saved files and this server instead, and
their answer starts with `(no editor is running: answered from the saved files)`; the `editor`
tool returns an error saying how to start an editor with its bridge. A connection file whose
port refuses connections belongs to an editor that is gone and is deleted. A listener that does
not prove itself (below) is skipped for a minute, so it delays at most one call a minute by about
a second. To pin one editor instance, pass its file:

```sh
redgem mcp /path/to/game --editor /path/to/connection.json
```

If that editor exits, calls fail with an error that says how to restart it.

The bridge listens on loopback (`127.0.0.1`). An MCP client in a container or a virtual machine
cannot reach that, so give the editor an address of the machine's own networks instead, such as
the Docker bridge's:

```sh
redgem /path/to/game --editor-bridge-address 172.17.0.1
```

It enables the bridge as `--editor-bridge` does, listening at that address only, and the
connection file names it, so clients dial it. Only loopback and private IPv4 addresses in
numbers are accepted (`127.x`, `10.x`, `172.16.x` to `172.31.x`, `192.168.x`, `169.254.x`):
never `0.0.0.0` or an address of the internet. Anyone who can reach that address can try the
port, so the credential and the handshake below are all that guard it: pick the address of the
network the client is on, not a shared one.

With `auto`, an `events` cursor belongs to whichever process answered: the editor, or this server
when no editor is open. After an editor opens or closes, start again from `since: 0`.

Scene listing, object details and scene comparison now read the editor's unsaved document.
`scene_edit` works there as on the files. Every call is one undo step: invalid assignments or
exceptions roll it back without losing earlier undo/redo. Changes update the viewport, select
what the call made or changed, and remain unsaved until `save`.

The `editor` tool takes these actions:

| Action | Result |
|--------|--------|
| `status` | Scene, play state, dirty flag, selection, undo/redo, external-conflict state, and whether a copy of an earlier session's unsaved edits waits for an answer (`recovery_pending`: the editor offers it when no other dialog is open). |
| `select` | Select the requested `object`, or every one of `objects`. |
| `frame` | Point the editor camera at `object` (selecting it), or at the selection. |
| `undo`, `redo`, `save` | Apply the corresponding editor command. Saving is explicit. |
| `play`, `pause`, `resume`, `stop` | Control the editor's game, using its normal input, audio and viewport. |
| `step` | Advance a paused game by exactly one fixed frame, keeping it paused. |
| `capture` | Return the last completed viewport as an MCP PNG image, without writing a file. |
| `open_scene` | Open the game's `scene` by name. A scene with unsaved edits is refused: `save` first, or pass `discard: true` to drop them. |
| `save_as` | Save the open scene as `scenes/<scene>.glb`, which is then the scene edited. |

`capture` accepts `max_size` (default 512, range 128–1024), the longest output side. Images are
reduced further when necessary for the reply, with the PNG as base64 text, to stay within the
bridge's 256 KiB limit (about 188 KiB of PNG). Only the scene
viewport is captured, never the desktop or other applications. `object` is accepted only by
`select` and `frame`, `objects` only by `select`; `max_size` only by `capture`. Read-only mode permits `status` and `capture` only.

Edits and document commands are refused while playing, during gestures/dialogs, or with an
external file conflict pending. Play starts a copy of the unsaved scene; Stop discards that
runtime and restores the edited document. Pause/resume/stop/step control that runtime, not the
file. Read operations still describe the edited document, not runtime-mutated objects. An
explicit `scene` must match the open scene; requests never switch or discard scenes.

`environment` reads and sets the open scene's environment, its unsaved edits included.

`events` reads the editor's log history. `game_query` asks the game the editor is playing (the
runtime, not the edited document); it refuses `frames` there, so pause and `step` to advance.
While editing, it reports that the editor is not playing; it does not fall back to the saved
files, which may differ from the open document. `api`, `game_run`, `game_check` and
`game_shot` remain ordinary CLI tools: they read saved files rather than the unsaved editor scene.
Evaluating Ruby in the playing game is a separate opt-in (below).

The bridge binds to IPv4 loopback, or to the private address `--editor-bridge-address` names
(above), and requires a random credential on every request, with
the game directory checked at both ends. Its connection file stays outside the repository and
is removed on clean shutdown. On POSIX it is owner-only inside an owner-only directory; on
Windows it inherits the user's profile access controls. Treat the file as a credential granting
control of that editor. MCP read-only and allow-list options restrict that client's calls.

At most four connections are handled at once, on the editor thread between frames. Requests
are limited to 64 KiB and replies to 256 KiB. Transport waits expire after five seconds. If an
edit times out, it may have completed: inspect status and the object before retrying. A pinned
connection (`--editor connection.json`) never falls back to the files.

Before it sends the credential or a request, the client sends a random nonce, and the editor must
answer within one second with an HMAC-SHA256 of it keyed by the credential. A program that took a
crashed editor's port therefore receives only that nonce. Until that proof, a failure means no
editor took the call; after it, any failure (a timeout, or a reset after the request went out)
fails the call. It is never retried elsewhere or applied to the files, because the edit may
already have happened.

## Ruby eval in the playing game

A development build of `redgem` (one built with its tests, as from source: the CMake option
`REDGEM_RUBY_EVAL` follows `REDGEM_BUILD_TESTS`) can evaluate Ruby inside the game an editor
plays. Release builds, and so the downloads, leave it out entirely: no option, no tool, none of
its code. Start the editor with it:

```sh
redgem /path/to/game --ruby-eval
```

`--ruby-eval` enables the bridge (as `--editor-bridge` does) and prints a line
`ruby eval token: <64 hex digits>`, new each time the editor starts. Connected to an editor, the
MCP server lists `game_eval`, which takes that `token` and `code`:

```json
{"token": "<the printed token>", "code": "Scene.find('Player').transform.position"}
```

The answer is the result's `inspect`, or the exception with its backtrace (the snippet's lines
are `(game_eval):<line>`). The code runs at the top level of the game's interpreter, between two
frames, so it sees and changes what the game's scripts see: the game is not reset afterwards.
It runs on the game's script budget, capped at 0.4 seconds (so that it always answers before the
bridge's five-second wait): code that never returns ends with a `ScriptTimeout`, as any script
call would. The result's `inspect` runs within the same budget. Code is limited to 16 KiB, and the answer is cut at
8 KiB with a notice, as any tool's text (see below).

It is refused, without running anything, when the token is missing or wrong, when the editor was
not started with `--ruby-eval` (the error says how to start it), and while the editor is editing
rather than playing (start the game with `editor` `action=play`). Read-only mode leaves the tool
out. The bridge's protections apply as well: its address (loopback unless
`--editor-bridge-address` names another), and the connection's credential.

## Bounded results

Each request is at most 64 KiB with at most 16 JSON nesting levels. Ordinary tool text is limited
to 8 KiB with a notice saying it was cut; narrow the scene list (`depth`, `limit`, then
`scene_get`) or the API query for more detail. Invalid arguments and a valid command that fails
both return `isError: true`, with what to change or the engine's diagnostic. Unknown or disabled
tools are JSON-RPC errors.

Event text starts with `cursor=N`, the value to pass as the next `since` (followed by `more`,
`dropped` or `cursor_ahead` when they apply), then one line per event, `#id level text`:

```text
cursor=2
#2 error scripts/coin.rb:12: Coin#update on 'Coin1': undefined method 'positon=' for Transform (NoMethodError)
```

Each event is its message's first line, led by the place in the game's files its backtrace names,
with the game's folder left out of paths. Each event's text is capped at 256 UTF-8 bytes and ends
with `...` when shortened. The cursor belongs to this server process; it is not a cursor into an
unrelated editor or game (with `--editor`, it belongs to that editor).
Events include engine log messages, not raw
standard output. Process history is bounded, so `dropped` identifies overwritten messages.

Requests run one at a time. A cancellation notification cannot interrupt a native command already
running; frame limits and the game's script budget bound headless work. A slow native operation
can still delay completion. Clients can terminate and restart a server that stops responding.

The protocol follows the official [stdio binding](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/stdio)
and [tool messages](https://modelcontextprotocol.io/specification/2026-07-28/server/tools).
