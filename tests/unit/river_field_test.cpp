// A river's field (scene/river_field.hpp): its water parts round rock and runs faster beside it,
// foam trails on behind rock and fades downstream, and white water foams. What stands in a river
// (scene/river_solids.hpp): rock, not leaves nor water over it.
#include <doctest/doctest.h>

#include <cmath>
#include <vector>

#include "scene/river_field.hpp"
#include "scene/props.hpp"
#include "scene/river_solids.hpp"
#include "scene/scene.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;

namespace {

constexpr float kWidth = 6.0f;
constexpr float kLength = 40.0f;
constexpr float kSpeed = 1.5f;
constexpr float kRockAlong = 15.0f;       // meters along the river: a rock in its middle
constexpr float kRockHalf = 0.6f;         // meters: half its size
constexpr float kBeside = 1.2f;           // meters from the river's middle: beside the rock
constexpr float kBefore = 1.0f;           // meters before the rock
constexpr float kNear = 2.0f;             // meters from the rock, up or down the river
constexpr float kFar = 20.0f;             // meters down the river from the rock
constexpr float kLevelTolerance = 0.05f;  // m/s
constexpr double kMoreFoam = 3.0;
constexpr double kSomeFoam = 0.2;
constexpr double kMostFoamBehind = 0.8;
constexpr double kFadedFoam = 0.1;
constexpr double kBankFoam = 0.35;

RiverShape straight(float drop = 0.0f) {
  return {{{{0.0f, 0.0f, 0.0f}, kWidth}, {{0.0f, -drop, kLength}, kWidth}}, kSpeed, 0.0f};
}

bool rock(Vec3 point) { return std::fabs(point.x) < kRockHalf && std::fabs(point.z - kRockAlong) < kRockHalf; }

float speed(const FlowFieldTexel& texel) { return std::hypot(texel.across, texel.along); }

}  // namespace

TEST_CASE("a river's field with nothing in it runs evenly along it") {
  const FlowField field = river_field(straight(), {});
  REQUIRE(field.rows > 0);
  for (float across : {-2.0f, 0.0f, 2.0f}) {
    const FlowFieldTexel& here = field.near(across, kLength * 0.5f);
    CHECK(std::fabs(here.along - kSpeed) < kLevelTolerance);
    CHECK(std::fabs(here.across) < kLevelTolerance);
  }
  CHECK(field.near(0.0f, kLength * 0.5f).foam < 0.05f);
}

namespace {

constexpr float kThread = 0.02f;  // meters: a river narrowed to far less than a texel at its end

}  // namespace

TEST_CASE("a river narrowed to less than a texel still runs on down between its banks") {
  const RiverShape narrowing{{{{0.0f, 0.0f, 0.0f}, kWidth}, {{0.0f, 0.0f, kLength}, kThread}}, kSpeed, 0.0f};
  const FlowField field = river_field(narrowing, {});
  CHECK(field.near(0.0f, kLength * 0.995f).along > 0.0f);
  CHECK(field.near(0.0f, kLength * 0.5f).along > kSpeed * 0.5f);
}

TEST_CASE("a river's water parts round a rock, faster beside it and slower before it") {
  const FlowField field = river_field(straight(), rock);
  const float upstream = kRockAlong - kRockHalf - kBefore;
  CHECK(field.near(-kBeside, upstream).across * field.near(kBeside, upstream).across < 0.0f);
  CHECK(std::fabs(field.near(-kBeside, upstream).across) > kLevelTolerance);
  CHECK(speed(field.near(kBeside, kRockAlong)) > kSpeed + kLevelTolerance);
  CHECK(speed(field.near(0.0f, kRockAlong - kRockHalf - field.step)) < kSpeed);
  CHECK(speed(field.near(0.0f, kRockAlong)) == 0.0f);  // (in the rock)
}

TEST_CASE("foam trails on behind a rock, and fades far downstream") {
  const FlowField field = river_field(straight(), rock);
  const double before = field.near(0.0f, kRockAlong - kRockHalf - kNear).foam;
  const double behind = field.near(0.0f, kRockAlong + kRockHalf + kNear).foam;
  const double far = field.near(0.0f, kRockAlong + kRockHalf + kFar).foam;
  CHECK(behind > before * kMoreFoam);
  CHECK(behind > kSomeFoam);
  CHECK(behind < kMostFoamBehind);  // (a streak, not a white sheet down the river)
  CHECK(far < kFadedFoam);
}

