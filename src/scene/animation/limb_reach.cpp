#include "scene/animation/limb_reach.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace redgem {
namespace {

constexpr std::size_t kRoot = 0;
constexpr std::size_t kMiddle = 1;
constexpr std::size_t kEnd = 2;
constexpr float kNoWeight = 0.0f;
constexpr float kWholeWay = 1.0f;  // from a pose to the goal, in one go
// The share of its whole length a limb stretches to: a hair under all of it, so that it keeps a
// side to bend to and does not snap straight.
constexpr float kMostStretch = 0.9995f;
constexpr float kLeastHinge = 1e-3f;  // the sine of the angle between two bones under which they are one line
constexpr float kHintOfBend = 1e-3f;  // meters a joint is taken to stand toward the side it bends to
constexpr float kLeastBend = 1e-4f;   // meters off the straight line under which a limb has no bend
constexpr float kMostlyAlong = 0.9f;  // the cosine over which a direction is too near an axis to cross it

Vec3 any_perpendicular(Vec3 direction) {
  const bool near_up = std::fabs(dot(direction, Vec3::up())) > kMostlyAlong;
  return normalize(cross(direction, near_up ? Vec3::right() : Vec3::up()));
}

// `v` without its part along `direction` (a unit vector).
Vec3 off_axis(Vec3 v, Vec3 direction) { return v - direction * dot(v, direction); }

// The shortest turn from one direction to another.
Quat arc(Vec3 from, Vec3 to) {
  const Vec3 start = normalize(from);
  const Vec3 goal = normalize(to);
  const Vec3 axis = cross(start, goal);
  const float angle = std::atan2(length(axis), dot(start, goal));
  if (length(axis) > kEpsilon) return quat_from_axis_angle(axis, angle);
  return dot(start, goal) < 0.0f ? quat_from_axis_angle(any_perpendicular(start), kPi) : Quat::identity();
}

// The side (a unit vector across `toward`) the limb bends to.
Vec3 bend_side(const LimbJoints& limb, Vec3 toward, const std::optional<Vec3>& pole) {
  const Vec3 along = normalize(limb.end - limb.root);
  const Vec3 bent = off_axis(limb.middle - limb.root, along);
  const Vec3 wanted = pole ? *pole - limb.root : rotate(arc(along, toward), bent);
  const Vec3 side = off_axis(wanted, toward);
  return length(side) > kLeastBend ? normalize(side) : any_perpendicular(toward);
}

// Which way the end lies from the root: toward the target, or as it did for a target on the root.
Vec3 reach_direction(const LimbJoints& limb, Vec3 offset) {
  if (length(offset) > kEpsilon) return normalize(offset);
  const Vec3 along = limb.end - limb.root;
  return length(along) > kEpsilon ? normalize(along) : Vec3::up();
}

// How far from the root the end can be, of the `distance` asked.
float reachable(float upper, float lower, float distance) {
  const float most = (upper + lower) * kMostStretch;
  const float least = std::max(std::fabs(upper - lower), kLeastBend);
  return std::clamp(distance, std::min(least, most), most);
}

bool has_no_length(float upper, float lower) { return upper <= kEpsilon || lower <= kEpsilon; }

// The way the limb's hinge (its elbow, its knee) lies: across both bones. None for a straight limb.
std::optional<Vec3> hinge_of(const LimbJoints& limb) {
  const Vec3 across = cross(normalize(limb.middle - limb.root), normalize(limb.end - limb.middle));
  if (length(across) <= kLeastHinge) return std::nullopt;
  return normalize(across);
}

// The rotation of a frame whose x lies along the limb's first bone and whose y is its hinge.
Quat hinge_frame(const LimbJoints& limb, Vec3 hinge) {
  const Vec3 along = normalize(limb.middle - limb.root);
  return quat_from_basis(along, hinge, cross(along, hinge));
}

// What turns the first bone from one placing of the limb to the other, rolled so that its hinge
// comes along: the second bone then bends the way its mesh does.
Quat root_turn(const LimbJoints& pose, const LimbJoints& goal) {
  const std::optional<Vec3> from = hinge_of(pose);
  const std::optional<Vec3> to = hinge_of(goal);
  const bool hinged = from && to;
  if (!hinged) return arc(pose.middle - pose.root, goal.middle - goal.root);
  return normalize(hinge_frame(goal, *to) * conjugate(hinge_frame(pose, *from)));
}

Vec3 position_of(const Scene& scene, ObjectId bone) { return scene.world_transform(bone).position; }

void turn_by(Scene& scene, ObjectId bone, Quat turn) {
  scene.set_world_rotation(bone, normalize(turn * scene.world_transform(bone).rotation));
}

ObjectId parent_of(const Scene& scene, ObjectId bone) { return bone == kNoObject ? kNoObject : scene.at(bone).parent; }

}  // namespace

