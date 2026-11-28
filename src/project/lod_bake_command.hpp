#pragma once

// `redgem assets <game> --bake <model> [--out <file>] [--replace] [field=value...]`: a model made the way the
// editor imports it, outside the editor. Its import settings (its sidecar, and any field given on
// the line for this bake only) are applied and its levels of detail made (editor/lod_levels.hpp),
// (and its pictures extracted, as an import does), and the result is written as a GLB of its own:
// prefabs/<its path under models/> unless --out says. An existing file is written over only with
// --replace. Scripted pipelines get the same levels as an import.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "project/tool_line.hpp"

namespace redgem::tools {

inline constexpr const char* kBakeOption = "--bake";
inline constexpr const char* kOutOption = "--out";
inline constexpr const char* kReplaceOption = "--replace";

// What to bake: `model` and `out` are paths inside the game ("models/tree.glb"); `assignments`
// are "field=value" words, as --settings takes them.
struct BakeRequest {
  std::string model;
  std::optional<std::string> out;
  bool replace = false;
  std::vector<std::string> assignments;
};

ToolResult bake_model(const std::filesystem::path& game_dir, const BakeRequest& request);

}  // namespace redgem::tools
