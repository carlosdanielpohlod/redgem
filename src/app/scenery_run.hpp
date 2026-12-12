#pragma once

// A scene script's scenery (SceneScript#scenery) laid over a scene without the game: what the
// editor draws before Play, so that the copies Scatter.place lays (a forest, its ferns and
// stones) show while the level is built. Nothing of a game runs: the script works on a copy of
// the scene's objects, its rays down to the ground go through a physics world made of the
// scene's bodies that never steps, and it has no sound, network, input or spawning (see
// ScriptContext::scenery_only). Its setup never runs.

#include <cstdint>
#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

#include "app/game_settings.hpp"
#include "scene/scatter.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {

struct SceneryRun {
  std::filesystem::path game_dir;
  std::string scene_name;        // which scene script runs: scripts/<scene_name>_scene.rb
  const SceneDesc& desc;         // the scene as it is now (only read)
  const GameSettings& settings;  // its physics (collision layers, most bodies) and script budget
};

// The copies the scenery lays, over the scene's own meshes. What goes wrong is logged, and only
// what was laid before it is kept.
Scattered run_scenery(const SceneryRun& run);

// What the game's scripts are on disk (each file's name, size and time): when it changes, the
// scenery may have, and is laid again.
using ScriptsStamp = std::vector<std::tuple<std::string, std::uintmax_t, std::filesystem::file_time_type>>;
ScriptsStamp scripts_stamp(const std::filesystem::path& game_dir);

}  // namespace redgem
