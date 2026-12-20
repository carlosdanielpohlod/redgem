#include "scene/animation/limb_reach.hpp"

#include <doctest/doctest.h>

#include <cmath>

#include "scene/animation/head_aim.hpp"
#include "scene/scene_desc.hpp"

using namespace redgem;

namespace {

constexpr float kTolerance = 2e-3f;
constexpr float kShoulderHeight = 1.5f;  // meters
constexpr float kBone = 0.3f;            // meters: the upper arm's length, and the forearm's
constexpr float kBend = 0.05f;           // meters the elbow of the pose stands behind the arm's line
constexpr float kFrame = 1.0f / 60.0f;
constexpr int kEaseFrames = 30;  // more frames than LimbReaches::kEaseSeconds takes
constexpr float kQuarterTurn = 90.0f;
constexpr float kHalfWeight = 0.5f;
constexpr float kSlowTurn = 0.1f;  // degrees a frame
constexpr int kSlowFrames = 300;
constexpr float kSlowTolerance = 0.01f;
constexpr float kRounding = 1e-5f;
constexpr float kHingeTolerance = 0.01f;
constexpr ObjectId kBody = 0;
constexpr ObjectId kShoulder = 1;
constexpr ObjectId kElbow = 2;
constexpr ObjectId kHand = 3;
constexpr ObjectId kGrip = 4;

const Vec3 kInReach{0.2f, 1.4f, -0.3f};
const Vec3 kPoseElbow{0.0f, -kBone, kBend};
const Vec3 kPoseHand{0.0f, -kBone, -kBend};

NodeDesc node(const char* name, int parent, Vec3 position) {
  NodeDesc desc;
  desc.name = name;
  desc.parent = parent;
  desc.local.position = position;
  return desc;
}

// A character with one arm hanging, its elbow a little back, and a grip standing free.
struct Character {
  Scene scene;
  LimbReaches reaches;
  HeadAims aims;

  Character() {
    SceneDesc desc;
    desc.nodes = {node("Body", -1, Vec3::zero()), node("Shoulder", kBody, {0.0f, kShoulderHeight, 0.0f}),
                  node("Elbow", kShoulder, kPoseElbow), node("Hand", kElbow, kPoseHand), node("Grip", -1, kInReach)};
    for (int bone = kBody; bone < static_cast<int>(kHand); ++bone) desc.nodes[bone].children = {bone + 1};
    scene = Scene::from_desc(desc);
  }

  Vec3 at(ObjectId bone) const { return scene.world_transform(bone).position; }
  Quat turned(ObjectId bone) const { return scene.world_transform(bone).rotation; }
  LimbJoints joints() const { return {at(kShoulder), at(kElbow), at(kHand)}; }
  void turn(float seconds) {
    reaches.undo(scene);
    aims.undo(scene);
    aims.apply(scene, seconds);
    reaches.apply(scene, seconds);
  }
  void frames(int count) {
    for (int i = 0; i < count; ++i) {
      turn(0.0f);  // as a frame does: on the clips' pose, then after the scripts
      turn(kFrame);
    }
  }
  void reach(Vec3 point, float weight = 1.0f) {
    ReachGoal goal;
    goal.point = point;
    goal.weight = weight;
    reaches.reach(scene, kHand, goal);
  }
};

void check_same_bones(const LimbJoints& before, const LimbJoints& after) {
  CHECK(length(after.middle - after.root) == doctest::Approx(length(before.middle - before.root)).epsilon(kTolerance));
  CHECK(length(after.end - after.middle) == doctest::Approx(length(before.end - before.middle)).epsilon(kTolerance));
}

}  // namespace

TEST_CASE("a limb's end lies on a point in reach, its bones as long as before") {
  const LimbJoints pose = Character().joints();
  const LimbJoints placed = reached_joints(pose, kInReach, std::nullopt);
  CHECK(approx_equal(placed.end, kInReach, kTolerance));
  CHECK(approx_equal(placed.root, pose.root, kTolerance));
  check_same_bones(pose, placed);
}

