#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

#include "render/atmosphere.hpp"
#include "render/cloud_noise.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr float kStraightUp = 1.0f;
constexpr float kLowSun = 0.05f;  // the cosine of a sun about 3 degrees over the horizon
constexpr float kBelow = -0.3f;   // under the horizon
constexpr float kHazyDay = 4.0f;
constexpr float kNearlyTwoDegrees = 0.035f;  // radians
constexpr float kTinyMove = 0.002f;
constexpr float kSample = 0.37f;
constexpr int kPeriod = 4;
constexpr std::uint8_t kDarkByte = 80;
constexpr std::uint8_t kBrightByte = 175;

Vec3 sun_at(float elevation) { return {std::cos(elevation), std::sin(elevation), 0.0f}; }

SkyLightKey key_toward(Vec3 to_sun) { return {to_sun, Vec3::one(), 1.0f, 0.3f, 1500.0f, Vec3{0.2f, 0.2f, 0.2f}}; }

}  // namespace

TEST_CASE("the air lets most of the sun through from straight up, and blue less than red") {
  const Vec3 through = transmittance_from_above(earth_atmosphere(1.0f), 0.0f, kStraightUp);
  CHECK(through.x > 0.8f);
  CHECK(through.x < 1.0f);
  CHECK(through.z < through.x);
}

TEST_CASE("the air takes more from a low sun than a high one, and all of a sun under the horizon") {
  const Atmosphere air = earth_atmosphere(1.0f);
  const Vec3 high = transmittance_from_above(air, 0.0f, kStraightUp);
  const Vec3 low = transmittance_from_above(air, 0.0f, kLowSun);
  CHECK(low.x < high.x);
  CHECK(low.z / low.x < high.z / high.x);  // a low sun is redder
  CHECK(length(transmittance_from_above(air, 0.0f, kBelow)) == doctest::Approx(0.0f));
  // Just set, seen from a little over the ground: the planet hides it, none comes through it.
  constexpr float kJustSet = -0.01f;  // the cosine of a sun about half a degree under the horizon
  CHECK(length(transmittance_from_above(air, height_in_air(2.0f), kJustSet)) == doctest::Approx(0.0f));
}

TEST_CASE("haze thickens the air, and none leaves only the molecules and the ozone") {
  const Vec3 clear = extinction_at(earth_atmosphere(1.0f), 0.0f);
  const Vec3 hazy = extinction_at(earth_atmosphere(kHazyDay), 0.0f);
  CHECK(hazy.x > clear.x);
  CHECK(earth_atmosphere(0.0f).mie_scattering == doctest::Approx(0.0f));
  CHECK(earth_atmosphere(-1.0f).mie_scattering == doctest::Approx(0.0f));  // never less than none
}

TEST_CASE("the higher the eye, the less air the sun crosses to it") {
  const Atmosphere air = earth_atmosphere(1.0f);
  CHECK(transmittance_from_above(air, 3.0f, kLowSun).x > transmittance_from_above(air, 0.0f, kLowSun).x);
  CHECK(height_in_air(-50.0f) == doctest::Approx(0.001f));  // the world under 1 m is a meter over the ground
  CHECK(height_in_air(2500.0f) == doctest::Approx(2.5f));
}

TEST_CASE("the sun through the air keeps its own color times what the air lets through") {
  const Atmosphere air = earth_atmosphere(1.0f);
  const Vec3 white = sunlight_through_air(air, Vec3::one(), sun_at(kPi * kHalf), 0.0f);
  const Vec3 low = sunlight_through_air(air, Vec3::one(), sun_at(std::asin(kLowSun)), 0.0f);
  CHECK(white.x > low.x);
  CHECK(low.x > low.z);
  const Vec3 doubled = sunlight_through_air(air, Vec3::one() * 2.0f, sun_at(kPi * kHalf), 0.0f);
  CHECK(doubled.y == doctest::Approx(white.y * 2.0f));
}

