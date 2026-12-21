---
description: "System tests that play the game, Ruby unit tests, and redgem-test."
---

# Testing your game

The example below tests the game made in [Your first game](first-game.md).

A system test is a Ruby script that plays your game: it holds keys, waits, checks what happened
and can take screenshots. It runs the real game, frame by frame, at the same pace on any machine.

```ruby
# tests/collect_coin_test.rb
SystemTest.define do |t|
  t.wait(30)                                   # frames
  t.hold(:w, frames: 60)                       # walk forward for a second
  t.wait_until(frames: 30) { Scene.find("Coin1").nil? }
  t.assert("the score counts the coin") { Scene.find("Player").get_component(Player).coins == 1 }
  t.screenshot("coin_collected")
end
```

Run it with `redgem-test`, the program that runs tests (it is built next to `redgem`):

```bash
./build/src/redgem-test my_game tests/collect_coin_test.rb --screenshots shots
```

The command exits with an error when an assertion fails or a script raises, so it fits in any
automated check. Add `--headless` to run without opening a window (no screenshots then);
`redgem-test --help` lists every option.

To run every test of a game at once, each system test with no window, and get a line per file
(`PASS` or `FAIL` with the first error it said):

```bash
./build/src/redgem-test --all my_game
```

`redgem check my_game --run-tests` does the same after looking the game over (see
[The command line](command-line.md)).

