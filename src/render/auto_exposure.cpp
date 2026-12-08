#include "render/auto_exposure.hpp"

#include <algorithm>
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
