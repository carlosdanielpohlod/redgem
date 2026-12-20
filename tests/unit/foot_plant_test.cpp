#include "scene/animation/foot_plant.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <functional>
#include <vector>

#include "scene/props.hpp"
#include "scene/scene_desc.hpp"

using namespace redgem;

namespace {

constexpr float kFrame = 1.0f / 60.0f;
constexpr int kSettled = 60;             // frames: more than the easing takes
constexpr float kTolerance = 2e-3f;      // meters
constexpr float kSoleTolerance = 0.01f;  // meters
constexpr float kAnkle = 0.1f;           // meters of an ankle over its sole
constexpr float kSide = 0.1f;            // meters from the middle of the body to a foot
constexpr float kRiser = 0.2f;           // meters: one step of stairs
constexpr float kRampDegrees = 20.0f;
constexpr float kLifted = 0.25f;       // meters a stride lifts a foot
constexpr float kLiftSpeed = 2.0f;     // meters a second
constexpr float kFar = 100.0f;         // meters
constexpr float kStride = 0.25f;       // meters a fast run covers in a slow frame
constexpr float kQuarterTurn = 90.0f;  // degrees
constexpr float kKneeOut = 0.05f;      // meters
constexpr float kLittle = 0.05f;       // meters: what no eye takes for a jump in one frame

enum Bone : ObjectId {
  kBody,
  kHips,
  kLeftThigh,
  kLeftShin,
  kLeftFoot,
  kRightThigh,
  kRightShin,
  kRightFoot,
  kLeftToe,
  kLift
};

NodeDesc node(const char* name, int parent, Vec3 position, std::vector<int> children) {
  NodeDesc desc;
  desc.name = name;
  desc.parent = parent;
  desc.local.position = position;
  desc.children = std::move(children);
  return desc;
}

Scene legs_scene() {
  const Vec3 shin{0.0f, -0.4f, -0.03f};
  const Vec3 foot{0.0f, -0.35f, 0.03f};
  SceneDesc desc;
  desc.nodes = {node("Body", -1, Vec3::zero(), {kHips}),
                node("Hips", kBody, {0.0f, 0.9f, 0.0f}, {kLeftThigh, kRightThigh}),
                node("LeftThigh", kHips, {-kSide, -0.05f, 0.0f}, {kLeftShin}),
                node("LeftShin", kLeftThigh, shin, {kLeftFoot}),
                node("LeftFoot", kLeftShin, foot, {kLeftToe}),
                node("RightThigh", kHips, {kSide, -0.05f, 0.0f}, {kRightShin}),
                node("RightShin", kRightThigh, shin, {kRightFoot}),
                node("RightFoot", kRightShin, foot, {}),
                node("LeftToe", kLeftFoot, {0.0f, -0.05f, -0.1f}, {}),
                node("Lift", -1, Vec3::zero(), {})};
  return Scene::from_desc(desc);
}

using Ground = std::function<std::optional<GroundSpot>(Vec3 from)>;

std::optional<GroundSpot> flat(Vec3 from) { return GroundSpot{{from.x, 0.0f, from.z}}; }
// A step of stairs under the right foot only.
std::optional<GroundSpot> step_at_right(Vec3 from) {
  return GroundSpot{{from.x, from.x > 0.0f ? kRiser : 0.0f, from.z}};
}
// Ground that climbs to the right.
std::optional<GroundSpot> ramp(Vec3 from) {
  const float slope = degrees_to_radians(kRampDegrees);
  return GroundSpot{{from.x, from.x * std::tan(slope), from.z}, {-std::sin(slope), std::cos(slope), 0.0f}};
}

struct Walker {
  Scene scene = legs_scene();
  FootPlants plants;
  Ground ground = flat;
  bool standing = true;
  bool driven = false;

  Walker() { plants.plant(scene, kBody, {kLeftFoot, kRightFoot}, options()); }

