// Cascaded sun shadows: where the slices of the view end, the spheres around them, and that
// their tiles move in whole texels only.
#include <doctest/doctest.h>

#include <cmath>
#include <string>

#include "render/render_math.hpp"
#include "render/shaders/lit_shadows.hpp"
#include "render/shaders/lit_vertex.hpp"
#include "render/shadow_cascades.hpp"
#include "test_support.hpp"

#include <raymath.h>  // after raylib.h (through shadow_cascades.hpp): it relies on raylib's own types

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr float kNear = 0.5f;
constexpr float kDistance = 200.0f;
constexpr int kFour = 4;
constexpr float kTanHalfFov = 0.6f;
constexpr float kAspect = 16.0f / 9.0f;
constexpr Vec3 kSlantedSun{0.6f, 0.8f, 0.0f};
constexpr float kSliceFrom = 10.0f;
constexpr float kSliceTo = 40.0f;
constexpr float kNudge = 0.001f;  // meters: far less than a texel

CascadeCamera camera_at(Vector3 position, Vector3 forward) {
  return {position, Vector3Add(position, forward), Vector3Normalize(forward), kTanHalfFov, kAspect, kNear};
}

// The far corners of a slice ending `to` meters along a camera looking down -Z from the origin.
float farthest_corner_from(const CascadeCamera& camera, float to, Vec3 center) {
  const float up = to * camera.tan_half_fov;
  const float side = up * camera.aspect;
  return length(Vec3{side, up, -to} - center);
}

}  // namespace

TEST_CASE("the slices of the view deepen away from the camera, the last ending where shadows end") {
  const CascadeEnds ends = cascade_ends(kFour, kNear, kDistance);
  CHECK(ends[3] == doctest::Approx(kDistance));
  for (int i = 1; i < kFour; ++i) CHECK(ends[i] > ends[i - 1]);
  CHECK(ends[1] - ends[0] < ends[3] - ends[2]);  // nearer ones thinner
  CHECK(cascade_ends(1, kNear, kDistance)[0] == doctest::Approx(kDistance));
}

