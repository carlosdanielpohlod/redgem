---
description: "Making games with a coding assistant: the Agent panel in the editor (Claude Code, Codex), the guide every new game gets, the commands to use (asset search, scene diffs against Git), and how to keep it cheap."
---

# Making games with an AI assistant

For an MCP client, [the stdio server](mcp.md) exposes the same developer commands through ten
tools (eleven with an editor), with a read-only mode, an allow list and cursor-based process
events. Register it once per game; `--editor auto` makes it use the open editor when there is one:

```sh
claude mcp add redgem -- redgem mcp /path/to/game --editor auto
```

A coding assistant that works in a terminal (one that reads files and runs commands) can make a
RedGem game with you: write behaviours, place objects in a level, play the game and read what went
wrong. RedGem gives it what it needs in text, so it does not have to guess an API it has never
seen, open a binary scene file or look at a window.

## What a new game comes with

`redgem new` (and the project hub) writes three files into every new game:

- **`AGENTS.md`**: the guide to the game, in the file most assistants look for: its layout, the
  commands below with examples, how to run its tests, its conventions (one behaviour per file,
  named after its class) and the 25 calls games make most, each with a line of Ruby. Under 120
  lines, so it costs little to read at the start of every session. The calls are taken from the
  same reference `redgem api` prints, so they are the engine's real ones.
- **`CLAUDE.md`**: one line that points at `AGENTS.md`, for the assistant that reads that file
  instead.
