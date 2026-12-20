#include "scene/animation/limb_reach.hpp"

#include <algorithm>
#include <cmath>

namespace redgem {
namespace {

constexpr std::size_t kRoot = 0;
constexpr std::size_t kMiddle = 1;
constexpr std::size_t kEnd = 2;
constexpr float kNoWeight = 0.0f;
// The share of its whole length a limb stretches to: a hair under all of it, so that it keeps a
// side to bend to and does not snap straight.
constexpr float kMostStretch = 0.9995f;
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
  const ObjectHandle handle = scene.handle(end);
  Reach* known = find(handle);
  Reach& reach = known != nullptr ? *known : reaches_.emplace_back();
  reach.end = handle;
  reach.goal = goal;
  reach.held = true;
}

void LimbReaches::release(const Scene& scene, ObjectId end) {
  if (Reach* reach = find(scene.handle(end))) reach->held = false;
}

bool LimbReaches::reaching(const Scene& scene, ObjectId end) const {
  const ObjectHandle handle = scene.handle(end);
  return std::any_of(reaches_.begin(), reaches_.end(), [&](const Reach& reach) { return reach.end == handle; });
}

LimbReaches::Reach* LimbReaches::find(ObjectHandle end) {
  const auto found =
      std::find_if(reaches_.begin(), reaches_.end(), [&](const Reach& reach) { return reach.end == end; });
  return found != reaches_.end() ? &*found : nullptr;
}

std::optional<LimbReaches::Bones> LimbReaches::bones_of(const Scene& scene, const Reach& reach) {
  const ObjectId end = scene.resolve(reach.end);
  const ObjectId root = limb_root(scene, end);
  if (root == kNoObject) return std::nullopt;
  return Bones{root, parent_of(scene, end), end};
}

void LimbReaches::apply_all(Scene& scene, float dt, bool after_scripts) {
  const auto done = [&](Reach& reach) { return !place(scene, reach, dt, after_scripts); };
  // (One at a time and in order: a limb may reach for what the one before it carries.)
  for (auto reach = reaches_.begin(); reach != reaches_.end();) {
    reach = done(*reach) ? reaches_.erase(reach) : std::next(reach);
  }
}

bool LimbReaches::place(Scene& scene, Reach& reach, float dt, bool after_scripts) {
  const std::optional<Bones> bones = bones_of(scene, reach);
  if (!bones) return false;
  restore(scene, *bones, reach, after_scripts);
  follow_object(scene, reach);
  ease(reach, dt);
  if (reach.let_go()) return false;
  bend(scene, *bones, reach);
  keep(scene, *bones, reach);
  return true;
}

void LimbReaches::restore(Scene& scene, const Bones& bones, Reach& reach, bool after_scripts) {
  for (std::size_t i = 0; i < kBones; ++i) reach.rotations[i].restore(scene.at(bones[i]), after_scripts);
}

void LimbReaches::keep(const Scene& scene, const Bones& bones, Reach& reach) {
  for (std::size_t i = 0; i < kBones; ++i) reach.rotations[i].keep(scene.at(bones[i]));
}

void LimbReaches::follow_object(const Scene& scene, Reach& reach) {
  if (reach.goal.object == kNoHandle) return;
  const ObjectId object = scene.resolve(reach.goal.object);
  // (An object that is gone lets the limb go, from where it last was.)
  if (object == kNoObject)
    reach.held = false;
  else
    reach.goal.point = position_of(scene, object);
}

void LimbReaches::bend(Scene& scene, const Bones& bones, const Reach& reach) {
  const LimbJoints pose{position_of(scene, bones[kRoot]), position_of(scene, bones[kMiddle]),
                        position_of(scene, bones[kEnd])};
  const LimbJoints goal = reached_joints(pose, reach.goal.point, reach.goal.pole);
  const Quat end_rotation = reach.goal.rotation.value_or(scene.world_transform(bones[kEnd]).rotation);
  turn_by(scene, bones[kRoot], arc(pose.middle - pose.root, goal.middle - goal.root));
  const Vec3 lower = position_of(scene, bones[kEnd]) - position_of(scene, bones[kMiddle]);
  turn_by(scene, bones[kMiddle], arc(lower, goal.end - goal.middle));
  scene.set_world_rotation(bones[kEnd], end_rotation);
  for (std::size_t i = 0; i < kBones; ++i) {
    Quat& local = scene.at(bones[i]).local.rotation;
    local = mix(reach.rotations[i].pose(), local, reach.weight);
  }
}

void LimbReaches::ease(Reach& reach, float dt) {
  const float step = dt / kEaseSeconds;
  const float goal = reach.held ? reach.goal.weight : kNoWeight;
  reach.weight = std::clamp(goal, reach.weight - step, reach.weight + step);
}

}  // namespace redgem
