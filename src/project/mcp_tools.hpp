#pragma once

#include <filesystem>
#include <set>
#include <string>

#include "project/mcp_protocol.hpp"

namespace redgem {
class SceneDocument;
}

namespace redgem::tools::mcp {
// Lines a scene list shows when the request names no limit, in file and live mode alike.
inline constexpr std::size_t kDefaultListLimit = 50;

// What --editor takes instead of a connection file: find this game's running editor on every call.
inline constexpr const char* kDiscoverEditor = "auto";

struct Options {
  std::filesystem::path game;
  bool read_only = false;
  std::set<std::string> allow;
  std::filesystem::path editor_connection{};  // a connection file, kDiscoverEditor, or empty for files only
  std::filesystem::path bridge_root{};        // where discovery looks (the user's data folder when empty)
};
// Whether calls look for the running editor themselves, falling back to files when there is none.
inline bool discovers_editor(const Options& options) { return options.editor_connection == kDiscoverEditor; }
// The game's folder, whole: what the folders made next to it (builds, recordings) are found from.
inline std::filesystem::path game_folder(const Options& options) {
  return std::filesystem::weakly_canonical(std::filesystem::absolute(options.game));
}
// The scene args names (args["scene"], main unless it says), opened from its file as the editor
// would. Throws std::invalid_argument when there is no such scene, or it cannot be read.
SceneDocument saved_scene(const Options& options, const Json& args);
Json catalog(const Options& options);
Json invoke(const Options& options, const std::string& name, const Json& args);
void validate_arguments(const Json& schema, const Json& args);
// scene_diff takes one of against (an earlier .glb) and revision (a Git revision): throws
// std::invalid_argument when it has both, neither, or a revision Git could not take as one.
void check_diff_baseline(const Json& args);
}  // namespace redgem::tools::mcp