  static PlantOptions options() {
    PlantOptions options;
    options.tilt = degrees_to_radians(35.0f);
    return options;
  }
  Vec3 at(ObjectId bone) const { return scene.world_transform(bone).position; }
  Vec3 up_of(ObjectId bone) const { return rotate(scene.world_transform(bone).rotation, Vec3::up()); }
  // Flat ground that goes where the lift goes, as far out as `to` (x).
  Ground on_lift(float to = kFar) {
    return [this, to](Vec3 from) -> std::optional<GroundSpot> {
      if (from.x > to) return std::nullopt;
      return GroundSpot{{from.x, at(kLift).y, from.z}, Vec3::up(), scene.handle(kLift)};
    };
  }
  void frame(int count = 1) {
    for (int i = 0; i < count; ++i) {
      plants.undo(scene);
      plants.find_ground(scene, kFrame, [this](ObjectId body, ObjectId, const PlantOptions&) {
        Footing footing;
        footing.driven = driven;
        footing.standing = standing;
        footing.base = at(body);
        footing.ground_under = [this](Vec3 from, float) { return ground(from); };
        footing.where_is = [this](ObjectHandle object) -> std::optional<Transform> {
          const ObjectId id = scene.resolve(object);
          if (id == kNoObject) return std::nullopt;
          return scene.world_transform(id);
        };
        return footing;
      });
      plants.apply(scene);
    }
  }
};

bool same(const Transform& a, const Transform& b) {
  return length(a.position - b.position) == 0.0f && std::fabs(dot(rotate(a.rotation, Vec3::up()), Vec3::up()) -
                                                              dot(rotate(b.rotation, Vec3::up()), Vec3::up())) == 0.0f;
}

}  // namespace

TEST_CASE("feet on flat ground stay as their clips have them") {
  Walker walker;
  const Vec3 left = walker.at(kLeftFoot);
  const Vec3 hips = walker.at(kHips);
  walker.frame(kSettled);
  CHECK(length(walker.at(kLeftFoot) - left) < kTolerance);
  CHECK(length(walker.at(kHips) - hips) < kTolerance);
}

TEST_CASE("a foot over a step stands on it, and the other stays on the ground") {
  Walker walker;
  walker.ground = step_at_right;
  walker.frame(kSettled);
  CHECK(walker.at(kRightFoot).y == doctest::Approx(kRiser + kAnkle).epsilon(kTolerance));
  CHECK(walker.at(kLeftFoot).y == doctest::Approx(kAnkle).epsilon(kTolerance));
}

TEST_CASE("the hips sink to let a foot down to a lower step") {
  Walker walker;
  walker.ground = [](Vec3 from) { return GroundSpot{{from.x, from.x > 0.0f ? 0.0f : -kRiser, from.z}}; };
  const float hips = walker.at(kHips).y;
  walker.frame(kSettled);
  CHECK(walker.at(kHips).y == doctest::Approx(hips - kRiser).epsilon(kTolerance));
  CHECK(std::fabs(walker.at(kLeftFoot).y - (kAnkle - kRiser)) < kTolerance);
  CHECK(std::fabs(walker.at(kRightFoot).y - kAnkle) < kTolerance);
}

TEST_CASE("both soles lie on a ramp, leaning with it") {
  Walker walker;
  walker.ground = ramp;
  walker.frame(kSettled);
  const Vec3 normal = ramp(Vec3::zero())->normal;
  for (const ObjectId foot : {kLeftFoot, kRightFoot}) {
    CHECK(std::fabs(dot(walker.at(foot), normal) - kAnkle) < kSoleTolerance);
    CHECK(dot(walker.up_of(foot), normal) == doctest::Approx(1.0f).epsilon(kTolerance));
  }
}

TEST_CASE("a foot leans no more than it is told") {
  Walker walker;
  PlantOptions options = Walker::options();
  options.tilt = degrees_to_radians(kRampDegrees / 2.0f);
  walker.plants.plant(walker.scene, kBody, {kLeftFoot, kRightFoot}, options);
  walker.ground = ramp;
  walker.frame(kSettled);
  CHECK(walker.up_of(kLeftFoot).y == doctest::Approx(std::cos(options.tilt)).epsilon(kTolerance));
}