TEST_CASE("the sphere around a slice holds its corners, and is the same however the camera turns") {
  const CascadeCamera ahead = camera_at({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
  const SliceSphere sphere = slice_sphere(ahead, kSliceFrom, kSliceTo);
  const Vec3 center{0.0f, 0.0f, -sphere.center};
  CHECK(farthest_corner_from(ahead, kSliceTo, center) <= sphere.radius + test::kTolerance);
  CHECK(farthest_corner_from(ahead, kSliceFrom, center) <= sphere.radius + test::kTolerance);
  const CascadeCamera turned = camera_at({0.0f, 0.0f, 0.0f}, {1.0f, -0.3f, 0.2f});
  CHECK(slice_sphere(turned, kSliceFrom, kSliceTo).radius == doctest::Approx(sphere.radius));
}

TEST_CASE("one cascade is the single shadow map; more share it, a quarter each") {
  const CascadeCamera camera = camera_at({0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
  const Cascades single = fit_cascades(camera, kSlantedSun, 1, kDistance);
  REQUIRE(single.count == 1);
  CHECK(single.cascades[0].extent == doctest::Approx(kShadowExtent));
  CHECK(single.cascades[0].size == doctest::Approx(1.0f));
  CHECK(cascade_scale(single.cascades[0], 1) == doctest::Approx(1.0f));
  const Cascades four = fit_cascades(camera, kSlantedSun, kFour, kDistance);
  REQUIRE(four.count == kFour);
  CHECK(four.cascades[3].corner.x == doctest::Approx(kHalf));
  CHECK(four.cascades[3].corner.y == doctest::Approx(kHalf));
  CHECK(four.cascades[3].extent > four.cascades[0].extent);
  CHECK(cascade_texels(kFour) == kShadowMapSize / 2);
  CHECK(fit_cascades(camera, kSlantedSun, kFour + 3, kDistance).count == kFour);
}

TEST_CASE("a cascade moves in whole texels: a camera moving less than one leaves it where it was") {
  const auto target_of = [](float x) {
    return fit_cascades(camera_at({x, 2.0f, 0.0f}, {0.0f, 0.0f, -1.0f}), kSlantedSun, kFour, kDistance).cascades[0];
  };
  const Cascade still = target_of(0.0f);
  const float texel = still.extent / static_cast<float>(cascade_texels(kFour));
  const Cascade nudged = target_of(kNudge);
  CHECK(Vector3Distance(still.view.target, nudged.view.target) < texel * kHalf);
  // Wherever it went, it is a whole number of texels across the sun's view from where it was.
  const Cascade moved = target_of(texel * 3.3f);
  const Vector3 right = Vector3Normalize(Vector3CrossProduct(still.view.up, to_raylib(kSlantedSun)));
  const float across = Vector3DotProduct(Vector3Subtract(moved.view.target, still.view.target), right) / texel;
  CHECK(std::fabs(across - std::round(across)) < 0.01f);
}

TEST_CASE("shadows reaching far put the sun far enough back to see every caster of the farthest slice") {
  constexpr float kFarthest = 2000.0f;  // meters: as far as an environment's shadows reach
  const CascadeCamera camera = camera_at({0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
  const Cascades near = fit_cascades(camera, kSlantedSun, kFour, kSliceTo);
  CHECK(near.sun_distance == doctest::Approx(kShadowSunDistance));  // shadows close by keep it where it was
  const Cascades far = fit_cascades(camera, kSlantedSun, kFour, kFarthest);
  const Cascade& last = far.cascades[kFour - 1];
  CHECK(far.sun_distance >= last.extent * kHalf + kCastersAbove);
  CHECK(length(to_vec3(last.view.position) - to_vec3(last.view.target)) == doctest::Approx(far.sun_distance));
}

namespace {

constexpr float kCasterRadius = 1.0f;  // meters
constexpr float kStrongWind = 2.0f;

// The sun's view of a cascade, world to -1..1 across its tile (as the shadow pass draws it).
Matrix sun_view_projection(const Cascade& cascade, float sun_distance) {
  const float half = cascade.extent * kHalf;
  const Matrix look = MatrixLookAt(cascade.view.position, cascade.view.target, cascade.view.up);
  return MatrixMultiply(look, MatrixOrtho(-half, half, -half, half, 1.0, kTwo * sun_distance));
}

// A view of the farthest cascade that knows the first one.
View last_cascade_view(const Cascades& cascades, float wind) {
  View view;
  const Cascade& first = cascades.cascades[0];
  view.nearer[0] = nearer_cascade(cascades, 0, sun_view_projection(first, cascades.sun_distance), kFour - 1, wind);
  view.nearer_count = 1;
  return view;
}

}  // namespace

TEST_CASE("a farther cascade leaves out a caster whose shadow falls only where a nearer one is looked up") {
  const Cascades cascades =
      fit_cascades(camera_at({0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, -1.0f}), kSlantedSun, kFour, kDistance);
  const View view = last_cascade_view(cascades, 0.0f);
  const Cascade& first = cascades.cascades[0];
  const Vec3 middle = to_vec3(first.view.target);
  CHECK(shadowed_nearer(view, {middle, kCasterRadius}));
  // Its shadow reaches the border, where the farther cascade is looked up.
  const Vec3 right = to_vec3(
      Vector3Normalize(Vector3CrossProduct(Vector3Subtract(first.view.target, first.view.position), first.view.up)));
  CHECK_FALSE(shadowed_nearer(view, {middle + right * (first.extent * kHalf), kCasterRadius}));
  // Above the sun's view of the nearer cascade, a caster is not in it.
  const Vec3 to_sun = normalize(kSlantedSun);
  CHECK_FALSE(shadowed_nearer(view, {middle + to_sun * (kTwo * cascades.sun_distance), kCasterRadius}));
  // A view that knows no nearer cascade leaves nothing out.
  CHECK_FALSE(shadowed_nearer(View{}, {middle, kCasterRadius}));
}

TEST_CASE("only cascades filtered as usual leave casters out, and swaying copies keep a wider border") {
  CHECK_FALSE(leaves_out_nearer(0));
  CHECK_FALSE(leaves_out_nearer(kSoftShadowCascades - 1));
  CHECK(leaves_out_nearer(kSoftShadowCascades));
  const Cascades cascades =
      fit_cascades(camera_at({0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, -1.0f}), kSlantedSun, kFour, kDistance);
  const float still = last_cascade_view(cascades, 0.0f).nearer[0].inner;
  CHECK(last_cascade_view(cascades, kStrongWind).nearer[0].inner < still);
  CHECK(still < 1.0f - kTwo * kShadowFade);
}

namespace {

// The number a GLSL constant `name` is set to in `source` ("const float NAME = 0.08;").
float glsl_constant(const std::string& source, const std::string& name) {
  const std::size_t at = source.find(name + " = ");
  REQUIRE(at != std::string::npos);
  return std::stof(source.substr(at + name.size() + std::string(" = ").size()));
}

}  // namespace

TEST_CASE("what the culling of casters knows of the lit shader's shadows is what the shader does") {
  const std::string shadows = shaders::kLitShadows;
  CHECK(glsl_constant(shadows, "SHADOW_FADE") == doctest::Approx(kShadowFade));
  CHECK(glsl_constant(shadows, "SOFT_CASCADES") == doctest::Approx(static_cast<float>(kSoftShadowCascades)));
  CHECK(glsl_constant(shadows, "SHADOW_KERNEL") == doctest::Approx(kShadowFilterTexels));
  CHECK(glsl_constant(shadows, "SHADOW_NORMAL_OFFSET") == doctest::Approx(kShadowNormalOffset));
  CHECK(glsl_constant(shadows, "SHADOW_BASE_EXTENT") == doctest::Approx(kShadowExtent));
  // The sway at the strongest gust: its reach, times the gust's sine on top of the wind's.
  const std::string placement = shaders::kVertexPlacement;
  const float gust = 1.0f + glsl_constant(placement, "WIND_GUST");
  const float lift = glsl_constant(placement, "WIND_LIFT");
  const float sway = glsl_constant(placement, "WIND_REACH") * std::sqrt(gust * gust + 1.0f + gust * gust * lift * lift);
  CHECK(sway <= kSwayPerWind);
}
