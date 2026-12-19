#pragma once

// MCP's `material` tool: the materials a scene's objects are drawn with, read and changed on the
// saved scene or in the editor's open one, as the Inspector's mesh card does (docs: mcp.md).
//
//   list  the scene's materials, or those of `object`: each with its number, name, how many
//         objects show it, its fields (project/material_fields.hpp) and its pictures; at most `limit`
//   set   `fields` {"roughness": 0.4} and `textures` {"normal": "images/bark_n.png"} on one material,
//         named by `material` (its name or #number) or as the only one `object` is drawn with. Each
//         is checked first (a picture is a file of the game's images/ folder), then all are set
//         as one undo step. A material is shared: every object
//         that shows it changes.

#include <filesystem>
#include <string>

#include "editor/document/scene_document.hpp"
#include "project/mcp_tools.hpp"

namespace redgem::tools {

// What a call leaves: the material it set (kNoIndex when it only read), and its answer.
struct MaterialOutcome {
  int material = kNoIndex;
  std::string text;
};

// Runs one call on `document`, finding pictures in `game_dir`. A wrong call throws
// std::invalid_argument with what to change, and changes nothing.
MaterialOutcome edit_materials(SceneDocument& document, const std::filesystem::path& game_dir, const mcp::Json& args);

// The actions that only read, which --read-only keeps.
bool reads_materials(const std::string& action);

}  // namespace redgem::tools

namespace redgem::tools::mcp {

// The tool on the saved scene: set saves it.
Json material_tool(const Options& options, const Json& args);

}  // namespace redgem::tools::mcp