TEST_CASE("a foot a stride lifts stays that far over the ground it finds") {
  Walker walker;
  walker.ground = step_at_right;
  walker.frame(kSettled);
  walker.plants.undo(walker.scene);
  // (The thigh swings forward, as a clip would have it, and takes the foot up with it.)
  walker.scene.at(kRightThigh).local.position.y += kLifted;
  walker.frame(kSettled);
  CHECK(std::fabs(walker.at(kRightFoot).y - (kRiser + kAnkle + kLifted)) < kTolerance);
}

TEST_CASE("feet over nothing stay as their clips have them") {
  Walker walker;
  const Vec3 left = walker.at(kLeftFoot);
  walker.ground = [](Vec3) { return std::nullopt; };
  walker.frame(kSettled);
  CHECK(length(walker.at(kLeftFoot) - left) < kTolerance);
}

TEST_CASE("in the air the feet go back to the clips' pose, with no snap") {
  Walker walker;
  walker.ground = step_at_right;
  walker.frame(kSettled);
  const float planted = walker.at(kRightFoot).y;
  walker.standing = false;
  walker.frame();
  CHECK(planted - walker.at(kRightFoot).y < kLittle);
  walker.frame(kSettled);
  CHECK(std::fabs(walker.at(kRightFoot).y - kAnkle) < kTolerance);
}

TEST_CASE("a body that goes up a step at once does not take its feet and hips along at once") {
  Walker walker;
  walker.ground = walker.on_lift();
  walker.frame(kSettled);
  const Vec3 left = walker.at(kLeftFoot);
  const float hips = walker.at(kHips).y;
  walker.plants.undo(walker.scene);
  walker.scene.at(kBody).local.position.y += kRiser;
  SUBCASE("a stair: the ground under the feet stays") {
    walker.frame();
    CHECK(std::fabs(walker.at(kLeftFoot).y - left.y) < kLittle);
    CHECK(walker.at(kHips).y - hips < kLittle);
  }
  SUBCASE("a lift: the ground goes up with it") {
    walker.scene.at(kLift).local.position.y += kRiser;
    walker.frame();
    CHECK(std::fabs(walker.at(kLeftFoot).y - (left.y + kRiser)) < kTolerance);
  }
}

TEST_CASE("feet on their way back to the clips go up a step with no snap either") {
  Walker walker;
  walker.frame(kSettled);
  walker.plants.lift(walker.scene, kBody);
  walker.frame();
  const float hips = walker.at(kHips).y;
  walker.plants.undo(walker.scene);
  walker.scene.at(kBody).local.position.y += kRiser;
  walker.ground = [](Vec3 from) { return GroundSpot{{from.x, kRiser, from.z}}; };
  walker.frame();
  CHECK(walker.at(kHips).y - hips < kRiser / 2);
}

TEST_CASE("a steep rock under one foot is no slope the body walks on") {
  Walker walker;
  // Flat ground a little under the soles, and a rock level with them under the right foot.
  walker.ground = [](Vec3 from) {
    const bool rock = from.x > kSide / 2;
    return rock ? GroundSpot{{from.x, 0.0f, from.z}, normalize(Vec3{0.0f, 0.5f, 0.87f})}
                : GroundSpot{{from.x, -kSide, from.z}};
  };
  walker.frame(kSettled);
  const float hips = walker.at(kHips).y;
  walker.plants.undo(walker.scene);
  walker.scene.at(kBody).local.position.z -= kSide;
  walker.frame();
  CHECK(std::fabs(walker.at(kHips).y - hips) < kTolerance);
}

TEST_CASE("an object lifts the feet it planted, not those of a character it carries") {
  Walker walker;
  FootPlants plants;
  // (The left shin and toe for a rider's leg, planted first; the hips carry it.)
  for (const ObjectId character : {kBody, kHips}) {
    walker.scene.at(character).props[props::kBody] = std::string(props::kBodyCharacter);
  }
  plants.plant(walker.scene, kHips, {kLeftToe}, Walker::options());
  plants.plant(walker.scene, kBody, {kRightFoot}, Walker::options());
  plants.lift(walker.scene, kBody);
  plants.apply(walker.scene);
  CHECK(plants.planted(walker.scene, kHips));
  CHECK_FALSE(plants.planted(walker.scene, kBody));
}