TEST_CASE("a river's banks foam only in a thin line along them") {
  const FlowField field = river_field(straight(), {});
  CHECK(field.near(kWidth * 0.5f - field.texel, kLength * 0.5f).foam < kBankFoam);
  CHECK(field.near(kWidth * 0.25f, kLength * 0.5f).foam < kFadedFoam);
}

TEST_CASE("a steep river foams where it is calm on the level") {
  const FlowField level = river_field(straight(), {});
  const FlowField steep = river_field(straight(kLength * 0.3f), {});
  CHECK(steep.near(0.0f, kLength * 0.5f).foam > level.near(0.0f, kLength * 0.5f).foam + 0.2f);
  CHECK(steep.near(0.0f, kLength * 0.5f).churn > level.near(0.0f, kLength * 0.5f).churn);
}

namespace {

constexpr float kGroundAlong = 25.0f;  // meters along the river: ground over its water, bank to bank
constexpr float kGroundHalf = 0.5f;
constexpr float kPebble = 0.1f;  // meters: half a stone smaller than a texel

bool ground_across(Vec3 point) { return std::fabs(point.z - kGroundAlong) < kGroundHalf; }
bool pebble(Vec3 point) { return std::fabs(point.x) < kPebble && std::fabs(point.z - kRockAlong) < kPebble; }

}  // namespace

TEST_CASE("ground over a river from bank to bank does not stop its water") {
  const FlowField field = river_field(straight(), ground_across);
  for (float along : {kLength * 0.25f, kGroundAlong, kLength * 0.8f})
    CHECK(std::fabs(field.near(0.0f, along).along - kSpeed) < kLevelTolerance);
  CHECK(field.near(0.0f, kGroundAlong).foam < kFadedFoam);
}

namespace {

constexpr float kSpurOut = 1.5f;  // meters a bank's ground reaches out into the river

// Ground reaching out from both banks, facing each other.
bool spurs(Vec3 point) {
  return std::fabs(point.x) > kWidth * 0.5f - kSpurOut && std::fabs(point.z - kRockAlong) < kRockHalf;
}

}  // namespace

TEST_CASE("ground reaching out from a bank turns the water as a bank does, foaming only thinly") {
  const FlowField field = river_field(straight(), spurs);
  const float inside = -kWidth * 0.5f + kSpurOut * 0.5f;
  CHECK(speed(field.near(inside, kRockAlong)) == 0.0f);
  CHECK(field.near(inside, kRockAlong + kRockHalf + kNear).foam < kBankFoam);
  CHECK(field.near(-kWidth * 0.5f + kSpurOut + field.texel, kRockAlong + kNear).foam < kBankFoam);
}

TEST_CASE("a stone smaller than a texel or two leaves no fleck of foam") {
  const FlowField field = river_field(straight(), pebble);
  CHECK(field.near(0.0f, kRockAlong).foam < kFadedFoam);
  CHECK(field.near(0.0f, kRockAlong + kNear).foam < kFadedFoam);
}

// --- What stands out of a river's water (scene/river_solids.hpp) ----------------------------------

namespace {

constexpr int kRockMaterial = 0;
constexpr int kLeafMaterial = 1;
constexpr int kWaterMaterial = 2;
constexpr float kCardOver = 1.5f;             // meters over the water: a leaf card hanging over it
constexpr Vec3 kTallRock{1.0f, 12.0f, 1.0f};  // meters: far taller than it reaches over the water
constexpr int kRocks = 40;
constexpr float kRockApart = 0.0437f;  // meters: no round number, for its corners to be none
constexpr int kSeamPoints = 64;
constexpr double kCoarseLevelTo = 0.2;  // of the view's height: a coarser level, drawn while smaller

MeshDesc shape_mesh(PrimitiveShape shape, int material) {
  MeshDesc mesh{"Shape", {make_primitive(shape)}, {}, {}, {}};
  mesh.primitives.front().material = material;
  for (std::size_t i = 0; i < mesh.primitives.front().positions.size(); i += 3)
    mesh.bounds.include(vec3_from(&mesh.primitives.front().positions[i]));
  return mesh;
}

NodeDesc placed(int mesh, Vec3 position, Vec3 scale) {
  NodeDesc node;
  node.name = "Placed";
  node.mesh = mesh;
  node.local.position = position;
  node.local.scale = scale;
  return node;
}

// A rock (a cube) standing out of a straight river, a leaf card over the water beside it, and a
// sheet of water (a waterfall's) across the river further down.
SceneDesc rocky_river(Vec3 rock_size) {
  SceneDesc desc;
  MaterialDesc rock;
  rock.name = "Rock";
  MaterialDesc leaf;
  leaf.name = "Leaf";
  leaf.alpha_mode = AlphaMode::Mask;
  MaterialDesc water;
  water.name = "Water";
  water.water.enabled = true;
  desc.materials = {rock, leaf, water};
  desc.meshes = {shape_mesh(PrimitiveShape::Cube, kRockMaterial), shape_mesh(PrimitiveShape::Plane, kLeafMaterial),
                 shape_mesh(PrimitiveShape::Plane, kWaterMaterial)};
  desc.nodes = {placed(0, {0.0f, 0.0f, kRockAlong}, rock_size), placed(1, {2.0f, kCardOver, kRockAlong}, Vec3::one()),
                placed(2, {0.0f, kCardOver, kRockAlong + kNear}, {kWidth, 1.0f, 1.0f})};
  return desc;
}

}  // namespace

