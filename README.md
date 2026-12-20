<p align="center"><img src="branding/redgem-logo.svg" alt="RedGem 3D Engine" width="460"></p>

# RedGem

<p align="center">
  <a href="https://github.com/carlosdanielpohlod/redgem/actions/workflows/linux.yml"><img src="https://github.com/carlosdanielpohlod/redgem/actions/workflows/linux.yml/badge.svg?branch=main" alt="Linux"></a>
  <a href="https://github.com/carlosdanielpohlod/redgem/actions/workflows/windows.yml"><img src="https://github.com/carlosdanielpohlod/redgem/actions/workflows/windows.yml/badge.svg?branch=main" alt="Windows"></a>
  <a href="https://github.com/carlosdanielpohlod/redgem/actions/workflows/macos.yml"><img src="https://github.com/carlosdanielpohlod/redgem/actions/workflows/macos.yml/badge.svg?branch=main" alt="macOS"></a>
</p>

RedGem is a 3D game engine with an editor and **Ruby** scripting. Build a level in the editor or
import it from **Blender**, test your game with Play, and export a standalone build.

<p align="center">
  <a href="https://www.redgem-engine.org/"><img src="docs/images/demo-forest.webp" alt="Playing a first-person forest scene inside the RedGem editor" width="900"></a><br>
  <sub>A first-person forest scene, played inside the editor.</sub>
</p>

<details>
<summary>Assets in the forest video</summary>

