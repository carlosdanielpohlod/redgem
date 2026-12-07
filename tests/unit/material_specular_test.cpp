#include <doctest/doctest.h>

#include <limits>

#include "render/material_specular.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr float kGlassF0 = 0.04f;    // ((1.5 - 1) / (1.5 + 1))^2
constexpr float kWaterIor = 1.333f;
constexpr float kWaterF0 = 0.02037f;
constexpr float kNearlyMirror = 0.996f;  // ((1000 - 1) / (1000 + 1))^2: how Blender writes a colored sheen
constexpr float kExportedIor = 1000.0f;
constexpr Vec3 kTint{0.5f, 0.25f, 0.0f};
constexpr float kBelowVacuum = 0.5f;
constexpr float kMirrorIor = 0.0f;  // glTF's special index: all reflected head-on
constexpr float kOverFull = 2.0f;
constexpr float kNegative = -1.0f;
constexpr double kTolerance = 0.001;

}  // namespace

TEST_CASE("a dielectric with nothing said reflects 4 % head-on, as glTF's default index of refraction") {
  const Vec3 f0 = dielectric_f0(SpecularDesc{});
  CHECK(f0.x == doctest::Approx(kGlassF0));
  CHECK(f0.y == doctest::Approx(kGlassF0));
  CHECK(f0.z == doctest::Approx(kGlassF0));
}

TEST_CASE("the index of refraction sets what is reflected head-on, and the specular color tints it") {
  SpecularDesc water;
  water.ior = kWaterIor;
  CHECK(dielectric_f0(water).x == doctest::Approx(kWaterF0).epsilon(kTolerance));
  SpecularDesc tinted;
  tinted.ior = kExportedIor;
  tinted.color = kTint;
  const Vec3 f0 = dielectric_f0(tinted);
  CHECK(f0.x == doctest::Approx(kTint.x * kNearlyMirror).epsilon(kTolerance));
  CHECK(f0.y == doctest::Approx(kTint.y * kNearlyMirror).epsilon(kTolerance));
  CHECK(f0.z == doctest::Approx(0.0f));
}

TEST_CASE("an index of refraction under one's, or none, cannot make a surface reflect what is not there") {
  SpecularDesc below;
  below.ior = kBelowVacuum;
  CHECK(dielectric_f0(below).x == doctest::Approx(0.0f));
  SpecularDesc broken;
  broken.ior = std::numeric_limits<float>::quiet_NaN();
  CHECK(dielectric_f0(broken).x == doctest::Approx(kGlassF0));
}

TEST_CASE("glTF's index of refraction 0 reflects all of the light head-on") {
  SpecularDesc mirror;
  mirror.ior = kMirrorIor;
  CHECK(dielectric_f0(mirror).x == doctest::Approx(1.0f));
}

TEST_CASE("the specular factor is kept within 0 to 1, and none counts as all") {
  SpecularDesc over;
  over.factor = kOverFull;
  CHECK(specular_weight(over) == doctest::Approx(1.0f));
  SpecularDesc negative;
  negative.factor = kNegative;
  CHECK(specular_weight(negative) == doctest::Approx(0.0f));
  SpecularDesc broken;
  broken.factor = std::numeric_limits<float>::quiet_NaN();
  CHECK(specular_weight(broken) == doctest::Approx(1.0f));
  CHECK(specular_weight(SpecularDesc{}) == doctest::Approx(1.0f));
}
