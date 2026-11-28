# Prefab files

A scene can refer to a reusable object stored in `prefabs/crate.glb` inside the game
folder. Keep exactly one root in that file. On an empty scene object, set the string
custom property `prefab_file` to `prefabs/crate.glb`. Paths are relative to the game
folder, including references inside another prefab. Symbolic links and paths outside
the game are refused.

Loading replaces the empty object's content with the prefab root's content. The
placement keeps its name, identity and parent. Its transform combines with the
source root's transform. Its custom properties override the source root's properties;
its existing children remain. Descendants come from the file. Geometry, materials
and images are shared by repeated instances of the same file.

A source root marked `prefab = true` becomes live when placed. Mark the reference
itself `prefab = true` to keep an inert template for `Scene.spawn` instead. Each scene
load reads the current files; changing a prefab does not update a running scene.

Descendant identities are deterministic for the source file path, placement identity
and source node identity. Renaming a source node preserves an explicit identity;
renaming the prefab file changes the generated descendant identities. Root placement
identities remain unchanged.

Animate descendants rather than the source root. Imported clips are named
`prefabs/crate.glb::Idle`, for example. Repeated instances share that clip's name;
per-object animation playback still affects only that object's hierarchy. Animated
placements require an identity transform on the source root.

Cycles and oversized expansions fail the load before replacing the running scene.
Defaults allow 64 source files, eight nested references, 4,096 instances and 100,000
expanded nodes, with 256 MiB of source GLB files and 512 MiB of estimated expanded
content. The GLB reader also checks a tighter memory budget before reading buffers. Editor
previews count copied scene data against their budget before allocating the snapshot.

A large world raises the two byte budgets in `game.json`, in MiB:

```json
{ "prefab_budget_mb": { "source": 1024, "decoded": 2048 } }
```

`source` counts the prefab files as read from disk, `decoded` what they take once loaded (their
pictures decoded). Each is at most 4096, a scene's own budget: more is taken as 4096. A value that
is not a whole number from 1, or another key, is refused whole: the game keeps the defaults and
`redgem check` reports it. When a scene's prefabs pass a budget, the error names the one to raise;
at 4096 it asks to split the scene. The editor reads the budgets when it opens a game.
`Scene.spawn_prefab` keeps its own fixed runtime budget.

The editing viewport previews inherited geometry, lights and cameras. Clicking inherited parts
selects the authored reference; its placement pivot stays independent of source-root offsets.
Moving references, copying, reparenting and undo preserve their world placement. Saving keeps
references in the scene file, with inherited assets in their original prefab files.

Reopening or reloading the scene rereads its prefab sources. Placement drags use cached source
data. Missing or invalid references report an error and leave the authored scene editable so
the link can be repaired. Playing still validates every dependency.

The Project panel's **Prefabs** folder lists `prefabs/*.glb`. Double-click a file to place a
linked instance in front of the editor camera, drag it onto the Scene view to place it at the
ground under the pointer, or onto a Hierarchy object to parent it there. Placement validates
the complete scene's prefab dependencies first. A failed placement leaves the scene, selection
and undo history unchanged. Repeated instances share source assets and have independent identities.

To create a source file, select one hierarchy, open **Project > Prefabs**, and choose
**Save selection as prefab**. Enter a new lowercase name; the editor creates
`prefabs/<name>.glb`. Existing files are refused. The original scene and its undo history stay
unchanged; place the new file separately. Its root keeps the selected object's world
orientation and size, with its position reset to the origin. Meshes, materials, embedded images,
child identities, complete skeletons and descendant animations are retained. Linked selections
remain nested references rather than flattened geometry.

Include every joint of a used skeleton in the selected hierarchy and animate descendants rather
than the selected root. The editor validates dependencies and runtime budgets before publishing
a complete file; it never exposes an incomplete source. Export checks a conservative estimate of the
edited scene's data against the game's decoded budget (512 MiB by default) before copying and caps
the source GLB at its source budget (256 MiB by default).
Built games include regular files in `prefabs/` along with the other game assets.

## Overrides

A placement can change the parts it inherits. Its `prefab_overrides` property holds a JSON
object with one entry per changed part:

```json
{"lid": {"position": [0, 1, 0], "props": {"tag": "open"}, "unset": ["mass"]},
 "load/wheel": {"removed": true}}
```

A part is named by its path: the identities of the source nodes from the placement down to it,
joined by `/`. The parts of a nested prefab add their own identities, so `load/wheel` is the
`wheel` of the prefab placed as `load`. An entry can hold:

- `position`, `rotation` (x y z w) and `scale`: each replaces that part of the local transform;
- `props`: properties set or replaced (numbers, text, toggles), scripts included;
- `unset`: properties the file gives and this instance drops;
- `light` and `camera`: the whole light or camera of a part that has one;
- `removed`: the part and everything under it are left out.

Everything else comes from the file. Editing the prefab file updates every instance, except the
fields each one overrides. An override of a part the file no longer has is reported and skipped.

A child added under the placement stays under its root. Give it the string property
`prefab_parent` with a part's path to hang it from that part instead; its transform is then
relative to the part. The placement's own transform, name and properties still override the
source root, as before.

### Revert, apply and unpack

- **Revert** drops one overridden field (`position`, `props.tag`), every override of one part, or
  every override and root property of the placement. Children added under it are kept.
- **Apply** writes the placement's overrides, its root properties and its added children into
  the prefab file and saves it; every placement of the file then has them, and this one no longer
  overrides them. A part of a nested prefab becomes an override of that nested placement in the
  file. Undo brings the overrides back to the placement; the file stays written.
- **Unpack** replaces the placement with plain objects copied from its file, its overrides
  applied, removed parts left out and added children kept where they hang. A nested placement in
  the file stays a placement (one level is unpacked). The objects get new identities.

Apply and unpack skip, with a warning, overrides of parts the file no longer has; a child hung
from such a part, or from a removed one, goes under the root. `redgem scene override` records a
field only while it differs from the file: setting it back to the file's value drops it.

Each is one undo step. In the editor, select a placement: the Inspector's **Prefab** card lists
what it overrides, a field per row with a revert button, then **Revert all**, **Apply to prefab**
and **Unpack** (the last two ask first). From the command line: `redgem scene overrides`,
`override`, `revert`, `apply` and `unpack` (see [the command line](command-line.md)).

## Spawning from Ruby

`Scene.spawn_prefab("crate.glb", position: Vector3.new(2, 0, 4))` creates a rigid hierarchy
from the game's `prefabs/` folder. Positions default to the world origin and rotations to
identity. The root keeps its authored scale. The same `name:`, `parent:` and `physics:` options
as `Scene.spawn` are available. Missing, unsafe or animated/skinned files raise `ArgumentError`.

Imports are synchronous on first use. The runtime shares each file's meshes, materials and
images across its instances, with a cache of up to 32 files and 64 MiB of estimated data per
scene. Reload the scene to pick up changes to a cached file.