TEST_CASE("a limb stretches toward a point out of reach") {
  const LimbJoints pose = Character().joints();
  const LimbJoints placed = reached_joints(pose, pose.root + Vec3::right() * 10.0f, std::nullopt);
  check_same_bones(pose, placed);
  CHECK(approx_equal(normalize(placed.end - placed.root), Vec3::right(), kTolerance));
}

TEST_CASE("a limb bends toward its pole, and without one the way it was bent") {
  const LimbJoints pose = Character().joints();
  const Vec3 ahead = pose.root + Vec3::forward() * kBone;
  CHECK(reached_joints(pose, ahead, pose.root + Vec3::right()).middle.x > kBend);
  CHECK(reached_joints(pose, ahead, pose.root - Vec3::right()).middle.x < -kBend);
  // The elbow of a hanging arm, behind it, is under the arm once it is held out ahead.
  CHECK(reached_joints(pose, ahead, std::nullopt).middle.y < pose.root.y - kBend);
}

TEST_CASE("no limb, point or pole makes a limb's joints anything but numbers") {
  const LimbJoints straight{Vec3::zero(), Vec3::up(), Vec3::up() * kTwo};
  const LimbJoints folded{Vec3::zero(), Vec3::up(), Vec3::zero()};
  const LimbJoints none{Vec3::zero(), Vec3::zero(), Vec3::zero()};
  for (const LimbJoints& limb : {straight, folded, none}) {
    for (const Vec3 target : {Vec3::zero(), Vec3::up(), -Vec3::up(), Vec3::right()}) {
      for (const std::optional<Vec3>& pole : {std::optional<Vec3>{}, std::optional<Vec3>{target}}) {
        const LimbJoints placed = reached_joints(limb, target, pole);
        check_same_bones(limb, placed);
      }
    }
  }
}

TEST_CASE("a hand eases to its point, then holds there") {
  Character character;
  const Vec3 pose = character.at(kHand);
  character.reach(kInReach);
  character.frames(1);
  CHECK_FALSE(approx_equal(character.at(kHand), pose, kTolerance));
  CHECK_FALSE(approx_equal(character.at(kHand), kInReach, kTolerance));
  character.frames(kEaseFrames);
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
  character.frames(kEaseFrames);  // the same reach each frame, not added to itself
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
}

TEST_CASE("a hand keeps its pose's turn in the world, or takes the one asked") {
  Character character;
  const Quat pose = character.turned(kHand);
  character.reach(kInReach);
  character.frames(kEaseFrames);
  CHECK(approx_equal(character.turned(kHand), pose, kTolerance));
  ReachGoal goal;
  goal.point = kInReach;
  goal.rotation = quat_from_axis_angle(Vec3::up(), degrees_to_radians(kQuarterTurn));
  character.reaches.reach(character.scene, kHand, goal);
  character.frames(1);
  CHECK(approx_equal(character.turned(kHand), *goal.rotation, kTolerance));
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
}

TEST_CASE("a hand goes only as far as its weight") {
  Character character;
  const float whole = length(character.at(kHand) - kInReach);
  character.reach(kInReach, kHalfWeight);
  character.frames(kEaseFrames);
  const float left = length(character.at(kHand) - kInReach);
  CHECK(left > kBend);
  CHECK(left < whole - kBend);
  character.reach(kInReach, 0.0f);
  character.frames(kEaseFrames);
  CHECK(length(character.at(kHand) - kInReach) == doctest::Approx(whole).epsilon(kTolerance));
}

TEST_CASE("a hand let go eases back to its pose") {
  Character character;
  const LimbJoints pose = character.joints();
  character.reach(kInReach);
  character.frames(kEaseFrames);
  character.reaches.release(character.scene, kHand);
  CHECK(character.reaches.reaching(character.scene, kHand));  // on its way back
  character.frames(kEaseFrames);
  CHECK_FALSE(character.reaches.reaching(character.scene, kHand));
  CHECK(approx_equal(character.at(kElbow), pose.middle, kTolerance));
  CHECK(approx_equal(character.at(kHand), pose.end, kTolerance));
}

