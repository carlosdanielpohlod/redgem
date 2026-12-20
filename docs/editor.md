---
description: "The editor's panels, tools and shortcuts: placing objects, the Inspector, playing."
---

# The editor

```bash
./build/src/redgem games/platformer          # opens the editor
./build/src/redgem games/platformer --play   # just plays the game
```

The editor is built with Dear ImGui (dark theme, Inter and JetBrains Mono fonts, Font Awesome
icons):

* **Activity rail**: the strip down the left side has a button for each place you work in, icon
  over name. **Scene** shows the Hierarchy, **Assets** the Project panel, **Changes** the Changes
  panel (its badge counts the files changed since the last saved version), then, under a line,
  **Agent** and **Inspect** pick the right panel's tab. Each button shows its panel when it was
  hidden and brings it forward. The Agent's button has a dot until you first open it.
* **Right panel**: two big tabs at its top, **Agent** (chosen when the editor opens, marked NEW
  until you send it a first prompt) and **Inspect** (the Inspector). The chosen tab is underlined.
  The first time the editor opens, a callout beside the Agent tab says what it is; **Got it**
  closes it for good (kept in the editor's preferences, `editor-preferences.json`).
* **Toolbar**: move / rotate / scale gizmos, local or world axes, the pivot several selected objects
  turn and scale around (their middle, or the first one selected), grid snapping (or hold Ctrl
  while dragging), Play / Pause / Stop with Fullscreen beside them, and Build.
* **Hierarchy**: the object tree with search. Click to select, Ctrl+click to add an object to the
  selection or take it away, Shift+click to select every row from the last one clicked; double
  click to frame, drag onto another object to parent it (or onto empty space to unparent; a row of
  the selection takes the whole selection along), right click for actions (on the whole selection) and to create objects. Scripts and models from the
  Project panel can be dropped on it.
* **Scene**: hold the right mouse button and use WASD/QE to fly, wheel to dolly, F to frame the
  selection, click to pick objects (Ctrl or Shift + click adds or takes away), drag a rectangle to
  select what shows inside it (with Ctrl or Shift held, added to the selection), W / E / R switch
  the gizmo. Drop a model on the ground to place it there, or a script on an object to attach it.
* **Inspector** (the **Inspect** tab): name, tag, visible, *Template* (hidden in the game, copied with `Scene.spawn`), then
  one card per component: Transform, Mesh with its materials (color, metallic, roughness, emission
  and their pictures, see [Material pictures](#material-pictures)), Pose preview (see
  [Pose preview](#pose-preview)),
  Light (type, color, intensity, range and spot cones), Camera (field of view, clipping), one card per Ruby script,
  Physics (body, trigger, collider, layer, mass), Joint (kind, the object it is connected to, anchor,
  axis, limits, motor, a distance joint's lengths and spring, break force; see
  [Levels](levels.md#editing-the-level-in-blender) for what each means), vehicle wheels and custom
  properties. **Add Component** adds scripts (existing or new), a physics body, a trigger, a joint
  or a property. The Scene view draws each joint: a ball at its anchor, its axis, its limits as an
  arc and a line to what it holds to. With several objects
  selected it shows what they have in common: tag, visible, *Template* and the Transform, a dash
  where their values differ. An edit applies to all of them. **Ask the Agent about** *object*, at
  the bottom, switches to the Agent tab with the object attached to the next prompt.
* **GameObject menu**: terrain you sculpt with a brush (see [Levels](levels.md#terrain)), empty
  objects, cube / sphere / plane / cylinder / capsule (with colliders),
  directional / point / spot lights, cameras, and the game's models.
* **Your own models, sounds and pictures**: drop `.glb` files (exported from Blender), `.wav` /
  `.ogg` / `.mp3` / `.flac` files and `.png` / `.jpg` / `.jpeg` / `.webp` pictures from your file
  manager onto the editor window. They are copied into the game's `models/`, `sounds/` and
  `images/` folders and show up in the Project panel.
* **Project**: the game's scripts, models, sounds, scenes and images. Double click a script to edit
  it, a model to add it to the scene, a sound to hear it, a scene to open it (see [Scenes](#scenes)),
  a picture to see it in your system's viewer.
  *New script* creates a `Behaviour` from a template, *New scene* a scene; *Open folder* shows the
  files.
* **Console**: engine and Ruby output (filter by level). Click a Ruby backtrace row to open the
  project's script and scroll to the reported line. **File > Check Game** looks the game's files
  on disk over as [`redgem check`](command-line.md#redgem-check-look-a-game-over) does (without
  saving first, and without the game's tests) and puts each error and warning in the Console, then
  the summary. An error at a script's line gets a row under it that opens that line. The editor
  waits for the check, which starts the game's first scene as `redgem check` does; with unsaved
  changes, the Console says first that they are not in it.
* **Scripts**: each open Ruby file gets its own tab next to the Scene. Drag tabs to split the view
  anywhere (or press *Split right*), like a code editor's editor groups. The code is colored as
  you type: keywords, strings, symbols, comments, numbers, constants and `@variables` each have a
  color of the editor's theme. Ctrl+S saves and checks
  the syntax (errors show the line); *Open externally* uses your default editor. Play saves all
  open scripts and reloads them.
* **Agent**: a chat with a coding agent (Claude Code, Codex or one of your own), the right panel's
  first tab. It works in the game's folder and sees and changes the open scene through the
  editor's tools; see [The Agent panel](assistants.md#the-agent-panel). Before a conversation it
  says what it does and offers three example prompts: a click puts one in the message box, to send
  or change. The line over the box shows the context: the selected object and the open scene.
* **View menu**: hide the Hierarchy (Ctrl+B), the right panel (Ctrl+Alt+B) or the bottom panels
  (Ctrl+J) to give the scene or the code more room, or pick the Agent or Inspect tab; the toolbar's
  outer buttons toggle the sides.
* **Play / Pause / Stop** (Ctrl+P, Esc): runs the game inside the Scene view with the current edits
  and fresh scripts; Stop restores the scene exactly as it was. The game is drawn at the quality
  its own window would use: the one picked for the graphics card, or the one `game.json` or its
  scripts (`Settings.quality`) name, with smoothed edges. The view keeps its own size (no render
  scale), and Play keeps no settings for the next run. The edited scene is drawn with all its
  level asks for: a level whose sky or scattered copies the quality cuts is laid out again on Play
  and on Stop. A note in the middle of the window says the game is starting (or which scene opens,
  from File > Open scene and the Project panel) while the editor is held up.
* **Fullscreen** (the button beside Pause, or Ctrl+F11, also while the game runs): Play shows the
  game alone over the whole screen, with no menus, panels or bars, until Esc stops it. The editor
  keeps the choice in its preferences.
* **Ctrl+Z / Ctrl+Y** undo and redo, **Ctrl+D** duplicate, **Del** delete, **Ctrl+X / Ctrl+C /
  Ctrl+V** cut, copy and paste, **Ctrl+S** save. Help > Keyboard Shortcuts lists them all. File >
  New / Open Game goes back to the hub.

**Edit > Preferences** sets the scene camera's fly speed and the move, rotate and scale snap
steps. The fly camera accepts six distinct letter or arrow keys. Choosing an assigned key swaps
its direction with the key you replaced. Save applies the values and keeps them for the next session. Restore defaults fills the
original values; Cancel discards changes.

## Material pictures

Under a material's color, metallic, roughness and emission, the Inspector lists its five texture
slots, each with a thumbnail and the picture's name, or *None*:

* **Color map**: the surface's colors, tinted by the material's color.
* **Surface map**: roughness in the green channel and metalness in the blue one (glTF's
  metallic-roughness map), scaled by the sliders.
* **Normal map**: small bumps and grooves, as a tangent-space normal map.
* **Occlusion map**: how much ambient light reaches each spot, in the red channel.
* **Glow map**: where the surface glows, tinted by the emission color.

Click a slot to pick one of the pictures of the game's `images/` folder (or *None*), or drag a
picture from the Project panel's Images onto it. The picture goes inside the scene's `.glb` (the
same picture used twice is stored once), so the scene still shows it in Blender and when copied to
another scene; a picture no material shows any more is left out when the scene is saved. Each
change is one undo step. PNG, JPEG, still WebP and KTX2 (Basis Universal) pictures can be used.
A picture's [import settings](import-settings.md#textures) can cap its size, and the Inspector
warns when they say it belongs in another slot. A KTX2 picture is carried as it is (the scene
then requires `KHR_texture_basisu`, with no plain fallback), so one bigger than the cap is
refused instead of scaled down.

## Import settings

Click a model, a picture or a sound in the Project panel: with no object selected, the Inspector
shows how the engine takes it in (its scale, colliders, size, loop...). **Apply** writes them next
to the file and imports a model again wherever the open scene holds it. See
[Import settings](import-settings.md).

## Pose preview

Select a model that a clip of the scene moves (a skinned character, or its mesh alone). The
Inspector's **Pose preview** card lists those clips. Pick one and drag **Time** to see the model
as the clip poses it that many seconds in, without pressing Play: no script runs. The pose is held
past the clip's end. Pick **Rest pose**, select another object, or press Play, and the model is
back at rest.

Only the Scene view shows the pose. The scene keeps the rest pose: saving, undo, parenting and
the game all see the model as it was. The selected object itself is not posed, only what is
under it and the bones of its skinned meshes, so moving it with the gizmo keeps the pose on
screen.

## Several objects at once

Everything selected moves, turns and scales together with the gizmo (around the middle of the
selection, or around the first object selected: the toolbar's pivot button; a scale goes along the
pivot's axes, and an object turned another way and stretched unevenly takes the nearest placement
without shear), and Duplicate, Delete,
Cut, Copy and Paste act on all of it. A child goes along with its selected parent. Each of these is
one undo step, however many objects it touches.

**Copy** takes the selected objects with everything under them: their meshes, materials, pictures,
skeletons and animations, scripts and properties, lights and cameras. **Paste** (Ctrl+V) puts them
next to the selected object, or at the top level when nothing is selected; **Paste as Child**
(Ctrl+Shift+V, or the Hierarchy's menu) puts them under the selected object. They land where they
were in the world, and a name that is already taken gets a number (`Crate.001`). Paste works in the
scene they came from, in another scene of the game (open it and paste), and in another editor
window: the copy goes on the system's clipboard as text. A copy bigger than 64 MB stays in the
editor's own clipboard and pastes only in the window it was copied in.

A pasted object has its own copy of its meshes and pictures, even in the scene it was copied from
(Duplicate shares them instead); the saved file keeps repeated data once (see below).

A duplicated object moves with the clips that move the original: a duplicated character plays
the same clips (each copy of a bone gets the keys of its original), so it does not stand still in
the pose it was copied in. The copied object itself stays where it is put: keys that move the
original's top node are not copied onto it.

Undo goes back up to 200 steps, and keeps at most 256 MB for them (its copies of the objects and
terrains, and what deleted objects and undone imports were made of: vertices, pictures and their
bytes in the scene's file; an estimate, counted as each step begins): past either, the oldest steps
go, and what no step can bring back any more is let go of, so a long session with many imports does
not keep growing. The latest step always stays, however big.

Saving rewrites the open scene's file in place, still a `.glb` that opens in Blender. When the file
changes on disk (e.g. you re-export from Blender) the editor reloads it automatically, unless you
have unsaved edits.

The saved file holds only what the scene uses, and each piece of data once, so a level edited for
months does not keep growing:

* **Repeated data is written once.** A model imported twice, or an object pasted twice, stores its
  vertex data, pictures, samplers and textures once: the second copy points at the first one's
  (found by comparing their bytes). Each import keeps its own materials and meshes, so the
  Inspector still edits one without the other. A terrain's vertices are never shared, since
  sculpting writes over them (a terrain sculpted while it shares them gets a copy of its own
  first). Copy uses the same rule, so a copy of two imports of one model carries its data once.
* **Unused data is left out.** What no object uses any more (a deleted object's meshes, materials
  and pictures, an import that was undone, a picture no material shows) is not written. Template
  objects (`prefab`), prefab placements and pictures set in the Inspector count as used.
* **Undo is unaffected.** Both happen only in the written file: the open scene keeps everything,
  numbered as it was, so undo after a save brings a deleted object back with all its data, and the
  next save writes it again.

When a save leaves out more than the save before it, the Console logs a line with how many bytes. `redgem scene
compact <game> [--scene name]` does the same from the command line: it rewrites a scene without its
repeats and unused data and says how much it left out (see [the command line](command-line.md)).

## Prefab placements

Select a placement of a prefab file and the Inspector shows a **Prefab** card under Transform. It
names the file and lists each field the placement overrides, as "part  field = value"; the
placement's own properties are fields of its root. The arrow next to a field reverts it to the
file's value. **Revert all** drops every override. **Apply to prefab** writes them into the file,
so every placement of it gets them. **Unpack** turns the placement into plain objects. Apply and
Unpack ask first. Each is one undo step; undoing Apply leaves the file written. See
[Prefabs](prefabs.md#revert-apply-and-unpack).

## Scenes

A game can have several scenes: levels, missions, menus. Each is a `.glb` file, known by the name
a script loads it with:

| Scene | File | Loaded with |
|-------|------|-------------|
| `main` | `scene.glb` | `Game.load_scene("main")` |
| `level2` | `scenes/level2.glb` | `Game.load_scene("level2")` |

The game always starts on `main` (`scene.glb`); scripts move to the others with
`Game.load_scene`. The editor opens on `main` too, and edits one scene at a time:

* **Open** another scene with a double click in the Project panel's *Scenes* folder, or with
  File > Open Scene. When the open scene has unsaved edits, the editor asks first (Save, Discard
  or Cancel), like when closing. Each scene has its own undo history: it starts empty when the
  scene opens.
* **New scene** (File > New Scene, or *New scene* in the *Scenes* folder) makes
  `scenes/<name>.glb` with ground, a sun and a camera, and opens it. Names are lowercase letters,
  digits, `_` and `-`, starting with a letter (`level2`, `boss-fight`); `main` is taken.
* **Save** (Ctrl+S) writes the open scene back to its own file. File > Save Scene As writes it as a
  new scene of the game, which is then the one open. A scene that uses files next to it (textures
  exported outside the `.glb`) is not saved into another folder that way, where it would not find
  them: export it from Blender as a `.glb` with its textures in it first.
* **Play** starts the game on the open scene as it is edited, under its own name
  (`Game.scene_name`, and its `scripts/<name>_scene.rb` runs). Stop comes back to it.

The window title and the status bar name the open scene, and the editor follows that scene's file
for changes made outside. Built games carry every scene: Build copies the whole game folder,
`scenes/` included.

## Display scaling

The editor and project hub follow the monitor's content scale. On Windows and X11, text,
spacing and the toolbar grow with the scale; Retina windows retain logical coordinates and
use a denser framebuffer. Moving between monitors rebuilds spacing from the original theme.
The font atlas rasterizes interface text, code and icons at the current density without replacing
their font handles. Pointer coordinates, scene picking and the game's preview keep their existing
coordinate system. The scene preview still renders at its logical viewport resolution, so its
image does not yet gain the extra pixel density of Retina text. In **Edit > Preferences**, turn
off **Follow monitor scale** to set an editor scale from 75% to 200%. Save applies the scale to
the editor immediately and remembers it for the next session. The project hub follows the monitor.

## Spot lights

In the Inspector's **Light** card, choose **Spot**. **Outer cone** sets the angle from the light's
axis where the beam ends. **Inner cone** sets where the light starts fading. The controls use
degrees, keep the angles at least 0.1° apart, and save both with the scene.

## Physics layers

Choose **Layer** in the Inspector's **Physics** card to assign a body or trigger to one of the
layers in `game.json` under `physics.layers`. Choose `default` to clear the object's assignment.
With several objects selected, one change applies to the selected objects with physics settings
and can be undone together. The editor watches the modification time and size of `game.json`.
If a write leaves invalid JSON, the editor logs a warning and keeps the last valid list. If an
assigned name disappears from the list, the Inspector warns and the simulation uses the default
layer.

## Physics collider view

During Play or Pause, **View > Physics colliders** draws the collision shapes the simulation
actually uses over the game. It is off by default and does not change the scene or the shipped
game. Boxes, spheres, capsules and triangle meshes follow their physics poses, including
characters and trigger volumes; vehicle chassis shapes are included, wheels are not.

Static shapes are gray, moving bodies green, kinematic bodies blue, characters cyan and
triggers amber. Wires stay visible through opaque geometry, behind the game HUD and touch controls. Pause the game to inspect a
collision or compare a mesh with its collider. The view samples at most 8,192 triangles in a
frame, first sharing it across colliders (up to 256 triangles each), then assigning unused
budget to shapes with more detail. Shared wire edges are drawn once, and the world-pass
command buffer holds at most 4,096 commands, with script commands taking priority. Free
line capacity determines a conservative triangle estimate; deduplicated edges fill the remaining
space and stop at its actual capacity. Invalid coordinates are skipped. If a geometry or command
limit leaves edges out, the View menu warns that the limit was reached. Curves are tessellated.

The overlay is a runtime view: it does not appear before Play, and does not draw contact points,
velocities or joints. Turning it off stops gathering the geometry.

## NPC gizmos

The Scene view draws the NPC parts of the selected objects (see [NPCs](scripting/npcs.md) and
[Interaction](scripting/interaction.md)). **View > NPC gizmos** turns them on and off; they are on
by default and never change the scene.

| Part | What is drawn | Color |
|---|---|---|
| `Interactable` | a ring of its `range` on the ground, and its `prompt` key over it | blue |
| `Perception` | its sight cone from its eyes, `sight` meters long and `fov` degrees wide | red |
| `Perception` | a ring of its `hearing` on the ground | purple |
| `Schedule` | its plan, one `HH:MM activity` a line, over the object | white text |
| `NavAgent` | the path it still walks, through the corners ahead, and a cross where it was sent | green |

While editing, the gizmos come from the object's properties, the settings each part reads when its
script gives it none: an object with a `prompt` text shows an Interactable, and so does one with a
`dialogue` (a Talkable's, with its "Talk" prompt); one with a `sight`, `fov`, `eyes` or `hearing`
property shows a Perception, and one with a `plan` property a Schedule, its entries as written.
Missing settings show the part's defaults. A NavAgent has nowhere to go before Play.

During Play or Pause, they come from the parts the game's scripts gave the object, with the
values they have now (`add_component(Perception, sight: 20)` included), and are drawn in the
game's picture like the [physics colliders](#physics-collider-view); their texts (a prompt, a plan)
are written over it where the game's camera shows them, also with the game fullscreen. Once the
game loads another scene they are not drawn, and at most 64 selected objects show theirs.

## Changes panel

The **Changes** tab, beside the Console, keeps versions of the game and puts them on GitHub: set
up, publish, save a version, get changes, history and conflicts. See
[Saving your game to GitHub](version-control.md).

## Story panel

The **Story** tab, beside the Console, runs a dialogue or a quest of the game without Play. It reads
the files on disk (`dialogues/` and `quests/`) each time a run starts, so a file saved in another
program shows at once.

- Pick a dialogue and press **Talk**. The panel shows the line's node, speaker and text (in the
  language the game would start in, and its I18n key), the line's effects, and every choice of the line: a
  choice whose conditions do not hold is greyed out, and each shows its `if`, its `effects` and
  where it leads. Press a choice to take it, or **Continue** on a line with none.
- Pick a quest and press **Start quest**: it starts at its first stage, from nothing. The panel
  shows its stage, the stage's text and objectives, and a button for every stage to move it there.
  A dialogue's effects move the quests too.
- **GameVariables (scratch)** lists every variable the runs set. They are the preview's own: Play,
  the game's saves and the edited scene never see them. **Reset variables** clears them, the
  conversation and the quests, and reads the game's texts (`locales/`) again.

The runs go in an engine of their own with no scene: nothing of the scene's scripts runs, so a
`check` objective is never passed, a conversation has no speaker for a `talk_to` objective, and
voices do not play.

## Menu panel

The **Menu** tab, beside the Story tab, sets how the game's menus look: the theme in game.json's
`"menu"` section (see [Giving the menu your game's look](scripting/gameplay.md#giving-the-menu-your-games-look)).
It lists every key a theme has, section by section: fonts, sizes, colors, buttons, layout,
background, logo, footer, transition, sounds and music.

- The list at the top picks what is edited: **Every screen** (the menus' theme), or one screen's
  own (`title`, `pause`, `over`, `settings`, `controls`, `journal`, and any screen game.json gives
  a theme of its own). A screen's own keys go over the menus' theme.
- Each field shows what the screen is drawn with now. A key the layer sets itself has its name
  highlighted and a × that takes it away, so the layer under it (or the engine's own look) says it
  again. Fonts, pictures and sounds are picked from the game's `fonts/`, `images/` and `sounds/`.
- Every change is written to game.json at once (a drag once it is let go), keeping the rest of
  the file. A game.json that is no JSON object at that moment (half typed in another program) is
  left as it is: the panel says so in red and tries again with the next change. **Undo** and **Redo**,
  or Ctrl+Z and Ctrl+Shift+Z while the panel has the keyboard, step through the panel's changes;
  the scene's own undo is apart.
- **Preview** plays the game with the screen edited open (the title screen while every screen's
  theme is), and every change shows in it as it is made: colors, the buttons' layout, the
  background, the music. Picking another layer in the list shows its screen. A game with no menu
  of its own gets one on its camera (a scene with no camera cannot show one: the panel says so). **Stop preview**,
  or the editor's Stop, ends it.
- What the game would not take of the section (a key it does not have, a value of the wrong kind)
  is listed in yellow under the buttons, as `redgem check` says it.

A script's `GameMenu.theme =` and `screen.theme =` go over what game.json says, so what a script
sets wins over the panel in the game and in its preview.

## Scene recovery

While editing, the editor writes changed scene data roughly once a minute, outside active
interactions, dialogs and Play. This is a separate hidden copy beside the scene
(`.scene.glb.recovery`, or the corresponding name beside a scene in `scenes/`). The original
file, dirty indicator and undo history stay unchanged. Copies and partial writes do not ship.
Successful Save/Save As remove the current session's backup. The recovery dialog's
**Discard recovery copy** removes the specific copy offered there. An OS-held per-scene
lease prevents a second editor from offering or deleting a live editor's copy; its small hidden
lock file stays in place, and the OS releases ownership after exit or a crash. If cleanup fails
after Save, a fingerprinted dismissal marker in the user's RedGem data folder suppresses that old copy
across restarts, independently of the scene folder's permissions. New copies clear old
dismissals and carry a fresh generation. Cleanup errors never prevent closing without saving.

After an interrupted session, opening that scene offers **Recover changes** or **Discard
recovery copy**. Recovery restores unsaved work; **Save** replaces the original only when you
choose it. A changed original is flagged, even if its timestamp and size match: check which
version you want before saving. A damaged copy is refused and can be discarded.

Recovery includes authored nodes, stable identities, materials and terrain edits, retaining
raw prefab links. Images stored outside the GLB still resolve beside it; those images and
prefab sources themselves are not backed up. Script files are separate. The current recovery
write is synchronous, limited to 64 MiB, and requires embedded GLB buffers. The original scene
must remain loadable to reopen the editor. Source verification reads at most 1 MiB on the editing thread. Larger sources are treated as
unverifiable, so the recovery prompt warns even if size and timestamp are unchanged. The limit
does not restrict the original source size or the normal memory budget used to load its decoded
images. A second editor taking over after a live writer closes preserves that writer's backup
as a hidden `.recovery.previous-<id>` sibling and logs its path. On opening a scene, the editor
offers the newest archive when there is no current recovery copy to show. A waiting editor
preserves the former writer's copy and continues its own session. Reopen the scene to see that
archive. The archive stays available until you discard it in the recovery dialog or the recovered
scene is saved successfully. After a successful save or autosave of the recovered work, the
archive is kept as a hidden `.recovery.applied-<id>` file and stops appearing in the dialog.

An autosave failure
remains visible in the status bar and is retried only after another edit. Recovery refuses to
replace edits made while its prompt was open. Keep manual saves and version control for larger
scenes or changes to external assets.

## Building

**Build** (in the toolbar, or File > Build Game) asks which system to build for, saves the open
scene and the scripts, and builds the game into a folder beside it: `<game>-build` for the system
the editor runs on, `<game>-build-<system>` for another one (see
[Building and sharing](shipping.md)). The build
runs in the background, so the editor keeps working while it does: a box in the Scene view's
bottom-right corner shows what is being built, for how long it has been, and the step it is at
(copying the game's files, packing the app, signing it). When it ends, the box says how it went:
the folder it filled, with **Open folder**, or what went wrong. The Console keeps the same lines.

One build runs at a time: Build is greyed out until the running one ends. The build reads the
game's files from disk, never the scene open in the editor, so you can keep editing while it runs;
what you save meanwhile is only sure to be in the next build. Closing the editor while a build
runs waits for it, saying so, then closes as usual, asking first about anything edited and not
saved (**Keep the editor open** stays instead).
A build is not stopped halfway: the tools it runs would leave half-written files behind.
