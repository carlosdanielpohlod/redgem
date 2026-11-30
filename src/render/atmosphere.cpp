#include "render/atmosphere.hpp"

#include <algorithm>
#include <cmath>

namespace redgem::render_math {
namespace {

constexpr int kTransmittanceSteps = 64;  // steps along a ray to the top of the air
// How far the sun may move (radians) before the sky's light is worked out again: about the sun's
// own width.
constexpr float kSunMoved = 0.01f;
constexpr float kLowestEye = 1.0f;     // meters: an eye on the ground still sees its horizon
constexpr float kTintChanged = 0.02f;  // a share of the sun's color
constexpr float kSettingChanged = 1e-4f;
constexpr float kEyeMoved = 0.1f;  // km up or down: the sky seen from there has changed
// Rec. 709's weights of red, green and blue in the brightness the eye sees.
constexpr Vec3 kLuminanceWeights{0.2126f, 0.7152f, 0.0722f};
constexpr Vec3 kWhite{1.0f, 1.0f, 1.0f};
// The rows of a sky picture averaged for its colors: the top tenth (straight up) and the twentieth
// just over the horizon (its middle row is the horizon).
constexpr float kZenithRows = 0.1f;
constexpr float kHorizonRows = 0.05f;

Vec3 exp_of(Vec3 v) { return {std::exp(v.x), std::exp(v.y), std::exp(v.z)}; }

float ozone_share(const Atmosphere& air, float height) {
  return std::max(0.0f, 1.0f - std::fabs(height - air.ozone_middle) / air.ozone_half_width);
}

// Whether a ray from `radius` (km from the planet's middle) going `cos_zenith` up meets the ground.
bool meets_ground(const Atmosphere& air, float radius, float cos_zenith) {
  const float grazing = air.bottom_radius / radius;
  return cos_zenith < 0.0f && cos_zenith * cos_zenith > 1.0f - grazing * grazing;
}

// How far (km) a ray from `radius` going `cos_zenith` up has to go to leave the air.
float distance_to_top(const Atmosphere& air, float radius, float cos_zenith) {
  const float under_root = radius * radius * (cos_zenith * cos_zenith - 1.0f) + air.top_radius * air.top_radius;
  return std::max(0.0f, -radius * cos_zenith + std::sqrt(std::max(under_root, 0.0f)));
}

// The mean color of the rows from `first` (a share of the picture's height) for `share` of it.
Vec3 mean_of_rows(const FloatImage& sky, float first, float share) {
  const auto top = static_cast<std::uint32_t>(first * static_cast<float>(sky.height));
  const auto rows = std::max(1u, static_cast<std::uint32_t>(share * static_cast<float>(sky.height)));
  Vec3 sum{};
  for (std::uint32_t y = top; y < std::min(top + rows, sky.height); ++y) {
    for (std::uint32_t x = 0; x < sky.width; ++x) sum = sum + sky.at(x, y);
  }
  const auto count =
      static_cast<float>(std::max(1u, std::min(rows, sky.height - std::min(top, sky.height)) * sky.width));
  return sum / count;
}

bool sun_moved(const SkyLightKey& made, const SkyLightKey& now) {
  return dot(normalize(made.to_sun), normalize(now.to_sun)) < std::cos(kSunMoved);
}

bool air_changed(const SkyLightKey& made, const SkyLightKey& now) {
  return !approx_equal(made.haze, now.haze, kSettingChanged) ||
         !approx_equal(made.clouds, now.clouds, kSettingChanged) ||
         !approx_equal(made.cloud_height, now.cloud_height, kSettingChanged) ||
         !approx_equal(made.ground, now.ground, kSettingChanged) ||
         !approx_equal(made.eye_height, now.eye_height, kEyeMoved);
}

}  // namespace

Atmosphere earth_atmosphere(float haze) {
  Atmosphere air;
  const float aerosols = std::max(haze, 0.0f);
  air.mie_scattering *= aerosols;
  air.mie_absorption *= aerosols;
  return air;
}

Vec3 extinction_at(const Atmosphere& air, float height) {
  const float rayleigh = std::exp(-std::max(height, 0.0f) / air.rayleigh_height);
  const float mie = std::exp(-std::max(height, 0.0f) / air.mie_height);
  const float aerosols = (air.mie_scattering + air.mie_absorption) * mie;
  return air.rayleigh_scattering * rayleigh + Vec3{aerosols, aerosols, aerosols} +
         air.ozone_absorption * ozone_share(air, height);
}

Vec3 transmittance_from_above(const Atmosphere& air, float height, float cos_zenith) {
  const float radius = air.bottom_radius + std::max(height, 0.0f);
  const float mu = std::clamp(cos_zenith, -1.0f, 1.0f);
  if (meets_ground(air, radius, mu)) return {};
  const float length_km = distance_to_top(air, radius, mu);
  const float step = length_km / static_cast<float>(kTransmittanceSteps);
  const float across = std::sqrt(std::max(1.0f - mu * mu, 0.0f));
  Vec3 depth{};
  for (int i = 0; i < kTransmittanceSteps; ++i) {
    const float t = (static_cast<float>(i) + kHalf) * step;
    const float at = std::hypot(across * t, radius + mu * t) - air.bottom_radius;
    depth = depth + extinction_at(air, at) * step;
  }
  return exp_of(-depth);
}

float height_in_air(float world_meters) { return std::max(world_meters, kLowestEye) / kMetersPerKilometer; }

Vec3 sunlight_through_air(const Atmosphere& air, Vec3 sun_color, Vec3 to_sun, float eye_height) {
  const Vec3 up = normalize(to_sun);
  return hadamard(sun_color, transmittance_from_above(air, height_in_air(eye_height), up.y));
}

float luminance(Vec3 color) { return dot(color, kLuminanceWeights); }

Vec3 tint_of(Vec3 color) {
  const float brightness = luminance(color);
  return brightness > kEpsilon ? color / brightness : kWhite;
}

bool sky_light_stale(const SkyLightKey& made, const SkyLightKey& now) {
  return sun_moved(made, now) || !approx_equal(made.sun_tint, now.sun_tint, kTintChanged) || air_changed(made, now);
}

SkyGradient sky_gradient_of(const FloatImage& sky) {
  if (sky.empty()) return {};
  return {mean_of_rows(sky, 0.0f, kZenithRows), mean_of_rows(sky, kHalf - kHorizonRows, kHorizonRows)};
}

}  // namespace redgem::render_math
