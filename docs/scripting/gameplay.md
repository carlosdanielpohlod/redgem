---
description: "Gameplay recipes: movement, cameras, triggers, spawning, UI, sound, menus and more."
---

# Gameplay recipes

Short answers to "how do I...". Each snippet goes inside a behaviour.

## Read the keyboard

```ruby
Input.axis(:horizontal)        # -1..1: A/D or left/right arrows
Input.axis(:vertical)          # -1..1: S/W or down/up arrows
Input.action_pressed?(:jump)   # true on the frame Space goes down
Input.action?(:run)            # true while Left Shift is held
Input.down?(:e)                # any key: held
Input.pressed?(:e)             # any key: went down this frame
```

Built-in actions: `:jump` (Space), `:fire` (Left Ctrl or Enter), `:run` (Left Shift), `:interact` (E,
what an [Interactor](interaction.md) uses things with). A game
declares its own and lets players change them: see [Controls](#controls).

Keys go by these names:

| Keys | Names |
|---|---|
| Letters and digits | `:a` to `:z`, `:"0"` to `:"9"` (written `"key:7"` as text) |
| Function keys | `:f1` to `:f12` |
| Editing | `:escape`, `:enter`, `:tab`, `:backspace`, `:insert`, `:delete`, `:home`, `:end`, `:page_up`, `:page_down` |
| Arrows | `:up`, `:down`, `:left`, `:right` |
| Punctuation | `:space`, `:apostrophe`, `:comma`, `:minus`, `:period`, `:slash`, `:semicolon`, `:equals`, `:left_bracket`, `:right_bracket`, `:backslash`, `:grave` |
| Modifiers | `:left_shift`, `:right_shift`, `:left_control`, `:right_control`, `:left_alt`, `:right_alt`, `:left_super`, `:right_super` |
| Locks and system | `:caps_lock`, `:scroll_lock`, `:num_lock`, `:print_screen`, `:pause`, `:menu` |
| Keypad | `:kp_0` to `:kp_9`, `:kp_decimal`, `:kp_divide`, `:kp_multiply`, `:kp_subtract`, `:kp_add`, `:kp_enter`, `:kp_equals` |

A key is named for where it is on a US keyboard: on another layout, `:semicolon` is the key in that
place, whatever it types. Some systems keep a key for themselves (Print Screen, the Super keys),
and a game never sees it go down there.

## Read a gamepad

A game written with axes and actions already works with a gamepad: the left stick moves
`:horizontal` and `:vertical` (by as much as it is pushed), and A, X, B and Y are `:jump`, `:fire`,
`:run` and `:interact`. For the rest, ask the gamepad itself:

```ruby
Input.gamepad?                        # is one plugged in?
Input.gamepad_axis(:right_x)          # -1..1: left_x, left_y, right_x, right_y (left and up are negative)
Input.gamepad_axis(:right_trigger)    # 0..1: left_trigger, right_trigger
Input.gamepad_down?(:start)           # held; also gamepad_pressed? and gamepad_released?
```

Buttons are named as on an Xbox pad: `:a`, `:b`, `:x`, `:y`, `:left_bumper`, `:right_bumper`,
`:back`, `:start`, `:dpad_up`, `:dpad_down`, `:dpad_left`, `:dpad_right`, `:left_stick`,
`:right_stick`. To walk slowly with a half-pushed stick, use `clamped` instead of `normalized`:

```ruby
direction = Vector3.new(Input.axis(:horizontal), 0, -Input.axis(:vertical)).clamped
```

Up to four gamepads are read at once, numbered from 0. Each is a player: `pad:` picks whose
actions, axes or buttons to read, and leaving it out reads the first.

```ruby
Input.pads                              # [0, 1]: the gamepads plugged in
Input.action_pressed?(:jump, pad: 1)    # the second player jumped
Input.axis(:horizontal, pad: 1)         # the second player's stick
Input.gamepad_down?(:start, pad: 1)
```

The keyboard and the mouse belong to the first player (pad 0). The other players start with the
gamepad's bindings only, unless a player binds keys of their own (two players sharing one keyboard).

Gamepads cannot rumble: the window library the engine uses (raylib 5.5) has no vibration on
desktops nor on Android. `Input.rumble?` says so (false), and `Input.rumble(pad, strength,
seconds)` is a hook that does nothing yet and returns false; it still checks its player, a
strength from 0 to 1 and a time that is not negative, so a game can call it now and offer a
vibration option only where `Input.rumble?` is true.

```ruby
Input.rumble(0, 0.8, 0.2) if Input.rumble?   # the first player's gamepad, hard, a fifth of a second
```

## Controls

A game names what its players do (actions, which are on or off, and axes, from -1 to 1) and says
what triggers them. Scripts then read the names, never the keys, so players can change the keys.
The built-in `:jump`, `:fire`, `:run`, `:interact`, `:horizontal` and `:vertical` are always there; a game adds
its own, or binds one of those anew, in the `input` section of its `game.json`:

```json
{
  "input": {
    "actions": {
      "dash": ["key:e", "pad:b"],
      "jump": ["key:space", "key:w", "pad:a"]
    },
    "axes": {
      "steer": {"negative": ["key:a", "pad:dpad_left"], "positive": ["key:d", "pad:dpad_right"], "pad_axis": "left_x"},
      "climb": {"pad_axis": "right_y", "invert": true}
    }
  }
}
```

A binding is `key:` with a key's name (`key:space`, `key:left_shift`, `key:f5`, `key:kp_1`),
`mouse:` with a mouse button's (`mouse:left`, `mouse:right`, `mouse:middle`, and the side buttons
`mouse:side` and `mouse:extra`) or the wheel's direction (`mouse:wheel_up`, `mouse:wheel_down`), or
`pad:` with a gamepad button's (`pad:a`, `pad:dpad_up`). The wheel is pressed on every frame it
turns that way, and let go on the first it does not: `action_pressed?` sees each turn, which suits
picking the next weapon. An axis' `pad_axis` is a stick that moves it too, by as
much as it is pushed; `invert` runs that stick the other way (up is negative on a stick). A
binding the engine does not know is left out with a warning, and the game plays on. Scripts can
declare names too, before using them. There, a binding may also be a Symbol (a key) or
`{keys: [...], mouse: [...], buttons: [...]}`, mixed as one likes:

```ruby
Input.define_action(:dash, keys: [:e], buttons: [:b])     # or define_action(:dash, :e, "pad:b")
Input.define_action(:shoot, :f, mouse: [:left], buttons: [:right_bumper])
Input.define_action(:next_weapon, "mouse:wheel_up", "pad:y")
Input.define_axis(:steer, negative: [:a, "pad:dpad_left"], positive: {keys: [:d], buttons: [:dpad_right]},
                  pad_axis: :left_x)
Input.actions                   # [:dash, :fire, :interact, :jump, :run]
Input.action_released?(:dash)   # true on the frame the last of its keys and buttons lets go
```

Declaring a name again binds it anew; declaring it as the other kind (an axis that was an action)
also takes away what players had bound to the old one.

### Letting players rebind

Each player (a gamepad's number, `pad:`, 0 when left out or `nil`) has bindings of their own:

```ruby
Input.bindings(:jump)                         # ["key:space", "pad:a"]
Input.bindings(:horizontal)                   # {negative: ["key:a", "key:left"], positive: [...]}
Input.bind(:jump, key: :k)                    # Space and K both jump now
Input.bind(:jump, key: :j, button: :y)        # both given: both bound (unbind takes both away too)
Input.bind(:fire, mouse: :left)               # a click fires (or Input.bind(:fire, "mouse:left"))
Input.unbind(:jump, key: :space)              # only K
Input.unbind(:jump)                           # nothing: every key and button taken away
Input.bind(:fire, button: :y, pad: 1)         # the second player's Y fires
Input.bind(:horizontal, key: :j, side: :negative)   # an axis says which way the key pushes it
Input.reset_bindings(:jump)                   # back to the game's, for every player
Input.reset_bindings(pad: 1)                  # all of the second player's, back to the game's
```

What players bind is kept between runs in `bindings.json`, beside the game's save (see
[Save progress](#save-progress)).
It is written at the end of the frame in which it changed, once however many calls changed it,
and not at all when it ends up as the file already says. A player binds an axis' keys and
buttons only: its stick, and whether the stick is inverted, are always the game's, so a game's
"invert Y" option (declaring the axis again with `invert:`) reaches every player.

One key may be bound to several actions, and every action it is bound to sees it: Enter can both
`:fire` in the game and `:confirm` in a menu. A settings screen that wants each key to do one
thing checks `Input.bindings` of the other actions before binding it.

A "press a key" screen asks for the next key, mouse button or gamepad button pressed, or the
wheel turned. The block gets the binding as text, and the gamepad's number (`nil` for a key or the
mouse); a key or button already held when it asks does not count, so the click on a "Rebind" button
that asked is never taken for the binding (nor does its release click anything, and a scroll under
way when it asks is not caught either). A mouse button caught is the capture's until it is let
go: its release clicks nothing under the pointer. `mouse: false` leaves the mouse out of a capture,
for a screen that waits for a gamepad button while its own buttons still take clicks. On a touch
screen a tap is the mouse's left button, and a capture never catches it: taps keep working the
screen.
Escape, or a gamepad's B or Back, calls the capture off instead: the block gets `nil` for the
binding, so the player can back out (`cancel:` lists other bindings for that, `cancel: []` none).
Whatever went down on the frame a capture ends is the capture's: no action fires and no menu opens
with it.

```ruby
Input.capture_next do |binding, pad|
  next if binding.nil?   # called off: jump stays as it was

  Input.unbind(:jump, pad: pad)
  Input.bind(:jump, binding, pad: pad)
end
Input.capture_next(cancel: ["key:backspace"]) { |binding, pad| ... }   # Escape can be bound
Input.capture_next(mouse: false) { |binding, pad| ... }   # keys and gamepad buttons only
Input.capturing?       # still waiting
Input.capturing_for?(block)   # still waiting to call that block (not once another capture took its place)
Input.cancel_capture   # stop waiting (the block is never called)
Input.bindings_changes # a count that goes up whenever actions, axes or bindings may have changed
```

Sticks and triggers are not caught, only keys and buttons. `Input.axis_stick(:horizontal)` says
which stick moves an axis (`:left_x`, or `nil`): it is the game's, the same for every player.

### The controls page

`GameMenu`'s settings screen has a Controls button that opens a ready-made controls page (the
`:controls` screen). At its top, a choice of the player whose bindings it shows (1 to 4: the first
also has the keyboard). Under it, a row for each action and one for each side of each axis, every
one the game declared, in five cells: three for the player's keys and mouse buttons, and two for
their gamepad buttons. The first cell of each shows the first binding, the second the next (W
and Up both move up) and the third a third key, the last cell of each also listing any more a
game bound; an axis' stick shows in its first buttons' cell, though no player rebinds it. Up and
down move between the rows, left and right between a row's cells.

Enter, a gamepad's A or a click on a cell (which also moves the focus there) waits for the next
key, mouse button or wheel turn (a keys' cell) or gamepad button (a buttons' cell): that one takes
the place of what the cell had, and the row's other cells keep theirs, in their places; caught for
an empty second or third cell, it is added beside the others. One the row already has changes
nothing. Delete, Backspace or a gamepad's Y clears the focused cell (the note under the rows says so). Keys
are listed before mouse buttons, so a mouse button caught for the first cell of a row that has a
key shows after it. A button pressed for a keys' cell (or a key for a
buttons'), or a button of another player's gamepad, is not for it, and it waits on; any keyboard
key or mouse button is taken for any player. The click on a cell that starts a wait is not taken for
its binding; the next click is, and it clicks nothing else on the page. While a buttons' cell waits,
the mouse works the page as usual. Escape or a gamepad's Back calls the wait off (and B too, for a
keys' cell), so those are never bound there.
A key bound to two rows is allowed, as above, and both cells show it in orange with a `!`. "Reset to
defaults" puts all of the shown player's bindings back to the game's; Back (or Esc) goes back to the
settings, on their Controls button (the settings were kept on the way in). What players bind is
kept for the next runs as it changes. A game adds options to both screens as to any other
(`add_option`): they come after the engine's buttons unless an `index:` says otherwise.

