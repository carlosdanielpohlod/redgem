#pragma once

// Colors as people pick them and as light adds up. A color picker, "#rrggbb" and a script show a
// channel as sRGB, from 0 to 255; the engine keeps it linear, from 0 to 1 (brighter for lights).

#include <cmath>

#include "scene/scene_config.hpp"

namespace redgem {

inline constexpr float kMaxColorChannel = static_cast<float>(config::kMaxColorByte);  // as a picker shows it

// The sRGB curve (as shaders/srgb_decode.hpp has it): straight near black, a 2.4 power above.
inline constexpr float kSrgbStraightBelow = 0.04045f;      // shown values under this are on the straight part
inline constexpr float kLinearStraightBelow = 0.0031308f;  // and the linear ones they become
inline constexpr float kSrgbStraightSlope = 12.92f;
inline constexpr float kSrgbOffset = 0.055f;
inline constexpr float kSrgbScale = 1.055f;
inline constexpr float kSrgbPower = 2.4f;

// A channel as a picker shows it (0 to 1) in linear light, and back.
inline float linear_from_srgb(float shown) {
  if (shown < kSrgbStraightBelow) return shown / kSrgbStraightSlope;
  return std::pow((shown + kSrgbOffset) / kSrgbScale, kSrgbPower);
}
inline float srgb_from_linear(float linear) {
  if (linear < kLinearStraightBelow) return linear * kSrgbStraightSlope;
  return kSrgbScale * std::pow(linear, 1.0f / kSrgbPower) - kSrgbOffset;
}

}  // namespace redgem