- **`sig/redgem.rbs`**: the scripting API as Ruby type signatures (RBS), which editors' Ruby
  language servers read: completion, the line about each method, and type checks of the scripts
  (see [`redgem api`](command-line.md#redgem-api-the-scripting-api)).

None of them goes into a build of the game.

Edit `AGENTS.md` as the game grows: what an assistant should know about *your* game (its rules,
its scenes, what not to touch) belongs there.

## The commands it uses

Every one answers in a few lines and ends; each says more with `--help`. See
[The command line](command-line.md) for all of them.

| Need | Command |
|------|---------|
| What is in a level | `redgem scene list .` (a line per object: `#5 Player pos=0,1.1,0 scripts=Player tag=player`) |
| One object in full | `redgem scene get . Player` |
| Move, tune, attach | `redgem scene set . Coin1 position=1,2,3 prop.speed=2 script+=Spinner` |
| Tune a spotlight | `redgem scene set . Spotlight spot_cone=15,30` (inner and outer degrees) |
| Add or remove | `redgem scene add . Coin6 --from Coin1 position=4,1,0`, `redgem scene remove . Coin6` |
| Is the game in order | `redgem check .` (and `--run-tests` to run its tests) |
| Does it play | `redgem run . --seconds 5`: each script error once, with its file and line |
| Why is it slow | `redgem run . --profile`: each phase's time and the slowest script methods |
| What it looks like | `redgem shot . shot.png --at 2`: a small picture of that moment |
| What a class can do | `redgem api`, `redgem api Transform`, `redgem api --search raycast` |
| Which file it is | `redgem assets . orc --kind model` (models, textures, sounds, scripts, prefabs, best match first; a script is also found by the classes it defines, a model by its mesh, material, node and animation names) |
| What changed since a commit | `redgem scene diff . --against HEAD` (any Git revision: `HEAD~1`, `main`) |

Scenes are changed through the same code the editor saves them with, so an edit made from the
command line is saved exactly as the editor would save it. Objects are named by a short id
(`#12`), a path or a name; a name several objects share is refused with each of them listed.

The common errors come with what to do about them: a mistyped method of one of the engine's
classes is answered with the names near it, a class no script defines with the file it is looked
for in, a scene the game lacks with the scenes it has.

```console
$ redgem run . --frames 30
error: scripts/goal.rb:3: Goal#start on 'Goal' (behaviour disabled): undefined method 'positon=' for Transform (NoMethodError) -> did you mean: position=, position (redgem api Transform)
ran main for 30 frames (0.5 s): 1 errors, 0 warnings
```

## A good loop

1. Ask for one thing at a time: "a coin that spins and adds to the score".
2. The assistant writes the behaviour in `scripts/`, attaches it with `redgem scene set`, then
   runs `redgem check .` and `redgem run .` and fixes what they report.
3. When it matters how it looks, `redgem shot` takes a picture to look at.
4. A system test in `tests/` (see [Testing your game](testing.md)) keeps it working:
   `redgem check . --run-tests`.
5. Open the editor (`redgem .`) to see and play it yourself.

## The same loop over MCP

| Need | Tool call |
|------|-----------|
| What is in a level | `scene_list` (50 lines unless `limit` says otherwise), then `scene_get` |
| Move, tune, attach, copy | `scene_edit` with `assignments` (and `object_assignments` for different words per object, as a row of copies at different places), and `from` to copy an object with its mesh |
| Place a shape, light or camera | `scene_edit` `add` with a `kind` (`cube`, `point_light`, `camera`...) |
| Copy, group or remove several | `scene_edit` `duplicate`, `group` or `remove` with `objects` |
| Settings, input, texts, dialogues, quests | `project` (`settings`, `set_settings`, `texts`, `set_texts`, `story`, `set_story`) |
| Another level | `project` `new_scene`, then `editor` `open_scene` |
| Sand, grass and rock on a terrain | `terrain` `set_layers`, `scene_edit` `prop.terrain_layers=`, then `terrain` `paint` |
| Change one copy of a prefab | `scene_prefab` `override` a `part`, then `revert`, `apply` or `unpack` |
| Sky, fog, light and effects of a level | `environment` `settings`, then `set` (`fog_density`, `fog_height`, `haze`...) |
| What an object is made of | `material` `list` with `object`, then `set` (`roughness`, `base_color`, `textures`...) |
| Scale a model, make its levels of detail, shrink a texture | `import_settings` `set` the `fields` of an `asset`, then `apply` in the editor |
| Ship it | `build` `start` (a `target`), then `build` `status` with `wait` |
| Save a version to GitHub | `editor` `save`, then `vcs_commit` with a `message`; `vcs_status`, `vcs_history` read |
| Does it play | `game_run`; `print` and `assert` read the game, e.g. `Scene.find('Coin6').transform.position` |
| Why does it fall through the floor | `game_query` `raycast` or `inspect` (velocity, grounded) |
| Can the enemy reach the player | `game_query` `path` `from` and `to`, then `navigation` for the grid |
| What is the character playing | `game_query` `animation` with `object` |
| Do its tests pass | `game_check` with `run_tests: true` |
| Why is it slow | `game_run` with `profile: true`: each phase's time and the slowest script methods |
| What it looks like | `game_shot` (512x288), from anywhere with `from` and `look_at`, or `editor` `capture` for the editor's view |
| Does it play together | `game_net` with `players`, `latency_ms`, `jitter_ms` and `drop_percent` (`guest_links` for a guest's own); `host: "server"` for a dedicated server |
| A video of it | `game_record` with `seconds`: `<game>-recordings/recording.mp4` |
| Why the built game crashed | `crash_reports` `list`, then `symbolize` a report by `name` |
| What went wrong since last time | `events` with the last `cursor` |

A tool error says what to change (`frames: must be at most 600, not 601`), and a script that calls
`puts` is told to use `Debug.log`: scripts have no standard output.

## Keeping it cheap

What an assistant reads, it pays for. RedGem's answers are short on purpose; a few habits keep
them so:

- List a level with `--depth 0` or `--limit 20` first, then `get` the objects that matter.
- Ask `redgem api <Class>` or `redgem api --search <word>` instead of reading the whole reference.
- Prefer `redgem run` (text) to `redgem shot` (a picture) to find out whether something works; a
  picture is for how it looks. Shots are 512x288 unless asked otherwise.
- `redgem check` lists a screenful of problems; fix those before asking for `--all`.

## The manual for assistants

The manual's site has `llms.txt`, an index of its pages with a line about each, and
`llms-full.txt`, every page in one file to search. The docs build writes both
(`tools/docs/llms_txt.py`). The API reference is also data, with the type of every parameter and
of what every method returns: `redgem api --json`, and `docs/scripting/api.json` in the
repository, which tests keep in step with the engine (its classes, its methods, and the
parameters of the methods written in Ruby).

## Repeating a headless session

`redgem run` uses the game's fixed steps (1/60 s unless `game.json` sets `tick_hz`) and a random seed of 0. Use `--seed N` to repeat another
Ruby and particle random stream, including random values read while scripts first load. A seed
is a whole number from 0 to 2147483647. Scatter requests keep their own explicit seeds. Network
traffic, web responses and scripts that read external clocks or files are outside this replay.

Input comes from a JSON file. Each event replaces everything held (keys, mouse buttons, gamepads,
fingers on the screen) before its zero-based frame; it stays held until the next event. An event
with an empty `keys` list releases everything:

```json
[
  {"frame": 0, "keys": ["w"]},
  {"frame": 30, "keys": ["w", "space"]},
  {"frame": 31, "keys": ["w"]},
  {"frame": 120, "keys": []}
]
```

Besides `keys`, an event may give any of these:

| Field | Meaning |
|-------|---------|
| `"mouse": {"x": 320, "y": 180}` | Moves the pointer there; without `x` and `y` it stays where it was |
| `"mouse": {"buttons": ["left"]}` | Holds mouse buttons (`left`, `right`, `middle`, `side`, `extra`) until the next event |
| `"mouse": {"click": ["right"]}` | Presses buttons for this frame only: released on the next |
| `"mouse": {"wheel": -1}` | Turns the wheel by notches this frame (up is positive) |
| `"pads": [{"pad": 1, "buttons": ["a"], "axes": {"left_x": -1, "right_trigger": 1}}]` | Plugs in gamepad 0 to 3 (0 when `pad` is left out) for the rest of the run, holding buttons and pushing sticks (-1 to 1) and triggers (0 to 1) |
| `"touch": {"x": 100, "y": 200}` | A finger held on the screen there: down, moved by the next `touch`, up when an event has none |
| `"tap": {"x": 100, "y": 200}` | A finger down for this frame only |
| `"touches": [{"id": 1, "x": 100, "y": 200}, {"x": 600, "y": 300, "tap": true}]` | Every finger on the screen at once (up to ten): down until the next event, or, with `"tap": true`, for this frame only |

`x` and `y` are pixels from the top-left of the screen; with `"normalized": true` they are
fractions (0 to 1) of its width and height. The game reads a finger the way it reads one on a
phone: as the pointer (`Input.mouse_x`, `Input.mouse_y`), with the left button held. So `mouse`,
`touch`, `tap` and `touches` move the same pointer and an event takes only one of them. In
`touches` the first finger listed is the pointer, and together the fingers work the on-screen
controls of a phone — the stick under the left thumb, A, B and Start under the right — standing
in for the first gamepad while none is plugged in and the game has not hidden them with
`Input.touch_controls = false`, exactly as on a phone. A finger's `id` stays the same while it is
down (it is its place in the list when left out), so an event can move one finger and lift
another; `"touches": []` is the screen with every finger up, and an event with no `touches` is no
touch screen at all.
Everything goes through the input the game reads, so actions bound to `mouse:left` or `pad:a`
fire as they would for a player. A gamepad stays plugged in once an event lists it, with nothing
pressed when a later event leaves it out. A click or a tap is let go of on the next frame, so that
frame must have no event of its own (two clicks need a frame between them). A click or a tap of a
button the event before still holds (a finger held is the left button) is refused too: the game
would see no press. Each press and release is then a frame the game sees:

```json
[
  {"frame": 0, "mouse": {"x": 0.5, "y": 0.5, "normalized": true, "click": ["left"]}},
  {"frame": 10, "pads": [{"buttons": ["a"], "axes": {"left_x": 1}}]},
  {"frame": 40, "tap": {"x": 600, "y": 300}},
  {"frame": 60, "keys": []}
]
```

```sh
redgem run my-game --seed 42 --frames 180 --input input.json \
  --assert "Scene.find('Player').transform.position.y > -10" \
  --print "Scene.find('Player').transform.position" --every 60
```

`--assert` evaluates a Ruby expression after every frame and fails the run at its first false or
nil result. `--until` stops successfully when its expression becomes true; reaching the frame
limit or quitting without satisfying it fails. Both expressions use ordinary Ruby truthiness
(0 is true). `--print` evaluates an expression every `--every` frames (60 by default) and on the
last frame, showing its Ruby `inspect` value with a one-based frame number. Values and total
output are capped; increase `--every` to keep a longer run concise.

Expressions run in the game's interpreter with its script timeout, and can call game APIs.
Use them to read state: a mutation or a call to `rand` changes the session too. The order is
input, game frame, assertion, periodic print, stop condition. On an early stop, a final print
runs after the stop condition. A syntax error, exception or timeout in any expression fails the
run with its frame and option. The command exits 0 on success, 1 for a failed run, and 2 for
invalid options or an invalid input file.

## Object identities

An object's `#id` identifies that object across saves, renames and changes to its parent. Removing
another object does not renumber it. Objects made, duplicated, pasted or imported in the editor
get new identities; undo and redo restore the same identities with the objects.

A scene that has never been saved by the editor starts with numeric identities (`#0`, `#1`, and
so on). Its next save persists them in the scene. New objects use compact hexadecimal identities.
Always take an identity from `redgem scene list` or the result of `scene add`, and pass it back
unchanged; it is not an array index. Names and hierarchy paths remain valid selectors too.

The file keeps identities in the private `REDGEM_object_id` glTF extension, with an `id` string
on each node. It is listed in `extensionsUsed` so other glTF tools can ignore it. The engine
repairs invalid or duplicate identities with a warning. An external exporter that drops this
extension creates a scene without those persistent identities; list its objects again before
editing it. Identical names in different scenes do not identify the same object.

Before editing a scene, keep a copy of its `.glb`. Afterwards, use
`redgem scene diff . --against /path/to/before.glb` to inspect the changes by persistent identity.
In a game kept in Git, no copy is needed: `redgem scene diff . --against HEAD` compares with the
last commit, and any other revision (`HEAD~3`, `main`, a commit hash) works the same way.
A scene kept in Git LFS is only a pointer file at a revision, so that diff fails saying the
scene is in Git LFS: fetch it with Git LFS into a file of its own and compare with that file.
It reports object additions, removals and changed fields without writing either file. `--scene`
chooses another scene and `--limit` caps the details; see [the command line](command-line.md).

## The Agent panel

The editor has a chat with a coding agent: the **Agent** tab of the right panel, beside Inspect
(the rail's **Agent** button or View > Agent shows it). You talk to the agent there as you would in its own terminal chat. It works in
the game's folder, and it gets the editor's MCP tools ([MCP tools](mcp.md#live-editor)), so it can
list, select, move, add and remove objects in the open scene, play and stop the game, read the
editor's events and errors, and look at the viewport.

To use it:

1. Install [Node.js](https://nodejs.org) 18 or newer, with npm. On Ubuntu or Debian, run
   `sudo apt install nodejs npm`: the `nodejs` package alone has no `npx`.
2. Check it in a terminal: `npx --version` prints a version.
3. Log in once in a terminal: run `claude` and type `/login` (Claude Code), or run `codex login`
   (Codex, or set an `OPENAI_API_KEY`). The editor never asks for a password.
4. Open the **Agent** tab and start a session.

The editor speaks the [Agent Client Protocol](https://agentclientprotocol.com) (ACP) to agents. Each
agent is its own program, an open-source adapter that the editor starts. You do not install it: the
editor runs it with `npx --yes <package>`, which downloads it the first time.

| Agent | Adapter | npm package |
|-------|---------|-------------|
| Claude Code | `claude-agent-acp` | `@agentclientprotocol/claude-agent-acp` |
| Codex | `codex-acp` | `@agentclientprotocol/codex-acp` |

Installing an adapter yourself is optional (`npm i -g <package>`). The editor then starts it
directly, without npx.

An editor started from a desktop launcher or an AppImage does not get your terminal's PATH. So when
a program is not on its PATH, the editor on Linux and macOS also asks your login shell for its PATH,
and looks in the folders where nvm, asdf, Volta, fnm, npm and Homebrew install Node.js. If it still
does not find the adapter or `npx`, the panel says what to install. You can also give the command's
full path in the agent's settings (the gear).

If an agent asks for a login, the panel shows its message and how to log in.

### Using it

1. Pick an agent at the top of the panel. Your first message starts a session (the **+** button
   starts a new one).
2. Write in the box at the bottom. **Enter** sends, **Shift+Enter** starts a new line.
3. The answer streams in as markdown. Code blocks have a **Copy** button. Thinking is folded under
   *Thinking*, and each tool call is a card with its status; open it to see its input, its output
   and file changes as `-`/`+` lines. The agent's plan shows as a checklist.
4. Before the agent acts, it may ask: the question shows its options (allow once, allow always,
   reject). **Stop** ends the turn and answers any open question "cancelled".
5. The paperclip attaches the selected objects to your next message, as `redgem scene get`
   describes them, so you can ask about "these" without naming them.

The agent reads and writes files through the editor only inside the game's folder. Paths that
leave it are refused, and so are paths through symbolic links. Its first session turns on the
editor's local bridge ([MCP tools](mcp.md#live-editor)) and hands the agent
`redgem mcp <game> --editor <connection>` as its MCP server. Its edits to the scene are undo steps
like yours, and they stay unsaved until you or the agent save.

### Voice input

You can dictate a message instead of typing it. The text goes into the message box at the cursor,
and it is not sent: you can edit it first, then press **Enter**.

- Click the microphone beside the message box to start recording, and click it again to stop.
- Or hold **Ctrl+Space** while the panel has the keyboard, talk, and let go. A quick tap of
  Ctrl+Space starts recording, and the next press stops it.
- While it records, the row over the box shows a red dot and the time. **Esc** drops the
  recording. A recording stops by itself after a minute.

Speech is turned into text on your own computer, offline, with
[whisper.cpp](https://github.com/ggml-org/whisper.cpp) on the processor. The audio stays in memory:
it is never written to disk and never sent anywhere. It runs on a thread of its own, so the editor
does not freeze. A few seconds of speech take about a second on a recent laptop.

The speech model is not part of the download, because it is large. The first time you dictate,
the panel says what it needs and how large it is, and downloads it only if you agree. It comes
from a fixed revision of the whisper.cpp models on Hugging Face, in parts, with a progress bar,
and its SHA-256 is checked before it is used. A download that stops (you cancel it, the network
drops, the editor closes) goes on from where it was the next time. Models are kept in
`voice-models` in your RedGem settings folder (`~/.config/redgem/` on Linux).

| Model | Size | Use it for |
|-------|------|------------|
| Small (default) | 190 MB | Portuguese, Spanish and most other languages; English with technical words |
| Base | 60 MB | A slow computer, or a short download; it makes more mistakes |

Both are whisper's multilingual models, quantized to 5 bits (`q5_1`): about the quality of the
full model at under half its size. The small model understands Portuguese much better than the
base one, and it still turns a sentence into text in about a second on four cores.

The gear button's **Voice input** section has the settings, kept in `voice.json` in your RedGem
settings folder:

- **Language**: *Detect automatically* (the default) lets the model tell which language you speak.
  Pick a language when you always speak the same one: short phrases are then never mistaken for
  another language.
- **Speech model**: small or base. A model you have not downloaded is offered on your next
  dictation.
- **Remove** deletes the model's file.

Voice input is in the editor only: games built with RedGem and the dedicated server have none of
it. An editor built with `-DREDGEM_VOICE=OFF` leaves whisper.cpp out (a lighter build); its
microphone button then says that speech to text was not built in. On a Mac, the system asks once
whether RedGem may use the microphone.

### Past conversations

A conversation is not lost when the editor closes. The editor remembers each game's last 20
conversations: which agent each was had with, its first message as a title, and when it was last
used. When the editor opens the game again, the last conversation comes back as it was left. The
clock button beside **+** lists the others, and picking one reopens it with its agent.

The agent keeps the conversation itself. Reopening one asks the agent to replay it (ACP's
`session/load`, which both Claude Code's and Codex's adapters support), and the transcript is
rebuilt from that replay. An agent that cannot replay conversations starts a new one, and the panel
says so; the list stays. The list is kept in `agent-sessions.json` in your RedGem settings folder,
not in the game's folder, so it is not shared with the game.

### Your own agents

The gear button opens the list of agents. Each one has a name, a command, arguments (one per line)
and environment variables (`NAME=value`). Any program that speaks ACP over its standard streams can
be added. The list is kept in `agents.json` in your RedGem settings folder (`~/.config/redgem/` on
Linux). Variables are stored there as plain text, so an API key there can be read by anyone who can
read that file. **Restore** brings back the Claude Code and Codex presets.
