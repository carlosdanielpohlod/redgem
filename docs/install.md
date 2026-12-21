---
description: "Installing RedGem on Linux, Windows and macOS, or building it from source."
---

# Install

The editor is developed on Linux; there are Windows and macOS downloads too.
Pick one of the ways below.

## Download (easiest)

| System | Download |
|--------|----------|
| Linux (x86_64) | [redgem-linux-x86_64.tar.gz](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-linux-x86_64.tar.gz) |
| Linux (x86_64), AppImage | [RedGem-x86_64.AppImage](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/RedGem-x86_64.AppImage) |
| Linux (x86_64), Flatpak | [redgem-linux-x86_64.flatpak](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-linux-x86_64.flatpak) |
| Windows (x86_64) | [redgem-windows-x86_64.zip](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-windows-x86_64.zip) |
| Windows (x86_64), installer | [redgem-windows-x86_64-installer.exe](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-windows-x86_64-installer.exe) |
| macOS (Apple Silicon) | [redgem-macos-arm64.dmg](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-macos-arm64.dmg) (or the [.zip](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-macos-arm64.zip)) |
| macOS (Intel) | [redgem-macos-x86_64.dmg](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-macos-x86_64.dmg) (or the [.zip](https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-macos-x86_64.zip)) |

Unpack it anywhere and run `bin/redgem` (Linux), `redgem.exe` (Windows) or open `RedGem.app`
(macOS). Nothing is installed: delete the folder to remove it. The demos are in its `games/` folder.
Or take an installer: the Windows one installs into Program Files with a Start Menu entry and
an uninstaller, the Flatpak bundle installs with `flatpak install --user
redgem-linux-x86_64.flatpak` (then `flatpak run io.github.carlosdanielpohlod.redgem`; the
runtime comes from Flathub, and your home folder is shared so projects open where they are),
and the Mac disk image holds `RedGem.app` to drag into Applications.

- **Linux** needs a desktop with OpenGL 3.3 (with 4.3 or later the card is the compute tier), a
  processor with AVX2 and glibc 2.35 or newer
  (Ubuntu 22.04, Debian 12, Fedora 36 and later). It builds games for Linux, Windows and Android,
  which run on the same systems (see [Building and sharing](shipping.md#for-linux)).
- **The AppImage** is the same editor, tools, players and demos in one file that runs as it is:
  `chmod +x RedGem-x86_64.AppImage`, then run it as you would `bin/redgem`
  (`./RedGem-x86_64.AppImage` opens the project hub, `./RedGem-x86_64.AppImage my_game`
  a game, `./RedGem-x86_64.AppImage check my_game` checks one).
  Its other programs are named first: `./RedGem-x86_64.AppImage redgem-server --help`
  (or `redgem-relay`, `redgem-player`, `redgem-test`). It needs FUSE, which desktops have; where
  there is none (a container), add `--appimage-extract-and-run`. Its demos are inside it, read
  only: `./RedGem-x86_64.AppImage --appimage-extract` unpacks everything into
  `squashfs-root/`, demos included (or take them from the tarball).
  It updates itself with [AppImageUpdate](https://github.com/AppImageCommunity/AppImageUpdate):
  open it there, or run `appimageupdatetool RedGem-x86_64.AppImage`. It then downloads only what
  changed in the latest release.
- **Windows** builds games for Windows. The engine's automated tests run on Windows, the
  release checks open the packaged editor and player under Wine, and the editor has been opened
  and used on a real Windows computer. The programs are not code
  signed yet, so SmartScreen warns on first run ("Windows protected your PC"): choose *More
  info*, then *Run anyway*. Signing is ready in the pipeline and waits on a certificate (see
  [Signing the downloads](release-signing.md)).
- **macOS** needs macOS 11 or newer. It is built and tested on GitHub's Mac machines (macOS 14 on
  Apple Silicon, macOS 15 on Intel), which are virtual machines with no graphics card OpenGL can
  use: there the editor opens, edits, plays and saves a game drawn by Apple's software renderer.
  The editor has also been opened and used on a real Mac. It builds games for the Mac only.
  The app is not signed by a registered Apple developer nor notarized, so macOS refuses it the
  first time: right-click `RedGem.app` and choose *Open* (on macOS 15 and later: try once, then
  *System Settings > Privacy & Security > Open Anyway*), or run
  `xattr -dr com.apple.quarantine RedGem.app` in the unpacked folder.

Wherever this manual says `./build/src/redgem ...`, write `bin/redgem ...` (or `redgem.exe ...`,
or `RedGem.app/Contents/MacOS/redgem ...` on macOS).

## With Docker

You need [Docker](https://docs.docker.com/engine/install/) and a desktop session using X11.

```bash
git clone https://github.com/carlosdanielpohlod/redgem.git
cd redgem
tools/docker/editor.sh
```

The first run builds the image, which takes a few minutes. After that the editor opens in seconds.

- Games you create are saved in `~/RedGemGames` on your machine.
- The demos are in the `games/` folder of the checkout: `tools/docker/editor.sh games/platformer`.
- The script takes the same arguments as `redgem` itself, so wherever this manual says
  `./build/src/redgem ...`, write `tools/docker/editor.sh ...`. Paths must be inside
  `~/RedGemGames` or the checkout's `games/` folder: the container sees nothing else.
- The container has no sound.

## From source

You need a C++17 compiler, CMake 3.24 or newer, Ninja, Ruby with rake, and the X11 and OpenGL
development files. On Ubuntu or Debian:

```bash
sudo apt install build-essential cmake ninja-build git ca-certificates xz-utils ruby rake bison \
  libgl1-mesa-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libasound2-dev
```

On macOS: the Xcode command line tools (`xcode-select --install`), then
`brew install cmake ninja` and a Ruby with rake (the CI builds with Ruby 3.3).

Then:

```bash
cmake -S . -B build -G Ninja
cmake --build build
./build/src/redgem
```

CMake downloads the libraries RedGem is built on at fixed versions. The first build takes a few
minutes.

## Check that it works

`./build/src/redgem` (or `tools/docker/editor.sh`) opens the **project hub**. Choose
*Platformer* under *New game*, give it a name, and the editor opens with a level you can play
right away: press the Play button, move with WASD, jump with Space.

`./build/src/redgem --version` says which version you have (`RedGem 1.0.0`, say): give it when
you report a problem. (`redgem --help` lists everything else the command line does.)

## Agent panel (optional)

The editor's **Agent** tab is a chat with Claude Code or Codex. It needs Node.js 18 or newer, with
npm and `npx` (on Ubuntu or Debian: `sudo apt install nodejs npm`), and a login done once in a
terminal. See [The Agent panel](assistants.md#the-agent-panel) for the steps.

## Version control (optional)

The editor's **Changes** panel saves versions of a game and puts them on GitHub. It needs Git and
Git LFS (on Ubuntu or Debian: `sudo apt install git git-lfs`; on the Mac: `brew install git
git-lfs`; Git for Windows comes with LFS). See [Saving your game to GitHub](version-control.md).

## Blender (optional)

You can make whole games without it. Install [Blender](https://www.blender.org) 4.x when you want
to model your own objects or build levels there: see [Levels, lighting and Blender](levels.md).
