// The light of the air over the sky (render/sky_fog.hpp): the sky's light averaged over every side,
// as the lit shader averages it, and the sun's share on top.
#include <doctest/doctest.h>

#include "core/float_image.hpp"
#include "render/sky_fog.hpp"
#include "render/sky_harmonics.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr std::uint32_t kWide = 64;  // pixels of the test skies
constexpr std::uint32_t kHigh = 32;
constexpr float kLoose = 0.03f;  // nine harmonics only approximate a sky
constexpr float kBright = 3.0f;
constexpr float kAmbient = 0.8f;
constexpr float kSides = 6.0f;
constexpr float kLevelSides = 4.0f;

FloatImage even_sky(Vec3 color) {
  FloatImage sky = black_image(kWide, kHigh);
  for (std::uint32_t y = 0; y < kHigh; ++y) {
    for (std::uint32_t x = 0; x < kWide; ++x) add_share(sky, x, y, color, 1.0f);
  }
  return sky;
}

SkyAround gradient(Vec3 top, Vec3 horizon, Vec3 ground) { return {std::nullopt, 1.0f, top, horizon, ground}; }

}  // namespace

TEST_CASE("under an even sky picture the air takes the sky's light, times the picture's intensity") {
  const SkyAround sky{sky_irradiance(even_sky(Vec3::one())), kBright, {}, {}, {}};
  CHECK(approx_equal(mean_sky_light(sky), Vec3::one() * kBright, kLoose * kBright));
}

TEST_CASE("the gradient sky's air light is its top, its ground and four sides halfway down") {
  const Vec3 top{1.0f, 0.0f, 0.0f};
  const Vec3 horizon{0.0f, 1.0f, 0.0f};
  const Vec3 ground{0.0f, 0.0f, 1.0f};
  // Of six sides, one sees the top, one the ground and four halfway between the horizon and the ground.
  const Vec3 expected = (top + ground + (horizon + ground) * kHalf * kLevelSides) * (1.0f / kSides);
  CHECK(approx_equal(mean_sky_light(gradient(top, horizon, ground)), expected, test::kTolerance));
}

TEST_CASE("the air's light is the sky's times the ambient strength, and a quarter of the sun") {
  const SkyAround sky = gradient(Vec3::one(), Vec3::one(), Vec3::one());
  const Vec3 sun{4.0f, 2.0f, 0.0f};
  CHECK(approx_equal(air_light(sky, kAmbient, sun), Vec3::one() * kAmbient + sun * kAirSunAround, test::kTolerance));
  CHECK(approx_equal(air_light(sky, 0.0f, Vec3::zero()), Vec3::zero(), test::kTolerance));
}