A row is named by the game's translation files, as `game.controls.action_<name>` (an axis' sides
as `game.controls.action_<name>_negative` and `_positive`); without one, its name is made readable (`:air_dash`
is "Air dash", the sides of `:steer` "Steer -" and "Steer +"). The engine names its own (`:jump` is
"Jump", the negative side of `:horizontal` "Move left") and the keys and buttons ("Space", "Left
Shift", "A button", "Left stick X"), as `game.controls.*` texts a game may change too.

## Read the mouse

```ruby
Input.mouse_x, Input.mouse_y        # pixels from the top-left corner
Input.mouse_dx, Input.mouse_dy      # how far it moved since the last frame
Input.mouse_down?(:left)            # :left, :right, :middle, :side or :extra, held
Input.mouse_pressed?(:left)         # went down this frame
Input.mouse_released?(:left)        # went up this frame
Input.mouse_wheel                   # notches turned this frame
```

To turn a first-person camera with the mouse, hide the pointer and keep it in the window, then
use how far it moved:

```ruby
def start = Input.mouse_locked = true

def update(_dt)
  transform.rotate(Vector3.new(0, -Input.mouse_dx * 0.1, 0))
end
```

To click on things in the world, cast a ray from the camera through the pointer:

```ruby
if Input.mouse_pressed?(:left)
  origin, direction = Camera.screen_ray(UI.mouse_x, UI.mouse_y)
  hit = Physics.raycast(origin, direction, 100.0)
  hit[:object].destroy if hit
end
```

## A first-person weapon: the view model

Put the weapon (or the hands) under the camera and set `view_model = true` on it, in the
Inspector or from a script (`weapon.view_model = true`). Everything under it is drawn with it.
The view model is drawn after the world, over it: pressed against a wall, the weapon stays whole
instead of going into the wall. It has its own field of view, so a wide world (`Camera.fov = 100`)
does not stretch the weapon:

```ruby
Camera.view_model_fov = 55   # degrees; 50 unless set
```

It is lit by the sun, in the world's shadow where the eye is: under a tree or a roof the weapon and
the arms are in its shade, as the player is (all of it at once: a dapple of light does not cross
it). The world's point and spot lights nearest the eye light it too, in their shadows where the
eye is, and a fill light from the eye keeps it readable in the dark (`Camera.view_model_fill = 0.2`
brightens it, `0` turns it off, a `Vector3` tints it). It casts no shadow on the world. A body drawn around the first-person camera should not cast a shadow (`cast_shadow =
false`): from above, its head would shade the weapon.

A muzzle flash goes on a socket: an empty under the weapon, at the end of the barrel. A flash
that is part of the weapon (a mesh under it) is drawn with it. Particles, lights and tracers are
drawn in the world, with the world's field of view: start them where the socket shows there.

```ruby
muzzle = find!("Muzzle")
flash_at = Camera.from_view_model(muzzle.transform.position)
Particles.burst(flash_at, count: 6, glow: true, speed: 1.0)
```

Aim with the camera, not the weapon: a ray from `Camera.main.transform.position` along its
forward hits what is under the crosshair.

## Move a character

Give the object a **character** body: set *Body* in the Inspector's **Physics** card (objects made
in the editor already have one), or use *Add Component > Physics body* on an object without
physics. A character walks on floors, climbs slopes and is stopped by walls.

```ruby
def update(_dt)
  direction = Vector3.new(Input.axis(:horizontal), 0, -Input.axis(:vertical)).normalized
  character.move(direction * 6.0)                                    # meters per second
  character.jump(9.0) if Input.action_pressed?(:jump) && character.grounded?
end
```

To crouch, make its capsule shorter; to stand up, give it its height back. The feet stay where
they are. Standing up is refused (`resize` returns false and nothing changes) while something is
over its head, so try again on a later step. Change the size in `fixed_update`, between physics
steps:

```ruby
STANDING = 1.8
CROUCHING = 1.0
RADIUS = 0.35

def fixed_update(_dt)
  wants_to_crouch = Input.action?(:crouch)
  @crouched = true if wants_to_crouch && character.resize(height: CROUCHING, radius: RADIUS)
  @crouched = false if stands_up?(wants_to_crouch)
end

def stands_up?(wants_to_crouch)
  @crouched && !wants_to_crouch && character.resize(height: STANDING, radius: RADIUS)
end
```

`resize` always makes an upright capsule, whatever collider the character had. Move the camera
(the eye) down yourself: the object's origin does not move.

### Go over a character's moves again

*Experimental.* A game that predicts its player's character (see the multiplayer guide) keeps
the character's state and later puts it back, then goes over the moves made since, a fixed step
at a time:

```ruby
saved = character.state            # {position:, velocity:, grounded:}
character.state = saved            # back there; what it stands on is found again
character.simulate(Time.fixed_delta, move: direction * SPEED, jump: (JUMP_SPEED if jumped))
```

`simulate` steps that one character alone, as a physics step does: gravity, sliding along walls
and climbing steps, with the move and jump it is given (not root motion). What the character was
told for the next physics step (`move`, `jump`, root motion) stays for that step. Everything
else stays where it is. Nothing the character meets on the way is pushed, and no contact is told,
since those moves were already made once. Its object is where the character is at once, after
`state=` and `simulate` alike.

## Push things around

A **dynamic** body falls, rolls and gets pushed. From a script:

```ruby
rigidbody.add_impulse(Vector3.up * 5.0)
rigidbody.velocity = Vector3.new(0, 0, -10)
```

A **kinematic** body is moved by your script (set `transform.position`) and carries what stands
on it: platforms, lifts, doors.

Forces push for one physics step, so a steady push goes in `fixed_update`:

```ruby
def fixed_update(_dt)
  rigidbody.add_force(Vector3.up * 30.0)                                  # newtons: a hovering crate
  rigidbody.add_force(transform.forward * 5.0, at: transform.position + Vector3.up)   # also tips it
  rigidbody.add_torque(Vector3.new(0, 2, 0))                              # spins it around y
end
```

`rigidbody.mass`, `gravity_scale` (0 floats), `angular_velocity` (degrees per second) can be read
and changed while the game runs. `rigidbody.kinematic = true` hands a falling crate to your script
(a crane picks it up); `rigidbody.dynamic = true` drops it again, at rest. `rigidbody.sleep` keeps
a body still until something bumps it or `wake` is called.

## Doors, ropes and chains: joints

A joint holds two bodies together, or one to the world (give `nil` as the other). Points and axes
are in world space.

A door on a hinge that pushes open up to 110 degrees, and that its motor pulls shut (back to the
0 degrees it started at, its other limit):

```ruby
class Door < Behaviour
  def start
    pin = transform.position + Vector3.left * 0.5            # its left edge
    @hinge = Physics.joint(:hinge, game_object, nil, anchor: pin, axis: Vector3.up, limits: [0, 110])
  end

  def close = @hinge.motor(-60, 50)                           # degrees per second, newton meters
  def let_go = @hinge.motor(0, 0)
end
```

A rope of distance joints: each link may come closer to the one above it, never farther.

```ruby
hook = Vector3.new(0, 8, 0)
above = nil
links.each do |link|                                          # dynamic spheres, top to bottom
  Physics.joint(:distance, link, above, other_anchor: above ? nil : hook)
  above = link
end
```

`spring: 2, damping: 0.3` makes it a bungee. Other kinds: `:fixed` glues two bodies as they are,
`:slider` lets one slide along an axis (`limits:` in meters), `:point` lets it turn every way (a
ball and socket). `break_force: 500` breaks a joint pulled harder than 500 newtons, or twisted
harder than 500 newton meters (`joint.broken?` then says so); `joint.remove` lets go; destroying either object removes it.

A joint can also come with the scene: set up in the editor's Joint card (or with `joint`
properties in Blender, see [Levels](../levels.md)), it is made as the scene loads, and
`game_object.joint` returns it:

```ruby
class Gate < Behaviour
  def open = game_object.joint.motor(90, 200)                 # the hinge set up in the editor
end
```

## Collision layers

Bullets that fly through pickups, ghosts that walk through walls: give each body a **layer** and
say in `game.json` which layers meet. Up to 16 layers; `default` is always there.

```json
"physics": {
  "layers": ["default", "player", "enemy", "bullet", "pickup"],
  "collides": {"bullet": ["enemy", "default"], "pickup": ["player"]}
}
```

A layer with no `collides` entry meets every layer; two layers meet only when each lets the other
in, so above bullets hit enemies and walls but pass through players, pickups and other bullets,
and pickups only notice players. Put an object on a layer with the `layer` custom property (in
Blender or the Inspector), or from a script:

```ruby
bullet = Scene.spawn("Bullet", position: muzzle, rotation: transform.rotation)
bullet.rigidbody.layer = :bullet
bullet.rigidbody.velocity = transform.forward * 40.0
```

Triggers only notice bodies whose layer meets theirs, and queries look at the layers they are given.

### Physics on more than one thread

A game with many bodies can solve its physics on several threads with the `threads` key of the
same section (1 to 32; 1, the default, is how every game ran before):

```json
"physics": {"threads": 4}
```

Each step is then shared by a pool of that many threads, which solves it as one thread would, and
the world takes each frame's last step on a thread of its own while that frame is drawn. Scripts
never run while it does: `fixed_update`, `update` and every callback see the world between two
steps. That last step is taken after `update`, so it is a little later than with one thread:

- the frame drawn shows the objects where they were before it;
- the next frame, after its input, network and web callbacks and before its own steps, puts them
  where their bodies went and calls `on_collision_enter` and the others for it (where that step
  would have run with one thread), so collisions reach scripts a frame later;
- a force, an impulse or a velocity set in `update` acts in that step, one step sooner than with
  one thread (set them in `fixed_update` for the same game on any number of threads);
- `Time.elapsed` during `update` counts the steps finished, not that last one.

A dedicated server's rooms solve their physics on one thread whatever the setting.

## Tick rate

A game takes 60 fixed steps a second unless its `game.json` asks for another number, from 30 to
128:

```json
{ "title": "Arena", "tick_hz": 128 }
```

Everything that runs on the fixed step follows it: the physics (bodies, characters, vehicles,
water), every behaviour's `fixed_update`, and `Time.fixed_delta`, which is `1.0 / tick_hz`. So do
the tools that play a game a step a frame: a frame of `redgem run`, `redgem shot`, `redgem-test`
and the editor's Step is one step of the game, and `--seconds 1` plays `tick_hz` frames. `update`
still runs once per drawn frame, whatever the tick.

A faster tick makes movement and contacts finer and costs more: each step solves the whole world,
so 128 Hz takes about twice the physics time of 60 Hz. Keep anything that must keep pace with the
physics in `fixed_update`, and anything that counts frames to measure time in `Time.delta` or
`Time.fixed_delta` instead. After a long frame (a hitch), a game catches up on about 133 ms of
steps at most (a step's worth more at some ticks), whatever its tick. `redgem check` refuses a `tick_hz` out of bounds; a game played
with one ticks at 60.

### Drawn between steps

A game is often drawn more often than it ticks (144 or 240 frames a second at 60 or 128 Hz). The
bodies the physics moves on its own (dynamic bodies, characters and vehicles), and kinematic
bodies scripts move in `fixed_update` (moving platforms), are then drawn between where their last two steps left them, as far as the frame is into the next step, so they
move smoothly instead of in steps. What rides on them (a camera, a gun, a vehicle's wheels) is
drawn with them. They are drawn about a step behind the physics, about 17 ms at 60 Hz and 8 ms
at 128.

Scripts never see it: `transform.position` and every query are where the steps left the body, as
the physics has it. A body a script moved or turned since its last step is drawn where the script
put it. A character's turning is drawn as its scripts set it. Kinematic bodies moved in `update`,
and objects with no body, are drawn where scripts put them. An
object a script places each `update` from a body's `transform.position` (a camera that follows
it) follows the step pose, not the drawn one. The tools that take a whole step a frame (`redgem run`,
`redgem shot`, `redgem-test`) draw the steps' poses, as before.

A script that places something by a body each frame (a camera, a marker, a light) reads where the
body is drawn, `transform.render_position` (and `render_rotation`), not where the physics has it,
or the thing it places moves in steps while the body moves smoothly. `Camera.follow` and
`Camera.orbit` do. A camera parented to a character needs nothing: it is drawn with it.

```ruby
def update(_dt)
  @marker.transform.position = @hero.transform.render_position + Vector3.up * 2.5
end
```

A system test can play at a frame rate of its own, `t.frame_rate = 240`, to check this.

## How many bodies a scene holds

A scene's physics world holds 4096 bodies unless `game.json` asks for another number, from 64 to
65,536:

```json
"physics": {"max_bodies": 16384}
```

An object spawned once the world is full gets no body: it does not collide and raycasts miss it,
and the engine logs one error the first time. Destroy what a game no longer needs (spent bullets,
debris) rather than raising the limit for ever: a bigger world takes more memory (about 10 MB of
scratch memory a step for every 4096 bodies). `redgem check` refuses a number out of bounds; a
game played with one holds 4096.

## Drive a car

Give the chassis a **vehicle** body and mark its wheel children with `wheel = true`. Its props
`drive` (`all`, `front` or `rear`), `engine_torque`, `suspension_travel`, `suspension_frequency`,
`suspension_damping`, `tire_grip` (how hard its tires hold the road, times the usual car's:
0 is ice), its gears (`gear_count`, `first_gear_ratio` and `top_gear_ratio`, the ones between
spaced evenly), its engine's torque curve (`low_rpm_torque`, `torque_peak_at` and
`high_rpm_torque`: the share of `engine_torque` at low revs and at the redline, and where
between them it peaks) and its engine's revs (`redline_rpm`, the revs a minute it cannot pass,
and `shift_up_rpm` and `shift_down_rpm`, the revs it shifts at) tune how it drives (see the
custom properties in [Levels](../levels.md)).

