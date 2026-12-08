#pragma once

// Low fog and haze over the sky (shaders/sky.hpp's skyThroughAir): the sky behind them is fogged
// as a surface infinitely far off would be, so thick low fog fades into the horizon instead of
// standing out against it. Lit as the lit shader lights the air (shaders/lit_air.hpp's airAround):
// by the sky's light averaged over every side, and the sun. That light is worked out here, as the
// lit shader works it out, so fogged sky and fogged ground meet without a seam. No window and no
// graphics card needed, so it can be tested.

#include <optional>

#include "core/math.hpp"
#include "render/sky_harmonics.hpp"

namespace redgem::render_math {

// A grain of fog takes the sun as a white surface does on average over all its sides.
inline constexpr float kAirSunAround = 0.25f;  // AIR_SUN_AROUND

// The sky the lit shader takes its light from all around: a picture's (or the air's) harmonics
// times its intensity, or else the gradient of top, horizon and ground.
struct SkyAround {
  std::optional<SkyHarmonics> harmonics;
  float intensity = 1.0f;
  Vec3 top;
  Vec3 horizon;
  Vec3 ground;
};

// The sky's light averaged over six sides (up, down and the four level ones): skyAllAround.
Vec3 mean_sky_light(const SkyAround& sky);
// The light the air throws toward the eye from all around it, before its tint: airAround.
Vec3 air_light(const SkyAround& sky, float ambient, Vec3 sun_color);

}  // namespace redgem::render_math