TEST_CASE("a river's solids are the rock standing out of it, not leaves or water over it") {
  const SceneDesc desc = rocky_river({kRockHalf * 2.0f, 2.0f, kRockHalf * 2.0f});
  const Scene scene = Scene::from_desc(desc);
  const RiverSolids solids(scene, desc, straight());
  CHECK(solids.solid({0.0f, 0.0f, kRockAlong}));
  CHECK_FALSE(solids.solid({0.0f, 0.0f, kRockAlong - kNear}));
  CHECK_FALSE(solids.solid({2.0f, 0.0f, kRockAlong}));          // (under the leaf card)
  CHECK_FALSE(solids.solid({0.0f, 0.0f, kRockAlong + kNear}));  // (under the falling water)
}

TEST_CASE("no water gets through a rock where two of its faces meet") {
  // (A cube's top is two triangles: points along the line between them, for rocks here and there.)
  int through = 0;
  for (int rock = 0; rock < kRocks; ++rock) {
    SceneDesc desc = rocky_river({kRockHalf * 2.0f, 2.0f, kRockHalf * 2.0f});
    const Vec3 at{static_cast<float>(rock) * kRockApart - 1.0f, 0.0f,
                  kRockAlong + static_cast<float>(rock) * kRockApart};
    desc.nodes.front().local.position = at;
    const Scene scene = Scene::from_desc(desc);
    const RiverSolids solids(scene, desc, straight());
    for (int i = 1; i < kSeamPoints; ++i) {
      const float along = kRockHalf * (2.0f * static_cast<float>(i) / kSeamPoints - 1.0f);
      for (const float side : {along, -along}) through += solids.solid(at + Vec3{along, 0.0f, side}) ? 0 : 1;
    }
  }
  CHECK(through == 0);
}

TEST_CASE("a rock far taller than the water's reach over it still stands in it") {
  const SceneDesc desc = rocky_river(kTallRock);
  const Scene scene = Scene::from_desc(desc);
  CHECK(RiverSolids(scene, desc, straight()).solid({0.0f, 0.0f, kRockAlong}));
}

TEST_CASE("only a rock's finest level of detail stands in a river, not its coarser ones round it") {
  SceneDesc desc = rocky_river({kRockHalf * 2.0f, 2.0f, kRockHalf * 2.0f});
  NodeDesc coarse = placed(0, {0.0f, 0.0f, kRockAlong + kNear}, Vec3::one());  // (a level on its own)
  coarse.props[props::kScreenSizeTo] = kCoarseLevelTo;
  coarse.props[props::kLodRadius] = 1.0;
  desc.nodes.push_back(coarse);
  const Scene scene = Scene::from_desc(desc);
  const RiverSolids solids(scene, desc, straight());
  CHECK(solids.solid({0.0f, 0.0f, kRockAlong}));
  CHECK_FALSE(solids.solid({0.0f, 0.0f, kRockAlong + kNear}));
}

TEST_CASE("a river's field parts round the rock its scene's meshes stand in it") {
  const SceneDesc desc = rocky_river({kRockHalf * 2.0f, 2.0f, kRockHalf * 2.0f});
  const Scene scene = Scene::from_desc(desc);
  const RiverSolids solids(scene, desc, straight());
  const FlowField field = river_field(straight(), [&solids](Vec3 point) { return solids.solid(point); });
  CHECK(speed(field.near(0.0f, kRockAlong)) == 0.0f);
  CHECK(speed(field.near(kBeside, kRockAlong)) > kSpeed + kLevelTolerance);
}