```ruby
def fixed_update(_dt)
  vehicle.drive(throttle: Input.axis(:vertical), steering: Input.axis(:horizontal),
                handbrake: Input.down?(:space) ? 1.0 : 0.0)
end
```

`vehicle.speed` is in meters per second, negative in reverse.

## Float in water

Dynamic bodies and vehicles float in any water surface (a material with `water = true`, see
[Water surfaces](../levels.md#water-surfaces)) with no script: water pushes each one up by the
weight of what it displaces and slows it as it moves through. How deep one sits is its `density`
custom property, in kilograms per cubic meter: water is 1000, so a crate of `density = 500` (what a
body that does not say gets) floats half under, one of 250 a quarter under, and a stone of 2500
sinks. Its mass only says how hard it is to push. A script reads and changes it while the game
runs with `rigidbody.density` and `rigidbody.density =` (more than 0): a crate made denser than
water sinks, and one made lighter floats back up. The water's waves lift and tip what floats; to
keep something on a flat surface, give its water a `wave_height` of 0.

When the camera goes under the surface the picture fades into the water's color with distance and
wobbles a little; it fades in as the camera goes under the waves, so crossing the surface never
flickers.

Scripts ask where the water is:

```ruby
def fixed_update(_dt)
  @swimming = Water.under?(transform.position + Vector3.new(0, 1.2, 0)) # the head is under
  depth = Water.depth_at(transform.position) # meters under the surface, nil out of the water
  level = Water.height_at(transform.position.x, transform.position.z) # nil where it is dry
end
```

## Pickups and zones

Tick **Trigger** in the object's Physics card (it stops being solid) and react when something
enters:

```ruby
class Coin < Behaviour
  def on_trigger_enter(other)
    return unless other.get_component(Player)

    Audio.play(:coin)
    destroy
  end
end
```

Only moving things (characters, dynamic and kinematic bodies) set triggers off.

## Spawn objects

Mark an object as a **Template** in the Inspector (`prefab = true`). It disappears from the game
and becomes something to copy:

```ruby
bullet = Scene.spawn("Bullet", position: transform.position, rotation: transform.rotation)
bullet.add_component(Bullet, speed: 30.0)
```

The copy comes with the template's physics and scripts. `name:` names it (so `Scene.find` finds
it) and `parent:` puts it under another object, keeping the place it was given in the world:

```ruby
torch = Scene.spawn("Torch", name: "Lit Torch", parent: hand, position: hand.transform.position)
```

## Change an object's parent

An object moves with its parent. `parent =` puts it under another object while the game runs,
where it is in the world, and `nil` takes it off; `set_parent` with `keep_world: false` keeps
where it is relative to its parent instead, so the new parent places it:

```ruby
crate.parent = truck                              # stays put, then rides along
crate.parent = nil                                # dropped where it is
sword.set_parent(hand, keep_world: false)         # its pose in the old parent, now in the hand
```

`parent` reads it back. An object never goes under itself or anything it carries (an
`ArgumentError`), nor under a template, and a vehicle's wheel stays on it. A kinematic body or a
trigger under a parent goes where the parent takes it. A character passes through the kinematic bodies under it: a box in its hand never
pushes it, and it cannot stand on one nor collide with it (no `on_collision` between them). It
can pick up the body it stands on: the body leaves from under its feet and the character steps
down to the ground. A dynamic body, a character and a vehicle
are simulated in the world: the parent does not carry them, and under it they keep their own
motion (make a body kinematic, with `rigidbody.kinematic = true`, to carry it). A static collider
stays where it was made. When `keep_world: false` moves a body, it is taken to its new place and
stops, as when a script sets its position. A part taken out of a spawned copy is no longer posed
by that copy's animation.

## Look ahead with a ray

```ruby
hit = Physics.raycast(transform.position, transform.forward, 20.0, game_object)
Debug.log("I see #{hit[:object].name} #{hit[:distance]} m away") if hit
```

The last argument is an object the ray ignores (usually the one casting it). Every query also takes
`layers:` (a layer or a list) and `ignore:` (an object or a list):

```ruby
# Everything a laser goes through, nearest first.
Physics.raycast_all(eye, forward, 50.0, layers: [:enemy, :default], ignore: [game_object, gun])

# Would a ball of radius 0.4 get from here to there? (nil: the way is clear)
blocked = Physics.sphere_cast(transform.position, target, 0.4, ignore: game_object)

# An explosion: everything on the enemy layer within 5 m.
Physics.overlap_sphere(transform.position, 5.0, layers: :enemy).each do |hit|
  hit[:object].rigidbody&.add_impulse((hit[:point] - transform.position).normalized * 20.0)
end
```

`box_cast`, `capsule_cast`, `overlap_box` and `overlap_capsule` work the same way. Hits come
nearest first, each object once, at most 64.

## Hit boxes on animated characters

Experimental. A shooter tells a head shot from a hit on the arm by volumes under the character's
bones. `Hitboxes.build` makes them: one under each bone it names, kept where that bone is in every
frame, so a ray meets the arm that is there now, mid-swing.

```ruby
Hitboxes.build(soldier, {
  "Head"     => { region: :head, size: 0.25, offset: [0, 0.1, 0] },
  "Spine2"   => { region: :chest, size: [0.4, 0.35, 0.25] },
  "LeftArm"  => { region: :arm, shape: :capsule, size: [0.12, 0.3, 0.12], offset: [0, 0.15, 0] },
  "RightArm" => { region: :arm, shape: :capsule, size: [0.12, 0.3, 0.12], offset: [0, 0.15, 0] },
}, layer: "hitbox")

hit = Physics.raycast(eye, aim, 100, layers: ["hitbox"])
damage = { head: 100, chest: 30, arm: 15 }.fetch(Hitboxes.region(hit), 0) if hit
```

A bone is named as the rig names it, or without a rig's `prefix:` (`"Head"` finds
`mixamorig:Head`). Each box takes `region:` (the bone's name unless said), `size:` (meters: one
number, or `[width, height, depth]`; a capsule stands along the bone's up), `offset:` (meters from
the bone, in its own axes) and `shape:` (`:box`, `:capsule` or `:sphere`). `layer:` puts them on a
collision layer of `game.json`, so the shots can look for them alone. The boxes are kinematic
bodies: nothing moves them but their bones, and on a layer that meets nothing they push and block
nothing either, while rays still find them:

```json
"physics": { "layers": ["default", "hitbox"], "collides": { "hitbox": [] } }
```

`Hitboxes.region(hit)` says which part a raycast met, or nil. Build a character's boxes once:
each call adds boxes, and a copy spawned of the character carries its own. A copy that only shows
another machine's object still gets boxes with bodies, which is one more reason for that layer.

They are posed wherever the game runs, a dedicated server too, so the host can judge the hits. For
another player's character, the host's pose follows that player's synced animation (see
[NetworkSync](multiplayer.md)), a moment behind what that player sees: hits are not rewound to it.

## Chase the player: navigation

`Navigation.path` finds the way around walls, along floors and up stairs and slopes, from one point
to another: an Array of `Vector3` waypoints, or `nil` when there is no way there. An enemy walks to
each waypoint in turn and asks again now and then, as the player moves:

```ruby
class Chaser < Behaviour
  SPEED = 3.0
  REPATH_SECONDS = 0.5
  CLOSE_ENOUGH = 0.3

  def start
    @player = Scene.find('Player')
    @waypoints = []
    every(REPATH_SECONDS) { @waypoints = Navigation.path(transform.position, @player.transform.position) || [] }
  end

  def update(_delta)
    @waypoints.shift while @waypoints.any? && transform.position.flat.distance_to(@waypoints.first.flat) < CLOSE_ENOUGH
    target = @waypoints.first
    return character.move(Vector3.zero) unless target

    character.move((target - transform.position).flat.normalized * SPEED)
  end
end
```

`Navigation.nearest(point)` is the walkable point nearest a point (a spot to send someone to), and
`Navigation.walkable?(point)` whether a point is on walkable ground. `Navigation.draw(transform.position)`
shows the walkable cells around a point for one frame, a flat square each; call it every frame
while you look, in the game or while playing in the editor.

The walkable area is baked from the scene's static bodies: floors, walls, terrain and mesh colliders.
A game whose `game.json` has a `navigation` section bakes it as each scene loads (over the loading
frames of `Game.load_scene_async`, so no frame takes much longer); any other bakes it when a script
first asks (that frame takes longer). The section says how big the characters are,
and every key may be left out:

```json
"navigation": {
  "cell_size": 0.25,
  "agent_radius": 0.4,
  "agent_height": 1.8,
  "max_step": 0.4,
  "max_slope": 45
}
```

