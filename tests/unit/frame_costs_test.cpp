#include <doctest/doctest.h>

#include "render/frame_costs.hpp"

using namespace redgem;

namespace {
constexpr std::size_t kShadows = static_cast<std::size_t>(GpuPass::Shadows);
constexpr std::size_t kSurfaces = static_cast<std::size_t>(GpuPass::Surfaces);

PassMilliseconds one_pass(std::size_t pass, double milliseconds) {
  PassMilliseconds frame{};
  frame[pass] = milliseconds;
  return frame;
}

SentFrame sent(std::size_t pass, double milliseconds, std::uint64_t draw_calls, std::uint64_t triangles = 0) {
  SentFrame frame;
  frame.ms = one_pass(pass, milliseconds);
  frame.draw_calls = draw_calls;
  frame.triangles[pass] = triangles;
  return frame;
}
}  // namespace

TEST_CASE("a run of frames is the mean of the frames between two readings of the totals") {
  FrameCostTotals totals;
  add_gpu_frame(totals, one_pass(kShadows, 100.0));  // before the run
  add_cpu_frame(totals, sent(kSurfaces, 50.0, 1000));
  const FrameCostTotals before = totals;
  add_gpu_frame(totals, one_pass(kShadows, 2.0));
  add_gpu_frame(totals, one_pass(kShadows, 4.0));
  add_cpu_frame(totals, sent(kSurfaces, 1.0, 10));
  add_cpu_frame(totals, sent(kSurfaces, 3.0, 30));
  const FrameCost run = mean_frame(before, totals);
  CHECK(run.measured);
  CHECK(run.gpu_ms[kShadows] == doctest::Approx(3.0));
  CHECK(run.cpu_ms[kSurfaces] == doctest::Approx(2.0));
  CHECK(run.draw_calls == doctest::Approx(20.0));
  CHECK(sum_of(run.gpu_ms) == doctest::Approx(3.0));
}

TEST_CASE("a run the card answered for no frame of is not measured, though the program's time is") {
  FrameCostTotals totals;
  const FrameCostTotals before = totals;
  add_cpu_frame(totals, sent(kSurfaces, 2.0, 7));
  const FrameCost run = mean_frame(before, totals);
  CHECK_FALSE(run.measured);
  CHECK(sum_of(run.gpu_ms) == doctest::Approx(0.0));
  CHECK(run.cpu_ms[kSurfaces] == doctest::Approx(2.0));
  CHECK(run.draw_calls == doctest::Approx(7.0));
}

TEST_CASE("the triangles of a run are the mean each pass drew a frame") {
  FrameCostTotals totals;
  add_cpu_frame(totals, sent(kShadows, 1.0, 1, 900));  // before the run
  const FrameCostTotals before = totals;
  add_cpu_frame(totals, sent(kShadows, 1.0, 1, 100));
  add_cpu_frame(totals, sent(kShadows, 1.0, 1, 300));
  add_cpu_frame(totals, sent(kSurfaces, 1.0, 1, 600));
  const FrameCost run = mean_frame(before, totals);
  CHECK(run.triangles[kShadows] == doctest::Approx(400.0 / 3.0));
  CHECK(run.triangles[kSurfaces] == doctest::Approx(200.0));
  CHECK(sum_of(run.triangles) == doctest::Approx(1000.0 / 3.0));
}

TEST_CASE("a frame at sixty a second has a sixtieth of a second") {
  CHECK(kSixtyFramesMilliseconds * 60.0 == doctest::Approx(1000.0));
}

TEST_CASE("a frame's rate is set by the slower of the card and the program") {
  FrameCost frame;
  frame.measured = true;
  frame.gpu_ms[kShadows] = 10.0;
  frame.gpu_ms[kSurfaces] = 10.0;
  frame.cpu_ms[kSurfaces] = 5.0;
  CHECK(frames_per_second(frame) == doctest::Approx(50.0));
  frame.cpu_ms[kSurfaces] = 40.0;
  CHECK(frames_per_second(frame) == doctest::Approx(25.0));
}

TEST_CASE("a frame not measured has no rate") {
  FrameCost frame;
  frame.gpu_ms[kSurfaces] = 10.0;
  CHECK(frames_per_second(frame) == 0.0);
  frame.measured = true;
  frame.gpu_ms[kSurfaces] = 0.0;
  CHECK(frames_per_second(frame) == 0.0);
}
