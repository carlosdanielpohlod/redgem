#include <doctest/doctest.h>

#include <vector>

#include "render/ground_cover.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr int kNode = 4;
constexpr int kGrass = 1;
constexpr int kForest = 2;
constexpr std::size_t kRed = 0;
constexpr std::size_t kGreen = 1;
constexpr std::size_t kBlue = 2;
constexpr std::size_t kCovered = 3;

float color_of(const GroundCover& cover, int layer, std::size_t channel) {
  return cover.colors[static_cast<std::size_t>(layer) * kCoverNumbers + channel];
}

float range_of(const GroundCover& cover, int layer, std::size_t end) {
  return cover.ranges[static_cast<std::size_t>(layer) * kRangeNumbers + end];
}

}  // namespace

TEST_CASE("a layer takes the color of the sets on it, each as much as the ground it covers") {
  const std::vector<CoverShare> shares = {{kGrass, {1.0f, 0.0f, 0.0f}, 3.0f, 20.0f, 25.0f},
                                          {kGrass, {0.0f, 1.0f, 0.0f}, 1.0f, 30.0f, 36.0f}};
  const GroundCover cover = ground_cover(kNode, shares);
  CHECK(cover.node == kNode);
  CHECK(color_of(cover, kGrass, kRed) == doctest::Approx(0.75f));
  CHECK(color_of(cover, kGrass, kGreen) == doctest::Approx(0.25f));
  CHECK(color_of(cover, kGrass, kBlue) == doctest::Approx(0.0f));
  CHECK(color_of(cover, kGrass, kCovered) == doctest::Approx(kWholeCover));
  // From where the nearest set starts fading out to where the farthest one has gone.
  CHECK(range_of(cover, kGrass, 0) == doctest::Approx(20.0f));
  CHECK(range_of(cover, kGrass, 1) == doctest::Approx(36.0f));
}

TEST_CASE("a layer no set covers, or only sets that cover no ground, takes nothing over") {
  const GroundCover cover = ground_cover(kNode, {{kGrass, {1.0f, 1.0f, 1.0f}, 0.0f, 20.0f, 25.0f}});
  for (int layer : {0, kGrass, kForest}) CHECK(color_of(cover, layer, kCovered) == 0.0f);
}

TEST_CASE("a set on a layer the terrain cannot have is left out") {
  const GroundCover cover = ground_cover(kNode, {{kMaxTerrainLayers, {1.0f, 1.0f, 1.0f}, 1.0f, 20.0f, 25.0f},
                                                 {-1, {1.0f, 1.0f, 1.0f}, 1.0f, 20.0f, 25.0f}});
  for (int layer = 0; layer < kMaxTerrainLayers; ++layer) CHECK(color_of(cover, layer, kCovered) == 0.0f);
}

TEST_CASE("a set covers its copies' footprints, each scaled as the copy is") {
  ScatterSet set;
  Transform small;
  small.scale = {0.5f, 1.0f, 0.5f};
  Transform large;
  large.scale = {2.0f, 1.0f, 2.0f};
  set.places = {small, large};
  Bounds bounds;
  bounds.include({-1.0f, 0.0f, -1.0f});
  bounds.include({1.0f, 3.0f, 1.0f});  // 2 by 2 meters seen from above
  CHECK(covered_ground(set, bounds) == doctest::Approx(4.0f * 0.25f + 4.0f * 4.0f));
}

TEST_CASE("a set's tint is its own times its copies' mean one") {
  ScatterSet set;
  set.tint = {0.5f, 1.0f, 1.0f};
  CHECK(mean_tint(set).x == doctest::Approx(0.5f));
  set.tints = {{1.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 1.0f}};
  const Vec3 tint = mean_tint(set);
  CHECK(tint.x == doctest::Approx(0.25f));
  CHECK(tint.y == doctest::Approx(0.5f));
  CHECK(tint.z == doctest::Approx(1.0f));
}

TEST_CASE("a set's cover source: its terrain and layer, its tint, its ground and where it fades out") {
  constexpr int kMesh = 7;
  ScatterSet set;
  set.cover_node = kNode;
  set.cover_layer = kGrass;
  set.tint = {0.5f, 1.0f, 0.25f};
  set.visible_to = 30.0f;
  set.fade = 6.0f;
  set.places = {Transform{}};
  Bounds bounds;
  bounds.include({-1.0f, 0.0f, -1.0f});
  bounds.include({1.0f, 1.0f, 1.0f});
  const CoverSource source = cover_source(set, kMesh, bounds);
  CHECK(source.node == kNode);
  CHECK(source.mesh == kMesh);
  CHECK(source.share.layer == kGrass);
  CHECK(source.share.color.y == doctest::Approx(1.0f));
  CHECK(source.share.weight == doctest::Approx(4.0f));
  CHECK(source.share.from == doctest::Approx(24.0f));
  CHECK(source.share.to == doctest::Approx(30.0f));
}
