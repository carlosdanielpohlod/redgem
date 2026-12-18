#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

#include "scene/scene_desc.hpp"
#include "project/tool_line.hpp"

namespace redgem::tools {

inline constexpr std::size_t kDefaultDiffLines = 50;

// Describes changes to object state and the scene assets objects use, matched by persistent ID.
// `limit` bounds detail lines (0 means all). Counts always describe the complete comparison.
std::string scene_difference(const SceneDesc& before, const SceneDesc& after, const std::string& name,
                             std::size_t limit = kDefaultDiffLines);

// Whether `file` is a Git LFS pointer file: the small text file Git keeps in place of a scene
// kept in Git LFS (`version https://git-lfs.github.com/spec/v1`, then its `oid` and `size`),
// rather than the scene itself. The whole file must be that and nothing else, so a scene that
// merely holds such words somewhere in it is not taken for one.
bool is_git_lfs_pointer(const std::filesystem::path& file);

// Compares `current` with the earlier save at `baseline`. A baseline that is a Git LFS pointer
// file fails saying so, instead of being read as a scene.
ToolResult compare_scene_file(const SceneDesc& current, const std::string& name, const std::filesystem::path& baseline,
                              std::size_t limit);

}  // namespace redgem::tools