TEST_CASE("a color's tint has a luminance of 1, and a black light's is white") {
  CHECK(luminance(tint_of(Vec3{2.0f, 1.0f, 0.5f})) == doctest::Approx(1.0f));
  CHECK(tint_of(Vec3::zero()).x == doctest::Approx(1.0f));
}

TEST_CASE("the sky's light is worked out again when the sun moves past its width, and not before") {
  const SkyLightKey made = key_toward(sun_at(0.5f));
  CHECK_FALSE(sky_light_stale(made, made));
  CHECK_FALSE(sky_light_stale(made, key_toward(sun_at(0.5f + kTinyMove))));
  CHECK(sky_light_stale(made, key_toward(sun_at(0.5f + kNearlyTwoDegrees))));
  SkyLightKey cloudier = made;
  cloudier.clouds = 0.8f;
  CHECK(sky_light_stale(made, cloudier));
  SkyLightKey warmer = made;
  warmer.sun_tint = Vec3{1.2f, 1.0f, 0.7f};
  CHECK(sky_light_stale(made, warmer));
  SkyLightKey hazier = made;
  hazier.haze = 3.0f;
  CHECK(sky_light_stale(made, hazier));
}

TEST_CASE("the sky's light is worked out again when the eye climbs far, not when it jumps") {
  constexpr float kJump = 0.002f;  // km
  constexpr float kFlight = 3.0f;
  const SkyLightKey made = key_toward(sun_at(0.5f));
  SkyLightKey jumped = made;
  jumped.eye_height += kJump;
  CHECK_FALSE(sky_light_stale(made, jumped));
  SkyLightKey flown = made;
  flown.eye_height += kFlight;
  CHECK(sky_light_stale(made, flown));
}

TEST_CASE("a sky picture's gradient is its color straight up and just over the horizon") {
  FloatImage sky = black_image(8, 20);
  for (std::uint32_t x = 0; x < sky.width; ++x) {
    add_share(sky, x, 0, Vec3{0.1f, 0.2f, 0.8f}, 1.0f);
    add_share(sky, x, 1, Vec3{0.1f, 0.2f, 0.8f}, 1.0f);
    add_share(sky, x, 9, Vec3{0.7f, 0.7f, 0.7f}, 1.0f);
  }
  const SkyGradient gradient = sky_gradient_of(sky);
  CHECK(gradient.top.z == doctest::Approx(0.8f));
  CHECK(gradient.horizon.x == doctest::Approx(0.7f));
  CHECK(sky_gradient_of(FloatImage{}).top.x == doctest::Approx(0.0f));
}

TEST_CASE("the clouds' noise tiles: a period over, it is the same") {
  CHECK(tiling_noise(kSample, kSample, kPeriod) == doctest::Approx(tiling_noise(kSample + kPeriod, kSample, kPeriod)));
  CHECK(tiling_noise(kSample, kSample, kPeriod) == doctest::Approx(tiling_noise(kSample, kSample + kPeriod, kPeriod)));
  CHECK(tiling_cells(kSample, kSample, kPeriod) == doctest::Approx(tiling_cells(kSample + kPeriod, kSample, kPeriod)));
  const float cells = tiling_cells(kSample, kSample, kPeriod);
  CHECK(cells >= 0.0f);
  CHECK(cells <= 1.0f);
}

TEST_CASE("the clouds' picture is a whole tile whose shapes reach dark and bright") {
  const std::vector<std::uint8_t> texels = cloud_noise();
  REQUIRE(texels.size() == static_cast<std::size_t>(kCloudNoiseSide) * kCloudNoiseSide * kCloudNoiseChannels);
  std::uint8_t darkest = 255;
  std::uint8_t brightest = 0;
  for (std::size_t at = 0; at < texels.size(); at += kCloudNoiseChannels) {
    darkest = std::min(darkest, texels[at]);
    brightest = std::max(brightest, texels[at]);
  }
  CHECK(darkest < kDarkByte);
  CHECK(brightest > kBrightByte);
}
