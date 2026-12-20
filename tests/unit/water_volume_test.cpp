#include <doctest/doctest.h>

#include <cmath>

#include "app/scene_water.hpp"
#include "render/underwater.hpp"
#include "scene/water_volume.hpp"
#include "scene/water_waves.hpp"

using namespace redgem;

namespace {

constexpr float kPondHeight = 1.0f;
constexpr double kStill = 0.0;  // seconds into the waves' clock
constexpr float kPoolHeight = 3.0f;
constexpr float kWaves = 0.2f;
constexpr Vec3 kRedAbsorption{0.9f, 0.1f, 0.05f};
constexpr int kCrossingSamples = 200;
constexpr float kCrossingReach = 0.5f;  // meters above and below the surface the camera passes
constexpr float kLargestStep = 0.05f;   // of the look, between samples a few millimeters apart

PrimitiveDesc quad(float left, float right, float height, int material) {
  PrimitiveDesc primitive;
  primitive.material = material;
  primitive.positions = {left, height, -5.0f, right, height, -5.0f, right, height, 5.0f, left, height, 5.0f};
  primitive.normals = {0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f};
  primitive.indices = {0, 1, 2, 0, 2, 3};
  return primitive;
}

// A pond from x -5 to 5 at height 1, a raised pool over its right half at height 3, and a dry slab.
SceneDesc ponds() {
  SceneDesc desc;
  MaterialDesc water;
  water.water.enabled = true;
  water.water.wave_height = kWaves;
  water.water.absorption = kRedAbsorption;
  desc.materials = {water, MaterialDesc{}};
  desc.meshes = {MeshDesc{"Pond", {quad(-5.0f, 5.0f, kPondHeight, 0)}, {}, {}, {}},
                 MeshDesc{"Pool", {quad(0.0f, 5.0f, kPoolHeight, 0)}, {}, {}, {}},
                 MeshDesc{"Slab", {quad(10.0f, 20.0f, 0.0f, 1)}, {}, {}, {}}};
  for (int mesh = 0; mesh < 3; ++mesh) {
    NodeDesc node;
    node.name = desc.meshes[static_cast<std::size_t>(mesh)].name;
    node.mesh = mesh;
    desc.nodes.push_back(node);
  }
  return desc;
}

struct Ponds {
  SceneDesc desc = ponds();
  Scene scene = Scene::from_desc(desc);
  std::vector<WaterSurface> surfaces = water_surfaces(scene, desc);
};

}  // namespace

TEST_CASE("the water over a column is its highest surface, and nothing outside every footprint") {
  Ponds ponds;
  REQUIRE(ponds.surfaces.size() == 2);  // the slab's material is not water
  const auto pond = water_column_at(ponds.surfaces, -2.0f, 0.0f);
  REQUIRE(pond);
  CHECK(pond->height == doctest::Approx(kPondHeight));
  const auto pool = water_column_at(ponds.surfaces, 2.0f, 0.0f);
  REQUIRE(pool);
  CHECK(pool->height == doctest::Approx(kPoolHeight));
  CHECK(pool->surface->water.wave_height == doctest::Approx(kWaves));
  CHECK_FALSE(water_column_at(ponds.surfaces, 15.0f, 0.0f));
  CHECK_FALSE(water_column_at(ponds.surfaces, -2.0f, 8.0f));
}

TEST_CASE("a point is under water below its column's surface, and its depth says how far") {
  Ponds ponds;
  CHECK(water_under(ponds.surfaces, {-2.0f, 0.0f, 0.0f}));
  CHECK_FALSE(water_under(ponds.surfaces, {-2.0f, 2.0f, 0.0f}));
  CHECK(water_under(ponds.surfaces, {2.0f, 2.0f, 0.0f}));  // in the raised pool
  CHECK_FALSE(water_under(ponds.surfaces, {15.0f, -10.0f, 0.0f}));
  CHECK(*water_depth(ponds.surfaces, {-2.0f, -1.5f, 0.0f}) == doctest::Approx(2.5f));
  CHECK(*water_depth(ponds.surfaces, {-2.0f, 1.5f, 0.0f}) == doctest::Approx(-0.5f));
  CHECK_FALSE(water_depth(ponds.surfaces, {NAN, 0.0f, 0.0f}));
}

