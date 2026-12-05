#pragma once

// Levels of detail every mesh of a played scene gets when it loads (detail_levels.hpp), kept in
// the cache (detail_level_cache.hpp) so the next load reads them back. Each object of a mesh with
// levels gets a child for each, drawn by its size on screen (props screen_size_from,
// screen_size_to, lod_radius, lod_fade, lod_level: see props.hpp) with the same dithered
// cross-fade as the levels the editor makes. An object that has levels of its own keeps them and
// gets none; Scatter.place draws a template's levels for its copies too.

#include <cstddef>
#include <filesystem>

#include "scene/scene_desc.hpp"

namespace redgem::auto_lods {

// How far, as a share of the distance at which an object fills the view's height, one level
// cross-fades into the next.
inline constexpr float kFade = 0.1f;

// What adding levels did.
struct Added {
  std::size_t meshes = 0;  // meshes that got levels
  std::size_t levels = 0;  // levels in all
  std::size_t objects = 0;
};

// Adds levels to the scene's meshes and their objects (welded first: see mesh_welding.hpp). The
// levels are read from, and kept in, `cache` (none when it is empty).
Added add_levels(SceneDesc& scene, const std::filesystem::path& cache);

// Whether a node draws levels of detail already: its own props, or a child level.
bool has_levels(const SceneDesc& scene, const NodeDesc& node);

// "3 meshes got 7 levels (12 objects)".
std::string summary(const Added& added);

}  // namespace redgem::auto_lods
