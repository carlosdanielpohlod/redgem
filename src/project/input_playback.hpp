#pragma once

// Planned input (`--input`: a list of RunInput events) played into a game, frame by frame: without
// a window (`redgem run`), or while the game is played or recorded in one.

#include <cstddef>
#include <utility>
#include <vector>

#include "input/input_source.hpp"
#include "project/run_input.hpp"

namespace redgem::tools {

// The events of a plan, in order, each applied on its own frame.
class InputPlayback {
 public:
  explicit InputPlayback(std::vector<RunInput> events) : events_(std::move(events)) {}
  // Makes `source` hold what the plan says for the next frame (the first call is for frame 0).
  void advance(ScriptedInputSource& source, RunScreen screen);

 private:
  bool due() const { return next_ < events_.size() && events_[next_].frame == frame_; }
  void end_pulses(ScriptedInputSource& source, RunScreen screen);

  std::vector<RunInput> events_;
  std::size_t next_ = 0;
  long long frame_ = 0;
  bool pulsing_ = false;  // the event before next_ was applied on the frame before
  PluggedPads plugged_{};
};

// What a game played in a window reads in place of its player's devices: a plan, a step further
// each frame the engine starts (which it says with fit_surface, before it reads anything).
class PlannedInputSource final : public InputSource {
 public:
  explicit PlannedInputSource(std::vector<RunInput> events) : playback_(std::move(events)) {}
  bool is_key_down(Key key) const override { return held_.is_key_down(key); }
  MouseSample mouse() const override { return held_.mouse(); }
  bool touch_pointer() const override { return held_.touch_pointer(); }
  GamepadSample gamepad(std::size_t pad) const override { return held_.gamepad(pad); }
  const TouchLayout* touch_layout() const override { return held_.touch_layout(); }
  void show_touch_controls(bool show) override { held_.show_touch_controls(show); }
  void scale_touch_controls(float scale) override { held_.scale_touch_controls(scale); }
  void fit_surface(float width, float height) override { playback_.advance(held_, {width, height}); }

 private:
  ScriptedInputSource held_;
  InputPlayback playback_;
};

}  // namespace redgem::tools
