// Cascaded sun shadows: where the slices of the view end, the spheres around them, and that
// their tiles move in whole texels only.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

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

// A camera at `position`: the cascades cover all around it, whichever way it looks.
CascadeCamera camera_at(Vector3 position) { return {position, kTanHalfFov, kAspect, kNear}; }

// The far corners of a slice ending `to` meters along a camera at the origin looking down -Z.
float farthest_corner_from(const CascadeCamera& camera, float to) {
  const float up = to * camera.tan_half_fov;
  const float side = up * camera.aspect;
  return length(Vec3{side, up, -to});
}

}  // namespace

TEST_CASE("the slices of the view deepen away from the camera, the last ending where shadows end") {
  const CascadeEnds ends = cascade_ends(kFour, kNear, kDistance);
  CHECK(ends[3] == doctest::Approx(kDistance));
  for (int i = 1; i < kFour; ++i) CHECK(ends[i] > ends[i - 1]);
  CHECK(ends[1] - ends[0] < ends[3] - ends[2]);  // nearer ones thinner
  CHECK(cascade_ends(1, kNear, kDistance)[0] == doctest::Approx(kDistance));
}

TEST_CASE("the sphere around the camera that a slice's cascade covers holds the slice's corners") {
  const CascadeCamera ahead = camera_at({0.0f, 0.0f, 0.0f});
  const float reach = slice_reach(ahead, kSliceTo);
  CHECK(farthest_corner_from(ahead, kSliceTo) == doctest::Approx(reach));
  CHECK(farthest_corner_from(ahead, kSliceFrom) < reach);
}

