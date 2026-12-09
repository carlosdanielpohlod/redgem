// Where the casters of a cascade looked up only for what the camera sees may be: the camera's view
// volume flattened along the sun's light, and the casters whose shadows cannot fall in it left out.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <vector>

#include "render/render_math.hpp"
#include "render/scatter_chunks.hpp"
#include "render/shadow_cascades.hpp"
#include "render/shadow_reach.hpp"
#include "render/visibility.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr Vec3 kEye{0.0f, 2.0f, 0.0f};  // a camera standing on flat ground, looking along +X
constexpr Vec3 kAhead{1.0f, 0.0f, 0.0f};
constexpr float kTanHalfFov = 0.577f;  // 60 degrees up and down
constexpr float kAspect = 16.0f / 9.0f;
constexpr float kNear = 0.1f;
constexpr float kFar = 500.0f;
constexpr float kMargin = 1.0f;
constexpr float kSmall = 0.5f;  // meters: a caster's radius
constexpr Vec3 kHighAbove{0.0f, 50.0f, 0.0f};
constexpr Vec3 kOverhead{0.0f, 1.0f, 0.0f};
constexpr Vec3 kSunBehind{-0.7071068f, 0.7071068f, 0.0f};  // low behind the camera: shadows fall ahead
constexpr Vec3 kSunAhead{0.7071068f, 0.7071068f, 0.0f};    // low ahead: shadows fall back toward the camera
constexpr Vec3 kBehindAndHigh{-5.0f, 10.0f, 0.0f};         // its shadow falls 15 m ahead in a sun behind
constexpr Vec3 kFarBehind{-20.0f, 1.0f, 0.0f};
constexpr Vec3 kFarAhead{30.0f, 1.0f, 0.0f};
constexpr Vec3 kJustBehind{-0.8f, 1.0f, 0.0f};  // within the margin of the camera
constexpr Vec3 kFarAside{0.0f, 1.0f, 40.0f};    // square to the view, beyond its sides
constexpr float kNoSun = 0.0f;
constexpr float kSunTangent = 0.01f;
constexpr float kStrongWind = 2.0f;
constexpr float kShadowDistance = 150.0f;
constexpr int kThree = 3;
constexpr int kFour = 4;

ViewVolume eye_volume() { return {kEye, kAhead, Vec3::up(), kTanHalfFov, kAspect, kNear, kFar}; }

ShadowReach reach_toward(Vec3 to_sun) { return shadow_reach_of(view_corners(eye_volume()), to_sun, kMargin); }

Cascades cascades_of(int count) {
  return fit_cascades({{kEye.x, kEye.y, kEye.z}, kTanHalfFov, kAspect, kNear}, kSunBehind, count, kShadowDistance);
}

}  // namespace

TEST_CASE("the view volume's corners lie on its near and far planes, as wide as it sees") {
  const std::array<Vec3, kViewCorners> corners = view_corners(eye_volume());
  for (int i = 0; i < kViewCorners; ++i) {
    const Vec3 along = corners[static_cast<std::size_t>(i)] - kEye;
    const float distance = i < kViewCorners / 2 ? kNear : kFar;
    CHECK(dot(along, kAhead) == doctest::Approx(distance));
    CHECK(std::fabs(along.y) == doctest::Approx(distance * kTanHalfFov));
    CHECK(std::fabs(along.z) == doctest::Approx(distance * kTanHalfFov * kAspect));
  }
}

TEST_CASE("with the sun overhead, only casters over what the camera sees count") {
  const ShadowReach reach = reach_toward(kOverhead);
  CHECK(reach.limited);
  CHECK(casts_into_view(reach, kFarAhead, kSmall));
  CHECK(casts_into_view(reach, kJustBehind, kSmall));        // within the margin
  CHECK(casts_into_view(reach, kEye + kHighAbove, kSmall));  // straight above the camera
  CHECK_FALSE(casts_into_view(reach, kFarBehind, kSmall));
  CHECK_FALSE(casts_into_view(reach, kFarAside, kSmall));
  CHECK(casts_into_view(reach, kFarAside, length(kFarAside)));  // a big one reaches in
}

