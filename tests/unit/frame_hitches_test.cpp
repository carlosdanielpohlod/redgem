// How smooth a run of frames was: its mean, 99th percentile and worst frame, and its stalls with
// what likely caused each.
#include <doctest/doctest.h>

#include <vector>

#include "render/frame_hitches.hpp"

using namespace redgem;

namespace {

constexpr double kSmooth = 10.0;  // ms
constexpr double kStalled = 45.0;

std::vector<TimedFrame> smooth_run(int count) {
  std::vector<TimedFrame> frames;
  for (int step = 1; step <= count; ++step) frames.push_back({step, kSmooth, {}});
  return frames;
}

FrameEvents with(FrameEvent event, int count = 1) {
  FrameEvents events{};
  events[static_cast<std::size_t>(event)] = count;
  return events;
}

}  // namespace

TEST_CASE("no frames: nothing to tell") {
  const HitchReport report = hitch_report({});
  CHECK(report.frames == 0);
  CHECK(report.mean_ms == 0.0);
  CHECK(report.stalls.empty());
}

TEST_CASE("a smooth run has no stalls, and its percentile and worst are its mean") {
  const HitchReport report = hitch_report(smooth_run(100));
  CHECK(report.frames == 100);
  CHECK(report.mean_ms == doctest::Approx(kSmooth));
  CHECK(report.p99_ms == doctest::Approx(kSmooth));
  CHECK(report.max_ms == doctest::Approx(kSmooth));
  CHECK(report.stalls.empty());
}

TEST_CASE("a frame over twice the mean is a stall, told with its likeliest cause") {
  std::vector<TimedFrame> frames = smooth_run(100);
  frames[10] = {11, kStalled, with(FrameEvent::TextureUpload, 3)};
  frames[50].ms = kStalled;                 // nothing counted: cause unknown
  frames[50].step_ms = kStalled - kSmooth;  // (the game's step took it)
  FrameEvents both = with(FrameEvent::MeshUpload);
  both[static_cast<std::size_t>(FrameEvent::ShaderCompile)] = 1;
  frames[80] = {81, kStalled, both};
  const HitchReport report = hitch_report(frames);
  REQUIRE(report.stalls.size() == 3);
  CHECK(report.stalls[0].step == 11);
  CHECK(report.stalls[0].cause == FrameEvent::TextureUpload);
  CHECK_FALSE(report.stalls[1].cause);
  CHECK(report.stalls[1].step_ms == doctest::Approx(kStalled - kSmooth));
  CHECK(report.stalls[2].cause == FrameEvent::ShaderCompile);  // a compile outweighs an upload
  CHECK(report.max_ms == doctest::Approx(kStalled));
  CHECK(report.p99_ms == doctest::Approx(kStalled));
  const StallTally tally = tally_stalls(report.stalls);
  CHECK(tally.by_cause[static_cast<std::size_t>(FrameEvent::TextureUpload)] == 1);
  CHECK(tally.by_cause[static_cast<std::size_t>(FrameEvent::ShaderCompile)] == 1);
  CHECK(tally.by_cause[static_cast<std::size_t>(FrameEvent::MeshUpload)] == 0);
  CHECK(tally.unknown == 1);
}

TEST_CASE("a stall's cause may be in the frames the card was behind by") {
  std::vector<TimedFrame> frames = smooth_run(100);
  frames[20].events = with(FrameEvent::ShaderCompile);
  frames[22].ms = kStalled;  // two frames later: the card was still on frame 20's work
  CHECK_FALSE(hitch_report(frames).stalls.front().cause);
  CHECK(hitch_report(frames, 2).stalls.front().cause == FrameEvent::ShaderCompile);
  CHECK_FALSE(hitch_report(frames, 1).stalls.front().cause);
  frames[0].ms = kStalled;  // (the first frame has none before it)
  CHECK_FALSE(hitch_report(frames, 2).stalls.front().cause);
}

TEST_CASE("the percentile is the nearest rank") {
  CHECK(percentile({}, kWorstFramesShare) == 0.0);
  CHECK(percentile({3.0, 1.0, 2.0}, 0.5) == doctest::Approx(2.0));
  CHECK(percentile({5.0}, kWorstFramesShare) == doctest::Approx(5.0));
}

TEST_CASE("events are counted a frame at a time, and named") {
  collect_frame_events(false);
  count_frame_event(FrameEvent::ShaderCompile);
  CHECK(take_frame_events() == FrameEvents{});  // nobody collects: nothing is counted
  collect_frame_events(true);
  count_frame_event(FrameEvent::ShaderCompile);
  count_frame_event(FrameEvent::Streaming);
  count_frame_event(FrameEvent::Streaming);
  const FrameEvents events = take_frame_events();
  CHECK(events[static_cast<std::size_t>(FrameEvent::ShaderCompile)] == 1);
  CHECK(events[static_cast<std::size_t>(FrameEvent::Streaming)] == 2);
  CHECK(take_frame_events() == FrameEvents{});
  collect_frame_events(false);
  CHECK(frame_event_name(FrameEvent::MeshUpload) == "mesh upload");
  CHECK_FALSE(likeliest_cause(FrameEvents{}));
}
