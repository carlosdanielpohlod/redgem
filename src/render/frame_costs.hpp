#pragma once

// What a frame cost, pass by pass: the graphics card's time on each (from timer queries), the time
// the program spent sending each to it, and how many draw calls it made. Totals since timing began,
// so that whoever reads them can average any run of frames: what `redgem shot` says of its last
// frames, and the statistics overlay of the last one.
// No graphics card needed here, so it can be tested.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace redgem {

// The passes of a frame, in the order they are drawn: the frame's texels and lights, the shadow
// maps, the reflection probe's face, the lit surfaces (sky, opaque and cut-out objects, terrain,
// decals), the motion vectors for temporal smoothing, the see-through ones (water among them), the
// particles and what is drawn last (the view model, resolving the samples), then temporal
// smoothing, ambient occlusion and the rest of post-processing.
enum class GpuPass {
  Prepare,
  Shadows,
  Reflection,
  Surfaces,
  Motion,
  SeeThrough,
  Particles,
  Temporal,
  Occlusion,
  Post,
  Count
};
inline constexpr std::size_t kGpuPassCount = static_cast<std::size_t>(GpuPass::Count);
inline constexpr double kNanosecondsPerMillisecond = 1.0e6;
// A frame at 60 frames a second.
inline constexpr double kSixtyFramesMilliseconds = 1000.0 / 60.0;

std::string_view gpu_pass_name(GpuPass pass);
double gpu_milliseconds(std::uint64_t nanoseconds);

using PassMilliseconds = std::array<double, kGpuPassCount>;

// Everything measured since timing began.
struct FrameCostTotals {
  std::uint64_t gpu_frames = 0;  // frames the card answered for (some frames behind the program)
  PassMilliseconds gpu_ms{};
  std::uint64_t cpu_frames = 0;
  PassMilliseconds cpu_ms{};
  std::uint64_t draw_calls = 0;
};

// The mean frame of a run of frames; measured is false when the run has none the card answered.
struct FrameCost {
  bool measured = false;
  PassMilliseconds gpu_ms{};
  PassMilliseconds cpu_ms{};
  double draw_calls = 0.0;
};

void add_gpu_frame(FrameCostTotals& totals, const PassMilliseconds& frame);
void add_cpu_frame(FrameCostTotals& totals, const PassMilliseconds& frame, std::uint64_t draw_calls);
// The mean frame between two readings of the totals, `from` the earlier.
FrameCost mean_frame(const FrameCostTotals& from, const FrameCostTotals& to);
double sum_of(const PassMilliseconds& passes);

}  // namespace redgem
