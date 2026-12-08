#include "render/auto_exposure.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace redgem {
namespace {

template <typename Value>
void take(const std::optional<Value>& override_value, Value& out) {
  if (override_value) out = *override_value;
}

// Whether the scene got brighter than the exposure is adapted to.
bool brightening(float current, float target) { return target > current; }

// EV over middle grey of a measured log2 luminance; a broken measure (endless, not a number) is
// middle grey.
float ev_of(float log2_luminance) {
  return std::isfinite(log2_luminance) ? log2_luminance - render_math::kMiddleGreyLog2 : 0.0f;
}

}  // namespace

AutoExposure with_overrides(AutoExposure settings, const AutoExposureOverrides& overrides) {
  take(overrides.enabled, settings.enabled);
  take(overrides.min_ev, settings.min_ev);
  take(overrides.max_ev, settings.max_ev);
  take(overrides.speed_up, settings.speed_up);
  take(overrides.speed_down, settings.speed_down);
  take(overrides.compensation, settings.compensation);
  settings.max_ev = std::max(settings.max_ev, settings.min_ev);
  return settings;
}

namespace render_math {

namespace {

constexpr float kHalf = 0.5f;

int bin_of(float log2_luminance) {
  const auto bin = static_cast<int>(std::floor((log2_luminance - kHighlightBinLow) / kHighlightBinWidth));
  return std::clamp(bin, 0, kHighlightBins - 1);
}

float bin_middle(int bin) { return kHighlightBinLow + (static_cast<float>(bin) + kHalf) * kHighlightBinWidth; }

using Bins = std::array<float, kHighlightBins>;

// The cells' weights (or counts: `weighted` off) in their bins.
Bins binned(const std::vector<float>& cells, int side, bool weighted) {
  Bins bins{};
  for (std::size_t at = 0; at < cells.size(); ++at) {
    const auto x = static_cast<int>(at % static_cast<std::size_t>(side));
    const auto y = static_cast<int>(at / static_cast<std::size_t>(side));
    bins[static_cast<std::size_t>(bin_of(cells[at]))] += weighted ? cell_weight(x, y, side) : 1.0f;
  }
  return bins;
}

// The first bin (from the darkest; from the brightest with `down`) by which `share` of the total
// is reached.
int bin_reaching(const Bins& bins, float share, bool down) {
  float total = 0.0f;
  for (const float in_bin : bins) total += in_bin;
  float seen = 0.0f;
  for (int step = 0; step < kHighlightBins; ++step) {
    const int bin = down ? kHighlightBins - 1 - step : step;
    seen += bins[static_cast<std::size_t>(bin)];
    if (seen >= total * share) return bin;
  }
  return down ? 0 : kHighlightBins - 1;
}

// The weighted mean of the cells whose bins lie from `low` to `high`.
float clipped_mean(const std::vector<float>& cells, int side, int low, int high) {
  float sum = 0.0f;
  float weight = 0.0f;
  for (std::size_t at = 0; at < cells.size(); ++at) {
    const int bin = bin_of(cells[at]);
    if (bin < low || bin > high) continue;
    const float w = cell_weight(static_cast<int>(at % static_cast<std::size_t>(side)),
                                static_cast<int>(at / static_cast<std::size_t>(side)), side);
    sum += cells[at] * w;
    weight += w;
  }
  return weight > 0.0f ? sum / weight : kMiddleGreyLog2;
}

}  // namespace

float cell_weight(int x, int y, int side) {
  const float span = static_cast<float>(side);
  const float dx = (static_cast<float>(x) + kHalf) / span - kHalf;
  const float dy = (static_cast<float>(y) + kHalf) / span - kHalf;
  const float reach = std::sqrt(dx * dx + dy * dy) / std::sqrt(kHalf);  // 1 at a corner
  const float bell = std::exp(-kHalf * reach * reach / (kMeteringSpread * kMeteringSpread));
  return kEdgeWeight + (1.0f - kEdgeWeight) * bell;
}

Metered metered_cells(const std::vector<float>& cells, int side) {
  const Bins weights = binned(cells, side, true);
  const int low = bin_reaching(weights, kDarkClip, false);
  const int high = bin_reaching(weights, kBrightClip, true);
  const Bins counts = binned(cells, side, false);
  return {clipped_mean(cells, side, low, std::max(high, low)), bin_middle(bin_reaching(counts, kHighlightShare, true))};
}

float target_ev(const Metered& metered, const AutoExposure& settings) {
  const float mean = ev_of(metered.mean_log2);
  // (A broken measure of the highlights leaves the mean alone.)
  const float past_room =
      std::isfinite(metered.bright_log2) ? ev_of(metered.bright_log2) - kHighlightRoom - mean : 0.0f;
  const float ev = mean + kHighlightGuard * std::max(past_room, 0.0f);
  return std::clamp(ev, settings.min_ev, std::max(settings.max_ev, settings.min_ev));
}

float adapted_ev(float current, float target, const AutoExposure& settings, float seconds) {
  const float step = std::clamp(seconds, 0.0f, kLongestAdaptStep);
  const float speed = brightening(current, target) ? settings.speed_up : settings.speed_down;
  const float closed = 1.0f - std::exp(-std::max(speed, 0.0f) * step);
  return current + (target - current) * closed;
}

float exposure_scale(float ev, float compensation) { return std::exp2(compensation - ev); }

bool starts_anew(const ExposureHistory& history, std::uint64_t viewer, std::uint64_t scene) {
  return !history.adapted || history.viewer != viewer || history.scene != scene;
}

float adapt_seconds(const ExposureHistory& history, double now) {
  return std::clamp(static_cast<float>(now - history.time), 0.0f, kLongestAdaptStep);
}

}  // namespace render_math
}  // namespace redgem
