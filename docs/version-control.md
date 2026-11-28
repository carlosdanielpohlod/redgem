# Saving your game to GitHub

The editor's **Changes** panel keeps versions of your game and puts them on GitHub. You do not
need to know Git: the panel runs it for you. It sits in the bottom panels, beside the Console.

You need two programs, the same ones a programmer would install:

- **Git**: [git-scm.com](https://git-scm.com). On Ubuntu or Debian: `sudo apt install git`. On
  the Mac: `brew install git`.
- **Git LFS**, for models, pictures and sounds: [git-lfs.com](https://git-lfs.com). On Ubuntu or
  Debian: `sudo apt install git-lfs`. On the Mac: `brew install git-lfs`. Git for Windows comes
  with it.

When one of them is missing, the panel says which one and how to install it. Press **Refresh**
once it is installed. The editor finds them where a terminal would, so a Git installed with
Homebrew or in your home folder works too.

## Set up version control

Press **Set up version control** once. The editor:

- makes the game's folder a Git repository, on the branch `main`;
- writes a `.gitignore` that leaves out what is not the game: build folders (`<game>-build`), the
  editor's recovery copies (`.scene.glb.recovery` and their `.recovery.lock`), files half saved,
  caches and recordings. Lockfiles such as `Gemfile.lock` are kept, and so is `.archive_key`,
  so that every computer builds the game with the same key;
- writes a `.gitattributes` that sends models (`.glb`, `.gltf`, `.bin`), pictures (`.png`,
  `.jpg`, `.webp`, `.ktx2`, `.hdr`, `.exr`, `.tga`), sounds (`.wav`, `.ogg`, `.mp3`, `.flac`),
  fonts and videos through Git LFS;
- saves a first version of everything.

A `.gitignore` or `.gitattributes` you already had keeps its lines: the editor only adds the
ones it lacks. Pressing it again on a game that is set up changes nothing.

Without Git LFS, Set up and Publish refuse. A game's big files would otherwise go into Git
itself, and GitHub refuses any file over 100 MB, which leaves the history stuck.

## Publish to GitHub

Type the repository's name (the game's folder name by default), choose whether it is
**Private** (on by default: only you and those you invite see it), and press **Publish to
GitHub**.

To sign in, the panel shows a short code and an **Open GitHub** button. GitHub's page asks for
the code; type it and confirm. The editor never asks for your password or for a token. If you
use the GitHub CLI and are logged in (`gh auth login`), the editor signs in with that instead.

The editor then makes the repository on your account, connects the game to it and sends every
version, LFS files and all. It keeps the sign-in with Git's own credential helper, the one you
set up if you did: otherwise the Credential Manager on Windows and the keychain on the Mac. On
Linux it uses your desktop's keyring through Git's libsecret helper (`git-credential-libsecret`)
when it finds one, and otherwise Git's memory cache: the sign-in then lasts 8 hours, and the
panel says so. Nothing of the sign-in is written in the game's folder, in a log or in a plain
text file.

For a sign-in that lasts on Linux, install the libsecret helper. Some distributions package it
(as `git-credential-libsecret`). Elsewhere, build the copy that comes with Git:

```bash
sudo apt install libsecret-1-dev
sudo make -C /usr/share/doc/git/contrib/credential/libsecret
sudo cp /usr/share/doc/git/contrib/credential/libsecret/git-credential-libsecret /usr/local/bin/
```

Then press **Sign in to GitHub** in the panel. The same button signs in again once the 8 hours
are over: a version saved after that says so instead of being sent.

## Save a version

The panel lists the files that changed since the last version. Write what you changed in the
box and press **Save version**. The editor saves the open scene first, saves a version of every
change, and sends it to GitHub when the game is published.

A version is refused when nothing changed, when a conflict is still open (see below), or when a
file over 100 MB does not go through Git LFS. Make that file smaller, add its kind of file to
`.gitattributes`, or add it to `.gitignore` to leave it out.

## Get changes

**Get changes** brings in the versions others sent to GitHub (or that you sent from another
computer). Save your own changes as a version first.

When you and someone else changed the same file, the panel marks it `!`. Text files such as
scripts are merged by Git when the changes do not touch the same lines. Models, scenes, pictures
and sounds are never merged: choose **Keep mine** or **Keep theirs** for each, then save a
version.

## History

The panel lists the last 20 versions. Click a changed file to see only the versions that
changed it. Each of them then has **Restore this file to this version**: the file goes back to
how it was, as a change you save like any other.

## For coding assistants

The MCP tools `vcs_status`, `vcs_history` and `vcs_commit` do the same as the panel's list,
history and Save version (see [MCP tools](mcp.md#version-control)). Setting up and publishing
stay in the editor, because they need you to sign in.
