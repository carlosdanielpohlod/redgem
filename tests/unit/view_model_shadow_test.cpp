// The view model's own sun shadow: the sun's view of it takes in everything within reach of the
// eye, looks along the sun's light, and keeps its texels a few millimeters wide.
#include <doctest/doctest.h>

#include <cmath>

#include "render/view_model_shadow.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::render_math;
using redgem::test::kTolerance;

namespace {

constexpr Vec3 kEye{3.0f, 1.7f, -2.0f};
constexpr float kFinestShadow = 0.002f;  // meters a texel covers, at most: a finger's shadow stays sharp

Vec3 unit(Vec3 v) { return v * (1.0f / length(v)); }

// How far along the sun's view a point lies, from where the sun stands.
float along_view(const ViewModelSunView& view, Vec3 point) {
  return dot(point - view.position, unit(view.target - view.position));
}

}  // namespace

TEST_CASE("the sun's view of the view model looks at the eye along the sun's light") {
  const Vec3 to_sun = unit(Vec3{0.3f, 0.8f, -0.5f});
  const ViewModelSunView view = view_model_sun_view(kEye, to_sun);
  CHECK(length(view.target - kEye) < kTolerance);
  const Vec3 looking = unit(view.target - view.position);
  CHECK(dot(looking, to_sun) == doctest::Approx(-1.0f));
  CHECK(std::fabs(dot(view.up, looking)) < 1.0f);  // its up is never along its view
}

TEST_CASE("everything within reach of the eye lies between the sun's clip planes and across its picture") {
  const Vec3 to_sun = unit(Vec3{-0.2f, 0.6f, 0.4f});
  const ViewModelSunView view = view_model_sun_view(kEye, to_sun);
  for (const Vec3 offset : {to_sun, to_sun * -1.0f, Vec3{1.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, -1.0f}}) {
    const float depth = along_view(view, kEye + offset * kViewModelReach);
    CHECK(depth >= view.near_plane - kTolerance);
    CHECK(depth <= view.far_plane + kTolerance);
  }
  CHECK(view.extent >= kViewModelReach * 2.0f - kTolerance);
}

TEST_CASE("a sun straight overhead still gives the view an up across it") {
  const ViewModelSunView view = view_model_sun_view(kEye, Vec3::up());
  CHECK(std::fabs(dot(view.up, Vec3::up())) < kTolerance);
}

TEST_CASE("the view model's shadow is sharp enough for fingers") {
  CHECK(view_model_shadow_texel_meters() <= kFinestShadow);
  CHECK(view_model_shadow_texel_meters() > 0.0f);
}

TEST_CASE("the view model's shadow's depth range is the span between its clip planes") {
  const ViewModelSunView view = view_model_sun_view(kEye, Vec3::up());
  CHECK(view_model_shadow_depth_range() == doctest::Approx(view.far_plane - view.near_plane));
}
