#pragma once

// `redgem assets <game> --bake <model> [--out <file>] [field=value...]`: a model made the way the
// editor imports it, outside the editor. Its import settings (its sidecar, and any field given on
// the line for this bake only) are applied and its levels of detail made (editor/lod_levels.hpp),
// and the result is written as a GLB of its own, prefabs/<name>.glb unless --out says. Scripted
// pipelines get the same levels as an import.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "project/tool_line.hpp"

namespace redgem::tools {

inline constexpr const char* kBakeOption = "--bake";
inline constexpr const char* kOutOption = "--out";

// `model` and `out` are paths inside the game ("models/tree.glb"); `assignments` are
// "field=value" words, as --settings takes them.
ToolResult bake_model(const std::filesystem::path& game_dir, const std::string& model,
                      const std::optional<std::string>& out, const std::vector<std::string>& assignments);

}  // namespace redgem::tools
