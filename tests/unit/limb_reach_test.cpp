#include "scene/animation/limb_reach.hpp"

#include <doctest/doctest.h>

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
  void frames(int count) {
    for (int i = 0; i < count; ++i) {
      reaches.apply_on_clips(scene);  // as a frame does: on the clips' pose, then after the scripts
      reaches.apply(scene, kFrame);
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
  character.reaches.apply_on_clips(character.scene);
  character.scene.set_world_position(kGrip, moved);  // as a script moves it
  character.reaches.apply(character.scene, kFrame);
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