LimbJoints reached_joints(const LimbJoints& limb, Vec3 target, const std::optional<Vec3>& pole) {
  const float upper = length(limb.middle - limb.root);
  const float lower = length(limb.end - limb.middle);
  if (has_no_length(upper, lower)) return limb;
  const Vec3 offset = target - limb.root;
  const Vec3 toward = reach_direction(limb, offset);
  const float distance = reachable(upper, lower, length(offset));
  // (The law of cosines: the angle at the root of a triangle whose sides are all known.)
  const float along = (upper * upper + distance * distance - lower * lower) / (kTwo * distance);
  const float aside = std::sqrt(std::max(upper * upper - along * along, 0.0f));
  const Vec3 middle = limb.root + toward * along + bend_side(limb, toward, pole) * aside;
  return {limb.root, middle, limb.root + toward * distance};
}

ObjectId limb_root(const Scene& scene, ObjectId end) { return parent_of(scene, parent_of(scene, end)); }

void LimbReaches::reach(const Scene& scene, ObjectId end, const ReachGoal& goal) {
  const Chain chain = chain_of(scene, end);
  Reach* known = find(chain);
  Reach& reach = known != nullptr ? *known : reaches_.emplace_back();
  reach.chain = chain;
  reach.goal = goal;
  reach.held = true;
}

void LimbReaches::release(const Scene& scene, ObjectId end) {
  if (Reach* reach = find(chain_of(scene, end))) reach->held = false;
}

bool LimbReaches::reaching(const Scene& scene, ObjectId end) const {
  const Chain chain = chain_of(scene, end);
  return std::any_of(reaches_.begin(), reaches_.end(), [&](const Reach& reach) { return reach.chain == chain; });
}

LimbReaches::Reach* LimbReaches::find(const Chain& chain) {
  const auto found =
      std::find_if(reaches_.begin(), reaches_.end(), [&](const Reach& reach) { return reach.chain == chain; });
  return found != reaches_.end() ? &*found : nullptr;
}

LimbReaches::Chain LimbReaches::chain_of(const Scene& scene, ObjectId end) {
  Chain chain{};
  ObjectId bone = end;
  for (std::size_t i = kBones; i > 0 && bone != kNoObject; --i) {
    chain[i - 1] = scene.handle(bone);
    bone = parent_of(scene, bone);
  }
  return chain;
}

bool LimbReaches::whole(const Scene& scene, const Chain& chain) {
  return scene.resolve(chain[kRoot]) != kNoObject && chain_of(scene, scene.resolve(chain[kEnd])) == chain;
}

void LimbReaches::undo(Scene& scene) {
  for (auto reach = reaches_.rbegin(); reach != reaches_.rend(); ++reach) {
    // (Bone by bone: those a limb has left go back to their pose, whatever became of the others.)
    for (std::size_t i = 0; i < kBones; ++i) {
      const ObjectId bone = scene.resolve(reach->chain[i]);
      if (bone != kNoObject) reach->rotations[i].undo(scene.at(bone));
    }
  }
}

Quat LimbReaches::pose_behind(const Scene& scene, ObjectId bone, Quat found) const {
  const ObjectHandle handle = scene.handle(bone);
  for (auto reach = reaches_.rbegin(); reach != reaches_.rend(); ++reach) {
    for (std::size_t i = 0; i < kBones; ++i) {
      if (reach->chain[i] == handle) found = reach->rotations[i].pose_behind(scene.at(bone), found);
    }
  }
  return found;
}

void LimbReaches::forget(const Scene& scene, ObjectId bone) {
  const ObjectHandle handle = scene.handle(bone);
  for (Reach& reach : reaches_) {
    for (std::size_t i = 0; i < kBones; ++i) {
      if (reach.chain[i] == handle) reach.rotations[i].forget();
    }
  }
}