TEST_CASE("a hand follows the object it holds, in the same frame, and lets go of one that is gone") {
  Character character;
  ReachGoal goal;
  goal.object = character.scene.handle(kGrip);
  character.reaches.reach(character.scene, kHand, goal);
  character.frames(kEaseFrames);
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
  const Vec3 moved = kInReach + Vec3::up() * kBend;
  character.turn(0.0f);
  character.scene.set_world_position(kGrip, moved);  // as a script moves it
  character.turn(kFrame);
  CHECK(approx_equal(character.at(kHand), moved, kTolerance));
  character.scene.request_destroy(kGrip);
  character.scene.finalize_destroy(kGrip);
  character.frames(kEaseFrames);
  CHECK_FALSE(character.reaches.reaching(character.scene, kHand));
}

TEST_CASE("a hand stays on its point while a clip moves its arm and its body turns") {
  Character character;
  character.reach(kInReach);
  character.frames(kEaseFrames);
  character.scene.at(kShoulder).local.rotation = quat_from_axis_angle(Vec3::right(), degrees_to_radians(kQuarterTurn));
  character.frames(1);
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
  character.scene.at(kBody).local.rotation = quat_from_axis_angle(Vec3::up(), degrees_to_radians(kQuarterTurn));
  character.frames(1);
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
}

TEST_CASE("a bone without two over it has no limb") {
  const Character character;
  CHECK(limb_root(character.scene, kHand) == kShoulder);
  CHECK(limb_root(character.scene, kShoulder) == kNoObject);
  CHECK(limb_root(character.scene, kBody) == kNoObject);
}

TEST_CASE("a hand both aimed and reaching goes back to its pose once both let go") {
  Character character;
  const LimbJoints pose = character.joints();
  const Quat turned = character.turned(kHand);
  character.reach(kInReach);
  character.aims.aim(character.scene, kBody, kHand, Vec3::right() * kQuarterTurn, kQuarterTurn);
  character.frames(kEaseFrames);
  const Quat held = character.turned(kHand);
  character.frames(kEaseFrames);  // neither takes what the other did for a new pose
  CHECK(approx_equal(character.turned(kHand), held, kTolerance));
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
  character.reaches.release(character.scene, kHand);
  character.aims.release(character.scene, kHand);
  character.frames(kEaseFrames);
  CHECK(approx_equal(character.at(kHand), pose.end, kTolerance));
  CHECK(approx_equal(character.turned(kHand), turned, kTolerance));
}

TEST_CASE("a limb that reaches with no weight still follows the slowest turn of a script") {
  Character character;
  character.reach(kInReach, 0.0f);
  const Quat step = quat_from_axis_angle(Vec3::right(), degrees_to_radians(kSlowTurn));
  for (int frame = 0; frame < kSlowFrames; ++frame) {
    Quat& local = character.scene.at(kShoulder).local.rotation;
    local = local * step;
    character.frames(1);
  }
  const Vec3 up = rotate(character.turned(kShoulder), Vec3::up());
  CHECK(up.z == doctest::Approx(std::sin(degrees_to_radians(kSlowTurn * kSlowFrames))).epsilon(kSlowTolerance));
}

TEST_CASE("an arm goes back to its pose when its hand is gone, or hangs elsewhere") {
  for (const bool destroyed : {true, false}) {
    Character character;
    const Vec3 elbow = character.at(kElbow);
    character.reach(kInReach);
    character.frames(kEaseFrames);
    CHECK_FALSE(approx_equal(character.at(kElbow), elbow, kTolerance));
    if (destroyed) {
      character.scene.request_destroy(kHand);
      character.scene.finalize_destroy(kHand);
    } else {
      character.scene.set_parent(kHand, kGrip, true);
    }
    character.frames(1);
    CHECK(approx_equal(character.at(kElbow), elbow, kTolerance));
  }
}

