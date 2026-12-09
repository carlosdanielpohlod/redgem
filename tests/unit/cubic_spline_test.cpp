// Cubic-spline animation keys (glTF's CUBICSPLINE), played as linear keys laid along the curve.

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

#include "scene/animation/cubic_spline.hpp"

using namespace redgem;

namespace {

constexpr std::size_t kOneFloat = 1;
constexpr std::size_t kRotation = 4;
constexpr float kNear = 1e-4f;

}  // namespace

TEST_CASE("a cubic spline's linear keys start and end on its keys, and follow its tangents between") {
  // From 0 to 1 over a second, leaving flat and arriving flat: an ease-in-out, 0.5 halfway.
  const std::vector<float> times{0.0f, 1.0f};
  const std::vector<float> values{0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
  const LinearKeys keys = linear_keys_of_spline(times, values, kOneFloat, false);
  REQUIRE(keys.times.size() == kSplineStepsPerKey + 1);
  REQUIRE(keys.values.size() == keys.times.size());
  CHECK(keys.values.front() == doctest::Approx(0.0f));
  CHECK(keys.values.back() == doctest::Approx(1.0f));
  CHECK(keys.times.back() == doctest::Approx(1.0f));
  CHECK(keys.values[kSplineStepsPerKey / 2] == doctest::Approx(0.5f));
  // Flat at both ends: the first step moves less than a straight line would.
  CHECK(keys.values[1] < 1.0f / static_cast<float>(kSplineStepsPerKey));
}

TEST_CASE("a cubic spline's tangents are scaled by the time between its keys") {
  // Leaving at a speed of 1 a second, over two seconds, to a value of 2: a straight line.
  const std::vector<float> times{0.0f, 2.0f};
  const std::vector<float> values{1.0f, 0.0f, 1.0f, 1.0f, 2.0f, 1.0f};
  const LinearKeys keys = linear_keys_of_spline(times, values, kOneFloat, false);
  for (std::size_t i = 0; i < keys.times.size(); ++i) CHECK(keys.values[i] == doctest::Approx(keys.times[i]));
}

TEST_CASE("a cubic spline of rotations gives rotations of length 1") {
  const std::vector<float> times{0.0f, 1.0f};
  const float half = std::sqrt(0.5f);
  const std::vector<float> values{0, 0, 0, 0, 0, 0,    0, 1,    0, 0, 0, 0,   // no turn, flat
                                  0, 0, 0, 0, 0, half, 0, half, 0, 0, 0, 0};  // a quarter turn, flat
  const LinearKeys keys = linear_keys_of_spline(times, values, kRotation, true);
  REQUIRE(keys.values.size() == keys.times.size() * kRotation);
  for (std::size_t key = 0; key < keys.times.size(); ++key) {
    float squares = 0.0f;
    for (std::size_t i = 0; i < kRotation; ++i)
      squares += keys.values[key * kRotation + i] * keys.values[key * kRotation + i];
    CHECK(std::sqrt(squares) == doctest::Approx(1.0f).epsilon(kNear));
  }
}

TEST_CASE("a cubic spline whose keys lack their three parts gives no keys") {
  CHECK(linear_keys_of_spline({0.0f, 1.0f}, {0.0f, 1.0f}, kOneFloat, false).times.empty());
  CHECK(linear_keys_of_spline({}, {}, kOneFloat, false).times.empty());
}