TEST_CASE("one cascade is the single shadow map; more share it, a quarter each") {
  const CascadeCamera camera = camera_at({0.0f, 2.0f, 0.0f});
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

TEST_CASE("a farther cascade judges its casters' levels of detail as far as its texels are coarser") {
  const CascadeCamera camera = camera_at({0.0f, 2.0f, 0.0f});
  const Cascades four = fit_cascades(camera, kSlantedSun, kFour, kDistance);
  CHECK(cascade_level_scale(four, 0) == doctest::Approx(1.0f));
  for (int i = 1; i < kFour; ++i) {
    const float coarser = cascade_scale(four.cascades[i], kFour) / cascade_scale(four.cascades[0], kFour);
    CHECK(cascade_level_scale(four, i) == doctest::Approx(coarser));
    CHECK(cascade_level_scale(four, i) > cascade_level_scale(four, i - 1));
  }
  const Cascades single = fit_cascades(camera, kSlantedSun, 1, kDistance);
  CHECK(cascade_level_scale(single, 0) == doctest::Approx(1.0f));  // the single map: as before
}

TEST_CASE("a cascade moves in whole texels: a camera moving less than one leaves it where it was") {
  const auto target_of = [](float x) {
    return fit_cascades(camera_at({x, 2.0f, 0.0f}), kSlantedSun, kFour, kDistance).cascades[0];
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
  const CascadeCamera camera = camera_at({0.0f, 2.0f, 0.0f});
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
  const Cascades cascades = fit_cascades(camera_at({0.0f, 2.0f, 0.0f}), kSlantedSun, kFour, kDistance);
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
  const Cascades cascades = fit_cascades(camera_at({0.0f, 2.0f, 0.0f}), kSlantedSun, kFour, kDistance);
  const float still = last_cascade_view(cascades, 0.0f).nearer[0].inner;
  CHECK(last_cascade_view(cascades, kStrongWind).nearer[0].inner < still);
  CHECK(still < 1.0f - kTwo * (kShadowFade + kCascadeBlend));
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
  CHECK(glsl_constant(shadows, "CASCADE_BLEND") == doctest::Approx(kCascadeBlend));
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

namespace {

constexpr float kEyeHeight = 2.0f;  // meters
constexpr float kFarMove = 2.0f;    // meters: more than a kept cascade's nearer ones may drift
constexpr int kFirstFar = kSoftShadowCascades;
constexpr int kLastOfFour = kFour - 1;
constexpr float kCalm = 0.0f;
constexpr float kGale = 10.0f;              // a wind whose sway any cascade's texels resolve
constexpr float kSmallCaster = 0.5f;        // meters across a held caster's sphere
constexpr std::uint64_t kDrawnOn = 100;     // the frame a cascade was drawn on
constexpr std::uint64_t kLongAfter = 1000;  // a frame long after it
constexpr float kRebuildMove = 0.75f;       // meters: past kRebuildDrift, within kKeptCascadeDrift
constexpr std::uint64_t kFastFrames = 3;    // frames a fast view takes to move kRebuildMove

Cascades cascades_from(Vector3 position, Vec3 to_sun = kSlantedSun, int count = kFour) {
  return fit_cascades(camera_at(position), normalize(to_sun), count, kDistance);
}

KeptCascade drawn(const Cascades& cascades, int cascade, std::uint64_t frame = kDrawnOn) {
  return kept_cascade(cascades, cascade, normalize(kSlantedSun), frame);
}

bool kept(const KeptCascade& kept, const Cascades& now, int cascade, float wind = kCalm,
          std::uint64_t frame = kLongAfter) {
  return keeps_cascade(kept, now, cascade, {normalize(kSlantedSun), wind, frame});
}

}  // namespace

TEST_CASE("a still view keeps its far cascades for as long as it stands still, and draws the near ones every frame") {
  const Cascades cascades = cascades_from({0.0f, kEyeHeight, 0.0f});
  for (int i = 0; i < cascades.count; ++i) CHECK(kept(drawn(cascades, i), cascades, i) == (i >= kFirstFar));
  // Never drawn: drawn.
  CHECK_FALSE(kept(KeptCascade{}, cascades, kFirstFar));
  // One cascade alone is the whole map: always drawn.
  const Cascades single = cascades_from({0.0f, kEyeHeight, 0.0f}, kSlantedSun, 1);
  CHECK_FALSE(kept(drawn(single, 0), single, 0));
}

TEST_CASE("a kept cascade is drawn again when the sun turns, the view moves away or the map is cut otherwise") {
  const Cascades still = cascades_from({0.0f, kEyeHeight, 0.0f});
  const KeptCascade far = drawn(still, kFirstFar);
  CHECK(kept(far, cascades_from({kNudge, kEyeHeight, 0.0f}), kFirstFar));
  CHECK_FALSE(kept(far, cascades_from({kFarMove, kEyeHeight, 0.0f}), kFirstFar));
  const Vec3 turned_sun = normalize(Vec3{0.8f, 0.6f, 0.0f});
  CHECK_FALSE(keeps_cascade(far, cascades_from({0.0f, kEyeHeight, 0.0f}, turned_sun), kFirstFar,
                            {turned_sun, kCalm, kLongAfter}));
  CHECK_FALSE(kept(far, cascades_from({0.0f, kEyeHeight, 0.0f}, kSlantedSun, kFour - 1), kFirstFar));
  // A nearer cascade cut otherwise (its casters were left out against its old size): drawn.
  KeptCascade resized = far;
  resized.nearer_extents[0] *= kTwo;
  CHECK_FALSE(kept(resized, still, kFirstFar));
}

TEST_CASE(
    "a far cascade is kept for good only while the wind sways foliage by less than the filter's reach in its texels") {
  const Cascades cascades = cascades_from({0.0f, kEyeHeight, 0.0f});
  const Cascade& far = cascades.cascades[kLastOfFour];
  const float texel = far.extent / static_cast<float>(cascade_texels(kFour));
  const float held_wind = kHeldSwayTexels * texel / kSwayPerWind;  // the strongest wind it holds
  CHECK(holds_sway(far, kFour, kCalm));
  CHECK(holds_sway(far, kFour, held_wind * kHalf));
  CHECK_FALSE(holds_sway(far, kFour, held_wind * kTwo));
  // The nearer far cascade, its texels smaller, lets go of the sway at a weaker wind.
  const Cascade& nearer = cascades.cascades[kFirstFar];
  const float nearer_texel = nearer.extent / static_cast<float>(cascade_texels(kFour));
  const float between = kHeldSwayTexels * (texel + nearer_texel) * kHalf / kSwayPerWind;
  CHECK(kept(drawn(cascades, kLastOfFour), cascades, kLastOfFour, between));
  CHECK_FALSE(kept(drawn(cascades, kFirstFar), cascades, kFirstFar, between));
  CHECK(keepable(cascades, kFirstFar));
  CHECK_FALSE(keepable(cascades, 0));  // a near one never
  // Kept in a calm, the wind rising past what it holds draws it again.
  CHECK(kept(drawn(cascades, kLastOfFour), cascades, kLastOfFour));
  CHECK_FALSE(kept(drawn(cascades, kLastOfFour), cascades, kLastOfFour, kGale));
}

TEST_CASE("a moving view draws a kept cascade's next aside once it drifts, and shows the kept one meanwhile") {
  const Cascades still = cascades_from({0.0f, kEyeHeight, 0.0f});
  const KeptCascade far = drawn(still, kFirstFar);
  CHECK_FALSE(wants_rebuild(far, still, kFirstFar, kCalm));
  CHECK_FALSE(wants_rebuild(far, cascades_from({kNudge, kEyeHeight, 0.0f}), kFirstFar, kCalm));
  const Cascades moved = cascades_from({kRebuildMove, kEyeHeight, 0.0f});
  CHECK(wants_rebuild(far, moved, kFirstFar, kCalm));
  CHECK(kept(far, moved, kFirstFar));
  CHECK(build_parts(far, kCalm, kNudge) == kBuildParts);
  // A fast view (as far in a few frames): fewer parts, for the next to be whole in time.
  const int fast = build_parts(far, kCalm, kRebuildMove / static_cast<float>(kFastFrames));
  CHECK(fast >= 1);
  CHECK(fast < kBuildParts);
  // A nearer cascade that drifted as far asks for the next too.
  KeptCascade nearer_moved = far;
  nearer_moved.nearer[0].x -= kRebuildMove;
  CHECK(wants_rebuild(nearer_moved, still, kFirstFar, kCalm));
}

TEST_CASE("in a wind they cannot hold, the far cascades are drawn aside all the time, a few frames each") {
  const Cascades cascades = cascades_from({0.0f, kEyeHeight, 0.0f});
  const KeptCascade far = drawn(cascades, kFirstFar);
  CHECK(wants_rebuild(far, cascades, kFirstFar, kGale));
  CHECK(build_parts(far, kGale, 0.0f) == kSwayBuildParts);
  // Shown while the next is drawn, then one more: no longer.
  const auto shown_for = static_cast<std::uint64_t>(kTwo * kSwayBuildParts);
  CHECK(kept(far, cascades, kFirstFar, kGale, kDrawnOn + shown_for));
  CHECK_FALSE(kept(far, cascades, kFirstFar, kGale, kDrawnOn + shown_for + 1));
}

TEST_CASE("a kept cascade is drawn again when a caster it holds changes in its view, and not for one outside it") {
  const Cascades cascades = cascades_from({0.0f, kEyeHeight, 0.0f});
  const KeptCascade far = drawn(cascades, kFirstFar);
  const Vec3 inside = to_vec3(far.cascade.view.target);
  CHECK(held_changed(far, {{inside, kSmallCaster}}));
  CHECK_FALSE(held_changed(far, {}));
  // Beside the cascade's square, a sphere reaches in by its radius.
  const Vector3 axis = Vector3Normalize(Vector3Subtract(far.cascade.view.position, far.cascade.view.target));
  const Vector3 right = Vector3Normalize(Vector3CrossProduct(far.cascade.view.up, axis));
  const float beyond = far.cascade.extent * kHalf + kSmallCaster * kTwo;
  const Vec3 beside = inside + to_vec3(right) * beyond;
  CHECK_FALSE(held_changed(far, {{beside, kSmallCaster}}));
  CHECK(held_changed(far, {{beside, kSmallCaster * kTwo * kTwo}}));
  // Behind the sun's near plane, or past its far one, nothing is drawn into the cascade.
  CHECK_FALSE(held_changed(far, {{inside + to_vec3(axis) * (far.sun_distance + kFarMove), kSmallCaster}}));
  CHECK_FALSE(held_changed(far, {{inside - to_vec3(axis) * (far.sun_distance * kTwo), kSmallCaster}}));
}

TEST_CASE("a farther cascade's casters left out keep a border as wide as a kept cascade's drift") {
  const Cascades cascades = cascades_from({0.0f, kEyeHeight, 0.0f});
  const float per_meter = kTwo / cascades.cascades[0].extent;
  const float looked_up = 1.0f - kTwo * (kShadowFade + kCascadeBlend);
  CHECK(last_cascade_view(cascades, 0.0f).nearer[0].inner <= looked_up - kKeptCascadeDrift * per_meter);
}
