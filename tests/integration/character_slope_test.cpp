// A character on a walkable slope: left alone it stays where it stands (gravity does not slide it
// down the hill), and it still walks up and down the slope when asked. Fixed steps only.

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <memory>

#include "core/config.hpp"
#include "core/math.hpp"
#include "physics/physics_world.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {

constexpr float kDt = config::kDefaultFixedDeltaSeconds;
constexpr int kStepsPerSecond = 60;
constexpr int kSettleSteps = kStepsPerSecond * 2;
constexpr int kStandSeconds = 10;
// How far a character left alone may move in all that time: less than a millimetre.
constexpr float kStandStillEpsilon = 0.001f;

enum Ids : ObjectId { kGround = 0, kHero = 1 };

constexpr float kRadius = 0.4f;
constexpr float kHeight = 1.8f;
constexpr Vec3 kHeroHalf{kRadius, kHeight / 2, kRadius};
// A hill rising toward -X (a slope the character may walk on, under its 50 degree limit).
constexpr float kGentleSlopeDegrees = 20.0f;
constexpr float kSteepWalkableSlopeDegrees = 40.0f;
constexpr float kTooSteepSlopeDegrees = 65.0f;  // over the character's 50 degree limit
// A second on a slope too steep to walk on slides a character at least this far down it.
constexpr float kSlidEnough = 1.0f;
constexpr Vec3 kHillHalf{30.0f, 0.5f, 30.0f};
constexpr float kDropAbove = 3.0f;  // how high over the hill's middle the character starts: clear of it
constexpr float kWalkSpeed = 4.0f;
// A second of walking at kWalkSpeed covers at least this share of its ground along X, up or down
// (uphill less than all of it: the slope takes the part of the walk that goes into it).
constexpr float kWalkedShare = 0.5f;
constexpr float kWalkedEnough = kWalkSpeed * kWalkedShare;

// Rolling ground as a game's terrain is: a mesh of triangles, rising toward -X like the hill, with
// bumps, so that the triangles under the character lean a few degrees apart.
constexpr int kGroundCells = 40;            // along each side
constexpr float kGroundCellSize = 0.5f;     // metres
constexpr float kGroundRise = 0.35f;        // metres up for each metre toward -X (about 20 degrees)
constexpr float kBumpHeight = 0.15f;        // metres
constexpr float kBumpsPerMetre = 0.6f;      // radians of the bumps' wave a metre
constexpr Vec3 kGroundHalf{kGroundCells * kGroundCellSize / 2, 5.0f, kGroundCells * kGroundCellSize / 2};

float ground_height(float x, float z) {
  return -kGroundRise * x + kBumpHeight * std::sin(x * kBumpsPerMetre) * std::cos(z * kBumpsPerMetre);
}

void add_ground_vertex(PrimitiveDesc& ground, int column, int row) {
  const float x = column * kGroundCellSize - kGroundHalf.x;
  const float z = row * kGroundCellSize - kGroundHalf.z;
  ground.positions.insert(ground.positions.end(), {x, ground_height(x, z), z});
  ground.normals.insert(ground.normals.end(), {0.0f, 1.0f, 0.0f});
}

void add_ground_cell(PrimitiveDesc& ground, int column, int row) {
  const auto at = [](int c, int r) { return static_cast<std::uint32_t>(r * (kGroundCells + 1) + c); };
  const std::uint32_t a = at(column, row), b = at(column + 1, row);
  const std::uint32_t c = at(column + 1, row + 1), d = at(column, row + 1);
  ground.indices.insert(ground.indices.end(), {a, c, b, a, d, c});
}

MeshDesc rolling_ground() {
  PrimitiveDesc ground;
  for (int row = 0; row <= kGroundCells; ++row) {
    for (int column = 0; column <= kGroundCells; ++column) add_ground_vertex(ground, column, row);
  }
  for (int row = 0; row < kGroundCells; ++row) {
    for (int column = 0; column < kGroundCells; ++column) add_ground_cell(ground, column, row);
  }
  MeshDesc mesh;
  mesh.primitives = {ground};
  return mesh;
}

Bounds box_bounds(Vec3 half) {
  Bounds bounds;
  bounds.include(-half);
  bounds.include(half);
  return bounds;
}

