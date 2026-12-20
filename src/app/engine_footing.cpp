// What a character whose feet find the ground stands on (see FootPlants), as the physics has it.

#include "app/engine.hpp"

#include <optional>
#include <vector>

#include "core/config.hpp"

namespace redgem {
namespace {

// The cosine of the steepest slope a foot stands on: what is steeper is a wall.
constexpr float kLeastFacingUp = 0.3f;
constexpr float kLeastRay = 1e-4f;  // meters: a ray that meets something nearer started inside it

// The body that carries a character: its capsule (itself, or what it hangs from), or one of its own.
ObjectId body_of(const Scene& scene, const PhysicsWorld& physics, ObjectId character) {
  for (ObjectId id = character; id != kNoObject; id = scene.at(id).parent) {
    if (physics.body_type(id) == BodyType::Character) return id;
  }
  return physics.has_object(character) ? character : kNoObject;
}

// Every body of an object and of what is under it: its capsule, its hit boxes, what it holds.
void add_bodies(const Scene& scene, const PhysicsWorld& physics, ObjectId id, std::vector<ObjectId>& bodies) {
  if (physics.has_object(id)) bodies.push_back(id);
  for (const ObjectId child : scene.at(id).children) add_bodies(scene, physics, child, bodies);
}

std::optional<GroundSpot> spot_of(const std::optional<RaycastHit>& hit) {
  const bool stands = hit && hit->distance > kLeastRay && hit->normal.y >= kLeastFacingUp;
  if (!stands) return std::nullopt;
  return GroundSpot{hit->point, hit->normal};
}

}  // namespace

bool Engine::stands(ObjectId body, ObjectId hips) const {
  const bool ragdoll = physics_->simulated_pose(hips).has_value();
  if (ragdoll) return false;
  const bool walks = body != kNoObject && physics_->body_type(body) == BodyType::Character;
  return !walks || physics_->character_grounded(body);
}

// The height of a character's soles: as told, or the bottom of its body, or its own origin.
float Engine::sole_height(ObjectId character, ObjectId body, const PlantOptions& options) const {
  const float origin = scene_.world_transform(character).position.y;
  if (options.sole) return origin + *options.sole;
  const std::optional<Bounds> bounds = body != kNoObject ? physics_->body_bounds(body) : std::nullopt;
  if (!bounds) return origin;
  // (The physics holds a character's capsule this far over what it stands on.)
  const bool hovers = physics_->body_type(body) == BodyType::Character;
  return bounds->min.y - (hovers ? config::kCharacterPadding : 0.0f);
}

Footing Engine::footing_of(ObjectId character, ObjectId hips, const PlantOptions& options) const {
  const ObjectId body = body_of(scene_, *physics_, character);
  const Vec3 stepped = scene_.world_transform(character).position;
  Footing footing;
  footing.standing = stands(body, hips);
  footing.shift = render_poses_.drawn(scene_, character, drawn_share()).position - stepped;
  footing.base = Vec3{stepped.x, sole_height(character, body, options), stepped.z} + footing.shift;
  QueryFilter filter{options.layers, {}};
  add_bodies(scene_, *physics_, body != kNoObject ? body : character, filter.ignore);
  footing.ground_under = [this, filter](Vec3 from, float reach) {
    return spot_of(physics_->raycast(from, Vec3::up() * -1.0f, reach, filter));
  };
  return footing;
}

void Engine::find_ground_for_feet(float delta) {
  foot_plants_.find_ground(scene_, delta, [this](ObjectId character, ObjectId hips, const PlantOptions& options) {
    return footing_of(character, hips, options);
  });
}

}  // namespace redgem
