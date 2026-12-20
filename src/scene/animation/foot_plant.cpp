#include "scene/animation/foot_plant.hpp"

#include <algorithm>
#include <cmath>

#include "scene/props.hpp"

namespace redgem {
namespace {

// How fast a foot (and the hips) goes to new ground: the share of the way left after a second is
// e to the minus this.
constexpr float kFollowRate = 18.0f;
constexpr float kPositionTolerance = 1e-6f;
constexpr float kMostStride = 1.0f;  // meters a character goes in a frame; farther, it was put there
constexpr float kLeastToes = 0.01f;  // meters from an ankle to what may be toes

bool untouched(Vec3 found, Vec3 written) {
  return approx_equal(found.x, written.x, kPositionTolerance) && approx_equal(found.y, written.y, kPositionTolerance) &&
         approx_equal(found.z, written.z, kPositionTolerance);
}

// Whichever of two places of the ground is nearer the height a character stands at.
std::optional<GroundSpot> nearer(const std::optional<GroundSpot>& a, const std::optional<GroundSpot>& b, float height) {
  const bool only_one = !a || !b;
  if (only_one) return a ? a : b;
  return std::fabs(b->point.y - height) < std::fabs(a->point.y - height) ? b : a;
}

Vec3 ankle_of(const Scene& scene, ObjectHandle foot) { return scene.world_transform(scene.resolve(foot)).position; }

// Which way the toes of a foot point, level; none for a foot with nothing under it.
std::optional<Vec3> toes_ahead(const Scene& scene, ObjectId foot) {
  const Vec3 ankle = scene.world_transform(foot).position;
  Vec3 ahead = Vec3::zero();
  for (const ObjectId child : scene.at(foot).children) {
    Vec3 out = scene.world_transform(child).position - ankle;
    out.y = 0.0f;
    if (length(out) > length(ahead)) ahead = out;
  }
  if (length(ahead) <= kLeastToes) return std::nullopt;
  return normalize(ahead);
}

// The ground at most `step` meters over or under where the character stands, below an ankle.
std::optional<GroundSpot> spot_under(Vec3 ankle, const Footing& footing, float step) {
  Vec3 from = ankle + footing.shift;
  from.y = footing.base.y + step;
  return footing.ground_under(from, kTwo * step);
}

// The character's body an object is of: itself or the nearest it hangs from; none without one.
ObjectId carrier_of(const Scene& scene, ObjectId object) {
  for (ObjectId id = object; id != kNoObject; id = scene.at(id).parent) {
    if (get_string(scene.at(id).props, props::kBody) == props::kBodyCharacter) return id;
  }
  return kNoObject;
}

// Whether `hips` are of another character than `object`, as a rider's under a horse are.
bool of_another(const Scene& scene, ObjectId object, ObjectId hips) {
  const ObjectId carrier = carrier_of(scene, object);
  return carrier != kNoObject && carrier != carrier_of(scene, hips);
}

// A place with the slope of the ground under the body, if there is any: that is what the body walks
// on, and not a steep rock under one foot.
std::optional<GroundSpot> sloped_as(std::optional<GroundSpot> spot, const std::optional<GroundSpot>& middle) {
  const bool both = spot && middle;
  if (both) spot->normal = middle->normal;
  return spot;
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
  const ObjectHandle hips = scene.handle(hips_of(scene, feet.front()));
  // (Feet under other hips are nobody's from now on: the next apply lets them go.)
  Plant* before = find(scene, character);
  if (before != nullptr && before->hips != hips) before->character = kNoHandle;
  Plant* known = with_hips(hips);
  if (known != nullptr) release(scene, *known);
  Plant& plant = known != nullptr ? *known : plants_.emplace_back();
  plant.character = scene.handle(character);
  plant.hips = hips;
  plant.feet = feet_of(scene, plant, feet);
  plant.options = options;
  plant.held = true;
}

// The feet, each as it stands already where the plant has it.
std::vector<FootPlants::Foot> FootPlants::feet_of(const Scene& scene, const Plant& plant,
                                                  const std::vector<ObjectId>& feet) {
  std::vector<Foot> found;
  for (const ObjectId id : feet) {
    const ObjectHandle bone = scene.handle(id);
    const auto known =
        std::find_if(plant.feet.begin(), plant.feet.end(), [&](const Foot& foot) { return foot.bone == bone; });
    found.push_back(known != plant.feet.end() ? *known : Foot{});
    found.back().bone = bone;
  }
  return found;
}

FootPlants::Plant* FootPlants::with_hips(ObjectHandle hips) {
  const auto found =
      std::find_if(plants_.begin(), plants_.end(), [&](const Plant& plant) { return plant.hips == hips; });
  return found != plants_.end() ? &*found : nullptr;
}

void FootPlants::lift(const Scene& scene, ObjectId character) {
  const Plant* lifted = under(scene, character);
  for (Plant& plant : plants_) {
    if (&plant == lifted) plant.held = false;
  }
}

bool FootPlants::planted(const Scene& scene, ObjectId character) const { return under(scene, character) != nullptr; }

// The plant of the legs an object carries: the one it planted, or else one planted from another
// object of the same character.
const FootPlants::Plant* FootPlants::under(const Scene& scene, ObjectId object) const {
  const ObjectHandle handle = scene.handle(object);
  const Plant* carried = nullptr;
  for (const Plant& plant : plants_) {
    if (!carries(scene, object, plant)) continue;
    if (plant.character == handle) return &plant;
    const bool first_of_it = carried == nullptr && !of_another(scene, object, scene.resolve(plant.hips));
    if (first_of_it) carried = &plant;
  }
  return carried;
}

// Whether the hips of a plant that is somebody's are under an object.
bool FootPlants::carries(const Scene& scene, ObjectId object, const Plant& plant) {
  const ObjectId hips = scene.resolve(plant.hips);
  const bool kept = plant.character != kNoHandle && hips != kNoObject;
  return kept && scene.would_cycle(object, hips);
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
    ease_weight(plant, footing, dt);
    // (Feet on their way back to the clips follow the ground too, or stairs would show in them.)
    if (footing.standing) {
      find_under(scene, plant, footing, dt);
    } else {
      plant.base.reset();
      plant.contact.reset();
    }
  }
}

void FootPlants::ease_weight(Plant& plant, const Footing& footing, float dt) {
  const bool grounded = plant.held && footing.standing;
  const float step = dt / kEaseSeconds;
  plant.weight = std::clamp(grounded ? 1.0f : 0.0f, plant.weight - step, plant.weight + step);
  if (footing.driven) plant.weight = 0.0f;
}

void FootPlants::find_under(const Scene& scene, Plant& plant, const Footing& footing, float dt) {
  const Follow follow{lifted_at_once(plant, footing), 1.0f - std::exp(-dt * kFollowRate)};
  const float base = footing.base.y;
  const std::optional<GroundSpot> middle = spot_under(footing.base - footing.shift, footing, plant.options.step);
  std::optional<GroundSpot> nearest = middle;
  float lowest = base;
  for (Foot& foot : plant.feet) {
    const std::optional<GroundSpot> spot = spot_under(ankle_of(scene, foot.bone), footing, plant.options.step);
    ease_foot(foot, spot, base, follow);
    lowest = std::min(lowest, spot ? spot->point.y : base);
    nearest = nearer(nearest, spot, base);
  }
  ease_hips(plant, base - lowest, follow);
  plant.base = footing.base;
  plant.contact = contact_at(sloped_as(nearest, middle), footing);
}

// The hips go `down` to let the lower foot reach. The body goes up a step of stairs at once: they
// and the feet stay behind, and follow.
void FootPlants::ease_hips(Plant& plant, float down, const Follow& follow) {
  plant.drop += follow.rise;
  plant.drop += (down - plant.drop) * follow.share;
}

std::optional<FootPlants::Contact> FootPlants::contact_at(const std::optional<GroundSpot>& spot,
                                                          const Footing& footing) {
  if (!spot) return std::nullopt;
  const std::optional<Transform> placed =
      spot->object != kNoHandle ? footing.where_is(spot->object) : std::optional<Transform>(Transform{});
  if (!placed) return std::nullopt;
  return Contact{*spot, rotate(conjugate(placed->rotation), spot->point - placed->position)};
}

// How far the ground took the place a character stood on since; none when that ground is gone.
std::optional<Vec3> FootPlants::carried(const Contact& contact, const Footing& footing) {
  if (contact.spot.object == kNoHandle) return Vec3::zero();
  const std::optional<Transform> placed = footing.where_is(contact.spot.object);
  if (!placed) return std::nullopt;
  return placed->position + rotate(placed->rotation, contact.local) - contact.spot.point;
}

// How far a character was lifted (or let down) at once since the last frame, as by a step of
// stairs: what neither the slope it walks on nor the ground's own move tells of. One that went
// farther than it can was put there, and is not lifted.
float FootPlants::lifted_at_once(const Plant& plant, const Footing& footing) {
  const std::optional<Vec3> ground = plant.contact ? carried(*plant.contact, footing) : std::nullopt;
  if (!ground) return 0.0f;
  const Vec3 own = footing.base - plant.base.value_or(footing.base) - *ground;
  const Vec3 normal = plant.contact->spot.normal;
  const float rise = own.y + (normal.x * own.x + normal.z * own.z) / normal.y;
  const bool walked = std::hypot(own.x, own.z) <= kMostStride && std::fabs(rise) <= plant.options.step;
  return walked ? rise : 0.0f;
}

void FootPlants::ease_foot(Foot& foot, const std::optional<GroundSpot>& spot, float base, const Follow& follow) {
  const GroundSpot under = spot.value_or(GroundSpot{{0.0f, base, 0.0f}});
  foot.offset -= follow.rise;
  foot.offset += (under.point.y - base - foot.offset) * follow.share;
  foot.normal = normalize(mix(foot.normal, under.normal, follow.share));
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
  if (plant.weight <= 0.0f) {
    release(scene, plant);
    return;
  }
  for (const Foot& foot : plant.feet) {
    const ObjectId bone = scene.resolve(foot.bone);
    legs_.reach(scene, bone, goal_of(scene, plant, foot));
  }
  move_hips(scene, plant);
}

// Where a foot goes from its pose.
ReachGoal FootPlants::goal_of(const Scene& scene, const Plant& plant, const Foot& foot) {
  const ObjectId bone = scene.resolve(foot.bone);
  const Transform pose = scene.world_transform(bone);
  const Quat facing = scene.world_transform(scene.resolve(plant.character)).rotation;
  ReachGoal goal;
  goal.eased = false;
  goal.ahead = toes_ahead(scene, bone).value_or(rotate(facing, Vec3::forward()));
  goal.point = pose.position + Vec3::up() * (foot.offset * plant.weight);
  goal.rotation = normalize(lean(foot.normal, plant.options.tilt * plant.weight) * pose.rotation);
  return goal;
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