BodyDesc body(ObjectId id, const PropertyMap& props, Transform world, Vec3 half) {
  BodyDesc desc;
  desc.object = id;
  desc.config = body_config_from_props(props);
  desc.world = world;
  desc.bounds = box_bounds(half);
  return desc;
}

Transform hill_pose(float degrees) {
  Transform pose;
  pose.position = {0.0f, -kHillHalf.y, 0.0f};
  pose.rotation = quat_from_axis_angle(Vec3{0.0f, 0.0f, -1.0f}, degrees_to_radians(degrees));
  return pose;
}

Transform hero_pose() {
  Transform pose;
  pose.position = {0.0f, kDropAbove, 0.0f};
  return pose;
}

struct Hill {
  std::unique_ptr<PhysicsWorld> world = create_jolt_physics_world({0.0f, config::kGravityY, 0.0f});

  explicit Hill(float degrees, int settle_steps = kSettleSteps) {
    const PropertyMap solid{{"collider", std::string("box")}};
    REQUIRE_FALSE(world->add_object(body(kGround, solid, hill_pose(degrees), kHillHalf)));
    add_hero(settle_steps);
  }

  // Rolling mesh ground instead of a box.
  explicit Hill(const MeshDesc& ground) {
    BodyDesc desc = body(kGround, {{"collider", std::string("mesh")}}, Transform{}, kGroundHalf);
    desc.mesh = &ground;
    REQUIRE_FALSE(world->add_object(desc));
    add_hero(kSettleSteps);
  }

  void add_hero(int settle_steps) {
    REQUIRE_FALSE(world->add_object(body(kHero, {{"body", std::string("character")}}, hero_pose(), kHeroHalf)));
    run(settle_steps);
  }

  void run(int steps) {
    for (int i = 0; i < steps; ++i) world->step(kDt);
  }

  Vec3 at() const { return world->simulated_pose(kHero)->position; }

  float walked_x(Vec3 velocity) {
    const float from = at().x;
    world->set_character_move(kHero, velocity);
    run(kStepsPerSecond);
    world->set_character_move(kHero, Vec3{});
    return at().x - from;
  }
};

void check_stands_still(Hill& hill) {
  REQUIRE(hill.world->character_grounded(kHero));
  const Vec3 from = hill.at();
  hill.run(kStepsPerSecond * kStandSeconds);
  CHECK(length(hill.at() - from) < kStandStillEpsilon);
  CHECK(hill.world->character_grounded(kHero));
}

void check_stands_still(float degrees) {
  Hill hill(degrees);
  check_stands_still(hill);
}

}  // namespace

TEST_CASE("a character left alone on a walkable slope does not slide down it") {
  SUBCASE("a gentle slope") { check_stands_still(kGentleSlopeDegrees); }
  SUBCASE("a steep slope it can still walk on") { check_stands_still(kSteepWalkableSlopeDegrees); }
}

TEST_CASE("a character left alone on rolling mesh ground does not creep over it") {
  const MeshDesc ground = rolling_ground();
  for (const Vec3 start : {Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.3f, 0.0f, -2.1f}, Vec3{-3.7f, 0.0f, 2.6f}}) {
    CAPTURE(start.x);
    Hill hill(ground);
    hill.world->set_character_state(kHero, {start.x, ground_height(start.x, start.z) + kDropAbove, start.z}, Vec3{});
    hill.run(kSettleSteps);
    check_stands_still(hill);
  }
}

TEST_CASE("a character still walks up and down a walkable slope") {
  Hill hill(kSteepWalkableSlopeDegrees);
  REQUIRE(hill.world->character_grounded(kHero));
  const float start_y = hill.at().y;
  CHECK(hill.walked_x(Vec3{-kWalkSpeed, 0.0f, 0.0f}) < -kWalkedEnough);  // uphill
  CHECK(hill.at().y > start_y);
  CHECK(hill.walked_x(Vec3{kWalkSpeed, 0.0f, 0.0f}) > kWalkedEnough);  // downhill
  CHECK(hill.world->character_grounded(kHero));
}

TEST_CASE("a character on a slope too steep to walk on still slides down it") {
  Hill hill(kTooSteepSlopeDegrees, kStepsPerSecond);
  const float from = hill.at().x;
  hill.run(kStepsPerSecond);
  CHECK(hill.at().x - from > kSlidEnough);  // the hill falls away toward +X
}