`redgem-test` is a development tool. It is not part of a built game: the program your players
receive (what `redgem build` and the editor's Build make) contains no test code at all, and
`SystemTest` and the rest of what tests are written with do not exist in the Ruby your game
runs in. They are only there while `redgem-test` plays it.

## What a test can do

| Call | Effect |
|------|--------|
| `t.wait(frames)` | Lets the game run |
| `t.hold(:w, :a, frames: 60)` | Holds keys for that long |
| `t.press(:space)` | Taps a key |
| `t.move_mouse(x, y)`, `t.click(x, y)` | Moves the mouse to a point in UI units (where `UI` drew it, what `Camera.world_to_screen` says); clicks there with the left button |
| `t.type("Ana")` | Types a text (what `Input.text` and `UI.text_field` read) |
| `t.tilt(:left_y, -1.0, frames: 60)` | Pushes a gamepad stick (or pulls a trigger) for that long |
| `t.press_button(:a)`, `t.hold_button(:a, frames: 30)` | Taps or holds gamepad buttons |
| `t.hold_until(:w, frames: 300) { ... }` | Holds keys until the block is true |
| `t.wait_until(frames: 120) { ... }` | Waits until the block is true, or fails |
| `t.wait_for(seconds: 20) { ... }` | Waits until the block is true, or fails after that many real seconds: for another program (a game that joins, a server). Its frames go at the game's pace and do not count toward the test's 3600 (a test may spend five minutes of real time in such waits, slow frames counted for the time they take, or the seconds `redgem-test --wait-limit <seconds>` gives, for a long run such as a load test) |
| `t.assert("message") { ... }` | Fails the test when the block is false |
| `t.frame_rate = 240` | From the next frame, plays the game as a window drawing 240 frames a second would: each frame is that much game time, with as many fixed steps as it holds, and bodies drawn between their steps. The same every run. `nil` goes back to a fixed step a frame, the default |
| `t.screenshot("name")` | Saves a picture of the next frame as `name.png` in the screenshots folder (`--screenshots <dir>`, `screenshots` unless said) |

Inside the blocks you have the whole scripting API, so a test can also move objects or read any
behaviour's state. Taking pictures is something only tests do: a game's own scripts have no call
for it. What the game saves with `Save` goes to a file of the test's own, which starts
empty: a test never sees or changes your real progress.

## Replaying input without a test file

`redgem run --input plan.json` plays the game with no window from a JSON list of input events:
keys, the mouse (moves, held buttons, clicks, the wheel), gamepads 0 to 3 (buttons, sticks,
triggers) and a finger on the screen (held, moved, lifted, or a tap), each from a zero-based
frame. `--assert` and `--until` then check the game after every frame, and the command fails when
they do not hold, so a plan file is a quick check of its own:

```bash
redgem run my_game --frames 120 --input plan.json --until "Scene.find('Door').nil?"
```

The events go through the same input a player's devices feed, so `Input.mouse_x`,
`Input.mouse_down?`, `Input.gamepad_axis`, and actions bound to `mouse:left` or `pad:a` all see
them. See [The command line](command-line.md) and
[Repeating a headless session](assistants.md#repeating-a-headless-session) for every field.

## Opening a window and closing it again

To check that a built game or the editor starts on a machine, in a window, with nobody there to
close it, set `REDGEM_CLOSE_AFTER_FRAMES`: every window of the engine closes itself once it has
shown that many frames, as its close button would, and the program ends as it does then.

```bash
REDGEM_CLOSE_AFTER_FRAMES=120 ./my_game_build/my_game   # a built game: exits with 0 if all went well
REDGEM_CLOSE_AFTER_FRAMES=120 redgem my_game            # the editor
```

## Testing Ruby code by itself

Code that needs no running game (a formula, a helper class) can be tested without one. A file of
unit tests defines classes that inherit from `RedGemTest::Case`; every method whose name starts
with `test_` is a test:

```ruby
# tests/score_test.rb
class ScoreTest < RedGemTest::Case
  def test_a_coin_is_worth_ten_points
    assert_equal 10, 1 * 10
    assert_in_delta 0.5, Vector3.new(0.5, 0, 0).length
  end
end
```

```bash
./build/src/redgem-test --ruby tests/score_test.rb
```

It runs in the same Ruby a game runs in, with the scripting API and an empty scene. The
assertions are `assert`, `refute`, `assert_equal`, `assert_nil`, `assert_in_delta`,
`assert_vector` and `assert_raises`; a system test has them too.

To test the game's own classes, say which game they are from: they then load by name from its
`scripts` folder, as they do when the game runs (without `--game`, from the test file's folder).

```bash
./build/src/redgem-test --ruby tests/score_test.rb --game .
```

A test may reopen one of the game's classes to add to it, a trace or a stand-in for a method:

```ruby
# tests/fighter_trace_test.rb
class Fighter
  alias untraced_strike strike
  def strike(*args) = (Debug.log("strike #{args.inspect}"); untraced_strike(*args))
end
```

A `class` or `module` line at the top of the file (not indented) loads that class from the game's
scripts first, so the line reopens the game's `Fighter` instead of making a new, empty one.

## The tests a new game comes with

The `third-person`, `top-down`, `menu-only`, `multiplayer-levels` and `fps` templates come with
tests of their own, in the new game's `tests/` folder: system tests that walk the hero, jump, turn
the camera, walk to a spot, go through the menus, play a quest through two levels or win a round
against the bot, and unit tests
of the scripts' arithmetic. They pass as the game is made:

```bash
./build/src/redgem new my_game --template third-person
./build/src/redgem check my_game --run-tests
```

Keep them passing as you change the game, change them when you change what they check, and add
your own next to them.

## Running the tests on every push

Every new game comes with a GitHub Actions workflow, `.github/workflows/test.yml`, that runs its
check and its tests on GitHub's machines on pushes to main and on pull requests. It downloads the latest
RedGem for Linux (the `redgem-linux-x86_64.tar.gz` of the latest release) and runs
`redgem check --run-tests` on the game; the run fails when a script does not compile, a scene
names a file that is not there, or a test fails. Put the game's folder in a repository on GitHub,
with the game at its top, and push: nothing else is needed. For a game in a folder of a bigger
repository, move the file to that repository's `.github/workflows/` and set `GAME_DIR` to the
game's folder. To copy it into a game made before it existed, this is the whole file:

```yaml
# Tests the game on GitHub's machines, on pushes to main and on pull requests: downloads the
# latest RedGem for Linux, looks the game over and runs its tests (tests/*_test.rb), as
# `redgem check . --run-tests` does on your own machine. The run fails when a script does not
# compile, a scene names a file that is not there, or a test fails.
#
# It came with the game (`redgem new`): see "Testing your game" in the RedGem manual. GitHub runs
# it from .github/workflows/ at the top of the repository. If the game is in a folder of the
# repository, move this file up there and set GAME_DIR to that folder.
name: Game tests

# (A push to a pull request's branch runs it as the pull request: once, not twice. Name your
# default branch here if it is not main.)
on:
  push:
    branches: [main]
  pull_request:
  workflow_dispatch:

permissions:
  contents: read

jobs:
  test:
    name: Check and test the game
    runs-on: ubuntu-24.04
    timeout-minutes: 20
    env:
      GAME_DIR: .
      # The latest release. To stay on one version, name it: .../releases/download/v0.10.0/...
      REDGEM_DOWNLOAD: https://github.com/carlosdanielpohlod/redgem/releases/latest/download/redgem-linux-x86_64.tar.gz
    steps:
      - uses: actions/checkout@v4

      - name: Download RedGem
        run: |
          curl -fsSL --retry 3 -o "${RUNNER_TEMP}/redgem.tar.gz" "${REDGEM_DOWNLOAD}"
          tar -xzf "${RUNNER_TEMP}/redgem.tar.gz" -C "${RUNNER_TEMP}"

      # (System tests run with no window: no display is needed.)
      - name: Check the game and run its tests
        run: |
          "${RUNNER_TEMP}/redgem/bin/redgem" check "${GAME_DIR}" --run-tests
```

It runs the system tests with no window, so it needs no display, and their `t.screenshot` calls
take no pictures. To keep a game on one version of RedGem, name that version in `REDGEM_DOWNLOAD`
instead of `latest` (for example
`https://github.com/carlosdanielpohlod/redgem/releases/download/v0.10.0/redgem-linux-x86_64.tar.gz`).
A game whose scripts use what only a newer RedGem has fails on an older one: a game made from
templates newer than the last release, with a RedGem built from source, needs that build in its
workflow instead of the download.
