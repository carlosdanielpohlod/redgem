// A character's moves gone over again (prediction): its state kept and put back, and the character
// stepped alone from there, ends where the world's own steps took it, pushing nothing and telling
// of no contact on the way. Fixed steps only.

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <optional>
#include <vector>

#include "core/config.hpp"
#include "physics/physics_world.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {

constexpr float kDt = config::kDefaultFixedDeltaSeconds;
constexpr int kSettleSteps = 120;
constexpr int kWalkSteps = 60;
constexpr float kTolerance = 0.01f;  // meters: "the same place"

enum Ids : ObjectId { kGround = 0, kHero = 1, kWall = 2, kCrate = 3 };

constexpr float kRadius = 0.4f;
constexpr float kHeight = 2.0f;
constexpr Vec3 kHeroHalf{kRadius, kHeight / 2, kRadius};
constexpr Vec3 kStart{0.0f, kHeight / 2, 0.0f};
constexpr Vec3 kWallHalf{0.1f, 2.0f, 3.0f};
constexpr Vec3 kWallCenter{2.0f, 2.0f, 0.0f};  // in the way of a walk along x
constexpr Vec3 kCrateHalf{0.5f, 0.5f, 0.5f};
constexpr Vec3 kCrateCenter{0.0f, 0.5f, 2.0f};  // in the way of a walk along z
constexpr Vec3 kAlongX{4.0f, 0.0f, 0.0f};       // a second of it ends past the wall, were it not there
constexpr Vec3 kAlongZ{0.0f, 0.0f, 4.0f};
constexpr Vec3 kStill{0.0f, 0.0f, 0.0f};
constexpr float kHigh = 3.0f;  // meters over the ground: in the air
constexpr float kJump = 5.0f;  // meters a second up
constexpr Vec3 kRootMotion{0.3f, 0.0f, 0.0f};

Bounds box_bounds(Vec3 half) {
  Bounds bounds;
  bounds.include(-half);
  bounds.include(half);
  return bounds;
}

BodyDesc body(ObjectId id, const PropertyMap& props, Vec3 position, Vec3 half) {
  BodyDesc desc;
  desc.object = id;
  desc.config = body_config_from_props(props);
  desc.world.position = position;
  desc.bounds = box_bounds(half);
  return desc;
}

struct Room {
  std::unique_ptr<PhysicsWorld> world = create_jolt_physics_world({0.0f, config::kGravityY, 0.0f});

  Room() {
    const PropertyMap solid{{"collider", std::string("box")}};
    REQUIRE_FALSE(world->add_object(body(kGround, solid, {0, -0.5f, 0}, {20, 0.5f, 20})));
    REQUIRE_FALSE(world->add_object(body(kWall, solid, kWallCenter, kWallHalf)));
    REQUIRE_FALSE(world->add_object(body(kCrate, {{"body", std::string("dynamic")}}, kCrateCenter, kCrateHalf)));
    REQUIRE_FALSE(world->add_object(body(kHero, {{"body", std::string("character")}}, kStart, kHeroHalf)));
    steps(kSettleSteps);
    world->drain_events();
  }

  void steps(int count) {
    for (int i = 0; i < count; ++i) world->step(kDt);
  }

  // Walks with the world's steps.
  void walk(Vec3 velocity) {
    world->set_character_move(kHero, velocity);
    steps(kWalkSteps);
    world->set_character_move(kHero, kStill);
  }

  // ... or alone (simulate_character).
  void walk_alone(Vec3 velocity) {
    for (int i = 0; i < kWalkSteps; ++i)
      REQUIRE(world->simulate_character(kHero, kDt, CharacterStep{velocity, {}, {}}));
  }

  CharacterState hero() const { return *world->character_state(kHero); }
  Vec3 crate() const { return world->simulated_pose(kCrate)->position; }
};

void check_near(Vec3 actual, Vec3 expected) {
  CHECK(std::fabs(actual.x - expected.x) <= kTolerance);
  CHECK(std::fabs(actual.y - expected.y) <= kTolerance);
  CHECK(std::fabs(actual.z - expected.z) <= kTolerance);
}

}  // namespace

TEST_CASE("a character put back and stepped alone ends where the world's steps took it") {
  Room room;
  const CharacterState before = room.hero();
  CHECK(before.grounded);
  room.walk(kAlongX);
  const CharacterState walked = room.hero();
  CHECK(walked.position.x < kWallCenter.x);  // (the wall stopped it)
  REQUIRE(room.world->set_character_state(kHero, before.position, before.velocity));
  check_near(room.hero().position, before.position);
  room.walk_alone(kAlongX);
  check_near(room.hero().position, walked.position);
  CHECK(room.hero().grounded);
}

TEST_CASE("a character put in the air is not on the ground, and falls when stepped alone") {
  Room room;
  const Vec3 up{kStart.x, kStart.y + kHigh, kStart.z};
  REQUIRE(room.world->set_character_state(kHero, up, kStill));
  CHECK_FALSE(room.hero().grounded);
  REQUIRE(room.world->simulate_character(kHero, kDt, CharacterStep{}));
  CHECK(room.hero().velocity.y < 0.0f);
  CHECK(room.hero().position.y < up.y);
}

TEST_CASE("a character stepped alone pushes nothing, and no contact of it is told") {
  Room room;
  const Vec3 crate = room.crate();
  const CharacterState before = room.hero();
  room.walk_alone(kAlongZ);
  CHECK(room.hero().position.z < kCrateCenter.z - kCrateHalf.z);  // (it met the crate)
  check_near(room.world->velocity(kCrate), kStill);
  REQUIRE(room.world->set_character_state(kHero, before.position, before.velocity));
  room.steps(1);
  check_near(room.crate(), crate);
  for (const ContactEvent& event : room.world->drain_events()) {
    const bool with_crate = event.other == kCrate || event.self == kCrate;
    CHECK_FALSE(with_crate);
  }
}

TEST_CASE("what a character was told for the world's next step stays for it through a replay") {
  Room room;
  const CharacterState before = room.hero();
  room.world->character_jump(kHero, kJump);
  room.world->add_character_displacement(kHero, kRootMotion);
  REQUIRE(room.world->simulate_character(kHero, kDt, CharacterStep{}));
  CHECK(room.hero().velocity.y <= 0.0f);  // (the replayed step did not jump)
  REQUIRE(room.world->set_character_state(kHero, before.position, before.velocity));
  room.steps(1);
  CHECK(room.hero().velocity.y > 0.0f);
  CHECK(room.hero().position.x > before.position.x + kRootMotion.x / 2);
}

TEST_CASE("only a character has a state to keep or to step, by some time") {
  Room room;
  CHECK_FALSE(room.world->character_state(kGround).has_value());
  CHECK_FALSE(room.world->set_character_state(kGround, kStart, kStill));
  CHECK_FALSE(room.world->simulate_character(kGround, kDt, CharacterStep{}));
  CHECK_FALSE(room.world->character_state(kNoObject).has_value());
  CHECK_FALSE(room.world->simulate_character(kHero, 0.0f, CharacterStep{}));
}
