#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <variant>

#include "app/terrain_files.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {

// A played scene's meshes made ready to draw: their vertices welded (mesh_welding.hpp) and, when
// `levels` (it is drawn), their levels of detail added (auto_lods.hpp, kept in the user's cache),
// with how long that took logged.
void prepare_played_meshes(SceneDesc& scene, bool levels);
// The levels of detail of a played scene's meshes alone (their vertices welded already).
void add_played_levels(SceneDesc& scene);

// Whether a folder is a game: it holds the scene a game starts with (scene.glb).
bool is_game_folder(const std::filesystem::path& folder);

// A game's scene.glb, read (what the loader has to say about it is logged), with its terrains'
// ground layers as `reading` says; the error when it cannot be read.
std::variant<SceneDesc, std::string> read_game_scene(const std::filesystem::path& game_dir,
                                                     TerrainReading reading = TerrainReading::WeightsAndPictures);

// Where a game keeps the scene a script calls `name` ("main" is scene.glb).
std::filesystem::path scene_file(const std::filesystem::path& game_dir, const std::string& name);

// Whether a script's scene name stays inside the game's folders (a warning says so when not).
bool safe_scene_name(const std::string& name);

// The scene a script asked for by name; nothing, with the reason logged, when it cannot be had.
std::optional<SceneDesc> read_scene(const std::filesystem::path& game_dir, const std::string& name,
                                    TerrainReading reading = TerrainReading::WeightsAndPictures);

}  // namespace redgem