TEST_CASE("an object lifts its own feet first, when what it carries is told by no body") {
  Walker walker;
  FootPlants plants;
  plants.plant(walker.scene, kHips, {kLeftToe}, Walker::options());
  plants.plant(walker.scene, kBody, {kRightFoot}, Walker::options());
  plants.lift(walker.scene, kBody);
  plants.apply(walker.scene);
  // (The rider's are still there: lifted, with nothing to ease, they would be gone.)
  CHECK(plants.planted(walker.scene, kHips));
}

TEST_CASE("feet stay on a lift that goes up, unevenly from frame to frame") {
  Walker walker;
  SUBCASE("in its middle") { walker.ground = walker.on_lift(); }
  SUBCASE("on its edge, one foot and the body's middle over nothing") { walker.ground = walker.on_lift(-kSide / 2); }
  walker.frame(kSettled);
  for (int i = 0; i < kSettled; ++i) {
    walker.plants.undo(walker.scene);
    const float gone = i % 3 == 0 ? 0.0f : kLiftSpeed * kFrame;  // (a step of the physics every so many frames)
    walker.scene.at(kLift).local.position.y += gone;
    walker.scene.at(kBody).local.position.y += gone;
    walker.frame();
    CHECK(std::fabs(walker.at(kLeftFoot).y - (walker.at(kLift).y + kAnkle)) < kTolerance);
  }
}

TEST_CASE("a body that climbs with no ground in reach keeps its pose") {
  Walker walker;
  walker.ground = [](Vec3) { return std::nullopt; };
  for (int i = 0; i < kSettled; ++i) {
    walker.plants.undo(walker.scene);
    walker.scene.at(kBody).local.position.y += kLiftSpeed * kFrame;
    walker.frame();
  }
  const Scene posed = legs_scene();
  CHECK(std::fabs(walker.at(kHips).y - walker.at(kBody).y - posed.world_transform(kHips).position.y) < kTolerance);
}

TEST_CASE("undone, every bone is in its pose to the bit, and its pose can be told before") {
  Walker walker;
  const Scene posed = legs_scene();
  walker.ground = ramp;
  walker.frame(kSettled);
  for (const ObjectId bone : {kHips, kLeftThigh, kLeftShin, kLeftFoot, kRightThigh, kRightShin, kRightFoot}) {
    const Transform behind = walker.plants.pose_behind(walker.scene, bone, walker.scene.at(bone).local);
    CHECK(same(behind, posed.at(bone).local));
  }
  walker.plants.undo(walker.scene);
  CHECK(same(walker.scene.at(kHips).local, posed.at(kHips).local));
}

TEST_CASE("lifted feet ease back to their pose, and then nothing is planted") {
  Walker walker;
  walker.ground = step_at_right;
  walker.frame(kSettled);
  walker.plants.lift(walker.scene, kBody);
  walker.frame();
  CHECK(walker.plants.planted(walker.scene, kBody));
  walker.frame(kSettled);
  CHECK_FALSE(walker.plants.planted(walker.scene, kBody));
  CHECK(walker.at(kRightFoot).y == legs_scene().world_transform(kRightFoot).position.y);
}

TEST_CASE("a knee with no bend of its own folds the way the character faces") {
  Walker walker;
  for (const ObjectId bone : {kLeftShin, kLeftFoot, kRightShin, kRightFoot}) {
    walker.scene.at(bone).local.position.z = 0.0f;
  }
  walker.scene.at(kBody).local.rotation = quat_from_euler_degrees({0.0f, kQuarterTurn, 0.0f});
  walker.ground = [](Vec3 from) { return GroundSpot{{from.x, kRiser, from.z}}; };
  walker.frame(kSettled);
  const Vec3 ahead = rotate(walker.scene.at(kBody).local.rotation, Vec3::forward());
  const Vec3 straight = mix(walker.at(kLeftThigh), walker.at(kLeftFoot), kHalf);
  CHECK(dot(walker.at(kLeftShin) - straight, ahead) > kKneeOut);
}