TEST_CASE("a caster behind the camera counts when the sun behind casts its shadow into view") {
  CHECK(casts_into_view(reach_toward(kSunBehind), kBehindAndHigh, kSmall));
  CHECK_FALSE(casts_into_view(reach_toward(kSunAhead), kBehindAndHigh, kSmall));  // its shadow falls behind
  CHECK(casts_into_view(reach_toward(kSunAhead), kFarAhead, kSmall));  // whose shadow falls toward the camera
}

TEST_CASE("a reach that is off, or a view with no width, leaves no caster out") {
  CHECK(casts_into_view(ShadowReach{}, kFarBehind, kSmall));
  CHECK(wholly_in_reach(ShadowReach{}, kFarBehind, kSmall));
  std::array<Vec3, kViewCorners> flat{};
  flat.fill(kEye);
  CHECK_FALSE(shadow_reach_of(flat, kOverhead, kMargin).limited);
}

TEST_CASE("a sphere lies wholly over the reach only when all of it is inside the margin") {
  const ShadowReach reach = reach_toward(kOverhead);
  CHECK(wholly_in_reach(reach, kFarAhead, kSmall));
  CHECK_FALSE(wholly_in_reach(reach, kFarAhead, kFarAhead.x));  // reaches back past the camera
  CHECK_FALSE(wholly_in_reach(reach, kFarBehind, kSmall));
}

TEST_CASE("the cascades drawn afresh every frame, but the last, skip casters out of view") {
  const Cascades three = cascades_of(kThree);
  CHECK(skips_casters_out_of_view(three, 0));
  CHECK(skips_casters_out_of_view(three, 1));
  CHECK_FALSE(skips_casters_out_of_view(three, 2));  // the last, and kept
  const Cascades four = cascades_of(kFour);
  CHECK_FALSE(skips_casters_out_of_view(four, 2));  // kept: read for a while as the camera turns
  CHECK_FALSE(skips_casters_out_of_view(four, kFour - 1));
  const Cascades two = cascades_of(2);
  CHECK(skips_casters_out_of_view(two, 0));
  CHECK_FALSE(skips_casters_out_of_view(two, 1));
  CHECK_FALSE(skips_casters_out_of_view(cascades_of(1), 0));  // one map takes everything
}

TEST_CASE("a reflection looks shadows up from the first cascade that draws all its casters") {
  CHECK(first_whole_cascade(cascades_of(kFour)) == 2);
  CHECK(first_whole_cascade(cascades_of(kThree)) == 2);
  CHECK(first_whole_cascade(cascades_of(2)) == 1);
  CHECK(first_whole_cascade(cascades_of(1)) == 0);
}

TEST_CASE("a cascade's lookups reach farther around the view with a wider sun and in wind") {
  const Cascades three = cascades_of(kThree);
  const float still = reach_margin(three, 0, kNoSun, 0.0f);
  CHECK(still >=
        kReachSlack + kShadowFilterTexels * three.cascades[0].extent / static_cast<float>(cascade_texels(kThree)));
  CHECK(reach_margin(three, 0, kSunTangent, 0.0f) > still);
  CHECK(reach_margin(three, 0, kNoSun, kStrongWind) == doctest::Approx(still + kSwayPerWind * kStrongWind));
  CHECK(reach_margin(three, 1, kNoSun, 0.0f) > still);  // wider texels
}

TEST_CASE("a cascade's pass leaves out objects and cells whose shadows cannot reach the view") {
  View view;  // (no frustum planes: every sphere is in its view)
  view.viewer = kEye;
  view.reach = reach_toward(kOverhead);
  CHECK(worth_drawing(view, {kFarAhead, kSmall}, 0.0f, kFar));
  CHECK_FALSE(worth_drawing(view, {kFarBehind, kSmall}, 0.0f, kFar));
  const ScatterChunk ahead{0, 1, {kFarAhead, kSmall}, kSmall};
  const ScatterChunk behind{0, 1, {kFarBehind, kSmall}, kSmall};
  CHECK(chunk_worth_drawing(view, ahead));
  CHECK_FALSE(chunk_worth_drawing(view, behind));
}
