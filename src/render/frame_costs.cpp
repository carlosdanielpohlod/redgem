#include "render/frame_costs.hpp"

#include <algorithm>
#include <numeric>

namespace redgem {
namespace {

constexpr std::array<std::string_view, kGpuPassCount> kPassNames{"prepare",   "shadows",     "reflection", "surfaces",
                                                                 "motion",    "see-through", "particles",  "temporal",
                                                                 "occlusion", "post"};

std::size_t index_of(GpuPass pass) { return static_cast<std::size_t>(pass); }

// The mean of each pass over `frames` frames, from the totals before and after them.
PassMilliseconds mean_passes(const PassMilliseconds& from, const PassMilliseconds& to, std::uint64_t frames) {
  PassMilliseconds mean{};
  if (frames == 0) return mean;
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass)
    mean[pass] = (to[pass] - from[pass]) / static_cast<double>(frames);
  return mean;
}

// The mean count of each pass over `frames` frames, as mean_passes.
PassMeans mean_counts(const PassTriangles& from, const PassTriangles& to, std::uint64_t frames) {
  PassMeans mean{};
  if (frames == 0) return mean;
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass)
    mean[pass] = static_cast<double>(to[pass] - from[pass]) / static_cast<double>(frames);
  return mean;
}

void add_to(PassMilliseconds& total, const PassMilliseconds& frame) {
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass) total[pass] += frame[pass];
}

}  // namespace

std::string_view gpu_pass_name(GpuPass pass) {
  const std::size_t index = index_of(pass);
  return index < kPassNames.size() ? kPassNames[index] : std::string_view{};
}

double gpu_milliseconds(std::uint64_t nanoseconds) {
  return static_cast<double>(nanoseconds) / kNanosecondsPerMillisecond;
}

void add_gpu_frame(FrameCostTotals& totals, const PassMilliseconds& frame) {
  add_to(totals.gpu_ms, frame);
  ++totals.gpu_frames;
}

void add_cpu_frame(FrameCostTotals& totals, const SentFrame& frame) {
  add_to(totals.cpu_ms, frame.ms);
  totals.draw_calls += frame.draw_calls;
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass) totals.triangles[pass] += frame.triangles[pass];
  ++totals.cpu_frames;
}

FrameCost mean_frame(const FrameCostTotals& from, const FrameCostTotals& to) {
  const std::uint64_t gpu_frames = to.gpu_frames - from.gpu_frames;
  const std::uint64_t cpu_frames = to.cpu_frames - from.cpu_frames;
  FrameCost cost;
  cost.measured = gpu_frames > 0;
  cost.gpu_ms = mean_passes(from.gpu_ms, to.gpu_ms, gpu_frames);
  cost.cpu_ms = mean_passes(from.cpu_ms, to.cpu_ms, cpu_frames);
  cost.triangles = mean_counts(from.triangles, to.triangles, cpu_frames);
  if (cpu_frames > 0)
    cost.draw_calls = static_cast<double>(to.draw_calls - from.draw_calls) / static_cast<double>(cpu_frames);
  return cost;
}

double sum_of(const PassMilliseconds& passes) { return std::accumulate(passes.begin(), passes.end(), 0.0); }

double frames_per_second(const FrameCost& frame) {
  const double slowest = std::max(sum_of(frame.gpu_ms), sum_of(frame.cpu_ms));
  if (!frame.measured || slowest <= 0.0) return 0.0;
  constexpr double kSecond = 1000.0;  // in milliseconds
  return kSecond / slowest;
}

}  // namespace redgem