- **Deer:** [Deer-red](https://sketchfab.com/3d-models/deer-red-8aeb5a061f084ae1b0b205855b280d1f) by Suiteofart (Sketchfab, CC BY 4.0)
- **Trees:** [Realistic fir trees pack](https://sketchfab.com/3d-models/realistic-fir-trees-pack-lods-gameready-f58e8b6d733e4b0586e5b7db847b89e7), [Maple trees pack](https://sketchfab.com/3d-models/maple-trees-pack-lowpoly-game-ready-lods-b5d2833c258f4054a01ee2b4ef85adf0) and [Five Birch trees pack](https://sketchfab.com/3d-models/five-birch-trees-pack-lowpoly-lods-08fe5117138e4fdaa7ca440ef1201e07) by LOLIPOP; [Quaking Aspen Trees](https://sketchfab.com/3d-models/quaking-aspen-trees-4b5716cb8e3845928e94c93cac6dd526) by Jagobo; [Beech tree](https://sketchfab.com/3d-models/beech-tree-0983d8933531491f9be71c669e8a907b) by evolveduk (Sketchfab, CC BY 4.0, modified)
- **Plants, rocks and logs:** ferns, grasses, berry bushes, wood sorrel, boulders, logs and stumps by Quixel Megascans (Fab Standard License)
- **Ground and sky:** [Poly Haven](https://polyhaven.com/) and [ambientCG](https://ambientcg.com/) (CC0)

</details>

<p align="center">
  <img src="docs/images/editor-street.webp" alt="The RedGem editor: a parked car on a street at dusk in the Scene view, its Ruby scene script open beside it, and the Inspector" width="900"><br>
  <sub>The editor on the showcase street. Assets: see <a href="showcase/CREDITS.md">showcase/CREDITS.md</a>.</sub>
</p>

> **Experimental.** Check the [known limitations](KNOWN_LIMITATIONS.md) before starting a project.

<p align="center">
  <a href="https://www.redgem-engine.org/#showcase"><img src="docs/images/water-coast.webp" alt="Real-time coastal water with foam over a rocky shore, rendered by RedGem" width="720"></a><br>
  <a href="https://www.redgem-engine.org/#showcase">Watch the demo</a> ·
  <a href="https://www.redgem-engine.org/">Site</a> ·
  <a href="https://www.redgem-engine.org/manual/">Manual</a>
</p>

<details>
<summary>Assets in the demo video and the coast picture</summary>

[Treasure Chest](https://polyhaven.com/a/treasure_chest) by Rico Cilliers,
[Coast Rocks 01](https://polyhaven.com/a/coast_rocks_01) by Rico Cilliers and Rob Tuytel and the
[Ballito Rocky Beach](https://polyhaven.com/a/ballito_rocky_beach) sky, all from
[Poly Haven](https://polyhaven.com) (CC0).

</details>

```ruby
class Coin < Behaviour
  SPIN_DEGREES_PER_SECOND = 180.0

  def update(dt)
    transform.rotate(Vector3.new(0, SPIN_DEGREES_PER_SECOND * dt, 0))
  end

  def on_trigger_enter(other)
    return unless other.get_component(Player)

    GameManager.instance.collect_coin
    destroy
  end
end
```

## Features

- **Ruby scripting**: behaviours with `start`, `update`, triggers, collisions, timers and tweens;
  scenes set up in Ruby; classes load on first use, no `require`.
- **Gameplay kit**: keyboard, mouse and gamepad input, menus and a HUD that scales with the screen,
  particles, camera follow, orbit, shake and cuts, per-character animation with blending, events
  and root motion, navigation and crowds, saved progress (a game versions its save data and
  upgrades older saves).
- **NPCs**: state machines with sight and hearing, daily schedules, head tracking, crowd
  navigation, voiced branching dialogue and shared [quests](docs/scripting/quests.md).
- **Multiplayer**: games found by themselves on the local network, rooms by code over the internet
  through a relay that ships with the engine, named messages, objects kept in sync, a send rate per
  game, smooth drawing between physics steps, and hit boxes that follow each character's bones.
- **Editor**: scene view with gizmos, hierarchy, inspector, Ruby code tabs with syntax colors, play
  mode, undo, sculptable terrain painted in layers by hand or by rules, prefab overrides, per-asset
  import settings with automatic levels of detail, and one-click builds of the game for Linux,
  Windows and Android (and, on a Mac, for the Mac), made in the background.
- **LLM support through MCP**: an Agent panel in the editor chats with Claude Code, Codex or your
  own agent, which edits the open scene, writes scripts, presses Play and reads errors through the
  editor's MCP tools. `redgem mcp` gives any MCP client the same tools, with or without an open
  editor ([the Agent panel](docs/assistants.md#the-agent-panel), [MCP tools](docs/mcp.md)).
- **Blender as the modeling tool**: scenes are glTF files; custom properties carry gameplay data.
- **Advanced graphics**: physically based materials, HDR with filmic tone mapping, sun shadows,
  reflections, ambient occlusion, bloom, fog, temporal anti-aliasing, water with refraction and
  shore foam, scattered vegetation, particles that cast shadows, skeletal animation, decals such as
  bullet holes, and a first-person view model drawn over the scene.
- **Audio**: 3D positional sound with occlusion and Doppler, music crossfades, sound priorities,
  and mix groups with low-pass filters, reverb, and music ducking during dialogue.
- **Physics**: rigid bodies, character controllers, vehicles, triggers, raycasts.
- **Tests**: games are tested by scripts that play them frame by frame, run by a tool of their own
  (`redgem-test`): the game your players get has no test code in it, and no editor either.

## Built with

RedGem stands on open source. Thank you to the people behind these projects.

| Project | Used for | License |
|---------|----------|---------|
| [Blender](https://www.blender.org) | Modeling, level building and the scene exporter | GPL |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics) 5.3.0 | Rigid bodies, characters, vehicles, raycasts | MIT |
| [mruby](https://mruby.org) 3.4.0 | The Ruby interpreter that runs game scripts | MIT |
| [raylib](https://www.raylib.com) 5.5 | Window, input, OpenGL rendering, audio | zlib |
| [Android NDK](https://developer.android.com/ndk) | Compiling the engine for Android games | Apache 2.0 |
| [cgltf](https://github.com/jkuhlmann/cgltf) 1.15 | Loading glTF scenes | MIT |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.8 (docking) | The editor's interface | MIT |
| [rlImGui](https://github.com/raylib-extras/rlImGui) | Dear ImGui on raylib | zlib |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) 0.25 | Welding and ordering of loaded meshes; lighter levels of detail, made as a game loads and in the editor | MIT |
| [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) | Move, rotate and scale gizmos | MIT |
| [whisper.cpp](https://github.com/ggml-org/whisper.cpp) 1.9.6, with ggml | Speech to text for the editor's voice input, offline | MIT |
| [nlohmann/json](https://github.com/nlohmann/json) 3.12.0 | Reading and writing glTF JSON and settings; multiplayer messages (MessagePack) | MIT |
| [Mbed TLS](https://www.trustedfirmware.org/projects/mbed-tls/) 3.6.7 | HTTPS for the games' web requests | Apache 2.0 |
| [zlib](https://zlib.net) 1.3.2 | Decompressing gzip and deflate answers to web requests | zlib |
| [SQLite](https://www.sqlite.org) 3.50.4 | Where a dedicated server keeps its game's saves | Public domain |
| [doctest](https://github.com/doctest/doctest) 2.4.11 | C++ tests | MIT |
| [Inter](https://rsms.me/inter/), [JetBrains Mono](https://www.jetbrains.com/lp/mono/), [Font Awesome Free](https://fontawesome.com) | Editor fonts and icons | OFL |

The engine itself is **C++17**, built with CMake. Demo assets come from
[Kenney](https://kenney.nl), [Poly Haven](https://polyhaven.com) and [ambientCG](https://ambientcg.com)
(all CC0), and [BlenderKit](https://www.blenderkit.com) (see [showcase/CREDITS.md](showcase/CREDITS.md)).

## Quick start

**Download and run** (the tarball, AppImage and zips install nothing; installers beside them):

| System | Download | Then |
|--------|----------|------|
| Linux (x86_64) | [redgem-linux-x86_64.tar.gz](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-linux-x86_64.tar.gz) | unpack, run `bin/redgem` |
| Linux (x86_64), AppImage | [RedGem-x86_64.AppImage](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/RedGem-x86_64.AppImage) | `chmod +x` it, run it |
| Linux (x86_64), Flatpak | [redgem-linux-x86_64.flatpak](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-linux-x86_64.flatpak) | `flatpak install --user` it, run `flatpak run io.github.carlosdanielpohlod.redgem` |
| Windows (x86_64) | [redgem-windows-x86_64.zip](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-windows-x86_64.zip) | unpack, run `redgem.exe` |
| Windows (x86_64), installer | [redgem-windows-x86_64-installer.exe](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-windows-x86_64-installer.exe) | run it, open RedGem from the Start Menu |
| macOS (Apple Silicon) | [redgem-macos-arm64.dmg](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-macos-arm64.dmg) | open it, drag `RedGem.app` into Applications (see the macOS note below) |
| macOS (Intel) | [redgem-macos-x86_64.dmg](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-macos-x86_64.dmg) | open it, drag `RedGem.app` into Applications (see the macOS note below) |

> [!WARNING]
> **macOS:** the app is not signed nor notarized by Apple yet, so macOS refuses to open it the
> first time. In the unpacked folder, run:
>
> ```sh
> xattr -dr com.apple.quarantine RedGem.app
> ```
>
> Or right-click `RedGem.app` and choose *Open* (on macOS 15 and later: try once, then
> *System Settings > Privacy & Security > Open Anyway*).

In the project hub, choose **New game**, select **Platformer**, and create a project. Open it and
press **Play**. Use WASD to move and Space to jump. See the [installation guide](docs/install.md)
for system requirements and the [first-game tutorial](docs/first-game.md) to edit the level.

The editor's **Agent** panel (optional) needs Node.js 18 or newer with npm and npx
(`sudo apt install nodejs npm` on Ubuntu or Debian): see [The Agent panel](docs/assistants.md#the-agent-panel).

With Docker, on Linux:

```bash
tools/docker/editor.sh                  # builds the image the first time, then opens the editor
tools/docker/editor.sh games/platformer # open a demo
```

From source: a C++17 compiler, CMake 3.24 or newer, Ninja, Ruby with rake and the X11 and OpenGL
development files.

```bash
cmake -S . -B build -G Ninja
cmake --build build
./build/src/redgem                      # project hub: open a demo or create a game
./build/src/redgem --version            # which version this is
./build/src/redgem-test --help          # the tool that runs a game's tests
./build/src/redgem-relay                # the meeting point for multiplayer games over the internet
./build/src/redgem-server games/platformer   # a game on a dedicated server, for players to join
ctest --test-dir build                  # run the tests
```

## Making a game

```bash
./build/src/redgem new games/my_game --template platformer   # or empty, third-person, top-down, menu-only, multiplayer-levels, fps
./build/src/redgem games/my_game                             # edit and play it
./build/src/redgem build games/my_game dist/my_game          # standalone game: dist/my_game/my_game
./build/src/redgem build games/my_game dist/win --target windows   # a Windows .exe (see docs/shipping.md)
./build/src/redgem build games/my_game dist/apk --target android   # an Android .apk
```

A desktop build includes the game executable and its data. Share the entire output folder,
or the `.app` on macOS. See [Building and sharing](docs/shipping.md) for each platform.

A game is a folder: `scene.glb` (the scene, from Blender or the editor), `scripts/*.rb`,
`models/`, `sounds/` and `game.json`.

## Demos

Small games and scenes that ship with the engine, each with its scripts and tests:

- `games/platformer`: run, jump, push crates, ride platforms, collect the coins, reach the flag.
- `games/driving`: a time trial with wheel physics, checkpoints and lap times.
- `games/city`: a crossroad where cars obey traffic lights and brake for each other.
- `games/showcase`: a detailed street at dusk to drive through (built from downloaded assets,
  see [docs/contributing.md](docs/contributing.md)).

## Contributing

Small pull requests are welcome: [CONTRIBUTING.md](CONTRIBUTING.md) says how, and
[KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md) lists what is missing or wrong today.
[CHANGELOG.md](CHANGELOG.md) says what changed in each release.

## License

RedGem is [MIT licensed](LICENSE). The projects it is built on keep their own licenses, listed
in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md); every built game carries them too.

## Documentation

The manual is in [docs/](docs/index.md): [install](docs/install.md), [your first game](docs/first-game.md),
[the editor](docs/editor.md), [scripting](docs/scripting/behaviours.md), the
[API reference](docs/scripting/api.md), [the command line](docs/command-line.md) and
[making games with an AI assistant](docs/assistants.md). To read it as a site:

```bash
pip install -r docs/requirements.txt
mkdocs serve
```