TEST_CASE("under a raised pool a point is in the pond below it, and above both it is over the pool") {
  Ponds ponds;
  CHECK(*water_depth(ponds.surfaces, {2.0f, 0.0f, 0.0f}) == doctest::Approx(kPondHeight));
  CHECK(*water_depth(ponds.surfaces, {2.0f, 5.0f, 0.0f}) == doctest::Approx(kPoolHeight - 5.0f));
  CHECK(water_column_over(ponds.surfaces, {2.0f, 2.0f, 0.0f})->height == doctest::Approx(kPoolHeight));
  CHECK(water_column_at(ponds.surfaces, 2.0f, 0.0f)->height == doctest::Approx(kPoolHeight));  // the top one
}

TEST_CASE("the camera's view of the water carries how deep it is and the surface's look") {
  Ponds ponds;
  const UnderwaterView under = underwater_view(ponds.surfaces, {-2.0f, 0.0f, 0.0f}, kStill);
  CHECK(under.water);
  CHECK(under.depth == doctest::Approx(kPondHeight + water_heave(ponds.surfaces[0].water, -2.0f, 0.0f, kStill).height));
  CHECK(under.band == doctest::Approx(kUnderwaterBand));
  CHECK(under.absorption.x == doctest::Approx(kRedAbsorption.x));
  CHECK(underwater_amount(under) == 1.0f);
  CHECK(underwater_amount(underwater_view(ponds.surfaces, {-2.0f, 5.0f, 0.0f}, kStill)) == 0.0f);
  CHECK_FALSE(underwater_view(ponds.surfaces, {15.0f, 0.0f, 0.0f}, kStill).water);
  CHECK(underwater_amount(UnderwaterView{}) == 0.0f);
}

TEST_CASE("crossing the surface fades the underwater look in steadily, with no jump to flicker") {
  UnderwaterView view;
  view.water = true;
  float before = 0.0f;
  for (int i = 0; i <= kCrossingSamples; ++i) {
    view.depth = -kCrossingReach + kTwo * kCrossingReach * static_cast<float>(i) / kCrossingSamples;
    const float amount = underwater_amount(view);
    CHECK(amount >= before);
    CHECK(amount - before <= kLargestStep);
    before = amount;
  }
  CHECK(before == 1.0f);
  view.depth = -kUnderwaterMinBand;  // just above the surface: still clear
  CHECK(underwater_amount(view) == 0.0f);
  view.depth = 0.0f;
  CHECK(underwater_amount(view) > 0.0f);
  CHECK(underwater_amount(view) < kHalf);
  view.depth = view.band;
  CHECK(underwater_amount(view) == 1.0f);
}

TEST_CASE("asked with the waves on, the water's surface and depths are the waves' at that moment") {
  constexpr double kLater = 1.7;
  Ponds ponds;
  const WaterDesc& water = ponds.surfaces[0].water;
  for (const double seconds : {kStill, kLater}) {
    const float heave = water_heave(water, -2.0f, 0.0f, seconds).height;
    CHECK(waved_column_at(ponds.surfaces, -2.0f, 0.0f, seconds)->height == doctest::Approx(kPondHeight + heave));
    CHECK(*waved_depth(ponds.surfaces, {-2.0f, 0.0f, 0.0f}, seconds) == doctest::Approx(kPondHeight + heave));
    CHECK(waved_under(ponds.surfaces, {-2.0f, kPondHeight + heave - kWaves * 0.01f, 0.0f}, seconds));
    CHECK_FALSE(waved_under(ponds.surfaces, {-2.0f, kPondHeight + heave + kWaves * 0.01f, 0.0f}, seconds));
  }
  CHECK(water_heave(water, -2.0f, 0.0f, kStill).height != water_heave(water, -2.0f, 0.0f, kLater).height);
  CHECK_FALSE(waved_column_at(ponds.surfaces, 15.0f, 0.0f, kLater));
  CHECK_FALSE(waved_depth(ponds.surfaces, {NAN, 0.0f, 0.0f}, kLater));
}

TEST_CASE("a camera half a meter under the waves of a big sea has the whole underwater look, in a trough too") {
  constexpr float kBigWaves = 1.5f;
  constexpr float kUnder = 0.5f;
  Ponds ponds;
  ponds.surfaces[0].water.wave_height = kBigWaves;
  for (const double seconds : {0.0, 0.9, 2.3}) {
    const float surface = waved_column_at(ponds.surfaces, -2.0f, 0.0f, seconds)->height;
    const UnderwaterView view = underwater_view(ponds.surfaces, {-2.0f, surface - kUnder, 0.0f}, seconds);
    CHECK(view.depth == doctest::Approx(kUnder));
    CHECK(underwater_amount(view) == 1.0f);
  }
}
