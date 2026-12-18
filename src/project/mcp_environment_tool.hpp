#pragma once

// MCP's `environment` tool: the look of a scene beyond its objects (sky, fog, light, effects), the
// settings of its environment object (render/environment_settings.hpp), on the saved scene or in
// the editor's open one.
//
//   settings  every setting: its value (the scene's own, else the default), the values it takes and
//             what it does; then the scene's lights
//   set       `settings` {"fog_density": 0.02, "fog_height": 5}: each checked first, then all set as
//             one undo step (null gives one back to its default). A sky_image must name a picture
//             of the game's images folder, as the renderer looks for it. A scene without an
//             environment object gets one holding only these, so the others keep their defaults.

#include <filesystem>
#include <string>

#include "editor/document/scene_document.hpp"
#include "project/mcp_tools.hpp"

namespace redgem::tools {

// What a call leaves: the environment object (kNoIndex when the scene has none), and its answer.
struct EnvironmentOutcome {
  int object = kNoIndex;
  std::string text;
};

// Runs one call on `document`, finding a sky picture in `game_dir`'s images folder. A wrong call
// throws std::invalid_argument with what to change, and changes nothing.
EnvironmentOutcome edit_environment(SceneDocument& document, const std::filesystem::path& game_dir,
                                    const mcp::Json& args);

// The actions that only read, which --read-only keeps.
bool reads_environment(const std::string& action);

}  // namespace redgem::tools

namespace redgem::tools::mcp {

// The tool on the saved scene: set saves it.
Json environment_tool(const Options& options, const Json& args);

}  // namespace redgem::tools::mcp
