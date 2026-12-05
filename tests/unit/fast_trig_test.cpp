#include "render/shaders/fast_trig.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>

#include "render/shaders/atmosphere.hpp"
#include "render/shaders/lit_fragment.hpp"

using namespace redgem;

namespace {

constexpr float kMostError = 2.9e-4f;  // radians: a sixtieth of a degree
constexpr int kSteps = 2000;
constexpr float kFullTurn = 6.28318531f;

std::size_t count_of(const std::string& text, const std::string& part) {
  std::size_t count = 0;
  for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++count;
  return count;
}

}  // namespace

TEST_CASE("the short arc tangent is off by less than a sixtieth of a degree all the way round") {
  for (int step = 0; step < kSteps; ++step) {
    const float angle = kFullTurn * static_cast<float>(step) / static_cast<float>(kSteps) - kFullTurn / 2.0f;
    const float y = std::sin(angle);
    const float x = std::cos(angle);
    CHECK(std::fabs(shaders::fast_atan2(y, x) - std::atan2(y, x)) < kMostError);
  }
  CHECK(shaders::fast_atan2(0.0f, 0.0f) == 0.0f);  // a zero vector: no division by zero
}

TEST_CASE("the short arc sine is off by less than a sixtieth of a degree from -1 to 1") {
  for (int step = 0; step <= kSteps; ++step) {
    const float x = 2.0f * static_cast<float>(step) / static_cast<float>(kSteps) - 1.0f;
    CHECK(std::fabs(shaders::fast_asin(x) - std::asin(x)) < kMostError);
  }
}

TEST_CASE(
    "the shaders that read the panorama and the air's tables define the short arcs once, with the tested numbers") {
  const std::string trig = shaders::fast_trig();
  CHECK(trig.find("float fastAtan2(") != std::string::npos);
  CHECK(trig.find("float fastAsin(") != std::string::npos);
  for (const float number :
       {shaders::kAtanC1, shaders::kAtanC3, shaders::kAtanC5, shaders::kAtanC7, shaders::kAtanC9, shaders::kAtanC11,
        shaders::kAcosC0, shaders::kAcosC1, shaders::kAcosC2, shaders::kAcosC3}) {
    std::ostringstream written;
    written << std::setprecision(shaders::kGlslDigits) << number;
    CHECK(trig.find(written.str()) != std::string::npos);
  }
  for (const bool air : {false, true}) {
    shaders::LitFeatures features;
    features.atmosphere = air;
    CHECK(count_of(shaders::lit_fragment(features), "float fastAtan2(") == 1);
  }
  CHECK(count_of(shaders::atmosphere_pass(shaders::kSkyViewMain), "fastAsin") ==
        0);  // the air's tables keep the exact ones
}

TEST_CASE("the short arcs have no step: at the horizon, and on the octants' diagonals") {
  CHECK(shaders::fast_asin(0.0f) == 0.0f);
  constexpr float kNudge = 1e-6f;
  const float below = shaders::fast_atan2(1.0f - kNudge, 1.0f);
  const float above = shaders::fast_atan2(1.0f, 1.0f - kNudge);
  CHECK(std::fabs(above - below) < 5e-5f);
}
