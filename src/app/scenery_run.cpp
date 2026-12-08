#include "app/scenery_run.hpp"

#include <algorithm>
#include <chrono>
#include <system_error>
#include <memory>
#include <utility>

#include "app/scene_bodies.hpp"
#include "core/config.hpp"
#include "input/input.hpp"
#include "physics/physics_world.hpp"
#include "scene/scene.hpp"
#include "script/script_context.hpp"
#include "script/script_host.hpp"
#include "script/script_naming.hpp"

namespace redgem {
namespace {

constexpr Vec3 kNoGravity{0.0f, 0.0f, 0.0f};  // the world never steps: only rays go through it

// The scene's bodies, for Scatter's rays down to the ground.
std::unique_ptr<PhysicsWorld> ground_world(const Scene& scene, const SceneDesc& desc, const GameSettings& settings) {
  std::unique_ptr<PhysicsWorld> world = create_jolt_physics_world(kNoGravity, settings.collision_layers,
                                                                  settings.max_bodies);
  bodies::create_all({scene, desc}, *world);
  world->optimize_broad_phase();  // (thousands of rays search it)
  return world;
}

void connect(ScriptContext& context, Scene& scene, const SceneDesc& desc, InputState& input) {
  context.scenery_only = true;
  context.scene = &scene;
  // Only read: whatever would write it refuses in scenery (ScriptContext::scenery_only).
  context.scene_desc = const_cast<SceneDesc*>(&desc);
  context.input = &input;
}

bool has_scene_script(const SceneryRun& run) {
  std::error_code error;
  return std::filesystem::is_regular_file(run.game_dir / config::kScriptsDirName / scene_script_for(run.scene_name),
                                          error);
}

bool is_script(const std::filesystem::directory_entry& entry) {
  std::error_code error;
  return entry.is_regular_file(error) && entry.path().extension() == config::kRubyFileExtension;
}

void stamp_file(ScriptsStamp& stamp, const std::filesystem::directory_entry& entry) {
  std::error_code error;
  const std::uintmax_t size = entry.file_size(error);
  const auto time = entry.last_write_time(error);
  stamp.emplace_back(entry.path().generic_string(), size, time);
}

}  // namespace

ScriptsStamp scripts_stamp(const std::filesystem::path& game_dir) {
  ScriptsStamp stamp;
  std::error_code error;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(game_dir / config::kScriptsDirName, error)) {
    if (is_script(entry)) stamp_file(stamp, entry);
  }
  std::sort(stamp.begin(), stamp.end());
  return stamp;
}

Scattered run_scenery(const SceneryRun& run) {
  if (!has_scene_script(run)) return {};  // (nothing to lay: no physics world made for it)
  Scene scene = Scene::from_desc(run.desc);
  InputState input;  // nothing is held: a script that reads the keys finds none down
  ScriptContext context;
  connect(context, scene, run.desc, input);
  context.scene_name = run.scene_name;
  std::unique_ptr<PhysicsWorld> physics;  // (made only for a scenery, and outlives the scripts)
  ScriptHost host(context, run.game_dir / config::kScriptsDirName);
  host.vm().set_budget(std::chrono::milliseconds(run.settings.script_budget_ms));
  if (!host.scene_script_lays_scenery(run.scene_name)) return {};
  physics = ground_world(scene, run.desc, run.settings);
  context.physics = physics.get();
  host.run_scenery(run.scene_name);
  return std::move(scene.scattered());
}

}  // namespace redgem
