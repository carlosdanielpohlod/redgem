// Cubic-spline animation keys (glTF's CUBICSPLINE), sampled on their Hermite curve exactly.

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

#include "scene/animation/cubic_spline.hpp"

using namespace redgem;

namespace {

constexpr std::size_t kOneFloat = 1;
constexpr std::size_t kTwoKeys = 2;

// The one-float spline of `packed` (in-tangent, value, out-tangent a key) at `t` of its one
// stretch, which lasts `span` seconds.
float spline_at(const std::vector<float>& packed, float span, float t) {
  const SplineKeys keys = spline_keys_of(packed, kTwoKeys, kOneFloat);
  REQUIRE(keys.values.size() == kTwoKeys);
  float value = 0.0f;
  spline_value_at(keys.values.data(), keys.tangents.data(), kOneFloat, span, t, &value);
  return value;
}

}  // namespace

TEST_CASE("a cubic spline's packed keys are taken apart into values and tangents") {
  // In-tangent, value and out-tangent a key, as glTF writes them.
  const SplineKeys keys = spline_keys_of({1.0f, 10.0f, 2.0f, 3.0f, 20.0f, 4.0f}, kTwoKeys, kOneFloat);
  CHECK(keys.values == std::vector<float>{10.0f, 20.0f});
  CHECK(keys.tangents == std::vector<float>{1.0f, 2.0f, 3.0f, 4.0f});  // in then out, a key
  CHECK(spline_tangents_fit(keys.tangents, kTwoKeys, kOneFloat));
  CHECK_FALSE(spline_tangents_fit(keys.tangents, kTwoKeys + 1, kOneFloat));
  CHECK_FALSE(spline_tangents_fit({}, kTwoKeys, kOneFloat));
}

TEST_CASE("a cubic spline is sampled on its curve, not on linear keys laid along it") {
  // From 0 to 1 over a second with zero tangents at both ends: an ease-in-out. At 0.3 the Hermite
  // curve is at 3t^2 - 2t^3 = 0.216; linear keys every eighth of the stretch would put it at
  // 0.2203125 there, between their keys at 0.25 and 0.375.
  const std::vector<float> ease{0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
  CHECK(spline_at(ease, 1.0f, 0.0f) == doctest::Approx(0.0f));
  CHECK(spline_at(ease, 1.0f, 0.3f) == doctest::Approx(0.216f));
  CHECK(std::fabs(spline_at(ease, 1.0f, 0.3f) - 0.2203125f) > 0.004f);
  CHECK(spline_at(ease, 1.0f, 0.5f) == doctest::Approx(0.5f));
  CHECK(spline_at(ease, 1.0f, 1.0f) == doctest::Approx(1.0f));

  // Leaving at a speed of 4 a second and arriving flat: the curve overshoots towards 1 early, at
  // 0.804 by 0.3 where linear keys every eighth would give 0.7921875.
  const std::vector<float> eager{0.0f, 0.0f, 4.0f, 0.0f, 1.0f, 0.0f};
  CHECK(spline_at(eager, 1.0f, 0.3f) == doctest::Approx(0.804f));
  CHECK(std::fabs(spline_at(eager, 1.0f, 0.3f) - 0.7921875f) > 0.01f);
}

TEST_CASE("a cubic spline's tangents are scaled by the time between its keys") {
  // Leaving and arriving at a speed of 1 a second, over two seconds, to a value of 2: a straight
  // line, so 0.35 of the way through (0.7 seconds in) the value is 0.7.
  const std::vector<float> straight{1.0f, 0.0f, 1.0f, 1.0f, 2.0f, 1.0f};
  CHECK(spline_at(straight, 2.0f, 0.35f) == doctest::Approx(0.7f));
  CHECK(spline_at(straight, 2.0f, 1.0f) == doctest::Approx(2.0f));
}

TEST_CASE("a cubic spline whose keys lack their three parts gives no keys") {
  CHECK(spline_keys_of({0.0f, 1.0f}, kTwoKeys, kOneFloat).values.empty());
  CHECK(spline_keys_of({}, 0, kOneFloat).values.empty());
  CHECK(spline_keys_of({0.0f, 0.0f, 0.0f}, 1, 0).values.empty());
}
