#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "render/crown_shade.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::render_math;
using redgem::test::kTolerance;

namespace {

constexpr int kLeaves = 0;
constexpr int kBark = 1;
constexpr float kFull = 1.0f;
constexpr float kHalfOn = 0.5f;
constexpr float kTrunkTop = 2.0f;   // meters: where the leaves start
constexpr float kCrownTop = 6.0f;   // meters
constexpr float kCrownHalf = 2.0f;  // meters either side
constexpr float kQuarter = 0.25f;   // of a 2 m half width: half a meter
constexpr float kMidCrown = (kTrunkTop + kCrownTop) * 0.5f;

PrimitiveDesc part_of(int material, std::vector<float> positions) {
  PrimitiveDesc part;
  part.material = material;
  part.positions = std::move(positions);
  return part;
}

// A trunk from the ground up to kTrunkTop, and leaves from there to kCrownTop, kCrownHalf either side.
MeshDesc tree() {
  MeshDesc mesh;
  mesh.primitives = {part_of(kBark, {0.0f, 0.0f, 0.0f, 0.0f, kTrunkTop, 0.0f}),
                     part_of(kLeaves, {-kCrownHalf, kTrunkTop, -kCrownHalf, kCrownHalf, kCrownTop, kCrownHalf})};
  mesh.bounds.include({-kCrownHalf, 0.0f, -kCrownHalf});
  mesh.bounds.include({kCrownHalf, kCrownTop, kCrownHalf});
  return mesh;
}

MaterialDesc cut_out_leaf() {
  MaterialDesc material;
  material.base_color_image = 0;
  material.alpha_mode = AlphaMode::Mask;
  return material;
}

}  // namespace

TEST_CASE("a tree's crown is the box round its leaves, the trunk left out") {
  const Bounds crown = crown_box(tree(), {cut_out_leaf(), MaterialDesc{}});
  REQUIRE(crown.valid);
  CHECK(crown.min.y == doctest::Approx(kTrunkTop).epsilon(kTolerance));
  CHECK(crown.max.y == doctest::Approx(kCrownTop).epsilon(kTolerance));
}

TEST_CASE("a mesh with no leaves has its whole box as its crown") {
  MaterialDesc said_not = cut_out_leaf();
  said_not.foliage = false;
  const Bounds crown = crown_box(tree(), {said_not, MaterialDesc{}});
  CHECK(crown.min.y == doctest::Approx(0.0f).epsilon(kTolerance));
  CHECK(crown.max.y == doctest::Approx(kCrownTop).epsilon(kTolerance));
}

TEST_CASE("only foliage is shaded by its crown") {
  MaterialDesc leaf;
  leaf.foliage = true;
  CHECK(crown_strength_of(leaf, kHalfOn) == doctest::Approx(kHalfOn).epsilon(kTolerance));
  CHECK(crown_strength_of(MaterialDesc{}, kHalfOn) == doctest::Approx(0.0f).epsilon(kTolerance));
}

TEST_CASE("a leaf's place in its crown runs from -1 to 1 each way, a flat crown's across it too") {
  Bounds crown;
  crown.include({-kCrownHalf, kTrunkTop, 0.0f});
  crown.include({kCrownHalf, kCrownTop, 0.0f});
  const Vec3 top = crown_point(crown, {kCrownHalf * kHalfOn, kCrownTop, 0.0f});
  CHECK(top.x == doctest::Approx(kHalfOn).epsilon(kTolerance));
  CHECK(top.y == doctest::Approx(1.0f).epsilon(kTolerance));
  CHECK(top.z == doctest::Approx(0.0f).epsilon(kTolerance));
  // A flat crown reaches a share of its width across it.
  const Vec3 in_front = crown_point(crown, {0.0f, kMidCrown, kCrownHalf * kQuarter});
  CHECK(in_front.z == doctest::Approx(kQuarter / kCrownLeastShare).epsilon(kTolerance));
}

TEST_CASE("a crown's heart and underside keep less of the sky's light than its top shell") {
  const float top = crown_shade({0.0f, 1.0f, 0.0f}, kFull);
  const float heart = crown_shade(Vec3::zero(), kFull);
  const float under = crown_shade({0.0f, -1.0f, 0.0f}, kFull);
  const float side = crown_shade({1.0f, 0.0f, 0.0f}, kFull);
  CHECK(top == doctest::Approx(1.0f).epsilon(kTolerance));
  CHECK(heart == doctest::Approx(kCrownDarkest).epsilon(kTolerance));
  CHECK(heart < under);
  CHECK(under < side);
  CHECK(side < top);
}

TEST_CASE("no strength shades nothing, and nothing under the crown is shaded") {
  CHECK(crown_shade(Vec3::zero(), 0.0f) == doctest::Approx(1.0f).epsilon(kTolerance));
  const float below = -1.0f - kCrownBelowFade;
  CHECK(crown_shade({0.0f, below, 0.0f}, kFull) == doctest::Approx(1.0f).epsilon(kTolerance));
}

TEST_CASE("a flat, wide patch (grass, ground cover) is no crown: it is not shaded") {
  Bounds patch;
  patch.include({-kCrownHalf, 0.0f, -kCrownHalf});
  patch.include({kCrownHalf, kCrownHalf * kQuarter, kCrownHalf});
  CHECK_FALSE(shaded_crown(patch));
  CHECK(crown_reach(patch).y == doctest::Approx(0.0f).epsilon(kTolerance));
  CHECK(shaded_crown(crown_box(tree(), {cut_out_leaf(), MaterialDesc{}})));
}

TEST_CASE("the lit shader takes the crown shade's numbers from the engine") {
  const std::string constants = crown_shade_constants();
  for (const char* name : {"CROWN_DARKEST", "CROWN_UNDERSIDE", "CROWN_SUN_SHARE", "CROWN_BELOW_FADE", "CROWN_TINY"})
    CHECK(constants.find(std::string("const float ") + name) != std::string::npos);
  CHECK(constants.find(',') == std::string::npos);  // (GLSL numbers take a point)
}
