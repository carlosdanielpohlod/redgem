#include "app/engine.hpp"
#include <stdexcept>
#include "scene/object_state.hpp"

namespace redgem {
namespace {
using Json = nlohmann::json;
constexpr int kCheckpointSchema = 2;  // 2: an object's glow
constexpr std::size_t kCheckpointFields = 14;
constexpr const char* kParentField = "parent";
constexpr const char* kParentCopyField = "parent_copy";
constexpr float kColliderScaleTolerance = 1e-5f;

ObjectId checkpoint_target(const Scene& scene, ObjectHandle handle) {
  const auto id = scene.resolve(handle);
  if (id == kNoObject) throw std::runtime_error("checkpoint target is no longer alive");
  if (scene.at(id).pending_destroy) throw std::runtime_error("checkpoint target is pending destruction");
  return id;
}
std::string source_identity(const Scene& scene, ObjectId id) {
  if (id == kNoObject) return {};
  const auto& object = scene.at(id);
  const auto source = object.copy_of == kNoObject ? id : object.copy_of;
  const auto identity = scene.at(source).stable_id;
  if (identity.empty()) throw std::invalid_argument("checkpoint source has no scene-file identity");
  return identity;
}
bool is_copy(const Scene& scene, ObjectId id) { return id != kNoObject && scene.at(id).copy_of != kNoObject; }
Json checkpoint_header(const Scene& scene, const PhysicsWorld& physics, const std::string& name, ObjectId id) {
  const auto& object = scene.at(id);
  return {{"schema", kCheckpointSchema},
          {"scene", name},
          {"source", source_identity(scene, id)},
          {"copy", object.copy_of != kNoObject},
          {kParentField, source_identity(scene, object.parent)},
          {kParentCopyField, is_copy(scene, object.parent)},
          {"body", body_type_name(physics.body_type(id))},
          {"trigger", physics.is_trigger(id)}};
}
// What a header must say whatever parent its object has now: the parent is put back (see
// checkpoint_parent).
Json parent_free(Json header) {
  header.erase(kParentField);
  header.erase(kParentCopyField);
  return header;
}
bool same_parent(const Json& data, const Json& now) {
  return data.at(kParentField) == now.at(kParentField) && data.at(kParentCopyField) == now.at(kParentCopyField);
}
// The scene object (by its scene-file identity) the checkpoint's object hung from, or the root.
// A spawned copy cannot be told from its template's other copies: its child is not moved off it.
ObjectId kept_parent(const Scene& scene, const Json& data) {
  const std::string identity = data.at(kParentField).get<std::string>();
  if (identity.empty()) return kNoObject;
  const ObjectId parent = data.at(kParentCopyField).get<bool>() ? kNoObject : scene.find_by_stable_id(identity);
  if (parent == kNoObject) throw std::invalid_argument("the checkpoint's parent " + identity + " cannot be found");
  return parent;
}
// The parent the object goes back under: the one it has when it is the checkpoint's, else that one.
ObjectId checkpoint_parent(const Scene& scene, ObjectId id, const Json& data, const Json& now) {
  if (same_parent(data, now)) return scene.at(id).parent;
  const ObjectId parent = kept_parent(scene, data);
  if (scene.would_cycle(id, parent)) throw std::invalid_argument("the checkpoint's parent is under the object now");
  return parent;
}
void require_header(const Json& data, const Json& expected) {
  const bool shaped = data.is_object() && data.size() == kCheckpointFields;
  if (!shaped) throw std::invalid_argument("invalid object checkpoint fields");
  if (!data.at("schema").is_number_integer()) throw std::invalid_argument("invalid object checkpoint schema");
  for (auto entry = expected.begin(); entry != expected.end(); ++entry) {
    if (data.at(entry.key()) != entry.value())
      throw std::invalid_argument("checkpoint does not match this scene, source or physics body");
  }
}
// A collider's size is baked into its body: a restore that would change the world scale of any
// object with a body (its own scale, or a parent of another scale) is refused.
void require_collider_scales(const Scene& scene, const PhysicsWorld& physics,
                             const std::vector<ObjectPlacement>& placements) {
  for (const auto& placement : placements) {
    const bool rescales =
        !approx_equal(scene.world_transform(placement.id).scale, placement.world.scale, kColliderScaleTolerance);
    if (rescales && physics.has_object(placement.id))
      throw std::invalid_argument("checkpoint cannot rescale an existing collider");
  }
}
void stop_checkpoint_kinematic(PhysicsWorld& physics, ObjectId id) {
  if (physics.body_type(id) != BodyType::Kinematic) return;
  physics.set_velocity(id, Vec3::zero());
  physics.set_angular_velocity(id, Vec3::zero());
}
}  // namespace

nlohmann::json Engine::capture_object_checkpoint(ObjectHandle handle) {
  const auto id = checkpoint_target(scene_, handle);
  undo_bone_turns(BoneChange::Added);  // (what is kept is a bone's pose, not how it looks or reaches now)
  auto result = object_state_json(capture_object_state(scene_.at(id)));
  turn_bones(0.0f);
  result.update(checkpoint_header(scene_, *physics_, context_.scene_name, id));
  return result;
}
// (What a checkpoint kept is a bone's pose: a look or a reach turns it from there again.)
void Engine::put_back_in_pose(ObjectId id, const ObjectState& state) {
  undo_bone_turns(BoneChange::Added);
  apply_object_state(scene_.at(id), state);
  turn_bones(0.0f);
}
void Engine::restore_object_checkpoint(ObjectHandle handle, const nlohmann::json& data) {
  const auto id = checkpoint_target(scene_, handle);
  const Json now = checkpoint_header(scene_, *physics_, context_.scene_name, id);
  require_header(data, parent_free(now));
  const ObjectId parent = checkpoint_parent(scene_, id, data, now);
  const auto state = read_object_state(data);
  const auto placements = plan_object_restore(scene_, id, state, parent);
  require_collider_scales(scene_, *physics_, placements);
  if (parent != scene_.at(id).parent) scene_.set_parent(id, parent, false);
  put_back_in_pose(id, state);
  for (const auto& placement : placements) {
    physics_->teleport(placement.id, placement.world);
    stop_checkpoint_kinematic(*physics_, placement.id);
    water_.forget(scene_.handle(placement.id));
  }
}
void Engine::connect_object_checkpoints() {
  context_.capture_object_state = [this](ObjectHandle object) { return capture_object_checkpoint(object); };
  context_.restore_object_state = [this](ObjectHandle object, const nlohmann::json& data) {
    restore_object_checkpoint(object, data);
  };
}
}  // namespace redgem