TEST_CASE("a straight knee folds the way the toes point on a model that faces the other way") {
  Walker walker;
  for (const ObjectId bone : {kLeftShin, kLeftFoot}) walker.scene.at(bone).local.position.z = 0.0f;
  walker.scene.at(kLeftToe).local.position.z *= -1.0f;
  walker.ground = [](Vec3 from) { return GroundSpot{{from.x, kRiser, from.z}}; };
  walker.frame(kSettled);
  CHECK(walker.at(kLeftShin).z - mix(walker.at(kLeftThigh), walker.at(kLeftFoot), kHalf).z > kKneeOut);
}

TEST_CASE("running up a step of stairs lifts neither the feet nor the hips at once") {
  Walker walker;
  walker.ground = [](Vec3 from) { return GroundSpot{{from.x, from.z < -kStride / 2 ? kRiser : 0.0f, from.z}}; };
  walker.frame(kSettled);
  const float foot = walker.at(kLeftFoot).y;
  const float hips = walker.at(kHips).y;
  walker.plants.undo(walker.scene);
  walker.scene.at(kBody).local.position = {0.0f, kRiser, -kStride};  // (the feet are over the step too)
  walker.frame();
  CHECK(walker.at(kLeftFoot).y - foot < kRiser / 2);
  CHECK(walker.at(kHips).y - hips < kRiser / 2);
  walker.frame(kSettled);
  CHECK(std::fabs(walker.at(kLeftFoot).y - (kRiser + kAnkle)) < kTolerance);
}

TEST_CASE("bones the physics drives are left alone at once") {
  Walker walker;
  walker.ground = step_at_right;
  walker.frame(kSettled);
  walker.driven = true;
  walker.standing = false;
  walker.frame();
  const Scene posed = legs_scene();
  for (const ObjectId bone : {kHips, kRightThigh, kRightShin, kRightFoot}) {
    CHECK(same(walker.scene.at(bone).local, posed.at(bone).local));
  }
}

TEST_CASE("the same feet planted again, in any order, stay where they are") {
  Walker walker;
  walker.ground = [](Vec3 from) { return GroundSpot{{from.x, from.x > 0.0f ? 0.0f : -kRiser, from.z}}; };
  walker.frame(kSettled);
  const float hips = walker.at(kHips).y;
  walker.plants.plant(walker.scene, kBody, {kRightFoot, kLeftFoot}, Walker::options());
  walker.frame();
  CHECK(std::fabs(walker.at(kHips).y - hips) < kTolerance);
  CHECK(std::fabs(walker.at(kLeftFoot).y - (kAnkle - kRiser)) < kTolerance);
}

TEST_CASE("feet planted anew under other hips leave the first hips in their pose") {
  Walker walker;
  walker.ground = [](Vec3 from) { return GroundSpot{{from.x, -kRiser, from.z}}; };
  walker.frame(kSettled);
  // (A toe's limb is the shin and the foot, which hang from the thigh.)
  walker.plants.plant(walker.scene, kBody, {kLeftToe}, Walker::options());
  walker.frame(kSettled);
  CHECK(walker.at(kHips).y == legs_scene().world_transform(kHips).position.y);
}

TEST_CASE("a character that loses a foot has its feet planted no more") {
  Walker walker;
  walker.ground = step_at_right;
  walker.frame(kSettled);
  walker.scene.request_destroy(kLeftFoot);
  walker.scene.finalize_destroy(kLeftFoot);
  walker.frame();
  CHECK_FALSE(walker.plants.planted(walker.scene, kBody));
  CHECK(walker.at(kRightFoot).y == legs_scene().world_transform(kRightFoot).position.y);
}
