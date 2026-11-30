#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "app/profile_overlay.hpp"
#include "script/script_profile.hpp"

using namespace redgem;

namespace {
constexpr std::size_t kFrameLines = 2 + kProfilePhaseCount;  // FPS, frame time, then each phase
constexpr std::size_t kFrameCostLines = 3;
constexpr std::size_t kTimedPasses =
    2;  // shadows and post, of the test's frame  // the card's whole frame, the program's time, the draw calls

ProfileSummary summary() {
  ProfileSummary stats;
  stats.frames_per_second = 60.0;
  stats.mean.has_interval = true;
  stats.mean.frame_ms = 16.5;
  return stats;
}
}  // namespace

TEST_CASE("the overlay shows only the frame's phases when nothing else was measured") {
  const std::vector<std::string> lines = profile_overlay_lines(summary(), {});
  REQUIRE(lines.size() == kFrameLines);
  CHECK(lines[0] == "FPS: 60.00");
  CHECK(lines[1] == "Frame: 16.50 ms (wall time)");
}

TEST_CASE("the graphics card's frame and passes follow the phases once it measured them") {
  ProfileOverlayExtras extras;
  extras.gpu.last.gpu_ms[static_cast<std::size_t>(GpuPass::Shadows)] = 3.5;
  extras.gpu.last.gpu_ms[static_cast<std::size_t>(GpuPass::Post)] = 1.0;
  extras.gpu.last.cpu_ms[static_cast<std::size_t>(GpuPass::Surfaces)] = 0.25;
  extras.gpu.last.draw_calls = 42.0;
  CHECK(profile_overlay_lines(summary(), extras).size() == kFrameLines);  // not measured yet
  extras.gpu.measured = true;
  const std::vector<std::string> lines = profile_overlay_lines(summary(), extras);
  // (Only the passes that took any time: the others were not drawn.)
  REQUIRE(lines.size() == kFrameLines + kTimedPasses + kFrameCostLines);
  CHECK(lines[kFrameLines] == "GPU frame: 4.50 ms");
  CHECK(lines[kFrameLines + 1] == "GPU shadows: 3.50 ms");
  CHECK(lines[kFrameLines + 2] == "GPU post: 1.00 ms");
  CHECK(lines[kFrameLines + 3] == "CPU sending the passes: 0.25 ms");
  CHECK(lines[kFrameLines + 4] == "Mesh draws: 42");
}

TEST_CASE("the scripts' busiest methods close the overlay, at most the overlay's rows of them") {
  ScriptProfile scripts;
  ProfileOverlayExtras extras;
  extras.scripts = &scripts;
  CHECK(profile_overlay_lines(summary(), extras).size() == kFrameLines);  // no samples yet
  for (int i = 0; i < 8; ++i) scripts.record({"Game#update", "Method#n" + std::to_string(i)});
  scripts.record({"Game#update", "Method#n0"});
  const std::vector<std::string> lines = profile_overlay_lines(summary(), extras);
  REQUIRE(lines.size() == kFrameLines + 1 + kOverlayScriptRows);
  CHECK(lines[kFrameLines] == "Scripts (9 samples):");
  CHECK(lines[kFrameLines + 1] == "Method#n0 22.2% self, 22.2% total");
}

TEST_CASE("the graphics card's memory follows its passes, when the driver tells it") {
  ProfileOverlayExtras extras;
  extras.card_memory = "graphics memory: 4210 of 6141 MB used";
  const std::vector<std::string> lines = profile_overlay_lines(summary(), extras);
  REQUIRE(lines.size() == kFrameLines + 1);
  CHECK(lines[kFrameLines] == extras.card_memory);
}