A cell is walkable when its ground is no steeper than `max_slope` degrees and a character of
`agent_radius` and `agent_height` standing on it is inside nothing: walls keep characters
`agent_radius` away (at least half a cell's diagonal, so that no wall hides between two cells),
and a ceiling lower than `agent_height` leaves no room under it. Two cells side
by side are joined when their heights are no more than `max_step` apart, so a character climbs
stairs and curbs but not a ledge. Cells over each other (a bridge over a road) are told apart.

What it does not do yet:

- Moving bodies, characters and triggers are not in the grid: a path goes through a closed door or
  a crowd unless it is told to `avoid:` them. A `NavAgent` steers around the rest as it walks (see
  [Crowds](#crowds-agents-that-walk-among-others)).
- The bake sees the level as it is: one a script changes (walls spawned or destroyed) needs
  `Navigation.bake`, which takes as long again. `Navigation.stats` says what the last one cost.
- No jumps, ladders or teleporters between places the grid does not join.
- A grid has at most 262,144 columns (512 by 512): a larger level is baked with larger cells,
  with a warning. A search looks at no more than 16,384 cells, so that no frame stalls: a way
  longer than that gives `nil` too. Ask for paths a few times a second, not every frame.

## Crowds: agents that walk among others

A `NavAgent` is a character that walks where it is sent: along `Navigation.path`, keeping clear of
the other agents and of the bodies that move (crates, cars, the player), and finding another way
when something stands in its way. Two agents face to face both keep to their right and pass:

```ruby
class Villager < Behaviour
  def start
    @agent = game_object.add_component(NavAgent, speed: 1.5, radius: 0.4)
    @agent.go_to(Scene.find('Market').transform.position)
  end

  def update(_delta)
    @agent.go_to(Scene.find('Home').transform.position) if @agent.arrived?
  end
end
```

`go_to` is `false` when there is no way there; `arrived?`, `walking?`, `waypoints` and `velocity`
say how it is going, and `stop` stops it. Its settings (`speed`, `radius`, `arrive_distance`) are
what `add_component` was given, else the object's Blender properties of those names. The object
walks by its character controller (`body = "character"`), or by its transform when it has none.

Each frame it steers: of the velocities around the one toward its next waypoint, it takes the
nearest one that runs into nobody within the next 3 seconds and stays on walkable ground. Two agents
share the avoidance, each taking half; a body that moves is avoided whole. When an agent gets less
than a quarter of the way it would walk in a second (a crate pushed into a doorway, a crowd that
does not move), it asks for a way around what moves within 2 m of it:

```ruby
waypoints = Navigation.path(transform.position, goal, avoid: [crate, cart])
velocity = Navigation.steer(transform.position, velocity, toward * 3.0, speed: 3.0, radius: 0.4,
                            crowd: [[other.position, other_velocity, 0.4]], ignore: game_object)
```

`Navigation.steer` is what an agent does each frame, for a character a script moves itself: `crowd`
holds the characters that steer too, each `[position, velocity, radius]`; the bodies that move
near `position` are found on their own (but those of `ignore`).

What it does not do yet: agents see each other in Ruby, so a crowd costs more as it grows (each
agent looks at every other one each frame); there are no formations or queues; and a body is
avoided as a disc around its box seen from above, so a long one (a bus) is kept further from than
it needs.

## Follow, orbit and shake the camera

The camera follows, orbits and shakes on its own once told to: no script of its own has to move it
every frame.

**A third-person camera** follows an object at an offset, smoothed (`smoothing` is the seconds it
takes to close half the way, the same at any frame rate), looking at it, and comes in front of any
wall that would hide it (a `Physics.raycast` from the object to the camera):

```ruby
class Hero < Behaviour
  def start
    Camera.follow(game_object, offset: Vector3.new(0, 2.5, 5), smoothing: 0.12)
  end
end
```

`relative: true` takes the offset in the object's own axes (its +Z is behind it), so the camera
swings round as it turns; `dead_zone: 0.5` lets it move half a meter before the camera goes after
it; `look_at: false` leaves the camera's turn alone. It starts in its place; `snap: false` flies
there from where the camera is. What the object carries (its children) is never taken for a wall.

**An orbit viewer** looks at an object or a point from around it: the player turns it by dragging
with the right mouse button or with the right stick, and zooms with the wheel, within limits:

```ruby
class Viewer < Behaviour
  def start
    @orbit = Camera.orbit(Scene.find("Statue"), distance: 8, pitch: 25, distances: 3..15, pitches: -10..70)
  end

  def update(dt) = @orbit.turn(10 * dt, 0) # a script turns it too: a slow turntable
end
```

The player turns it also while the game is paused or slowed (`Time.unscaled_delta`); its yaw stays
within -180..180 and eases the short way round. `input: false` leaves it to the script alone. `Camera.stop_following` stops either; an object
followed or orbited that is destroyed is let go, and the camera stays where it was.

**A hit shakes the camera.** Each shake adds its strength to the camera's trauma (never past 1),
which fades out over its duration; what the camera shows moves and turns by the square of it,
along smooth noise, on top of a follow or an orbit. The camera object itself never moves, so a
script of your own that moves or turns it keeps exactly its own pose:

```ruby
def on_collision_enter(other)
  Camera.shake(0.4, duration: 0.3) if other.tag?(:enemy)
end
```

A camera with a parent (on a vehicle, a dolly) works too: the helpers place it in the world.

## Switch cameras

A scene may hold many cameras: the game is seen through its first one until a script picks
another. `Camera.main = camera` switches at once; `Camera.cut_to` can fade through black,
dissolve, or wipe:

```ruby
class SecurityDesk < Behaviour
  def update(_dt)
    Camera.cut_to(find!("LobbyCam"), fade: 0.6) if Input.pressed?(:f1)
    Camera.cut_to(find!("RoofCam"), dissolve: 1.2) if Input.pressed?(:f2)
    Camera.cut_to(find!("YardCam"), wipe: 0.8) if Input.pressed?(:f3)
    Camera.main = find!("Player Camera") if Input.pressed?(:escape)   # back at once
  end
end
```

The picture darkens over the first half of the fade, the cut happens on the darkest frame, and it
comes back over the second half; it plays on while the game is paused, and `Camera.cutting?` says
whether it still is. The black covers the world, never the UI. A newer cut darkens on from where
the last one had the picture; `Camera.main =` stops a cut. `Camera.main = nil` goes back to the
scene's first camera, and so does the game when the chosen camera is destroyed.

A dissolve keeps the frame it starts in: from the next frame the game is seen through the new
camera, under that picture, which fades out over the dissolve's seconds. A wipe keeps that frame
the same way, but the picture does not fade: an edge crosses it from the left over the wipe's
seconds, the new view showing where the edge has passed. The old view is held still while it fades
or wipes (the game is drawn through one camera a frame), and like the black both lie under the UI.
A cut takes a fade, a dissolve or a wipe, not more than one. A cut started while another plays goes
on from what that one shows: a dissolve or a wipe keeps the picture as dark as a fade had it, or
with the view an earlier dissolve held as faded or a wipe had taken; a fade darkens over a held
view, as wiped as it was, which is gone by its darkest.

`Camera.main` and everything above act on the camera switched to: `follow`, `orbit` and `shake`
move it. The camera left behind stays where it was, and takes up its follow or orbit again when
the game is seen through it once more (during a fade, that is from its darkest frame on). The
choice is the scene's: a scene loaded anew starts at its own first camera. The sound listener
(the ears) goes where `Camera.main` is every frame, its shake included, moving as fast as the
camera itself moved: a game that places it itself with `Audio.listener` takes it over
(`Audio.follow_camera` is then false) until `Audio.follow_camera = true` gives it back, or a new
scene does.

## Mark things on the screen

`Camera.world_to_screen` says where a point of the world is on the screen, in the units `UI`
draws in, at any window size and render scale: a health bar over an enemy, an arrow over a coin.
It is nil when the point is behind the camera; a point beside the view comes back off the screen.

```ruby
class HealthBar < Behaviour
  WIDTH = 60

  def update(_dt)
    x, y = Camera.world_to_screen(transform.position + Vector3.up * 2.2)
    return unless x

    UI.rect(x: x - WIDTH / 2, y: y, width: WIDTH, height: 8, color: :black)
    UI.rect(x: x - WIDTH / 2, y: y, width: WIDTH * @health / 100.0, height: 8, color: :red)
  end
end
```

It sees from where the picture is drawn from, shake included. A behaviour added after the first
`Camera.follow` (or orbit, or shake) sees the camera where this frame draws it; one that was there
before sees where it was a frame ago. `Camera.screen_ray` goes the other way.

## Show text on screen

Call it every frame from `update`:

```ruby
UI.text("Coins #{@coins}/#{@total}", x: 20, y: 40, size: 28, color: :gold)
```

Colors: `:white`, `:black`, `:red`, `:green`, `:blue`, `:yellow`, `:gold`, `:orange`, `:gray`, or
`[r, g, b]`.

To show it in the player's language, keep the text in the game's translation files and show it
with `I18n.t("hud.coins", coins: @coins, total: @total)`: see
[Texts in several languages](i18n.md).

### At any screen size: anchors

A game runs at whatever size the player picks (`Settings.resolutions`), so a HUD placed in
pixels from the top-left corner drifts away from the other corners. Give it an anchor instead:
x and y become offsets from that point of the screen, and the matching corner of what is drawn
sits there.

```ruby
UI.text("Lives #{@lives}", anchor: :top_right, x: -20, y: 20, size: 28)   # top-right corner
UI.image(:map_icon, anchor: :bottom_left, x: 20, y: -20, width: 64, height: 64)
open_map if UI.button("Map", anchor: :bottom, x: 0, y: -24, width: 200, height: 56)
```

The anchors are `:top_left`, `:top`, `:top_right`, `:left`, `:center`, `:right`,
`:bottom_left`, `:bottom` and `:bottom_right`. Texts, rectangles, images, buttons, text fields
and the settings widgets all take one. `UI.anchored(:center, x: 0, y: 0, width: 300, height: 200)`
gives the top-left `[x, y]` of a box placed that way, for laying out several things together. An
image is placed by the width and height you give it.

### At any screen size: the reference screen

Anchors keep things at their corners; the reference screen keeps them the right size. Every
size, position, margin and font size `UI` takes is in units of the screen the game lays its
interface out for, which `game.json` names:

```json
"ui": {"reference": [1920, 1080], "match": "height"}
```

Without it, the reference is the game's own window (`window_width` by `window_height`), its
height matched. On another screen a unit is `UI.scale` pixels: with `"match": "height"`, the
screen's height over the reference's, so a HUD takes the same share of the screen at 1280x720,
at 4K and in a small window; `"width"` follows the width instead, and `"fit"` takes the smaller
of the two, so all of the reference always shows. Texts are drawn at the pixels they take, from
letters made at about that size: they stay sharp at 4K rather than being stretched.

`UI.width` and `UI.height` are the screen in units (with the height matched, `UI.height` is the
reference's, and `UI.width` follows the screen's shape), so anchors and `UI.width / 2` work as
before. `UI.pixel_width` and `UI.pixel_height` are its pixels, `UI.reference` the reference's
size, and `UI.mouse_x` and `UI.mouse_y` the pointer in units: clicks and taps land on what is
drawn at any size. `Camera.world_to_screen` and `Camera.screen_ray` are in units too.

The player makes everything bigger or smaller with `Settings.ui_scale` (0.5 to 2; the settings
screen's "Interface size"), which `UI.scale` is multiplied by and which is kept with the other
settings. The game's menus already take the screen's height: they shrink with a smaller one, and
stay as they are with a larger one, where only the HUD grows.

### Long texts: word wrap

Give a text a `width:` and it wraps at spaces to lines no wider than that (a word longer than a
line is cut between letters; a word also breaks after a hyphen or a slash, and a script written
without spaces — Japanese, Chinese, Korean — between its letters, so a line is filled rather
than left short. No line starts with closing punctuation or a small kana: those hang past the
width instead, and an opening bracket moves to the line it opens). Its own line breaks (`"\n"`) always start a new line, with or
without a width. `UI.text_height` says how tall it will be, to size the box behind it:

```ruby
def dialog(line)
  height = UI.text_height(line, width: 520, size: 24) + 40
  UI.rect(anchor: :bottom, x: 0, y: -30, width: 560, height: height, color: :dark, alpha: 220, radius: 10)
  UI.text(line, anchor: :bottom, x: 0, y: -50, width: 520, size: 24)
end
```

`align:` lays each line out: `:left`, `:center` (x is the middle) or `:right` (x is the right
edge); with an anchor, the lines are aligned inside the text's box. `UI.wrap(text, width:, size:)`
gives the lines themselves, and `UI.line_height(size)` the distance between them.

### Lists that scroll

`UI::ScrollList` draws rows in a box, cuts off what falls outside it, and scrolls: with the mouse
wheel over it, a gamepad's right stick, and Page Up and Page Down (a gamepad's bumpers). Keep one
and draw it every frame; it calls your block for each row that shows, with its index and box:

```ruby
def update(_dt)
  @list ||= UI::ScrollList.new
  @focus ||= UI::Focus.new
  @focus.update(@levels.size)                                    # up and down move the focus
  @list.draw(@levels.size, anchor: :center, x: 0, y: 0, width: 480, height: 300,
             row_height: 52, gap: 8, focus: @focus) do |index, box|
    load_level(@levels[index]) if UI.button(@levels[index], **box, focused: @focus.at?(index))
  end
end
```

With a focus, the list scrolls to whichever row the focus moves to, and Page Up and Page Down
move the focus a page. When other widgets come before the rows in the focus, say where the rows
start with `first:`. Without a focus, up and down scroll a row at a time, which suits credits:

```ruby
@credits ||= UI::ScrollList.new
lines = UI.wrap(CREDITS, width: 600, size: 24)
@credits.draw(lines.size, anchor: :center, x: 0, y: 0, width: 600, height: 400,
              row_height: UI.line_height(24)) do |index, box|
  UI.text(lines[index], x: box[:x], y: box[:y], size: 24)
end
```

`@credits.offset` is how far it has scrolled (set it to roll the credits on their own), and
`reset` goes back to the top. To cut off anything else at a box's edges, draw it inside
`UI.clip(x:, y:, width:, height:) { ... }`; the pointer outside the box is over nothing drawn in
it. The menu's controls page is a scroll list.

## Menus, buttons and images

Everything in `UI` is drawn the frame you call it, so a menu is just a behaviour that draws
itself every frame. `UI.button` returns true on the frame it is clicked:

```ruby
def update(_dt)
  UI.rect(x: 0, y: 0, width: UI.width, height: UI.height, color: :black, alpha: 170)
  UI.text("My Game", x: UI.width / 2, y: 120, size: 72, align: :center)
  UI.image(:logo, x: 40, y: 40, width: 128)            # images/logo.png
  start_game if UI.button("Play", x: UI.width / 2 - 140, y: 300, width: 280, height: 58)
  Game.quit if UI.button("Quit", x: UI.width / 2 - 140, y: 374, width: 280, height: 58)
end
```

`UI.width` and `UI.height` are the size of the screen, so layouts can be centered. Pictures go in
the game's `images/` folder (`.png` or `.jpg`).

A text field hands back what is in it after this frame's typing, so keep the value and pass it in
again (`Input.text` is what was typed this frame, for anything else). What an input method is
composing — a Japanese or Chinese word being built from its sounds, picked from candidates —
shows in the field underlined (`Input.composition`) until it is committed and joins the text:

```ruby
@name = UI.text_field(@name, x: 40, y: 200, width: 320, height: 48, max_length: 12)
```

On a phone, the system's on-screen keyboard comes up while a text field is drawn, and goes once
no field is drawn (the field or the menu holding it closed, the scene changed). The back key puts
it away, and a tap on the field brings it back. Its letters reach `Input.text` and the field, and
its Backspace and Enter work as a desktop keyboard's (`Input.pressed?(:enter)` to accept the
text). The keyboard covers the bottom of the screen; `UI.keyboard_visible?` says whether it is up,
so that a layout can move the field above it:

```ruby
field_y = UI.keyboard_visible? ? 80 : UI.height - 160
@code = UI.text_field(@code, x: 40, y: field_y, width: 320, height: 48, max_length: 6)
```

## Pause, and the flow between screens

`Time.scale = 0` freezes the game: physics stops and behaviours get an `update` with a delta of
0, so a menu keeps working while everything else stands still. `Time.scale = 1` resumes.

The usual flow of a game is made of three things:

- **A title screen:** a menu that starts open, with the game frozen behind it.
- **Pause:** the same menu opened by a key.
- **Other screens and levels:** `Game.load_scene("level2")` to move on, and
  `Game.load_scene(Game.scene_name)` to restart the current one.

`GameMenu` is all of this, ready made: a title screen, a pause menu on Esc, P or a gamepad's
Start, an end screen, and a settings screen (see [A settings screen](#a-settings-screen)). Up and
down move the focus between its buttons; Enter or a gamepad's A picks the focused one. Put it on an object from the scene's script, and end the game from
anywhere:

```ruby
class MainScene < SceneScript
  def setup
    Camera.main.add_component(GameMenu)   # title: "...", start_open: false
  end
end

GameMenu.instance.finish("You win!")
```

Its screens are `:title`, `:pause`, `:over`, `:settings`, `:controls` and `:journal` (the quests
under way and completed, offered by the pause menu of a game with quest files: see
[Quests](quests.md#the-journal)). A game adds options and screens of its own:

```ruby
menu = GameMenu.instance
menu.screens[:credits] = GameMenu::Screen.new(heading: "Made by Ana", back: -> { menu.show(:pause) })
menu.screens[:pause].add_option("Credits", index: 1) { menu.show(:credits) }
```

`back` is what the pause keys do on that screen. A label or a heading may also be a lookup,
`-> { I18n.t("menu.credits") }`, made each time it is shown (see [Texts in several languages](i18n.md)). A screen that draws more than buttons is a
subclass of `GameMenu::Screen` (`draw`, `space_above`, `opened`, `closed`, `typing?`, and `rows`
for widgets of its own that take the focus before its buttons, with `focus`): the
platformer's multiplayer screen, `games/platformer/scripts/multiplayer_screen.rb`, is one. How the
menu looks is its theme's: see [Giving the menu your game's look](#giving-the-menu-your-games-look).

### A loading screen

A scene loaded in the background (`Game.load_scene_async`, and the menu's Restart) shows the
engine's loading screen from the frame it is asked for until the new scene takes the old one's
place: the scene's name, a bar that fills as it loads, the translated "Loading…" text and dots
that keep moving, over the frozen old scene. `Game.loading_progress` (0.0 to 1.0) is how far it
has come: reading the file and decoding its pictures, then making its bodies, its navigation grid
and its textures and meshes ready. It never goes back.

The screen takes the menus' theme (see
[Giving the menu your game's look](#giving-the-menu-your-games-look)): its background, logo and
footer, the heading font and color for the name, `colors.track` and `colors.accent` for the bar,
`colors.caption` for the text, `colors.muted` and `colors.accent` for the dots. Where they sit and
how large they are is the theme's `loading` section. Style it in game.json as the menu's screen
`loading`, or from a script:

```json
"menu": { "screens": { "loading": { "loading": { "bar_width": 600 }, "background": { "kind": "color" } } } }
```

```ruby
GameMenu::LoadingScreen.theme = { loading: { top: 0.6, spinner: nil }, colors: { accent: :gold } }
```

A scene's name shows as the game's text `scenes.<name>` when it has one (`"scenes.level2": "The
Harbour"` in locales/en.json), else as it is. A game that wants a screen of its own draws it each
frame with `Game.on_loading`:

```ruby
Game.on_loading do |delta|
  UI.text("Loading #{Game.loading_scene}...", x: 24, y: 24, size: 28)
  Game.cancel_scene_load if UI.button("Cancel", x: 24, y: 80, width: 160, height: 48)
end
Game.load_scene_async("level2")
```

Normal simulation pauses while the file is read; the loading screen, audio and network continue.
Failure or cancellation preserves the current scene. Check `Game.loading_error` after the load
ends to report a failure or retry. Successful activation removes the old loading callback.
The new scene is made ready over several frames while the loading screen keeps drawing (its
bodies a few milliseconds a frame, then its navigation grid when the game bakes one as each
scene loads, then its textures and meshes a few megabytes a frame); its scripts
all start in the frame it takes the old one's place, so they see the whole level. See
[the API's loading limits](api.md#game). Use `Game.load_scene` for the existing synchronous switch.

## A settings screen

`GameMenu` has one ready, reached from its title and pause screens: window mode, resolution,
render scale, vsync, frame-rate cap, quality and master volume, with a button to its controls page
(see [The controls page](#the-controls-page)). A game builds its own with
`Settings` and the widgets of `UI`, which the keyboard and a gamepad work through a focus:

```ruby
def update(_dt)
  @focus ||= UI::Focus.new
  @focus.update(3)   # up and down (arrows, D-pad) move it among three widgets
  box = { x: 40, width: 480, height: 44 }
  on = UI.toggle("VSync", Settings.vsync, y: 100, focused: @focus.at?(0), **box)
  Settings.vsync = on unless on == Settings.vsync
  names = %w[Low Medium High Ultra]
  index = Settings::QUALITIES.index(Settings.quality) || 3
  picked = UI.choice("Quality", names, index, y: 152, focused: @focus.at?(1), **box)
  Settings.quality = Settings::QUALITIES[picked] unless picked == index
  volume = UI.slider("Volume", Settings.volume, y: 204, focused: @focus.at?(2), **box)
  Settings.volume = volume unless volume == Settings.volume
end
```

Each change shows at once; `Settings.save` keeps them for the game's next runs. A quality caps
what the level's environment asks for (samples a pixel, temporal anti-aliasing, shadow cascades
and distance, scattered copies and how far they show, the sky picture's size, ambient occlusion,
bloom, how far the levels of detail made as the game loads hold, the share of the window the
scene is drawn at before it is rebuilt at full size): `:ultra` draws the level as it was made, at
the window's size, and nothing ever gets more than it asked for.
`:high` allows 2 samples a pixel, 3 shadow cascades, three quarters of the shadows' reach and of
the scattered copies (and of how far they show), 2 lights with shadows, and made levels of detail
a little nearer than ultra's; `:medium` 2 samples, 2
cascades, half the shadows' reach and of the scattered copies (and of how far they show), a
quarter of the sky picture's size, half the ambient occlusion, 1 light with shadows, made levels at a quarter of ultra's distance and the scene at two thirds of the window's sides; `:low` no samples and no temporal smoothing, 1 cascade, 35% of the reach,
a quarter of the copies, an eighth of the sky picture, no ambient occlusion, no bloom, no
lights with shadows, made levels as medium's and the scene at half the window's sides.
Until the player (or `game.json`) chooses a quality, the game draws at the one picked for the
graphics card (see [game.json](../shipping.md)), and `Settings.save` does not keep it: the next run
picks again.
What the graphics card cannot do is left out whatever the quality.

## Giving the menu your game's look

The menus are the first thing a player sees, so their look is the game's to choose. Everything
`GameMenu` and the `UI` widgets draw comes from a **theme**: fonts, sizes, colors, the buttons'
shape, the layout, the title screen's background, logo and footer, the transitions between
screens, and the menu's sounds and music. A game that sets nothing keeps the engine's own look.
*(Experimental: the keys may still change.)*

A theme is made of layers, each over the last, and each says only what it changes:

1. the engine's defaults (`UI::Theme::DEFAULTS`);
2. `UI.theme = {...}`: every widget, the HUD's buttons and sliders too;
3. game.json's `"menu": {"theme": {...}}`;
4. `GameMenu.theme = {...}` from a script;
5. one screen's own: game.json's `"menu": {"screens": {"title": {...}}}`, then
   `menu.screens[:title].theme = {...}`.

### In game.json

Non-programmers set it in game.json, or in the editor's **Menu** panel, which writes the same keys
and shows them in the game as they change ([Menu panel](../editor.md#menu-panel)). This gives a game a display font for its
headings, buttons on a picture, an icon on Play, the column on the right, screens that fade in,
and a title screen with a logo over the level, blurred, seen from a camera that flies around it:

```json
"menu": {
  "theme": {
    "heading_font": "Bangers",
    "colors": {"heading": "#ffcc33", "label": "#fff4d6", "button": "#2a1a4a",
               "hover": "#5a2a8a", "focused": "#5a2a8a", "focus_ring": "#ffcc33",
               "shade": "#120820", "shade_alpha": 150},
    "button": {"skin": "panel", "skin_focused": "panel_lit", "skin_edge": 14,
               "icons": {"play": "icon_play"}},
    "layout": {"align": "right", "margins": [0, 48, 0, 0]},
    "transition": {"kind": "fade", "seconds": 0.25},
    "sounds": {"move": "ui_move", "pick": "ui_pick", "back": "ui_back"},
    "music": {"name": "menu_theme", "volume": 0.6, "fade": 1.5}
  },
  "screens": {
    "title": {
      "layout": {"heading": "none", "top": 0.42},
      "logo": {"image": "logo", "anchor": "top_left", "x": 48, "y": 60, "scale": 1.0},
      "footer": {"text": "v{version}"},
      "background": {"kind": "scene", "blur": 0.5,
                     "camera_path": {"points": [[0, 4, 12], [10, 5, 0], [0, 6, -12]],
                                     "look_at": [0, 1, 0], "seconds": 30}}
    }
  }
}
```

Fonts are faces of `fonts/` (`.ttf` or `.otf`, a name or a list: see `UI.font`), pictures are
in `images/`, sounds in `sounds/`. Colors are a name (`"gold"`), `"#rrggbb"` or `[r, g, b]`.
Sizes are in the units the menu is laid out in: a screen 720 high, scaled to the real one with
the rest of the menu. `redgem check` says what is wrong with any key or value, and names any
font, picture or sound that is not there.

### What a theme has

| Section | Keys |
| --- | --- |
| (top) | `font` (the labels and rows), `heading_font` |
| `sizes` | `heading`, `caption`, `text`, `note`, `footer`, `label_share` (a label's height as a share of its button's) |
| `colors` | `text`, `heading`, `caption`, `muted`, `label`, `button`, `button_alpha`, `hover`, `focused`, `pressed` (none: the hover color darkened by `pressed_shade`), `disabled`, `disabled_text`, `border`, `focus_ring`, `accent` (a slider's fill), `track`, `track_alpha`, `scrollbar_alpha`, `handle_alpha`, `cell`, `cell_alpha`, `conflict`, `done`, `to_do`, `shade` (none: no shade), `shade_alpha` |
| `button` | `width` (the least), `max_width` (grow to the widest label, up to it), `height`, `gap`, `radius`, `border`, `padding`, `focus_ring`, `skin`, `skin_focused`, `skin_pressed`, `skin_disabled`, `skin_edge`, `icons` (option id: picture), `icon_share` |
| `layout` | `align` (`left`, `center`, `right`), `top` (the first button, as a share of the height), `margins` (`[top, right, bottom, left]`, the safe area), `heading` (`above` the buttons, at the `top`, or `none`), `heading_gap`, `heading_top` |
| `background` | `kind` (`scene`, `color`, `gradient`, `image`), `color`, `colors` (a gradient's top and bottom), `image`, `fit` (`cover`, `contain`, `stretch`), `blur` (0 to 1, the scene), `camera_path` (`points`, `look_at`, `seconds`) |
| `logo` | `image`, `anchor`, `x`, `y`, `scale`, `width` |
| `footer` | `text` (`{version}` and `{title}` are filled in; a key of the game's texts is translated), `anchor`, `x`, `y`, `color` |
| `transition` | `kind` (`none`, `fade`, `slide`), `seconds` |
| `sounds` | `move`, `pick`, `back`, `volume`, `group` (the audio group: `effects` unless said) |
| `music` | `name`, `volume`, `fade` |
| `loading` | the loading screen's: `top` (the scene's name, as a share of the height), `name_size`, `gap` (between the name, the bar, the text and the dots), `bar_width`, `bar_height`, `bar_radius`, `spinner` (a dot's size; none: no dots), `spinner_seconds` (a turn of the dots) |

A skin is a picture cut in nine: its corners keep `skin_edge` pixels, its edges stretch along and
its middle across, so one small picture makes buttons of any size. The built-in options have ids
for `icons` and for drawing: `play`, `resume`, `restart`, `settings`, `journal`, `play_again`,
`quit`. The settings rows, the controls page's cells and the journal take the theme too: their
captions, colors, padding and the buttons' face, lined up as `layout.align` says.

The sounds play through the audio groups, and the music in the music group, so the player's
volumes on the settings screen apply. A screen whose theme names music starts it (fading over
`fade` seconds); it plays on through screens that name none, and fades out when the menu closes.

### From a script

The same keys, as a Hash; a mistake raises an `ArgumentError` that says what is wrong:

```ruby
class MainScene < SceneScript
  def setup
    menu = Camera.main.add_component(GameMenu)
    GameMenu.theme = { heading_font: "Bangers", colors: { button: [20, 40, 70], hover: :gold },
                       button: { radius: 0, border: 2 }, layout: { align: :left, margins: 64 } }
    menu.screens[:title].theme = { background: { kind: :gradient, colors: [[60, 20, 80], :black] } }
    menu.screens[:credits] = CreditsScreen.new(menu)
    menu.screens[:credits].theme = { transition: { kind: :slide } }
  end
end
```

`UI.theme` is the theme widgets draw with now, read as `UI.theme[:colors, :button]`; inside a
menu it is the open screen's, so a screen of the game's own draws in the same colors.

The game's own HUD draws over the menu unless it steps aside. `GameMenu.open?` says whether a
menu is open, so a title or pause screen stays clean:

```ruby
def draw_hud
  return if GameMenu.open?

  UI.text("Coins: #{@coins}", x: 20, y: 20, size: 28, color: :gold)
end
```

### Drawing the buttons yourself

When a theme is not enough, draw the buttons, or the background, in Ruby. The menu still lays
them out, and still hears the keyboard, a gamepad, the mouse and taps on them:

```ruby
menu.on_draw_button do |label, box, state|
  glow = state.focused? || state.hover?
  UI.image(glow ? :scroll_lit : :scroll, **box)
  UI.text(label, x: box[:x] + box[:width] / 2, y: box[:y] + 14, size: 30,
                 color: state.pressed? ? :orange : :white, align: :center)
end
menu.on_draw_background { UI.image(:parchment, x: 0, y: 0, width: UI.width, height: UI.height) }
```

`box` is `{x:, y:, width:, height:}`; `state` (a `UI::ButtonState`) says `focused?`, `hover?`,
`pressed?`, `disabled?`, its `name` (the one that shows most) and the option's `id`. A screen's
own block wins over the menu's, and a subclass of `GameMenu::Screen` may define `draw_button`
and `draw_background` instead. `UI.draw_button(label, box, state)` draws one the theme's way, for
a block that only adds to it.

An option a game adds can say its id and when it can be picked; while it cannot, it is grayed:

```ruby
menu.screens[:pause].add_option("Play online", index: 1, id: :online,
                                enabled: -> { !Network.online? }) { menu.show(:online) }
```

## Play sounds and music

Files go in the game's `sounds/` folder.

```ruby
Audio.play(:jump)                      # sounds/jump.wav (or .ogg, .mp3, .flac)
Audio.play(:hit, volume: 0.5, pitch: 1.2)
Audio.music(:theme, loop: true)
Audio.stop_music
```

Every sound returns an id (or `nil` when its file is missing), so a sound that goes on can be
stopped and changed while it plays:

```ruby
@hum = Audio.play(:engine_hum, loop: true, volume: 0.4)
Audio.set(@hum, pitch: 0.8 + 0.7 * rush)   # volume: and pitch: change as it plays
Audio.stop(@hum) if Audio.playing?(@hum)
```

A new track crossfades from the one playing with `fade:` (seconds), and `stop_music` fades out the
same way:

```ruby
Audio.music(:night, fade: 2.0)
Audio.stop_music(fade: 1.5)
```

Each sound plays in a mix group: `:effects` unless it says, `:music` or `:voice`. The player turns
each group up or down on the settings screen (or a script, through `Settings.music_volume`,
`Settings.effects_volume` and `Settings.voice_volume`), apart from the master volume, and the music
follows the music group:

```ruby
Audio.play(:line_042, group: :voice)
Audio.play_at(:radio, position, loop: true, group: :music)
```

While someone speaks (a sound of the `:voice` group plays), the music and the `:music` group go
down, and come back once every voice is quiet. `Audio.ducking` says how far and how fast:

```ruby
Audio.ducking(volume: 0.25, attack: 0.1, release: 1.0) # lower, slower to come back
Audio.ducking(volume: Audio::NO_DUCKING)               # off
```

A game adds groups of its own under the engine's, each heard at its volume times the volumes over
it, and puts effects on a group: a low-pass that muffles its sounds and a reverb they echo in. The
groups under it get them too (the lowest cutoff, and the reverb of the nearest group that has one):

```ruby
Audio.group(:cave, parent: :effects, volume: 0.8)
Audio.effects(:cave, low_pass: 2_000, reverb: 0.4)   # Hz; 0 to 1 of each sound goes to the reverb
Audio.play_at(:drip, position, group: :cave)
Audio.effects(:cave)                                 # off again
```

The engine follows how loud each voice is as it plays, from its own samples (before its volume):
`Audio.loudness(handle)` is 0 to 1 for a sound of the `:voice` group or a group under it, and 0 for the others. A `VoiceMouth` opens a
speaker's mouth with it (see [Dialogue](dialogue.md#voice)), and a dialogue line's voice plays in
this group.

At most 128 sounds with ids play at once, positional ones (`Audio.play_at`) included; a sound that
does not loop lets its id go when it ends. Past that, a new sound takes the place of the weakest one
playing: the lowest `priority:` (0 to 255, 128 unless it says), then the quietest as heard, then
the oldest. A sound weaker than all of them does not play:

```ruby
Audio.play(:boss_roar, priority: 255)       # always heard
Audio.play_at(:leaf, position, priority: 10) # the first to give way
```

A positional sound behind one of the level's static bodies (a wall, a floor, a rock) is heard
quieter and muffled, and fades back when the way is clear; moving bodies and characters do not
muffle. `Audio.occlusion` says how much:

```ruby
Audio.occlusion(volume: 0.25, low_pass: 600, fade: 0.3)  # thicker walls
Audio.play_at(:radio, position, occlusion: false)        # heard through walls
Audio.occlusion(volume: 1, low_pass: nil)                # off
```

A sound that moves with a velocity plays higher coming nearer and lower going away (the Doppler
effect), and so does a listener that moves. Give the velocities as things move:

```ruby
@engine = Audio.play_at(:engine, car.position, loop: true, velocity: car.rigidbody.velocity)
Audio.move(@engine, car.position, car.rigidbody.velocity)          # every frame
Audio.listener(player.position, forward, up, player.character.velocity) # ears elsewhere than the camera's
Audio.doppler = 2.0                                                # stronger; 0 turns it off
```

The shift is smoothed over a few tens of milliseconds, so a sound passing right by the listener
glides down in pitch instead of jumping; a sound starts at the shift its velocity calls for.

## A sense of speed

```ruby
rush = (speed / TOP_SPEED).clamp(0.0, 1.0)
Camera.fov = 52 + 10 * rush          # the view widens
Camera.motion_blur = 0.7 * rush      # the edges of the picture streak
Audio.music_pitch = 0.8 + 0.7 * rush # the engine's note climbs (Audio.music(:engine) is looping)
```

## Change level

```ruby
Game.load_scene("level2")   # scenes/level2.glb; "main" is scene.glb
```

The switch happens at the end of the frame. Ruby global variables survive it, which is the simple
way to carry a score or lives from one level to the next. In a game played together, the host
changes the level for every machine (see [Changing level together](multiplayer.md#changing-level-together)).

## Do something later, or over a while

Every behaviour has timers. They run on game time, so they wait while the game is paused, and they
end with their object.

```ruby
after(2.0) { destroy }                                   # once, two seconds from now
every(0.5) { Scene.spawn("Bullet", position: muzzle) }   # again and again
tween(0.4) { |t| transform.scale = Vector3.one * (1.0 + t) }   # every frame, t going from 0 to 1
```

`after` and `every` return a timer you can `cancel`; `cancel_timers` calls off all of a behaviour's.
`tween` starts and ends gently; `ease: :linear` keeps a steady pace.

## Sparks, dust and smoke

`Particles.burst` lets out small dots that fly and fade. They are looks only: nothing collides
with them.

```ruby
# A coin picked up: gold sparks in every direction.
Particles.burst(transform.position, count: 24, color: :gold, glow: true)

# Smoke follows this object, from a local exhaust offset. Old puffs stay in the world.
@smoke = Particles.emitter(game_object, rate: 20, offset: [0, 0.5, 1], color: :gray,
                           direction: Vector3.up, spread: 20, speed: 1.0, life: 1.5,
                           size: 0.4, gravity: -0.05)
```

`Particles.emitter(object, rate: 24, offset: Vector3.zero, **settings)` returns a handle with
`active?` and `stop`. It takes the burst settings below except `count`: `rate` is particles per
game second, greater than zero and at most 4096. Offset uses the object's full world transform;
direction follows its world rotation. Birth positions are spread along the object's movement
between frames. Movement over 10 meters in one update is treated as a teleport: new particles
start at the destination. Each birth is aged and advanced by the time since its birth within
the frame. Emitted particles move independently in world space, without inheriting the
object's velocity. `Time.scale = 0` pauses emission.

Destroying the object or changing scenes ends its emitters; stopping one leaves its existing
particles to finish their lives. `Particles.clear` removes particles and emitters together. Up to
256 emitters share the existing limit of 4096 live particles. When that limit is full, missed
births are dropped rather than saved for a later burst. Priority passes to the next emitter
that is waiting for space, so a full pool cannot permanently favor the first one. Emitter
handles are never reused.

These are local visual effects, not replicated by `NetworkSync`. Start matching effects on
each client through gameplay events. A game running without a presenter, including a dedicated
server, returns inactive emitter handles and does not allocate or simulate emitters.

| Setting | Meaning | Default |
|---------|---------|---------|
| `count` | How many | 12 |
| `color`, `alpha` | A color name or `[r, g, b]`; 0 to 255 | `:white`, 255 |
| `glow` | Shines (sparks, magic) instead of covering what is behind (dust, smoke) | `false` |
| `direction`, `spread` | Where they fly, and how many degrees they may stray: 180 is everywhere | up, 180 |
| `speed`, `life`, `size` | Meters per second, seconds, meters across (each particle varies a little) | 3.0, 0.8, 0.12 |
| `gravity` | 1 falls like everything else, 0 floats, negative rises | 1.0 |
| `image` | A picture from the game's `images/` folder drawn on each particle, tinted by `color` | a soft dot |
| `frames`, `fps` | The image is a sprite sheet of `[columns, rows]` pictures, read like a page; `fps` of them a second, round and round, or all of them once over the particle's life without one | one picture |
| `spin` | Degrees per second each picture turns | 0 |
| `upright` | Each picture starts as it was drawn, as flames need, not turned any which way | `false` |
| `lit` | Takes the light of the sun, the sky and the lights near it, as smoke and dust do (glowing ones shine with their own light either way) | `false` |
| `soft` | Meters over which it fades where it meets the ground or a wall, instead of cutting a hard line into it | 0 |

A white picture with see-through edges works best, since the color tints it:
`Particles.burst(at, image: :smoke, color: :gray, alpha: 90, size: 1.2, life: 1.5, gravity: -0.05, spin: 40)`.

### Over their life

`size`, `color` and `alpha` may each be a list of up to 8 values, which every particle goes
through evenly over its life, from the first at its birth to the last at its end. A single size
or alpha does what particles always did: it holds for half the life, then the size shrinks to
0.3 of itself and the alpha fades out. A single color holds.

```ruby
# A flame that licks (an 8 x 4 sheet at 30 pictures a second), shrinking from yellow to a dark ember.
Particles.burst(torch, count: 1, image: :flame_sheet, frames: [8, 4], fps: 30, upright: true, glow: true,
                soft: 0.3, size: [0.5, 0.6, 0.15], color: [[255, 230, 160], [255, 120, 30], [70, 25, 15]], life: 0.6)

# Smoke that grows as it rises, fades in and out, and darkens in the shade.
Particles.burst(chimney, count: 1, image: :smoke, lit: true, soft: 1.0, size: [0.5, 2.5],
                alpha: [0, 120, 90, 0], gravity: -0.1, life: 3.0, spin: 20)
```

`cast_shadow: true` includes a particle in the directional sun's shadow cascades, and in the
shadows of point and spot lights whose objects cast shadows; it defaults to `false`. Its shadow is
an alpha-cutout sprite facing the sun (or each view of the lamp), using its current size, rotation,
alpha and flipbook cell (or the circular dot mask without an image). Fragments whose combined
texture and particle alpha is below 0.5 cast no shadow. Fading can therefore shrink or remove a
shadow abruptly. This is a sprite approximation, not volumetric smoke: overlapping particles do
not accumulate density, and `soft:` only fades the color pass
against the camera's scene depth.

Lit particles are lit at their corners by the sun, the sky and the nearest lights, as a puff lit
on about half of it. `lit: true` also receives the scene's filtered sun shadows, using the same
shadow cascades as surfaces, and the shadows of point and spot lights that cast them (looked up
where each pixel is). Shadows leave the sky's light and that of lamps without shadows intact.
Unlit particles, including unlit glowing ones, keep their own color in shadows.

`scatter:` (0 to 0.6, 0 by default) is how much of the sun's light a lit particle sends on forward
rather than every way alike, as droplets do: mist and spray glow seen against the sun and are a
faint veil with the sun behind the eye. Seen straight against the sun a particle is at most two and
a half times as bright as with 0, so many puffs over each other stay a bright veil rather than a
white glow. A waterfall's mist, spray and drops scatter.

```ruby
Particles.emitter(fall_foot, rate: 12, lit: true, scatter: 0.4, soft: 1.5, size: [0.8, 4.0],
                  alpha: [0, 15, 0], gravity: -0.02, speed: 0.6, life: 4.5)
```

## Leave marks: decals

Experimental. `Decals.place` projects a mark onto the surfaces under it: a bullet hole on a wall, a
scorch on the floor, blood on a crate. It falls on meshes and terrain alike, across a corner onto
both sides, and stays on what it fell on: a door that swings carries its marks along.

```ruby
hit = Physics.raycast(eye, aim, 100)
if hit
  Decals.place(hit)  # a soft dark spot where the shot landed
  Decals.place(hit[:point], hit[:normal], image: :bullet_hole, size: 0.08, spin: rand(360))
end
Decals.place(crater, Vector3.up, size: 3, color: [40, 30, 20], alpha: 220)
Decals.place(wall, facing, size: 0.5, color: :white, paint: true)  # white paint on a dark wall
```

A mark darkens what it lies on: its color multiplies it, so it takes the surface's light and
shade, dark in a dark corner and lit in the sun. `image:` is a picture of the game's `images/`
folder (`image: :bullet_hole` draws `images/bullet_hole.png`): dark where it marks most, see-through
where it marks nothing. Without one, a mark is a soft round spot. `alpha:` (0 to 255) says how much
it darkens, and `spin:` turns it about the normal (degrees). `size:` is meters across, and `depth:`
how far into and out of the surface it reaches (as far as it is wide unless said).

With `paint: true` a mark is laid over the surface in its own color instead of darkening it, so it
can be lighter than what it lies on: white paint on a dark wall, a chalk line on asphalt. The
picture's own colors show, tinted by `color:`, and `alpha:` says how much of the surface it covers.
A painted mark takes none of the surface's light and shade — it is as bright in a dark corner as in
the sun — so it suits paint and chalk, not a scorch.

`Decals.place` returns whether the mark fell on anything. Marks are kept up to `Decals.limit` (256
unless set, at most 4096): past it, placing one drops the oldest. `Decals.count` says how many are
kept, and `Decals.clear` removes them all; a scene loaded anew starts without any.

Marks are looks only, and local: they are not sent to the other machines of a multiplayer game
(each machine places its own where it sees a shot land), and a machine that draws nothing, a
dedicated server, keeps none. Skinned characters, meshes with shape keys, templates (`prefab = true`
objects, never drawn), the view model, water, and see-through or cut-out materials (glass, leaves, a
fence) take none. A two-sided surface (a flag, a sign) takes marks on both its sides. Pieces placed
from prefab files, and copies made by `Scene.spawn` or `Scene.spawn_prefab`, take marks like any
object, and carry them as they move. A shot marks what its raycast hits, and a raycast hits only what
collides: a rock without a collider is shot through, and the mark lands behind it. Give the pieces
shots should mark a collider (`collider: mesh`, or a box).

## Light that flickers and fades

An object with a light (a lamp, a fire's glow, made in Blender like any light) can change how
bright it shines and in what color while the game runs:

```ruby
glow = Scene.spawn("FireLight", position: torch)
every(0.05) { glow.light.intensity = 40 + rand * 25 }           # a flame's flicker
tween(0.6) { |t| glow.light.intensity = 300 * (1 - t) }        # a blast that fades
glow.light.color = [255, 120, 40]                               # or a name: :orange
```

`intensity` is in the units Blender gives the light (watts for a point or spot light, lux for the
sun) and is at least 0; `color` is three channels from 0 to 255, as a color picker shows them.

For a spot light, set both beam angles in degrees with `lamp.light.set_cone(inner: 15, outer: 30)`.
The light starts fading at the inner angle and reaches zero at the outer angle. Read the current
pair with `lamp.light.cone_angles`.

## Control animations

Every animation in a level plays in a loop from the start. `Animation` is for the ones that should
not, by the name the action has in Blender:

```ruby
Animation.stop(:DoorOpen)                              # in a scene script's setup: starts closed
Animation.play(:DoorOpen, loop: false)                 # opens once and stays open
Animation.play(:DoorOpen, loop: false, speed: -1.0)    # closes
Animation.pause(:Fan)                                  # freezes where it is; play carries on
Animation.playing?(:DoorOpen)                          # false once it reached its end
```

`Animation.names` lists the level's clips; `time`, `duration` and `seek(name, seconds)` are there
for syncing things to a clip. A stopped clip lets go of its objects, so scripts can move them.

## Animate one character

`Animation` is for the whole level. A character with several clips (idle, walk, run) picks its own
through `animation`, and so does each spawned copy of it:

```ruby
def start = animation.play(:Idle)

def update(_dt)
  animation.play(moving? ? :Run : :Idle, fade: 0.2)   # blends from one to the other over 0.2 s
end
```

Playing the clip a character is already on just carries on, so it is fine to call every frame.
`loop: false` plays once and holds the last pose; `speed:` and `restart: true` work as above.
A second clip can be laid over the first:

```ruby
animation.mix(:Wave)                 # a clip that only moves the arm: the legs keep walking
animation.mix(:Limp, weight: 0.5)    # half of it blended into everything
animation.unmix
```

`animation.follow_scene(fade: 0.3)` hands the character back to what the level plays, and
`animation.clip` is the name of its own clip (nil while it follows the level).

### Shape keys

A mesh's shape keys (Blender's, exported as glTF morph targets) come with the model: faces,
blinks, a door that bends. Keys keyed in an action (Blender exports them as a `weights`
channel) play with the clip like any other channel. A script sets them by name on an object and
on the meshes under it:

```ruby
face = find("Head")
face.morph_names           # => [:Smile, :Blink_L, :Blink_R]
face.morph(:Smile, 0.7)    # 0 leaves the mesh as modeled, 1 is the whole key
face.morph(:Smile)         # => 0.7 (nil when no part has that key)
```

Each copy of a mesh shows its own weights, the eight heaviest at most at once. A clip that moves a
key sets it again every frame it plays, as it does a bone. A key turns the mesh's normals and,
where the model carries tangents of its own, its tangents too, so a normal map's bumps turn with
the face they are on.

## Save progress

`Save` keeps numbers, texts and true/false values between runs, in one file per game:

```ruby
best = Save.get(:best_time, 999.0)    # the second value is what you get when nothing was saved
Save[:best_time] = time if time < best
Save[:name] = "Ana"
Save.delete(:name)
Save.clear                            # start from nothing
```

`Save.delete` and `Save.clear` raise `RuntimeError` if the store cannot write the change.
The existing data stays available and the call can be retried.

Whole numbers come back as integers (a saved `12.0` is read as `12`): call `.to_f` on a value you
divide.

The file is written on every change, to `save.json` in the game's own folder, named after the
`studio` and `title` of its `game.json`, where the player's system keeps what programs remember:

```
Linux     ~/.local/share/<studio>/<title>/save.json   ($XDG_DATA_HOME/<studio>/<title> when set)
Windows   %APPDATA%\<studio>\<title>\save.json
macOS     ~/Library/Application Support/<studio>/<title>/save.json
Android   the app's own files folder
```

The save stays with the game when its folder is moved or renamed, and is the same for every
version of it for as long as the studio and the title are. Change either and the game starts
with no save, in a new folder; nothing is moved. The game's folder also holds what its player
chose in its settings (`settings.json`), the keys its players bound (`bindings.json`) and the
reports of its crashes (`crashes/`). A game that names no studio is kept under `RedGem Games`;
letters a folder's name cannot hold (`/ \ : * ? " < > |`) become `_`.

Only the built game uses that folder. When you play the game in the editor or with
`redgem play`, it saves to `game-data/<studio>/<title>/` in your RedGem folder (`~/.config/redgem`
on Linux and Windows, `~/Library/Application Support/RedGem` on the Mac), so your test runs never
touch your own progress as a player. Tests get a save file of their own, in `test-saves/`, empty
at the start of each test.

Each change is flushed to the disk before it replaces the file, and the save before it is kept
beside it as `<name>.json.bak`, written the same way. A save found damaged (cut short by a crash
or a bad disk) is moved aside to `<name>.json.damaged`, never written over, and the backup takes its
place; the log says so, naming both files. When the backup is damaged too, it is moved aside as
well and the game starts from nothing. A save that cannot be read at all (another program holds
it, say) is left alone: the game runs without saving, and the log says why.

## Keep score across objects

Put a manager behaviour on one object and let the others find it:

```ruby
class GameManager < Behaviour
  attr_reader :coins

  def self.instance = Scene.find("GameManager")&.get_component(GameManager)

  def start = @coins = 0
  def collect_coin = @coins += 1
end

# anywhere else
GameManager.instance.collect_coin
```

## Time

`Time.elapsed` is seconds since the game started, `Time.delta` the length of the last frame.

## Measure frame times

```ruby
Debug.stats_visible = true           # also starts profiling; shows the developer panel
Debug.frame_stats[:mean][:update_ms] # average foreground update time, in milliseconds
Debug.frame_stats[:peak][:scene_ms]  # largest foreground scene operation in the window
Debug.stats_visible = false          # hides the panel while keeping collection active
Debug.profiling = false              # stops collection; keeps the last summary
Debug.reset_frame_stats              # clears the window and any unfinished measurement
```

The panel works in the player, editor Play and recordings. Collection is off by default and
keeps at most 120 completed frames. Timings use the steady clock, so pausing or slowing the game
does not change what is measured. Physics is included in update, and presentation includes any
upload, frame cap or synchronization wait: these are inclusive foreground wall times. Where the
graphics card can time its work (desktop OpenGL), the panel adds the card's time for the last frame
it answered for, in all and pass by pass (the passes `redgem shot` names), the program's time
sending those passes, and the frame's mesh draws (those two of the latest frame, the card's a few
frames older). Leave the panel off for reproducible pictures.

## Find the slow scripts

```ruby
Debug.profiling = true               # also starts the scripts' sampling profiler
Debug.script_profile(3)              # [{name: "Enemy#update", self: 120, total: 180, ...}, ...]
Debug.export_script_profile          # writes script_profile.tsv to the game's data folder
```

While profiling, the engine reads the scripts' call stack about every millisecond of Ruby
running. `self` counts the samples that caught a method running its own code, `total` the ones
that caught it anywhere on the stack; the panel lists the five methods with the most `self`.
Turning profiling on again starts a fresh profile, and `Debug.reset_frame_stats` clears it.
`redgem run <game> --profile` profiles a run with no window and lists what it found.


## Draw world diagnostics

```ruby
def update(_delta)
  origin = transform.position
  Debug.line(origin, origin + Vector3.up, color: :green)
  Debug.box(origin, Vector3.new(1, 2, 1), color: :yellow, depth_test: false)
end
```

Lines and axis-aligned wire boxes use world coordinates and are submitted every frame. Box size
is its full nonnegative width, height and depth. They create no objects and are local to the
presenter; a dedicated server validates arguments and returns `false` without collecting commands.
Calls return `true` when accepted and `false` after the shared limit of 4096 commands per frame.
The next frame starts with an empty buffer. Invalid vectors, box bounds or color channels are rejected before reaching the renderer. Use `Debug.label` for a text at a world position:

```ruby
Debug.label("HP #{health}", at: transform.position + Vector3.up * 2, color: :yellow)
```

It is centered where the main camera shows the point once the frame's scripts are done, drawn
over the game's interface and never hidden behind objects; nothing is drawn for a point behind
the camera.

`depth_test: true` hides shapes behind opaque geometry; `false` draws through it. Transparent
surfaces use the renderer's normal depth, so this is an opaque-scene diagnostic. Frames with shapes
use an unjittered camera and restart temporal history; normal temporal sampling resumes when no
shapes are submitted. Editor, scaled and recorded views reuse their color/depth target. Native
windows allocate one cached target on demand; if allocation fails, the game still draws, reports
a warning and omits the shapes. Changing the window size allows another allocation attempt.


## Keep separate progress in save slots

```ruby
Save.slot = 'profile-1'
Save[:coins] = 12
Save.slot = 'profile-2'
Save[:coins]                         # nil: another slot
Save.slot = 'profile-1'
Save[:coins]                         # 12
Save.slots                          # sorted String names, including 'default'
Save.slot = 'default'                # the original save, with its existing data
```

Every engine starts on `default`. Selection lasts across scene changes and is independent for
server rooms, even when their database is shared. `get`, `set`, `update`, `keys`, `delete` and
`clear` use the selected slot; clearing one does not erase the others. An `update` block writes
back to the store selected at entry, even if the block selects another slot. The block's other
side effects are not rolled back when it raises.

Names contain 1–48 lowercase ASCII letters/digits, hyphens or underscores and start with a letter
or digit. Symbols are accepted on assignment; the getter and list return Strings. Invalid names
raise `ArgumentError`; a failed selection leaves the previous slot and its data selected. At
most 64 named slots can be opened per engine/run (and per shared local-file backend); listing is
bounded to 4096 names. Unsupported custom backends or exceeded limits raise `RuntimeError`.

The default file is neither renamed nor migrated. Named files live beside it in
`<save-file>.slots/slot-<name>.json` and use the same atomic writes, backups and damaged-file
recovery. Existing symbolic links at slot folders/files/backups are refused. Files are cached
by the backend, so returning to an opened slot does not create stale copies of its values.
Local-file stores retain their existing single-threaded, one-process contract; shared server
rooms use SQLite. Named SQLite data has separate tables and the original default table remains
unchanged. Storage operations still run synchronously.

`Save.slots` includes persisted names plus slots opened during this run. A file slot is only
persisted after a write; the database remembers named slots when they are opened. A supplied
custom `SaveStore` keeps its original behavior and must implement the optional slot factory to
support named selection. Game tests isolate slot files too: fresh runs clear live data/backups,
restart runs copy them, and damaged evidence is retained rather than copied into another test.
Slots store values; [save versions](#migrate-saves-when-the-game-changes) bring an older slot up
to date, and [checkpoints](#keep-spawned-objects) keep the objects a game spawned.

### Migrate saves when the game changes

A shipped game gets patched, and its players' saves must still load. Declare which version of the
saved data the game writes, and how a slot of each older version becomes the next one:

```ruby
Save.version = 3
Save.migrate(from: 1) { |data| data.merge("coins" => data.delete("gold")) }
Save.migrate(from: 2) { |data| data.merge("lives" => 3) }
```

Declare them where scripts run before the game first reads its save (the top of the first
scene's script, say). A hook gets the slot's values as a Hash with String keys and returns the
new ones. Use that Hash for reads and writes inside the hook. Accessing a slot's values through
`Save` or switching slots inside a hook raises. A version that changed nothing needs no hook.
The first use of a slot after that (any `get`, `set`, `keys`... or `Save.slot =`) checks it:

- a slot of an older version goes through the hooks it needs, in order, and is written back whole
  and at once (one file write, or one database transaction), stamped with the new version, so
  each hook runs once per slot;
- a slot written by a newer version of the game is refused: it is not loaded, nothing writes over
  it, and every use of it raises a `RuntimeError` saying which versions they are;
- a hook that raises (or returns something that is not a Hash) leaves the slot as it was: the log
  says why, and the slot is refused the same way.

`Save.slot =` that meets a refused slot raises and keeps the slot that was selected;
`Save.clear` empties a refused slot, which then starts again at the current version. Declare the
hooks before the version is first used: a step with no hook counts as one that changed nothing,
and a hook declared after the slot was checked is too late for it (the log says so). A slot
written before the game declared a version counts as version 1, and a new slot is stamped with
the current version on its first write. The version is kept in the slot under the key
`__save_version`, which `Save.keys` does not list. A game that declares no version gets its
values as they are.

### Keep spawned objects

What `Scene.spawn` made at run time (a dropped item, a placed building) is not in the scene file.
A behaviour that names fields with `persist` asks for its object to be kept:

```ruby
class Crate < Behaviour
  persist :health, :loot

  def initialize = @health = 100   # what a new crate starts with
end

Save.checkpoint                 # whenever the game saves; returns how many objects it kept
Save.restore_checkpoint         # after the scene loads (its SceneScript#setup, say)
```

`Save.checkpoint(key = :checkpoint)` keeps, under that key of `Save`, the `GameClock` (its time
and speed) and every spawned object of the scene that carries such a behaviour: its template, its
name, its pose and look (its [checkpoint](#object-checkpoints)) and the persisted fields of each
of those behaviours. Their values are what `Save` can keep (a Symbol comes back as a String; a
`GameObject` cannot be kept). Objects destroyed by then are not kept, nor are objects of the
scene file, spawned objects with no persisting behaviour, or parts of a bigger spawned copy.

`Save.restore_checkpoint(key = :checkpoint)` spawns each one again from its template, poses it,
gives its behaviours their fields before they start (a behaviour its template did not give it is
added), and puts the `GameClock` back to when the checkpoint was made, so the hour schedules
follow is restored with the objects. It returns the new copies, and replaces the spawned objects
that persist something now rather than adding to them, so restoring twice leaves one set. A
checkpoint of another scene, one naming a template or behaviour class the game no longer has, or
one whose clock cannot be, raises an `ArgumentError` before anything is spawned or destroyed, and
the clock is left as it was. A checkpoint made before clocks were kept has no clock in it, and
restoring one leaves the clock as it is. Fields a class no longer persists are left as it starts
them. A copy spawned with `physics: false` comes back without one. A spawned copy put under
another spawned copy is not kept; one under an object of the scene file is spawned under it
again. Only the behaviours of the spawned object itself are looked at, not those of its parts.
Objects of `Network.spawn` are the network's: a checkpoint is for what one machine spawns.

### Keeping references to scene objects

A loaded object's `stable_id` is its identity in the scene file, independent of its name or
runtime `id`. Use `Scene.find_by_id(identity)` to look it up in the current scene; it accepts a
String or Symbol and returns `nil` when the original is gone or the identity is unknown.

```ruby
Save[:selected_object] = {
  "scene" => Game.scene_name,
  "id" => Scene.find!("Door").stable_id
}
selection = Save[:selected_object]
if selection && selection["scene"] == Game.scene_name
  door = Scene.find_by_id(selection["id"])
end
```

Identities are scoped to one scene: save the scene name with the identity. The raw String has
no `#` prefix (the command-line selector adds that prefix). Old files receive deterministic
identities on read; a scene must be saved by the editor or command-line tools to persist them
before an external tool reorders its nodes. See [scene editing](../command-line.md).

Runtime copies have `nil` identities, including their descendants and copies of copies. A copy
never resolves as its source, even after an object is destroyed or a runtime slot is reused.
An old object reference remains stale after a scene switch; look up the saved identity again.
An object whose in-memory source supplies no identity also returns `nil`. This lookup does not
serialize transforms, behaviours or spawned instances; object checkpoints and
[spawned-object checkpoints](#keep-spawned-objects) are separate APIs.

### Object checkpoints

`GameObject.capture_state` returns a versioned Hash of the object's local position, quaternion
rotation, scale, tint and visibility. Keep that Hash unchanged in `Save`, beside the object's
identity. On a fresh run or after loading the matching scene, resolve the identity and restore it:

```ruby
hero = Scene.find!("Hero")
Save[:hero] = { "id" => hero.stable_id, "state" => hero.capture_state }
# Later, in the same scene (for example its SceneScript#setup):
saved = Save[:hero]
hero = saved && Scene.find_by_id(saved["id"])
hero.restore_state(saved["state"]) if hero
```

Restoration validates the complete payload and resulting hierarchy before changing anything.
The scene name, source node, original/copy kind, parent source and current physics body must
match. Malformed, incompatible or oversized data raises `ArgumentError`; a destroyed or pending
object raises `RuntimeError`. A stale reference never restores a new object that reused its slot.
A hierarchy pending destruction is refused. In-memory sources need explicit scene-file identities.

The pose is local to the current parent. Physical bodies in the moved hierarchy are teleported
immediately and stop moving; velocities are not saved. Existing colliders cannot change scale:
a checkpoint that would rescale a physical hierarchy is refused. Render-only hierarchies can
restore scale. Local components and resulting world components are bounded to one million in
magnitude, and at most 4096 objects can move in one restoration.

A checkpoint also works on an explicitly chosen runtime copy of the same source and parent;
it cannot silently select a copy or overwrite its original. The game creates any needed copies
first (`Save.restore_checkpoint` does that for [spawned objects](#keep-spawned-objects)). This API neither spawns nor resurrects objects, changes parents, nor restores descendants'
individual local poses or appearance. Save each object's checkpoint if those values matter.
Animations, behaviours, joints, forces and game time remain active. Health, inventory and other
script-owned values must be saved explicitly beside the checkpoint; this is not a whole-game
snapshot. Checkpoints follow scene-file identity rules described above.
