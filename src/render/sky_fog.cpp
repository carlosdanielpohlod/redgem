#include "render/sky_fog.hpp"

#include <algorithm>
#include <array>

namespace redgem::render_math {
namespace {

constexpr float kSides = 6.0f;
constexpr float kHalf = 0.5f;
constexpr float kLevelSides = 4.0f;  // east, west, north and south
constexpr std::array<Vec3, 6> kAround{Vec3{0.0f, 1.0f, 0.0f},  Vec3{0.0f, -1.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f},
                                      Vec3{-1.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, 1.0f},  Vec3{0.0f, 0.0f, -1.0f}};

Vec3 non_negative(Vec3 v) { return {std::max(v.x, 0.0f), std::max(v.y, 0.0f), std::max(v.z, 0.0f)}; }

// The gradient sky's six sides, as the lit shader's sky() has them: the top overhead, the ground
// below, and halfway between the ground and the horizon level.
Vec3 mean_gradient(const SkyAround& sky) {
  const Vec3 level = (sky.ground + sky.horizon) * kHalf;
  return (sky.top + sky.ground + level * kLevelSides) * (1.0f / kSides);
}

}  // namespace

Vec3 mean_sky_light(const SkyAround& sky) {
  if (!sky.harmonics) return mean_gradient(sky);
  Vec3 total;
  for (const Vec3& side : kAround) total = total + non_negative(irradiance_toward(*sky.harmonics, side));
  return total * (sky.intensity / kSides);
}

Vec3 air_light(const SkyAround& sky, float ambient, Vec3 sun_color) {
  return mean_sky_light(sky) * ambient + sun_color * kAirSunAround;
}

}  // namespace redgem::render_math
