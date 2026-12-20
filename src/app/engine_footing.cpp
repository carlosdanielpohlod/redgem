// What a character whose feet find the ground stands on (see FootPlants), as the physics has it.

#include "app/engine.hpp"

#include <algorithm>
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

}  // namespace

bool Engine::stands(ObjectId body) const {
  const bool walks = body != kNoObject && physics_->body_type(body) == BodyType::Character;
  return !walks || physics_->character_grounded(body);
}

// The height of a character's soles: as told, or the bottom of its body, or its own origin.
float Engine::sole_height(ObjectId character, ObjectId body, const PlantOptions& options) const {
  const float origin = scene_.world_transform(character).position.y;
  if (options.sole) return origin + *options.sole;
  const std::optional<Bounds> bounds = body != kNoObject ? physics_->body_bounds(body) : std::nullopt;
  const std::optional<Vec3> placed = body != kNoObject ? physics_->body_position(body) : std::nullopt;
  const bool has_collider = bounds && placed;
  if (!has_collider) return origin;
  // (From where the object is now: a kinematic body gets there with the next step.)
  const float bottom = scene_.world_transform(body).position.y + bounds->min.y - placed->y;
  // (The physics holds a character's capsule this far over what it stands on.)
  const bool hovers = physics_->body_type(body) == BodyType::Character;
  return bottom - (hovers ? config::kCharacterPadding : 0.0f);
}

// The ground straight down, where it is drawn, past any body the ray starts inside; none under a wall.
std::optional<GroundSpot> Engine::ground_below(Vec3 from, float reach, const QueryFilter& filter) const {
  const std::vector<RaycastHit> hits = physics_->raycast_all(from, Vec3::up() * -1.0f, reach, filter);
  const auto hit =
      std::find_if(hits.begin(), hits.end(), [](const RaycastHit& each) { return each.distance > kLeastRay; });
  const bool stands_there = hit != hits.end() && hit->normal.y >= kLeastFacingUp;
  if (!stands_there) return std::nullopt;
  const Vec3 drawn = render_poses_.drawn(scene_, hit->object, drawn_share()).position;
  const Vec3 ahead = drawn - physics_->body_position(hit->object).value_or(drawn);
  return GroundSpot{hit->point + ahead, hit->normal, scene_.handle(hit->object)};
}

std::optional<Transform> Engine::drawn_place(ObjectHandle object) const {
  const ObjectId id = scene_.resolve(object);
  if (id == kNoObject) return std::nullopt;
  return render_poses_.drawn(scene_, id, drawn_share());
}

Footing Engine::footing_of(ObjectId character, ObjectId hips, const PlantOptions& options) const {
  const ObjectId body = body_of(scene_, *physics_, character);
  const Vec3 stepped = scene_.world_transform(character).position;
  Footing footing;
  footing.driven = physics_->simulated_pose(hips).has_value();
  footing.standing = !footing.driven && stands(body);
  footing.shift = render_poses_.drawn(scene_, character, drawn_share()).position - stepped;
  footing.base = Vec3{stepped.x, sole_height(character, body, options), stepped.z} + footing.shift;
  QueryFilter filter{options.layers, {}};
  add_bodies(scene_, *physics_, body != kNoObject ? body : character, filter.ignore);
  footing.ground_under = [this, filter](Vec3 from, float reach) { return ground_below(from, reach, filter); };
  footing.where_is = [this](ObjectHandle object) { return drawn_place(object); };
  return footing;
}

void Engine::find_ground_for_feet(float delta) {
  foot_plants_.find_ground(scene_, delta, [this](ObjectId character, ObjectId hips, const PlantOptions& options) {
    return footing_of(character, hips, options);
  });
}

}  // namespace redgem
