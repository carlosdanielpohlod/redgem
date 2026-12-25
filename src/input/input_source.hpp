#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "input/composition.hpp"
#include "input/devices.hpp"
#include "input/keys.hpp"
#include "input/touch_controls.hpp"

namespace redgem {

// What the game's text fields asked of the keyboard over a frame: whether one was drawn, whether
// one was tapped (which brings back a touch screen's keyboard the player put away), and where
// its caret is in the window's pixels, so an input method's candidate window can sit by the field.
struct TextInputRequest {
  bool field_shown = false;
  bool field_tapped = false;
  bool has_caret = false;
  int caret_x = 0;
  int caret_y = 0;
};

// Where raw key, mouse and gamepad states come from: the real devices, or code that says what is
// pressed.
class InputSource {
 public:
  virtual ~InputSource() = default;
  virtual bool is_key_down(Key key) const = 0;
  virtual MouseSample mouse() const { return {}; }
  // Whether the mouse's move since the last frame is no move of the player's (the pointer was put
  // somewhere else for them): the game sees no motion this frame.
  virtual bool mouse_jumped() const { return false; }
  // Whether the mouse is a finger on a touch screen (a tap is its left button): a capture then
  // leaves it out, so that a tap still works the screen it is on.
  virtual bool touch_pointer() const { return false; }
  // A gamepad by its number, from 0 to kMaxGamepads - 1: unplugged when there is none.
  virtual GamepadSample gamepad(std::size_t) const { return {}; }
  // What was typed since the last frame, as text (UTF-8): letters as the keyboard layout gives them.
  virtual std::string typed_text() const { return {}; }
  // What an input method is composing now (its pre-edit text, input/composition.hpp): shown in
  // the field while the player picks, and no part of what was typed until it is committed.
  virtual TextComposition composition() const { return {}; }
  // The on-screen controls to draw, on a touch screen showing them; null otherwise.
  virtual const struct TouchLayout* touch_layout() const { return nullptr; }
  // Shows or hides a touch screen's controls (a game with a touch interface of its own hides them).
  virtual void show_touch_controls(bool) {}
  // Says the player's own interface scale (Settings.ui_scale, held to its range), every frame:
  // a touch screen's controls are as big again as the rest of the interface is.
  virtual void scale_touch_controls(float) {}
  // Says how large what the game is drawn on is, in pixels, every frame: what is laid out over
  // the game (a touch screen's controls) is laid out on that, wherever on a window it sits.
  virtual void fit_surface(float, float) {}
  // Says, as a frame starts, what the text fields of the frame before asked for: a touch screen
  // shows its on-screen keyboard while one is drawn. Nothing else has one to show.
  virtual void request_text_input(const TextInputRequest&) {}
  // Whether an on-screen keyboard was asked to cover the bottom of the screen.
  virtual bool soft_keyboard_shown() const { return false; }
};

// Input fed by code: keys, a mouse and a gamepad that are wherever the program driving the game
// last put them (the editor's play mode, anything that plays a game without a person).
class ScriptedInputSource final : public InputSource {
 public:
  bool is_key_down(Key key) const override { return held_.count(key) != 0; }
  MouseSample mouse() const override { return mouse_; }
  bool touch_pointer() const override { return touch_pointer_ || touches_.has_value(); }
  // Plays a touch screen, whose taps are the mouse's left button.
  void set_touch_pointer(bool touch) { touch_pointer_ = touch; }
  // Plays a touch screen of that size with these fingers down (none, when the list is empty): as on
  // a phone, the on-screen controls stand in for the first gamepad while none is plugged in and the
  // game has not hidden them. The pointer is the caller's to put under the first finger.
  void set_touches(std::vector<TouchPoint> touches, float width, float height) {
    touches_ = std::move(touches);
    width_ = width;
    height_ = height;
  }
  // No touch screen any more: the fingers are up and no controls stand in for a gamepad.
  void clear_touches() {
    touches_.reset();
    controls_ = TouchControls{};
    shown_ = false;
  }
  GamepadSample gamepad(std::size_t pad) const override {
    // The on-screen controls stand in for the first gamepad only. (Reading the gamepad is where
    // the fingers are read: the layout is its by-product, as on a real touch screen.)
    if (pad != 0) return gamepads_.at(pad);
    shown_ = touches_.has_value() && wanted_ && !gamepads_.at(pad).connected;
    return shown_ ? controls_.update(*touches_, width_, height_, touch_scale_) : gamepads_.at(pad);
  }
  const TouchLayout* touch_layout() const override { return shown_ ? &controls_.layout() : nullptr; }
  void show_touch_controls(bool show) override { wanted_ = show; }
  void scale_touch_controls(float scale) override { touch_scale_ = scale; }
  void fit_surface(float width, float height) override {
    width_ = width;
    height_ = height;
  }
  std::string typed_text() const override { return typed_; }
  // What is "typed" every frame until told otherwise.
  void type_text(std::string text) { typed_ = std::move(text); }
  TextComposition composition() const override { return composition_; }
  // What an input method is "composing" until told otherwise.
  void set_composition(TextComposition composition) { composition_ = std::move(composition); }
  void request_text_input(const TextInputRequest& request) override { text_input_ = request; }
  bool soft_keyboard_shown() const override { return keyboard_shown_; }
  // What the engine last said the text fields asked for.
  const TextInputRequest& text_input_requested() const { return text_input_; }
  // Plays a touch screen whose on-screen keyboard is up (or not).
  void set_soft_keyboard_shown(bool shown) { keyboard_shown_ = shown; }
  // A gamepad plugged in with nothing pressed (until release_all unplugs it).
  void plug_gamepad(std::size_t pad) { gamepads_.at(pad).connected = true; }
  // Either of these plugs the gamepad in.
  void set_gamepad_axis(GamepadAxis axis, float value, std::size_t pad = 0) {
    gamepads_.at(pad).connected = true;
    gamepads_.at(pad).axes[static_cast<std::size_t>(axis)] = value;
  }
  void set_gamepad_button(GamepadButton button, bool down, std::size_t pad = 0) {
    gamepads_.at(pad).connected = true;
    gamepads_.at(pad).buttons[static_cast<std::size_t>(button)] = down;
  }
  void set_key(Key key, bool down) {
    held_.erase(key);
    if (down) held_.insert(key);
  }
  void move_mouse(float x, float y) { mouse_.x = x, mouse_.y = y; }
  void set_mouse_button(MouseButton button, bool down) { mouse_.buttons[static_cast<std::size_t>(button)] = down; }
  void set_mouse_wheel(float notches) { mouse_.wheel = notches; }
  void release_all() {
    held_.clear();
    mouse_.buttons = {};
    mouse_.wheel = 0.0f;
    gamepads_ = {};
    typed_.clear();
    composition_ = TextComposition{};
    if (touches_) touches_->clear();  // the fingers are up; the screen is still there
  }

 private:
  std::set<Key> held_;
  MouseSample mouse_;
  bool touch_pointer_ = false;
  std::array<GamepadSample, kMaxGamepads> gamepads_{};
  std::optional<std::vector<TouchPoint>> touches_;  // the fingers down, while a touch screen is played
  mutable TouchControls controls_;
  mutable bool shown_ = false;  // the on-screen controls stand in for the first gamepad
  bool wanted_ = true;
  float touch_scale_ = 1.0f;  // the player's interface scale, as the controls are sized by it
  float width_ = 0.0f;        // the size of the screen the fingers are on
  float height_ = 0.0f;
  std::string typed_;
  TextComposition composition_;
  TextInputRequest text_input_;
  bool keyboard_shown_ = false;
};

}  // namespace redgem