TEST_CASE("a hand that picks up what it reached for eases back with it") {
  Character character;
  const Vec3 pose = character.at(kHand);
  ReachGoal goal;
  goal.object = character.scene.handle(kGrip);
  character.reaches.reach(character.scene, kHand, goal);
  character.frames(kEaseFrames);
  character.scene.set_parent(kGrip, kHand, true);
  character.frames(1);
  CHECK(length(character.at(kHand) - kInReach) < length(pose - kInReach) * kHalfWeight);  // no jump
  character.frames(kEaseFrames);
  CHECK(approx_equal(character.at(kHand), pose, kTolerance));
  CHECK_FALSE(character.reaches.reaching(character.scene, kHand));
}

TEST_CASE("a limb keeps its bones' places and scales through a character scaled to nothing") {
  Character character;
  character.reach(kInReach);
  character.frames(kEaseFrames);
  character.scene.at(kBody).local.scale = Vec3::zero();
  character.frames(1);
  character.scene.at(kBody).local.scale = Vec3::one();
  character.frames(1);
  CHECK(approx_equal(character.scene.at(kElbow).local.position, kPoseElbow, 0.0f));
  CHECK(approx_equal(character.scene.at(kHand).local.scale, Vec3::one(), 0.0f));
  CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
}

TEST_CASE("what is added to a turned bone goes on its pose, and what drives it sets its pose") {
  Character character;
  const Quat recoil = quat_from_axis_angle(Vec3::right(), degrees_to_radians(kSlowTurn));
  for (const bool driven : {false, true}) {
    character.reach(kInReach);
    character.frames(kEaseFrames);
    Quat& local = character.scene.at(kShoulder).local.rotation;
    const Quat pose = character.reaches.pose_behind(character.scene, kShoulder, local);
    local = driven ? recoil : local * recoil;
    character.reaches.forget_driven(character.scene, [driven](ObjectId) { return driven; });
    character.reaches.undo(character.scene);
    const Quat expected = driven ? recoil : pose * recoil;
    CHECK(approx_equal(rotate(local, Vec3::one()), rotate(expected, Vec3::one()), kRounding));
    character.reaches.apply(character.scene, kFrame);
  }
}

TEST_CASE("a hand hung elsewhere while it reaches keeps the turn it has in the world") {
  Character character;
  ReachGoal goal;
  goal.point = kInReach;
  goal.rotation = quat_from_axis_angle(Vec3::up(), degrees_to_radians(kQuarterTurn));
  character.reaches.reach(character.scene, kHand, goal);
  character.frames(kEaseFrames);
  character.scene.at(kGrip).local.rotation = quat_from_axis_angle(Vec3::right(), degrees_to_radians(kQuarterTurn));
  character.scene.set_parent(kHand, kGrip, true);
  character.frames(1);
  CHECK(approx_equal(rotate(character.turned(kHand), Vec3::one()), rotate(*goal.rotation, Vec3::one()), kTolerance));
}

TEST_CASE("an elbow bends about its own hinge, whichever side its pole is on") {
  // The hinge (across both bones of the arm), as the upper arm's mesh has it.
  const auto hinge = [](const Character& character) {
    const LimbJoints arm = character.joints();
    const Vec3 across = normalize(cross(arm.middle - arm.root, arm.end - arm.middle));
    return rotate(conjugate(character.turned(kShoulder)), across);
  };
  for (const Vec3 side : {Vec3::right(), -Vec3::right(), Vec3::up(), Vec3::forward()}) {
    Character character;
    const Vec3 pose = hinge(character);
    ReachGoal goal;
    goal.point = kInReach;
    goal.pole = character.at(kShoulder) + side;
    character.reaches.reach(character.scene, kHand, goal);
    character.frames(kEaseFrames);
    CHECK(approx_equal(hinge(character), pose, kHingeTolerance));
    CHECK(approx_equal(character.at(kHand), kInReach, kTolerance));
  }
}
