#pragma once

// How long each pass of a frame takes, for the statistics overlay and `redgem shot` (see
// frame_costs.hpp): on the graphics card, measured with timer queries, a few sets of them taking
// turns (a frame's answers are looked for while the frames after it are drawn, as the card may run
// frames behind, and read only once the card has them, so the program never waits for it); in the
// program, sending each pass, by the clock; and the draw calls.
// Where the card cannot time (OpenGL ES, or a driver without timer queries) nothing is measured.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "render/frame_costs.hpp"

namespace redgem {

// Sets of queries that take turns: one written by this frame, the others looked at for the answers
// of the frames before (as many frames as a driver usually runs behind, and one more).
inline constexpr std::size_t kGpuTimerFrames = 4;

// The last frame measured, and the totals since timing began: measured is false until the card
// has answered for a whole frame (or when it cannot).
struct GpuTimings {
  bool measured = false;
  FrameCost last;
  FrameCostTotals totals;
};

// The set of queries frame `frame` writes, and the one frame `frame - age` wrote (age below
// kGpuTimerFrames): what it reads back, oldest first.
std::size_t gpu_write_set(std::uint64_t frame);
std::size_t gpu_set_before(std::uint64_t frame, std::size_t age);

// Every instanced draw of a mesh counts one, and its triangles times its copies (see mesh_pass.cpp).
void count_draw_call(std::uint64_t triangles);
std::uint64_t draw_calls_so_far();
std::uint64_t triangles_so_far();

// Needs the window's graphics context for everything but timings(); off until enabled.
class GpuTimers {
 public:
  GpuTimers() = default;
  GpuTimers(const GpuTimers&) = delete;
  GpuTimers& operator=(const GpuTimers&) = delete;

  void set_enabled(bool enabled);
  bool enabled() const { return enabled_; }
  // A new frame: what the card answered of the frames before is read, and the sets change turns.
  void start_frame();
  // Ends the pass being timed, if any, and times `pass` from here (only between start_frame and
  // finish_frame: a pass begun outside a timed frame is not timed).
  void begin(GpuPass pass);
  // The frame's last pass is over: what the program spent on it is added up.
  void finish_frame();
  // Lets the queries go (before the graphics context is).
  void release();
  const GpuTimings& timings() const { return timings_; }

 private:
  using Clock = std::chrono::steady_clock;
  using QuerySet = std::array<unsigned int, kGpuPassCount>;
  using IssuedSet = std::array<bool, kGpuPassCount>;
  bool active();
  bool loaded();
  void stop_pass();
  void collect(std::size_t set);
  bool all_answered(std::size_t set) const;
  void read_answers(std::size_t set);

  std::array<QuerySet, kGpuTimerFrames> queries_{};
  std::array<IssuedSet, kGpuTimerFrames> issued_{};
  std::optional<GpuPass> running_;
  Clock::time_point pass_started_{};
  SentFrame sent_;
  std::uint64_t draws_before_frame_ = 0;
  std::uint64_t triangles_before_pass_ = 0;
  std::uint64_t frame_ = 0;
  GpuTimings timings_;
  bool in_frame_ = false;
  bool enabled_ = false;
  bool checked_ = false;    // whether the card was asked if it can time
  bool supported_ = false;  // its answer; the queries are made with it
};

}  // namespace redgem