void LimbReaches::forget_driven(const Scene& scene, const std::function<bool(ObjectId)>& driven) {
  for (Reach& reach : reaches_) {
    for (std::size_t i = 0; i < kBones; ++i) {
      const ObjectId bone = scene.resolve(reach.chain[i]);
      if (bone != kNoObject && reach.rotations[i].changed(scene.at(bone)) && driven(bone)) reach.rotations[i].forget();
    }
  }
}

std::vector<std::pair<ObjectId, Quat>> LimbReaches::rotations(const Scene& scene) const {
  std::vector<std::pair<ObjectId, Quat>> rotations;
  for (const Reach& reach : reaches_) {
    for (const ObjectHandle handle : reach.chain) {
      const ObjectId bone = scene.resolve(handle);
      if (bone != kNoObject) rotations.emplace_back(bone, scene.at(bone).local.rotation);
    }
  }
  return rotations;
}

bool LimbReaches::carries(const Scene& scene, ObjectId object) const {
  return std::any_of(reaches_.begin(), reaches_.end(), [&](const Reach& reach) {
    const ObjectId root = scene.resolve(reach.chain[kRoot]);
    return root != kNoObject && scene.would_cycle(root, object);  // (the root itself, or what is under it)
  });
}

void LimbReaches::apply(Scene& scene, float dt) {
  // (One at a time and in order: a limb may reach for what the one before it carries.)
  for (auto reach = reaches_.begin(); reach != reaches_.end();) {
    reach = place(scene, *reach, dt) ? std::next(reach) : reaches_.erase(reach);
  }
}

LimbReaches::Bones LimbReaches::take_poses(const Scene& scene, Reach& reach) {
  Bones bones{};
  for (std::size_t i = 0; i < kBones; ++i) {
    bones[i] = scene.resolve(reach.chain[i]);
    reach.rotations[i].take_pose(scene.at(bones[i]));
  }
  return bones;
}

bool LimbReaches::place(Scene& scene, Reach& reach, float dt) {
  if (!whole(scene, reach.chain)) return false;
  const Bones bones = take_poses(scene, reach);
  follow_object(scene, reach, bones[kRoot]);
  ease(reach, dt);
  if (reach.let_go()) return false;
  bend(scene, bones, reach);
  for (std::size_t i = 0; i < kBones; ++i) reach.rotations[i].keep(scene.at(bones[i]));
  return true;
}

void LimbReaches::follow_object(const Scene& scene, Reach& reach, ObjectId root) {
  if (reach.goal.object == kNoHandle) return;
  const ObjectId object = scene.resolve(reach.goal.object);
  // (would_cycle: whether the object now hangs from the limb itself, as what a hand picked up does.)
  const bool lost = object == kNoObject || scene.would_cycle(root, object);
  if (!lost) {
    reach.goal.point = position_of(scene, object);
    return;
  }
  // The limb goes back to its pose from where the object last was.
  reach.goal.object = kNoHandle;
  reach.held = false;
}

void LimbReaches::bend(Scene& scene, const Bones& bones, const Reach& reach) {
  const LimbJoints pose{position_of(scene, bones[kRoot]), position_of(scene, bones[kMiddle]),
                        position_of(scene, bones[kEnd])};
  // (A hint too small to see in a limb that is bent already.)
  const LimbJoints hinted{pose.root, pose.middle + reach.goal.ahead * kHintOfBend, pose.end};
  const LimbJoints goal = reached_joints(hinted, reach.goal.point, reach.goal.pole);
  const Quat end_rotation = reach.goal.rotation.value_or(scene.world_transform(bones[kEnd]).rotation);
  turn_by(scene, bones[kRoot], root_turn(pose, goal));
  const Vec3 lower = position_of(scene, bones[kEnd]) - position_of(scene, bones[kMiddle]);
  turn_by(scene, bones[kMiddle], arc(lower, goal.end - goal.middle));
  scene.set_world_rotation(bones[kEnd], end_rotation);
  for (std::size_t i = 0; i < kBones; ++i) {
    Quat& local = scene.at(bones[i]).local.rotation;
    local = mix(reach.rotations[i].pose(), local, reach.weight);
  }
}

void LimbReaches::ease(Reach& reach, float dt) {
  const float step = reach.goal.eased ? dt / kEaseSeconds : kWholeWay;
  const float goal = reach.held ? reach.goal.weight : kNoWeight;
  reach.weight = std::clamp(goal, reach.weight - step, reach.weight + step);
}

}  // namespace redgem
