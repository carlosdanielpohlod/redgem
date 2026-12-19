#pragma once

// One event of the input `redgem run --input` replays: what is held from its frame on (keys, mouse
// buttons, gamepads, fingers on the screen), and what lasts that frame only (a click, a tap, a
// turn of the wheel). It is fed to the ScriptedInputSource the game reads, as a player's would be.

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "input/input_source.hpp"

namespace redgem::tools {

// A point on the screen: in pixels from its top-left corner, or, normalized, as fractions (0 to 1)
// of its width and height.
struct RunPoint {
  float x = 0.0f;
  float y = 0.0f;
  bool normalized = false;
};

struct RunMouse {
  std::optional<RunPoint> at;        // where it moves to (it stays where it was otherwise)
  std::vector<MouseButton> buttons;  // held until the next event
  std::vector<MouseButton> clicks;   // down for this frame, up on the next
  float wheel = 0.0f;                // notches turned this frame (up is positive)
};

struct RunPadAxis {
  GamepadAxis axis = GamepadAxis::LeftX;
  float value = 0.0f;
};

// A gamepad plugged in until the next event, with these buttons held and axes pushed.
struct RunPad {
  std::size_t pad = 0;
  std::vector<GamepadButton> buttons;
  std::vector<RunPadAxis> axes;
};

// A finger on a touch screen: down until the next event, or, a tap, for this frame only. Its `id`
// stays the same while it is down, so an event can move one finger and lift another.
struct RunTouch {
  int id = 0;
  RunPoint at;
  bool tap = false;
};

// At a zero-based frame, replace everything held. Between events it stays held.
struct RunInput {
  long long frame = 0;
  std::vector<Key> keys;
  std::optional<RunMouse> mouse;
  std::vector<RunPad> pads;
  // One finger, which the game reads as its pointer (the mouse, a touch being its left button).
  std::optional<RunTouch> touch;
  // Every finger on the screen at once, as on a phone: the first of them is the pointer, and
  // together they work the on-screen controls that stand in for the first gamepad. An empty list
  // is the screen with no finger down.
  std::optional<std::vector<RunTouch>> touches;
};

// The size of the screen normalized points are fractions of, in pixels.
struct RunScreen {
  float width = 0.0f;
  float height = 0.0f;
};

// Which gamepads an event of the run has listed so far.
using PluggedPads = std::array<bool, kMaxGamepads>;

// Reads one event of a run of `frames` frames into `event`; why it is not one otherwise.
std::string read_run_input(const nlohmann::json& value, long long frames, RunInput& event);

// Whether `event` clicks or taps: presses let go of on the frame after it.
bool lasts_one_frame(const RunInput& event);
// Whether `event` clicks or taps a button the event `before` it still holds: the game would see
// no press, the button being down already.
bool hides_press(const RunInput& before, const RunInput& event);

// Makes `event` what `source` holds, in place of whatever it held. A gamepad stays plugged in
// once an event lists it (`plugged` keeps which have been), as a player's would.
void apply_run_input(ScriptedInputSource& source, const RunInput& event, RunScreen screen, PluggedPads& plugged);
// Lets go of what `event` held for its frame only (clicks, taps, the wheel), the frame after it:
// fingers held stay down, and the pointer goes under the first of them still down.
void end_run_pulses(ScriptedInputSource& source, const RunInput& event, RunScreen screen);

}  // namespace redgem::tools
