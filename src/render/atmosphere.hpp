#pragma once

// The air around a planet, as light crosses it: molecules that scatter blue more than red
// (Rayleigh), aerosols that scatter all colors alike and mostly forward (Mie, the haze), and ozone
// that absorbs some orange. The renderer draws the sky, the haze on far things and the sun's color
// from it (see shaders/atmosphere.hpp, which takes these numbers as uniforms). What is worked out
// here, without a graphics card, is what the CPU needs: the sun's light once it has crossed the
// air, when to work the sky's light out again, and the sky's colors for what still takes a
// gradient. Lengths are in kilometers, as the shaders have them; the world's meters are turned
// into them where they meet.

#include "core/float_image.hpp"
#include "core/math.hpp"

namespace redgem::render_math {

inline constexpr float kMetersPerKilometer = 1000.0f;

// The tables' sizes (texels), as shaders/atmosphere.hpp lays them.
inline constexpr int kTransmittanceWidth = 256;
inline constexpr int kTransmittanceHeight = 64;
inline constexpr int kMultipleSide = 32;
inline constexpr int kSkyViewWidth = 192;
inline constexpr int kSkyViewHeight = 108;
inline constexpr int kAerialSide = 32;           // texels across a slice (the shaders' AERIAL_SIDE)
inline constexpr int kAerialSlices = 32;         // slices of distance, side by side (AERIAL_SLICES)
inline constexpr float kAerialFarthest = 64.0f;  // km: the last slice
// The air's sky as a picture, read back to work its light out (sky_light.hpp).
inline constexpr int kAirPictureWidth = 256;
inline constexpr int kAirPictureHeight = 128;
// How fast the wind moves the clouds (meters a second), and which way.
inline constexpr float kCloudDriftSpeed = 6.0f;
inline constexpr Vec3 kCloudDriftWay{0.8f, 0.0f, 0.6f};

// The Earth's air on a clear day (km, and per km at the ground).
inline constexpr float kEarthRadius = 6360.0f;   // the ground, at the world's height 0
inline constexpr float kAirTopRadius = 6460.0f;  // where the air ends
inline constexpr Vec3 kRayleighScattering{5.802e-3f, 13.558e-3f, 33.1e-3f};
inline constexpr float kRayleighHeight = 8.0f;  // km over which molecules thin by e
inline constexpr float kMieScattering = 3.996e-3f;
inline constexpr float kMieAbsorption = 0.444e-3f;
inline constexpr float kMieHeight = 1.2f;                                 // km over which aerosols thin by e
inline constexpr float kMieAnisotropy = 0.8f;                             // how much aerosols throw light forward
inline constexpr Vec3 kOzoneAbsorption{0.650e-3f, 1.881e-3f, 0.085e-3f};  // at its thickest
inline constexpr float kOzoneMiddle = 25.0f;                              // km: the ozone layer's thickest
inline constexpr float kOzoneHalfWidth = 15.0f;                           // km: it thins to none this far either side

struct Atmosphere {
  float bottom_radius = kEarthRadius;
  float top_radius = kAirTopRadius;
  Vec3 rayleigh_scattering = kRayleighScattering;
  float rayleigh_height = kRayleighHeight;
  float mie_scattering = kMieScattering;
  float mie_absorption = kMieAbsorption;
  float mie_height = kMieHeight;
  float mie_anisotropy = kMieAnisotropy;  // 0: all ways alike
  Vec3 ozone_absorption = kOzoneAbsorption;
  float ozone_middle = kOzoneMiddle;
  float ozone_half_width = kOzoneHalfWidth;
};

// The Earth's air on a clear day, with `haze` times its aerosols (1: a clear day; more: hazier,
// whiter skies and thicker air far away).
Atmosphere earth_atmosphere(float haze);

// How much the air takes out of each color of the light along a ray, at a height above the ground
// (km), per km.
Vec3 extinction_at(const Atmosphere& air, float height);

// What reaches a point `height` km above the ground of the light coming down from a direction
// `cos_zenith` from straight up (1: straight down from above), color by color: 1 lets it all
// through; nothing comes from under the horizon the ground hides.
Vec3 transmittance_from_above(const Atmosphere& air, float height, float cos_zenith);

// The world's height (meters) as the atmosphere's (km above its ground): never under a meter over it,
// so that an eye on the ground still has a horizon.
float height_in_air(float world_meters);

// The sun's light where the eye is (at `eye_height` meters), for a sun of `sun_color` coming from
// `to_sun` (a direction up toward it) above the air.
Vec3 sunlight_through_air(const Atmosphere& air, Vec3 sun_color, Vec3 to_sun, float eye_height);

// The one brightness of a color, as the eye weighs its three (Rec. 709).
float luminance(Vec3 color);

// What the sky's light was last worked out for: when the sun has moved or changed color enough,
// or the air or the clouds changed, it is worked out again.
struct SkyLightKey {
  Vec3 to_sun{};
  Vec3 sun_tint{};  // the sun's color over its luminance
  float haze = 0.0f;
  float clouds = 0.0f;
  float cloud_height = 0.0f;
  Vec3 ground{};
  float eye_height = 0.0f;  // km
};
bool sky_light_stale(const SkyLightKey& made, const SkyLightKey& now);

// The color of a light over its luminance (white for a light of none).
Vec3 tint_of(Vec3 color);

// The sky's colors for what still takes a gradient (particles, the light before the sky's is
// worked out): straight up, and around the horizon, from a picture of the sky laid as
// sky_directions.hpp says.
struct SkyGradient {
  Vec3 top;
  Vec3 horizon;
};
SkyGradient sky_gradient_of(const FloatImage& sky);

}  // namespace redgem::render_math
