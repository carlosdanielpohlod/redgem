#include <doctest/doctest.h>

#include "render/gpu_timers.hpp"

using namespace redgem;

TEST_CASE("a frame looks back at the sets the frames before it wrote, never at its own") {
  for (std::uint64_t frame = kGpuTimerFrames; frame < 3 * kGpuTimerFrames; ++frame) {
    CHECK(gpu_write_set(frame) < kGpuTimerFrames);
    CHECK(gpu_set_before(frame, 0) == gpu_write_set(frame));
    for (std::size_t age = 1; age < kGpuTimerFrames; ++age) {
      CHECK(gpu_set_before(frame, age) == gpu_write_set(frame - age));
      CHECK(gpu_set_before(frame, age) != gpu_write_set(frame));
    }
  }
}

TEST_CASE("the passes have names and the card's nanoseconds become milliseconds") {
  CHECK(gpu_pass_name(GpuPass::Prepare) == "prepare");
  CHECK(gpu_pass_name(GpuPass::Shadows) == "shadows");
  CHECK(gpu_pass_name(GpuPass::SeeThrough) == "see-through");
  CHECK(gpu_pass_name(GpuPass::Post) == "post");
  CHECK(gpu_pass_name(GpuPass::Count).empty());
  CHECK(gpu_milliseconds(2500000) == doctest::Approx(2.5));
}

TEST_CASE("timers that are off measure nothing and touch no graphics context") {
  GpuTimers timers;
  CHECK_FALSE(timers.enabled());
  const std::uint64_t draws = draw_calls_so_far();
  const std::uint64_t triangles = triangles_so_far();
  constexpr std::uint64_t kDrawn = 12;
  timers.start_frame();
  timers.begin(GpuPass::Surfaces);
  count_draw_call(kDrawn);
  timers.finish_frame();
  CHECK_FALSE(timers.timings().measured);
  CHECK(timers.timings().totals.cpu_frames == 0);
  CHECK(draw_calls_so_far() == draws + 1);
  CHECK(triangles_so_far() == triangles + kDrawn);
}
