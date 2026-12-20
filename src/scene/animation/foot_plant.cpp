#include "scene/animation/foot_plant.hpp"

#include <algorithm>
#include <cmath>

namespace redgem {
namespace {

// How fast a foot (and the hips) goes to new ground: the share of the way left after a second is
// e to the minus this.
constexpr float kFollowRate = 18.0f;
// A character climbs a ramp by at most this much for each meter it goes; more is a step of stairs.
constexpr float kSteepestRamp = 1.2f;
constexpr float kLevel = 0.01f;  // meters of height that make no step
constexpr float kPositionTolerance = 1e-6f;

bool untouched(Vec3 found, Vec3 written) {
  return approx_equal(found.x, written.x, kPositionTolerance) && approx_equal(found.y, written.y, kPositionTolerance) &&
         approx_equal(found.z, written.z, kPositionTolerance);
}

float flat_length(Vec3 v) { return std::hypot(v.x, v.z); }

// How far a step of stairs lifted (or let down) a character that went `moved`; 0 for anything else.
float step_taken(Vec3 moved, float most) {
  const float rise = std::fabs(moved.y);
  const bool stair = rise > flat_length(moved) * kSteepestRamp + kLevel && rise <= most;
  return stair ? moved.y : 0.0f;
}

// The ground at most `step` meters over or under where the character stands, below an ankle.
std::optional<GroundSpot> spot_under(Vec3 ankle, const Footing& footing, float step) {
  Vec3 from = ankle + footing.shift;
  from.y = footing.base.y + step;
  return footing.ground_under(from, kTwo * step);
}

// The turn that leans a foot from flat ground to ground that faces `normal`.
Quat lean(Vec3 normal, float most) {
  const Vec3 axis = cross(Vec3::up(), normal);
  const float angle = std::atan2(length(axis), dot(Vec3::up(), normal));
  if (length(axis) <= kEpsilon) return Quat::identity();
  return quat_from_axis_angle(axis, std::min(angle, most));
}

}  // namespace

ObjectId hips_of(const Scene& scene, ObjectId foot) {
  const ObjectId thigh = limb_root(scene, foot);
  return thigh == kNoObject ? kNoObject : scene.at(thigh).parent;
}

Vec3 FootPlants::HeldPosition::pose_behind(const GameObject& bone, Vec3 found) const {
  const bool of_the_move = moved && bone.parent == parent;
  if (!of_the_move) return found;
  return untouched(found, written) ? pose : pose + (found - written);
}

bool FootPlants::HeldPosition::changed(const GameObject& bone) const {
  return moved && !untouched(bone.local.position, written);
}

void FootPlants::plant(const Scene& scene, ObjectId character, const std::vector<ObjectId>& feet,
                       const PlantOptions& options) {
  Plant* known = find(scene, character);
  if (known != nullptr && !has_feet(scene, *known, feet)) {
    // (Nobody's from now on: its bones go back to their pose, and the next apply drops it.)
    known->character = kNoHandle;
    known = nullptr;
  }
  Plant& plant = known != nullptr ? *known : plants_.emplace_back();
  plant.options = options;
  plant.held = true;
  if (known != nullptr) return;
  plant.character = scene.handle(character);
  plant.hips = scene.handle(hips_of(scene, feet.front()));
  for (const ObjectId foot : feet) plant.feet.emplace_back().bone = scene.handle(foot);
}

bool FootPlants::has_feet(const Scene& scene, const Plant& plant, const std::vector<ObjectId>& feet) {
  return std::equal(feet.begin(), feet.end(), plant.feet.begin(), plant.feet.end(),
                    [&](ObjectId id, const Foot& foot) { return scene.handle(id) == foot.bone; });
}

void FootPlants::lift(const Scene& scene, ObjectId character) {
  if (Plant* plant = find(scene, character)) plant->held = false;
}

bool FootPlants::planted(const Scene& scene, ObjectId character) const {
  const ObjectHandle handle = scene.handle(character);
  return std::any_of(plants_.begin(), plants_.end(), [&](const Plant& plant) { return plant.character == handle; });
}

FootPlants::Plant* FootPlants::find(const Scene& scene, ObjectId character) {
  const ObjectHandle handle = scene.handle(character);
  const auto found =
      std::find_if(plants_.begin(), plants_.end(), [&](const Plant& plant) { return plant.character == handle; });
  return found != plants_.end() ? &*found : nullptr;
}

bool FootPlants::whole(const Scene& scene, const Plant& plant) {
  const ObjectId hips = scene.resolve(plant.hips);
  const bool there = hips != kNoObject && scene.resolve(plant.character) != kNoObject;
  return there && std::all_of(plant.feet.begin(), plant.feet.end(), [&](const Foot& foot) {
           const ObjectId bone = scene.resolve(foot.bone);
           return bone != kNoObject && hips_of(scene, bone) == hips;
         });
}

void FootPlants::undo(Scene& scene) {
  legs_.undo(scene);
  for (Plant& plant : plants_) {
    const ObjectId hips = scene.resolve(plant.hips);
    if (hips == kNoObject) continue;
    GameObject& bone = scene.at(hips);
    bone.local.position = plant.hips_position.pose_behind(bone, bone.local.position);
    plant.hips_position.moved = false;
  }
}

void FootPlants::find_ground(const Scene& scene, float dt, const FootingOf& footing_of) {
  for (Plant& plant : plants_) {
    if (!whole(scene, plant)) continue;
    const Footing footing = footing_of(scene.resolve(plant.character), scene.resolve(plant.hips), plant.options);
    ease_weight(plant, footing.standing, dt);
    if (footing.standing) find_under(scene, plant, footing, dt);
    if (!footing.standing) plant.base.reset();
  }
}

void FootPlants::ease_weight(Plant& plant, bool standing, float dt) {
  const bool grounded = plant.held && standing;
  const float step = dt / kEaseSeconds;
  plant.weight = std::clamp(grounded ? 1.0f : 0.0f, plant.weight - step, plant.weight + step);
}

void FootPlants::find_under(const Scene& scene, Plant& plant, const Footing& footing, float dt) {
  const float share = 1.0f - std::exp(-dt * kFollowRate);
  const float step = plant.options.step;
  const float rise = step_taken(footing.base - plant.base.value_or(footing.base), step);
  float lowest = 0.0f;
  bool climbed = false;
  for (Foot& foot : plant.feet) {
    const Vec3 ankle = scene.world_transform(scene.resolve(foot.bone)).position;
    climbed = ease_foot(foot, spot_under(ankle, footing, step), footing.base.y, rise, share) || climbed;
    lowest = std::min(lowest, foot.ground.value_or(footing.base.y) - footing.base.y);
  }
  // (The body goes up a step of stairs at once: the hips stay behind with the feet, and follow.)
  if (climbed) plant.drop += rise;
  plant.drop += (-lowest - plant.drop) * share;
  plant.base = footing.base;
}

// Whether the body took a step of stairs (of `rise`) over ground that stayed where it was under
// this foot.
bool FootPlants::ease_foot(Foot& foot, const std::optional<GroundSpot>& spot, float base, float rise, float share) {
  const std::optional<float> ground = spot ? std::optional<float>(spot->point.y) : std::nullopt;
  const bool still = ground && foot.ground && std::fabs(*ground - *foot.ground) <= kLevel;
  const bool climbed = still && rise != 0.0f;
  if (climbed) foot.offset -= rise;
  foot.offset += (ground.value_or(base) - base - foot.offset) * share;
  foot.normal = normalize(mix(foot.normal, spot ? spot->normal : Vec3::up(), share));
  foot.ground = ground;
  return climbed;
}

// Whether a character's feet are back in the clips' pose for good, or it lost a bone of them.
bool FootPlants::over(const Scene& scene, const Plant& plant) {
  const bool lifted = !plant.held && plant.weight <= 0.0f;
  return lifted || !whole(scene, plant);
}

void FootPlants::apply(Scene& scene) {
  const auto is_over = [&](const Plant& plant) { return over(scene, plant); };
  for (const Plant& plant : plants_) {
    if (is_over(plant)) release(scene, plant);
  }
  plants_.erase(std::remove_if(plants_.begin(), plants_.end(), is_over), plants_.end());
  for (Plant& plant : plants_) place(scene, plant);
  legs_.apply(scene, 0.0f);
}

void FootPlants::place(Scene& scene, Plant& plant) {
  for (const Foot& foot : plant.feet) {
    const ObjectId bone = scene.resolve(foot.bone);
    const Transform pose = scene.world_transform(bone);
    ReachGoal goal;
    goal.eased = false;
    goal.point = pose.position + Vec3::up() * (foot.offset * plant.weight);
    goal.rotation = normalize(lean(foot.normal, plant.options.tilt * plant.weight) * pose.rotation);
    legs_.reach(scene, bone, goal);
  }
  move_hips(scene, plant);
}

void FootPlants::move_hips(Scene& scene, Plant& plant) {
  const ObjectId hips = scene.resolve(plant.hips);
  GameObject& bone = scene.at(hips);
  HeldPosition& held = plant.hips_position;
  held.pose = bone.local.position;
  scene.set_world_position(hips, scene.world_transform(hips).position - Vec3::up() * (plant.drop * plant.weight));
  held.written = bone.local.position;
  held.parent = bone.parent;
  held.moved = true;
}

void FootPlants::release(const Scene& scene, const Plant& plant) {
  for (const Foot& foot : plant.feet) {
    const ObjectId bone = scene.resolve(foot.bone);
    if (bone != kNoObject) legs_.release(scene, bone);
  }
}

Transform FootPlants::pose_behind(const Scene& scene, ObjectId bone, Transform found) const {
  found.rotation = legs_.pose_behind(scene, bone, found.rotation);
  const ObjectHandle handle = scene.handle(bone);
  for (const Plant& plant : plants_) {
    if (plant.hips == handle) found.position = plant.hips_position.pose_behind(scene.at(bone), found.position);
  }
  return found;
}

void FootPlants::forget(const Scene& scene, ObjectId bone) {
  legs_.forget(scene, bone);
  const ObjectHandle handle = scene.handle(bone);
  for (Plant& plant : plants_) {
    if (plant.hips == handle) plant.hips_position.moved = false;
  }
}

void FootPlants::forget_driven(const Scene& scene, const std::function<bool(ObjectId)>& driven) {
  legs_.forget_driven(scene, driven);
  for (Plant& plant : plants_) {
    const ObjectId hips = scene.resolve(plant.hips);
    if (hips == kNoObject) continue;
    const bool moved_by_it = plant.hips_position.changed(scene.at(hips)) && driven(hips);
    if (moved_by_it) plant.hips_position.moved = false;
  }
}

void FootPlants::clear() {
  plants_.clear();
  legs_.clear();
}

}  // namespace redgem
