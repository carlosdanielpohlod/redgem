#pragma once

#include <array>
#include <string>

#include "input/raylib_input_source.hpp"

namespace redgem {

// Keyboard and mouse reach the game only while the Scene view has focus during play. The game
// sees the mouse in the view's own pixels, as if the view were its window. The mouse moves the
// game (a first-person view) only between frames the view had the focus through with the pointer
// kept as it was: what it does while the editor has it, the jump to the window's middle as the
// game captures the pointer (over the few frames a platform may take to report it), and the
// click that gives the view the focus are not the game's.
class GatedInputSource final : public InputSource {
 public:
  bool is_key_down(Key key) const override { return enabled && device.is_key_down(key); }
  MouseSample mouse() const override { return seen(device.mouse()); }
  bool mouse_jumped() const override { return jumped_; }
  GamepadSample gamepad(std::size_t pad) const override { return enabled ? device.gamepad(pad) : GamepadSample{}; }
  // Read even while the game has no input, so what was committed meanwhile is let go of rather
  // than handed to the game when it next has the keyboard.
  std::string typed_text() const override {
    const std::string typed = device.typed_text();
    return enabled ? typed : std::string();
  }
  TextComposition composition() const override { return enabled ? device.composition() : TextComposition{}; }
  // A text field drawn in the game asks for the input method by its caret, in the window's
  // pixels: the field's caret is in the Scene view's, where the view sits in the window.
  void request_text_input(const TextInputRequest& request) override {
    TextInputRequest asked = request;
    asked.field_shown = asked.field_shown && enabled;
    asked.caret_x += static_cast<int>(origin_x);
    asked.caret_y += static_cast<int>(origin_y);
    device.request_text_input(asked);
  }

  // Once a frame, before the game reads it: whether the game has the keys and mouse now, and
  // whether the pointer is captured (hidden and kept in the window).
  void next_frame(bool has_input, bool pointer_captured) { follow(device.mouse(), has_input, pointer_captured); }
  // next_frame, with the device's mouse given.
  void follow(const MouseSample& device_mouse, bool has_input, bool pointer_captured) {
    if (!moved_by_the_game(has_input, pointer_captured)) settling_ = kSettleFrames;
    jumped_ = settling_ > 0;
    if (jumped_) --settling_;
    for (std::size_t i = 0; i < stale_.size(); ++i) stale_[i] = held_from_before(i, device_mouse.buttons[i]);
    enabled = has_input;
    captured_ = pointer_captured;
  }
  // The device's mouse as the game sees it.
  MouseSample seen(MouseSample sample) const {
    sample.x -= origin_x;
    sample.y -= origin_y;
    if (!enabled) sample.wheel = 0.0f;
    for (std::size_t i = 0; i < stale_.size(); ++i) sample.buttons[i] = games_button(i, sample.buttons[i]);
    return sample;
  }

  bool enabled = false;
  float origin_x = 0.0f;  // where the Scene view's image starts in the window
  float origin_y = 0.0f;
  RaylibInputSource device;

 private:
  // Whether the game had the view's focus last frame and has it now, with the pointer kept as it was.
  bool moved_by_the_game(bool has_input, bool pointer_captured) const {
    return has_input && enabled && pointer_captured == captured_;
  }
  // Whether button `i`, `down` now, was held since before the view had the focus.
  bool held_from_before(std::size_t i, bool down) const { return down && (stale_[i] || !enabled); }
  bool games_button(std::size_t i, bool down) const { return enabled && down && !stale_[i]; }

  // Frames the mouse's moves are left out for after the focus or the capture changes: a platform
  // may report the pointer's warp a frame or two late.
  static constexpr int kSettleFrames = 3;

  int settling_ = 0;                             // frames left to leave the mouse's moves out
  bool jumped_ = true;                           // the mouse's move since the last frame is not the game's
  bool captured_ = false;                        // the pointer was captured last frame
  std::array<bool, kMouseButtonCount> stale_{};  // held since before the view had the focus
};

}  // namespace redgem
