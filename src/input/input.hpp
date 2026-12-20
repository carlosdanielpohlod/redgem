#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "input/devices.hpp"
#include "input/input_map.hpp"
#include "input/input_source.hpp"
#include "input/keys.hpp"
#include "input/player_bindings.hpp"

namespace redgem {

// A key, mouse button or gamepad button that went down (or the mouse wheel turned) while a capture
// waited for one (Input.capture_next), and the gamepad it is on (none for a key or the mouse).
// A capture's cancel key or button ends it with `cancelled` set: that binding was not chosen.
struct CapturedBinding {
  InputBinding binding;
  std::optional<std::size_t> pad;
  bool cancelled = false;
};

// What calls a capture off unless it is given others: Escape, and a gamepad's B or Back.
std::vector<InputBinding> default_capture_cancels();

// Whether a capture catches the mouse's buttons and wheel too, or leaves them to whatever else
// reads them (the buttons and cells of a menu, which a click then works as usual).
enum class MouseCapture { Caught, Ignored };

// The first gamepad: the one read when no other is asked for, and the first player's.
inline constexpr std::size_t kFirstGamepad = 0;

// Per-frame snapshot: down / pressed this frame / released this frame.
class InputState {
 public:
  explicit InputState(InputMap map = InputMap::defaults()) : bindings_(std::move(map)) {}

  void update(const InputSource& source);

  bool down(Key key) const { return current_.count(key) != 0; }
  bool pressed(Key key) const { return down(key) && previous_.count(key) == 0; }
  bool released(Key key) const { return !down(key) && previous_.count(key) != 0; }
  // -1..1, or nullopt if the axis is unknown. Each takes the player whose bindings are read, by
  // their gamepad's number.
  std::optional<float> axis(const std::string& name, std::size_t pad = kFirstGamepad) const;
  std::optional<bool> action_down(const std::string& name, std::size_t pad = kFirstGamepad) const;
  // Whether any of the action's keys or buttons went down this frame (or its wheel turned).
  std::optional<bool> action_pressed(const std::string& name, std::size_t pad = kFirstGamepad) const;
  // Whether the action stopped being held this frame.
  std::optional<bool> action_released(const std::string& name, std::size_t pad = kFirstGamepad) const;

  // What the actions and axes are bound to, for every player.
  PlayerBindings& bindings() { return bindings_; }
  const PlayerBindings& bindings() const { return bindings_; }

  // Waits for the next key, mouse button (or wheel turn) or gamepad button to go down (one held
  // already does not count, such as the click that asked for the capture): the first update that
  // sees one keeps it for take_captured, and stops waiting. One of `cancels` ends the capture as
  // cancelled instead. Whatever went down that frame is the capture's alone: nothing else reads it
  // as pressed (no action fires, no menu opens), and a mouse button caught is not seen again until
  // it was let go (its release clicks nothing). A capture that catches the mouse also hides the
  // buttons held and the wheel turning as it starts, until they are let go (the release of the
  // click that asked for it clicks nothing either, and a scroll under way is not caught).
  void capture_next(std::vector<InputBinding> cancels = default_capture_cancels(),
                    MouseCapture mouse = MouseCapture::Caught);
  void cancel_capture() { capturing_ = false; }
  bool capturing() const { return capturing_; }
  // What a capture caught, once: nothing again until the next one catches something.
  std::optional<CapturedBinding> take_captured();

  const std::string& typed_text() const { return typed_; }
  // What an input method is composing now (its pre-edit text): no part of the typed text until
  // it is committed, when it arrives in typed_text like any other typing.
  const TextComposition& composition() const { return composition_; }

