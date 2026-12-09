#include "app/scene_files.hpp"

#include "app/terrain_files.hpp"

#include <exception>
#include <utility>

#include "app/game_settings.hpp"
#include "core/config.hpp"
#include "core/game_files.hpp"
#include "core/log.hpp"
#include "core/safe_path.hpp"
#include "scene/gltf/gltf_loader.hpp"
#include "core/stopwatch.hpp"
#include "render/render_config.hpp"
#include "scene/auto_lods.hpp"
#include "scene/detail_level_cache.hpp"
#include "scene/mesh_welding.hpp"
#include "scene/prefabs.hpp"

namespace redgem {
namespace {

constexpr const char* kLinkedScene = "the scene is a symbolic link: built games do not carry links";

// The scene of a file, with the loader's warnings logged; the error when it cannot be read.
std::variant<SceneDesc, std::string> read_scene_file(const std::filesystem::path& file,
                                                     const std::filesystem::path& game_dir, TerrainReading reading) {
  LoadResult loaded = load_gltf_scene(file.string());
  if (!loaded.ok) return loaded.error;
  for (const std::string& warning : loaded.warnings) log::warning(warning);
  try {
    SceneDesc scene = prefabs::resolve(std::move(loaded.scene), game_dir, read_prefab_limits(game_dir));
    attach_terrain_layers(scene, game_dir, reading);
    prepare_played_meshes(scene, reading == TerrainReading::WeightsAndPictures);
    return scene;
  } catch (const std::exception& error) {
    return std::string(error.what());
  }
}

constexpr float kMillisecondsPerSecond = 1000.0f;

// Where the scene a script calls `name` is in a game's folder.
std::filesystem::path scene_in_game(const std::string& name) {
  if (name == config::kMainSceneName) return config::kSceneFileName;
  return std::filesystem::path(config::kScenesDirName) / (name + config::kSceneExtension);
}

}  // namespace

void prepare_played_meshes(SceneDesc& scene, bool levels) {
  mesh_welding::weld_meshes(scene);  // (drawn or not: its colliders are the same everywhere)
  mesh_welding::order_large_by_place(scene, config::kMaxVerticesPerMesh);  // pieces a view leaves out on their own
  if (levels) add_played_levels(scene);
}

void add_played_levels(SceneDesc& scene) {
  Stopwatch watch;
  const auto_lods::Added added = auto_lods::add_levels(scene, detail_level_cache::default_folder());
  if (added.levels == 0) return;
  const auto milliseconds = static_cast<int>(watch.lap() * kMillisecondsPerSecond);
  log::info(auto_lods::summary(added) + " in " + std::to_string(milliseconds) + " ms");
}

bool is_game_folder(const std::filesystem::path& folder) {
  return game_files::is_file(folder / config::kSceneFileName);
}

std::variant<SceneDesc, std::string> read_game_scene(const std::filesystem::path& game_dir, TerrainReading reading) {
  if (through_link(game_dir, config::kSceneFileName)) return std::string(kLinkedScene);
  return read_scene_file(game_dir / config::kSceneFileName, game_dir, reading);
}

std::filesystem::path scene_file(const std::filesystem::path& game_dir, const std::string& name) {
  return game_dir / scene_in_game(name);
}

bool safe_scene_name(const std::string& name) {
  if (safe_asset_name(name)) return true;
  warn_of_unsafe_asset_name(name);
  return false;
}

std::optional<SceneDesc> read_scene(const std::filesystem::path& game_dir, const std::string& name,
                                    TerrainReading reading) {
  if (!safe_scene_name(name)) return std::nullopt;
  if (through_link(game_dir, scene_in_game(name))) return std::nullopt;
  auto scene = read_scene_file(scene_file(game_dir, name), game_dir, reading);
  if (auto* loaded = std::get_if<SceneDesc>(&scene)) return std::move(*loaded);
  log::error("cannot load scene '" + name + "': " + std::get<std::string>(scene));
  return std::nullopt;
}

}  // namespace redgem
