// Engine: what a running game's scene is made of. Scenes that take each other's place, objects
// spawned into the one that runs and objects destroyed in it.

#include "app/engine.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "app/scene_bodies.hpp"
#include "app/scene_joints.hpp"
#include "app/scene_water.hpp"
#include "app/scene_files.hpp"
#include "core/log.hpp"
#include "physics/physics_config.hpp"
#include "scene/property.hpp"
#include "scene/props.hpp"

namespace redgem {
namespace {

// How far (meters a side) a hit box's size may drift from its body's before the body is made again:
// far less than a scaled bone changes it, more than a float's rounding.
constexpr float kHitboxScaleTolerance = 1e-4f;

// How many loading frames a bake was spread over, when more than one.
std::string frames_spread(int frames) {
  if (frames <= 1) return "";
  return " over " + std::to_string(frames) + " frames";
}

// What a body keeps when it is made anew at a new size: the layer and the type scripts left
// it on, its mass, its gravity scale, how it was moving, and whether it slept.
struct KeptBody {
  std::size_t layer = 0;
  BodyType type = BodyType::None;
  float mass = 0.0f;
  float gravity_scale = 1.0f;
  Vec3 velocity;
  Vec3 angular_velocity;
  bool sleeping = false;
};

KeptBody kept_body(PhysicsWorld& physics, ObjectId id) {
  return {physics.layer(id),    physics.body_type(id),        physics.mass(id),    physics.gravity_scale(id),
          physics.velocity(id), physics.angular_velocity(id), physics.sleeping(id)};
}

// What scripts set on the old body, and how it was moving, given to the new one: a dynamic
// body's velocity and turn, as a kinematic body's is its scripts' to give again.
void restore_body(PhysicsWorld& physics, ObjectId id, const KeptBody& kept) {
  physics.set_layer(id, kept.layer);
  if (physics.body_type(id) != kept.type) physics.set_body_type(id, kept.type);
  if (kept.mass > 0.0f) physics.set_mass(id, kept.mass);
  physics.set_gravity_scale(id, kept.gravity_scale);
  if (is_dynamic(kept.type)) {
    physics.set_velocity(id, kept.velocity);
    physics.set_angular_velocity(id, kept.angular_velocity);
  }
  if (kept.sleeping) physics.set_sleeping(id, true);
}
}  // namespace

Vec3 Engine::gravity() { return {0.0f, config::kGravityY, 0.0f}; }

std::unique_ptr<PhysicsWorld> Engine::new_physics_world() const {
  std::unique_ptr<PhysicsWorld> world =
      create_jolt_physics_world(gravity(), collision_layers_, max_bodies_, physics_threads_);
  if (!config::solves_in_parallel(physics_threads_)) return world;
  return std::make_unique<OverlappedPhysicsWorld>(std::move(world));
}

void Engine::adopt_physics(std::unique_ptr<PhysicsWorld> world) {
  // (A step still under way was the old world's: it ends with it, and is never finished.)
  step_prepared_ = false;
  step_in_flight_ = false;
  physics_ = std::move(world);
  overlapped_ = dynamic_cast<OverlappedPhysicsWorld*>(physics_.get());
}

void Engine::make_bodies() {
  adopt_physics(nullptr);  // (the old world goes first, threads and all: a large world is never held twice)
  adopt_physics(new_physics_world());
  bodies::create_all({scene_, scene_desc_}, *physics_);
  settle_world();
  if (navigation_.settings().bake_on_load) bake_navigation();
}

void Engine::settle_world() {
  joints::create_all({scene_, scene_desc_}, *physics_, context_.scene_joints);
  find_water();
  navigation_.forget();  // the grid was the old scene's
  context_.physics = physics_.get();
}

std::optional<NavSettings> Engine::navigation_to_bake() const {
  if (!navigation_.settings().bake_on_load) return std::nullopt;
  return navigation_.settings();
}

void Engine::bake_navigation() {
  physics_->optimize_broad_phase();  // the bake's many rays and overlaps search it
  report_bake(navigation_.bake(*physics_));
}

// The grid the scene's activation baked over its loading frames, or one baked now.
void Engine::adopt_navigation(SceneActivation& incoming) {
  NavBakeReport report;
  std::optional<NavGrid> grid = incoming.take_navigation(report);
  if (grid) return report_bake(navigation_.adopt(std::move(*grid), report));
  if (navigation_.settings().bake_on_load) bake_navigation();
}

void Engine::report_bake(const NavBakeReport& report) {
  log::info("navigation: baked " + std::to_string(report.cells) + " walkable cells of " +
            std::to_string(report.columns) + " columns in " + std::to_string(report.milliseconds) + " ms" +
            frames_spread(report.frames));
  if (!report.cells_enlarged) return;
  log::warning("navigation: the level is too large for its cell size; cells of " + std::to_string(report.cell_size) +
               " m are used instead");
}

void Engine::switch_scene_if_asked() {
  const FrameProfileScope phase(profiler_, ProfilePhase::Scene);
  if (context_.quit_requested) {
    context_.requested_scene.reset();
    return cancel_scene_load();
  }
  if (context_.cancel_scene_load) cancel_scene_load();
  if (!context_.requested_scene) return poll_scene_load();
  const std::string name = *context_.requested_scene;
  context_.requested_scene.reset();
  request_scene(name);
}

void Engine::switch_to(const std::string& name, SceneDesc desc) {
  SceneActivation incoming(name, std::move(desc), new_physics_world(), reserve_generation(), navigation_to_bake());
  incoming.make_world();
  switch_to(incoming);
}

void Engine::switch_to(SceneActivation& incoming) {
  // The Ruby VM survives (globals, loaded classes); the objects, bodies and behaviours do not.
  scripts_->reset_scene();
  scripts_->scene_was_reset();
  install_world(incoming);
  context_.scene_name = incoming.name();
  scene_generation_ = incoming.generation();
  start_effects_over();
  // Every object is in place by now: each script's first update sees the whole scene.
  scripts_->attach_scripts();
  scripts_->run_scene_script(incoming.name());
  network_watch_.restart();  // the time the scene took to load is not the network's
}

// What plays, flies and marks the scene starts over with the new one.
void Engine::start_effects_over() {
  animations_.reset(scene_desc_.animations, scene_);
  head_aims_.clear();
  limb_reaches_.clear();
  ears_.reset();                            // (a new scene's camera is not the old one moved)
  context_.listener_follows_camera = true;  // (the ears are the new scene's, as its camera is)
  particles_.clear();
  hitboxes_.clear();  // (the objects are gone with the scene)
  particle_emitters_.clear();
  decals_.start_over(context_.renders_particles ? &scene_ : nullptr, scene_desc_);
}

void Engine::install_world(SceneActivation& incoming) {
  runtime_prefabs_.clear();
  runtime_prefab_bytes_ = 0;
  scene_desc_ = std::move(incoming.desc());
  scene_ = std::move(incoming.scene());
  render_poses_.forget();  // (the old scene's objects are not the new one's)
  lag_.clear();
  adopt_physics(incoming.take_physics());
  water_.reset(scene_desc_);
  settle_world();
  adopt_navigation(incoming);
}

void Engine::place_spawned(ObjectId id, const std::optional<Transform>& world) {
  if (!world) return;
  Transform placed = *world;
  placed.scale = scene_.world_transform(id).scale;
  scene_.set_world_transform(id, placed);
}

void Engine::shape_spawned(ObjectId id, const SpawnRequest& request) {
  if (!request.name.empty()) scene_.at(id).name = request.name;
  place_spawned(id, request.world);
  // (After it is placed: the place asked for is in the world, and parenting keeps it there.)
  if (scene_.is_alive(request.parent)) scene_.set_parent(id, request.parent, true);
}

ObjectId Engine::spawn(const SpawnRequest& request) {
  if (!scene_.is_alive(request.source)) return kNoObject;
  const auto copies = scene_.clone_pairs(request.source);
  // A copy of a character that looks or reaches does neither: its bones start in their pose. What
  // was asked for itself (a hand, or what one holds) is copied as it is seen.
  for (std::size_t i = 1; i < copies.size(); ++i) {
    scene_.at(copies[i].second).local.rotation = rotation_in_pose(copies[i].first);
  }
  return finish_spawn(copies, request);
}

ObjectId Engine::make_object(const NodeDesc& node, const SpawnRequest& request) {
  const ObjectId id = scene_.instantiate_rigid({node}, 0, scene_desc_).front();
  finish_spawn({{kNoObject, id}}, request);
  return id;
}

// A hit box with a body: one Hitboxes.build made, or a copy of a character that has them.
bool Engine::is_hitbox(ObjectId id) const {
  return get_bool(scene_.at(id).props, props::kHitbox).value_or(false) && physics_->has_object(id);
}

void Engine::note_hitboxes(const std::vector<std::pair<ObjectId, ObjectId>>& copies) {
  for (const auto& [original, id] : copies) {
    if (is_hitbox(id)) hitboxes_.push_back({scene_.handle(id), scene_.world_transform(id).scale});
  }
}

void Engine::snap_hitboxes() {
  const auto gone = [this](const HitboxBody& hitbox) { return scene_.resolve(hitbox.handle) == kNoObject; };
  hitboxes_.erase(std::remove_if(hitboxes_.begin(), hitboxes_.end(), gone), hitboxes_.end());
  for (HitboxBody& hitbox : hitboxes_) snap_hitbox(hitbox);
}

void Engine::snap_hitbox(HitboxBody& hitbox) {
  const ObjectId id = scene_.resolve(hitbox.handle);
  const Transform world = scene_.world_transform(id);
  if (!approx_equal(world.scale, hitbox.scale, kHitboxScaleTolerance)) {
    rebuild_body(id);
    hitbox.scale = world.scale;
  }
  physics_->teleport(id, world);
}

// A script scaled an object: the bodies of it and of what it carries are made anew at their size.
void Engine::rebuild_scaled(ObjectId id) {
  if (remade_when_scaled(id)) rebuild_body(id);
  for (const ObjectId child : scene_.at(id).children) rebuild_scaled(child);
}

// Whether a scaled object's body is made anew: not a hit box's (snap_hitboxes does), nor one a
// joint of the scene holds or holds to (it would go with the old body: it keeps its size, said once).
bool Engine::remade_when_scaled(ObjectId id) {
  if (!physics_->has_object(id) || is_hitbox(id)) return false;
  if (!jointed(id)) return true;
  if (kept_scale_told_.insert(scene_.handle(id)).second) {
    log::warning("object '" + scene_.at(id).name + "': a joint holds it, so its colliders keep the size they had");
  }
  return false;
}

bool Engine::jointed(ObjectId id) const {
  const ObjectHandle handle = scene_.handle(id);
  const auto holds = [handle](const auto& entry) { return entry.first == handle || entry.second.other == handle; };
  return std::any_of(context_.scene_joints.begin(), context_.scene_joints.end(), holds);
}

// A collider's size is baked into its body: a new one is made at the new size (a corpse's hit
// boxes stay off the bullets' layer), keeping what the old one had.
void Engine::rebuild_body(ObjectId id) {
  const KeptBody kept = kept_body(*physics_, id);
  physics_->remove_object(id);
  bodies::create({scene_, scene_desc_}, *physics_, id);
  restore_body(*physics_, id, kept);
}

ObjectId Engine::finish_spawn(const std::vector<std::pair<ObjectId, ObjectId>>& copies, const SpawnRequest& request) {
  shape_spawned(copies.front().second, request);
  if (request.physics) {
    for (const auto& [original, id] : copies) bodies::create({scene_, scene_desc_}, *physics_, id);
    // (Once every body of the copy is there: a joint may hold two of its parts.)
    joints::create_copies({scene_, scene_desc_}, *physics_, copies, context_.scene_joints);
  }
  note_hitboxes(copies);
  water_.rescan();  // (the copy may have water: a pond, or River.new's)
  update_scene_water(water_, scene_, scene_desc_, *physics_, 0.0f);
  for (const auto& [original, id] : copies) scripts_->attach_object(id);
  return copies.front().second;
}

void Engine::process_destroyed() {
  // on_destroy callbacks may destroy more objects, so repeat until nothing is pending.
  for (std::vector<ObjectId> pending = scene_.pending_destroy_ids(); !pending.empty();
       pending = scene_.pending_destroy_ids()) {
    // Every object of the batch (e.g. a parent and its children) runs on_destroy while the
    // whole batch is still alive, then the batch is torn down.
    for (const ObjectId id : pending) scripts_->on_destroyed(id);
    for (const ObjectId id : pending) scripts_->detach(id);
    // Children first, so each parent is torn down with nothing left under it.
    for (auto id = pending.rbegin(); id != pending.rend(); ++id) {
      joints::forget(context_.scene_joints, scene_.handle(*id));
      physics_->remove_object(*id);
      scene_.finalize_destroy(*id);
    }
  }
}

}  // namespace redgem
