#pragma once

// The levels of detail made for meshes (detail_levels.hpp), kept on the disk so that a game loads
// as fast the next time: a file per mesh, named by a hash of what the mesh holds, in the user's
// cache folder (platform::user_cache_dir, "lods"). The same mesh in another game, or in another
// file, finds its levels too. A file that cannot be read, or does not fit the mesh, is made again.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "scene/detail_levels.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::detail_level_cache {

inline constexpr const char* kCacheFolder = "lods";
inline constexpr const char* kFileExtension = ".lods";

// A hash of the mesh's vertices, triangles and parts, and of how its levels are made (so changing
// that makes new ones): the same for the same mesh on every machine.
std::uint64_t mesh_key(const MeshDesc& mesh);

// The file of a mesh's levels in `folder`.
std::filesystem::path file_of(const std::filesystem::path& folder, std::uint64_t key);

// The levels kept for `mesh` (whose key is `key`) in `folder`; none when there are none, or they
// do not fit the mesh.
std::optional<std::vector<detail_levels::Level>> read(const std::filesystem::path& folder, std::uint64_t key,
                                                      const MeshDesc& mesh);
// Keeps a mesh's levels; false when they cannot be written (the levels still serve this load).
bool write(const std::filesystem::path& folder, std::uint64_t key, const std::vector<detail_levels::Level>& levels);

// The folder levels are kept in for this user; empty when the machine has no cache folder.
std::filesystem::path default_folder();

// A mesh's levels: those kept when they fit, else made and kept. An empty `folder` keeps nothing.
std::vector<detail_levels::Level> levels_of(const MeshDesc& mesh, const std::filesystem::path& folder);

}  // namespace redgem::detail_level_cache
