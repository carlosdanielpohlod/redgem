#pragma once

// The questions MCP's game_query asks a playing game about how things move: the way between two
// points on its navigation grid, the grid itself, an object's animation, and its physics world.
// Each answer is a few bounded lines (docs: mcp.md).
//
//   path        the way from `from` to `to`, as Navigation.path finds it: its points and length
//   navigation  whether the grid is baked, its size and cells, and the settings it was baked with
//   animation   the clips of the scene, and what `object` (a character) plays now
//   physics     the bodies of the scene by type, how many sleep, and its joints

#include <cstddef>
#include <string>

#include "app/engine.hpp"
#include "project/mcp_protocol.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::tools {

inline constexpr const char* kPathAction = "path";
inline constexpr const char* kNavigationAction = "navigation";
inline constexpr const char* kAnimationAction = "animation";
inline constexpr const char* kPhysicsAction = "physics";
// The most points of a path, and clips of a scene, an answer lists; the rest are counted.
inline constexpr std::size_t kMostPathPoints = 32;
inline constexpr std::size_t kMostClips = 32;

// The answer to one of these actions. Throws std::invalid_argument for another, or a request it
// cannot answer.
std::string answer_motion_query(Engine& engine, const SceneDesc& scene, const mcp::Json& args);

}  // namespace redgem::tools