  bool gamepad_connected(std::size_t pad = kFirstGamepad) const { return gamepads_.at(pad).connected; }
  // The numbers of the gamepads plugged in, smallest first.
  std::vector<std::size_t> connected_pads() const;
  // A stick or trigger; small stick movements around the center read as 0 (worn sticks drift).
  float gamepad_axis(GamepadAxis axis, std::size_t pad = kFirstGamepad) const;
  bool gamepad_down(GamepadButton button, std::size_t pad = kFirstGamepad) const {
    return gamepads_.at(pad).buttons[static_cast<std::size_t>(button)];
  }
  bool gamepad_pressed(GamepadButton button, std::size_t pad = kFirstGamepad) const {
    return gamepad_down(button, pad) && !previous_gamepads_.at(pad).buttons[static_cast<std::size_t>(button)];
  }
  bool gamepad_released(GamepadButton button, std::size_t pad = kFirstGamepad) const {
    return !gamepad_down(button, pad) && previous_gamepads_.at(pad).buttons[static_cast<std::size_t>(button)];
  }

  float mouse_x() const { return mouse_.x; }
  float mouse_y() const { return mouse_.y; }
  // How far the mouse moved since the previous frame.
  float mouse_dx() const { return mouse_.x - previous_mouse_.x; }
  float mouse_dy() const { return mouse_.y - previous_mouse_.y; }
  float mouse_wheel() const { return mouse_.wheel; }
  bool mouse_down(MouseButton button) const { return mouse_.buttons[static_cast<std::size_t>(button)]; }
  bool mouse_pressed(MouseButton button) const {
    return mouse_down(button) && !previous_mouse_.buttons[static_cast<std::size_t>(button)];
  }
  bool mouse_released(MouseButton button) const {
    return !mouse_down(button) && previous_mouse_.buttons[static_cast<std::size_t>(button)];
  }

 private:
  using Gamepads = std::array<GamepadSample, kMaxGamepads>;

  // Whether an action is held with these keys down and this gamepad and mouse as they are.
  static bool held(const std::set<Key>& keys, const GamepadSample& pad, const MouseSample& mouse,
                   const ActionBinding& binding);
  // Whether a mouse binding went down this frame: a button pressed, or the wheel turned its way.
  bool mouse_input_pressed(MouseInput input) const;
  bool just_pressed(const ActionBinding& binding, std::size_t pad) const;
  float key_push(const AxisBinding& binding, std::size_t pad) const;
  float stick_push(const AxisBinding& binding, std::size_t pad) const;
  // A capture waiting for a key or button catches the first that went down this frame.
  void catch_capture();
  // Makes everything held now read as held before too, so that none of it reads as pressed.
  void swallow_this_frame();
  // The mouse buttons pressed this frame read as up until they are let go; the wheel as still
  // until it stops.
  void swallow_mouse();
  // The mouse buttons held now read as up until they are let go; the wheel as still until it stops.
  void swallow_held_mouse();
  // The mouse of this frame, with what a capture swallowed hidden.
  void read_mouse(const InputSource& source);
  // Forgets the swallowed mouse buttons the device's sample says were let go, and the wheel once
  // it stopped.
  void forget_let_go(const MouseSample& raw);
  // Hides the mouse buttons swallowed, and the wheel while it is.
  void hide_swallowed_mouse();
  // Whether the capture waiting catches the mouse: asked to, and the mouse is no finger.
  bool catches_mouse() const { return capture_mouse_ == MouseCapture::Caught && !touch_pointer_; }
  bool cancels_capture(const InputBinding& binding) const;
  std::optional<CapturedBinding> first_pressed() const;
  std::optional<CapturedBinding> first_pressed_key() const;
  std::optional<CapturedBinding> first_pressed_mouse() const;
  std::optional<CapturedBinding> first_pressed_button(std::size_t pad) const;

  PlayerBindings bindings_;
  std::set<Key> current_;
  std::set<Key> previous_;
  MouseSample mouse_;
  MouseSample previous_mouse_;
  Gamepads gamepads_{};
  Gamepads previous_gamepads_{};
  std::string typed_;
  TextComposition composition_;
  bool capturing_ = false;
  std::optional<CapturedBinding> captured_;
  std::vector<InputBinding> capture_cancels_;
  MouseCapture capture_mouse_ = MouseCapture::Caught;
  // The mouse buttons a capture caught, which read as up until they are let go.
  std::array<bool, kMouseButtonCount> swallowed_buttons_{};
  bool swallowed_wheel_ = false;
  bool touch_pointer_ = false;  // the source's mouse is a finger on a touch screen
};

}  // namespace redgem
