#include "scene/auto_lods.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "scene/detail_level_cache.hpp"
#include "scene/detail_levels.hpp"
#include "scene/props.hpp"

namespace redgem::auto_lods {
namespace {

using detail_levels::Level;

constexpr const char* kLevelMark = " LOD ";
// The largest share of the view's height a level's switch is said at: a level whose surface does
// not stray at all may take over at any size.
constexpr float kAnySize = 1000.0f;
// What a level copies of its object's props, so that it looks and behaves the same when drawn.
constexpr const char* kDrawnProps[] = {props::kTint,    props::kGlow,        props::kCastShadow, props::kSway,
                                       props::kVisible, props::kVisibleFrom, props::kVisibleTo};

// A level made for a mesh: its own mesh, and the share of the view's height under which the
// mesh's bounding sphere is small enough for it.
struct MadeLevel {
  int mesh = kNoIndex;
  float below = 0.0f;
};
using MeshLevels = std::vector<MadeLevel>;

struct Candidate {
  const Level* level = nullptr;
  float below = 0.0f;
};

float radius_of(const MeshDesc& mesh) { return length(mesh.bounds.max - mesh.bounds.min) * kHalf; }

// Whether a level's switch is far enough past the one before it that their cross-fades do not
// meet: the distances at which the mesh covers those sizes are a fade apart.
bool spaced(float nearer, float farther) { return 1.0f / farther - 1.0f / nearer >= kFade; }

// The levels whose switches come one after the other, far enough apart: of two too close, the
// lighter one (it may be drawn as near).
std::vector<Candidate> spaced_levels(const std::vector<Level>& levels, float radius) {
  std::vector<Candidate> kept;
  for (const Level& level : levels) {
    const float below = std::min(detail_levels::switch_screen_size(level.error, radius), kAnySize);
    while (!kept.empty() && !spaced(kept.back().below, below)) kept.pop_back();
    kept.push_back({&level, below});
  }
  return kept;
}

bool see_through(const MaterialDesc& material) {
  return material.alpha_mode == AlphaMode::Blend || material.water.enabled;
}

std::vector<bool> see_through_materials(const SceneDesc& scene) {
  std::vector<bool> marks;
  marks.reserve(scene.materials.size());
  for (const MaterialDesc& material : scene.materials) marks.push_back(see_through(material));
  return marks;
}

// Whether a node is ground drawn with layers (a terrain): its layers are bound to its own mesh.
bool is_terrain(const NodeDesc& node) {
  return node.props.count(props::kTerrain) > 0 || node.props.count(props::kTerrainLayers) > 0;
}

bool is_level(const SceneDesc& scene, int child) {
  return scene.nodes.at(static_cast<std::size_t>(child)).props.count(props::kLodLevel) > 0;
}

// Whether a node, or one it is under, is drawn as the view model (with a field of view of its own).
bool in_view_model(const SceneDesc& scene, const NodeDesc& node) {
  for (const NodeDesc* at = &node; at != nullptr;) {
    if (get_bool(at->props, props::kViewModel).value_or(false)) return true;
    at = is_index_of(at->parent, scene.nodes.size()) ? &scene.nodes[static_cast<std::size_t>(at->parent)] : nullptr;
  }
  return false;
}

// Whether a node may be drawn with levels made for its mesh.
bool wants_levels(const SceneDesc& scene, const NodeDesc& node) {
  const bool drawn_apart = is_terrain(node) || in_view_model(scene, node);
  return node.skin == kNoIndex && !has_levels(scene, node) && !drawn_apart;
}

// For each mesh, whether an object may be drawn with levels made for it, and no terrain is drawn
// with it: only those meshes get levels.
std::vector<bool> wanted_meshes(const SceneDesc& scene) {
  std::vector<bool> wanted(scene.meshes.size(), false);
  std::vector<bool> ground(scene.meshes.size(), false);
  for (const NodeDesc& node : scene.nodes) {
    if (!is_index_of(node.mesh, wanted.size())) continue;
    const auto mesh = static_cast<std::size_t>(node.mesh);
    wanted[mesh] = wanted[mesh] || wants_levels(scene, node);
    ground[mesh] = ground[mesh] || is_terrain(node);
  }
  for (std::size_t mesh = 0; mesh < wanted.size(); ++mesh) wanted[mesh] = wanted[mesh] && !ground[mesh];
  return wanted;
}

MeshLevels add_mesh_levels(SceneDesc& scene, std::size_t mesh, const std::filesystem::path& cache) {
  const std::vector<Level> levels = detail_level_cache::levels_of(scene.meshes[mesh], cache);
  MeshLevels made;
  for (const Candidate& candidate : spaced_levels(levels, radius_of(scene.meshes[mesh]))) {
    scene.meshes.push_back(detail_levels::level_mesh(scene.meshes[mesh], *candidate.level, made.size() + 1));
    made.push_back({static_cast<int>(scene.meshes.size() - 1), candidate.below});
  }
  return made;
}

std::vector<MeshLevels> add_meshes_levels(SceneDesc& scene, const std::filesystem::path& cache, Added& added) {
  const std::vector<bool> marks = see_through_materials(scene);
  const std::vector<bool> wanted = wanted_meshes(scene);
  const std::size_t count = scene.meshes.size();
  std::vector<MeshLevels> made(count);
  for (std::size_t mesh = 0; mesh < count; ++mesh) {
    if (!wanted[mesh] || !detail_levels::simplifiable(scene.meshes[mesh], marks)) continue;
    made[mesh] = add_mesh_levels(scene, mesh, cache);
    added.meshes += made[mesh].empty() ? 0 : 1;
    added.levels += made[mesh].size();
  }
  return made;
}

bool takes_levels(const SceneDesc& scene, const NodeDesc& node, const std::vector<MeshLevels>& made) {
  const bool has_made = is_index_of(node.mesh, made.size()) && !made[static_cast<std::size_t>(node.mesh)].empty();
  return has_made && wants_levels(scene, node);
}

PropertyMap drawn_props(const NodeDesc& node) {
  PropertyMap kept;
  for (const char* key : kDrawnProps) {
    if (const auto found = node.props.find(key); found != node.props.end()) kept.insert(*found);
  }
  return kept;
}

void set_level_props(PropertyMap& props, float radius, float from, float to) {
  props[props::kLodRadius] = static_cast<double>(radius);
  props[props::kLodFade] = static_cast<double>(kFade);
  props[props::kLodMade] = true;
  if (from > 0.0f) props[props::kScreenSizeFrom] = static_cast<double>(from);
  if (to > 0.0f) props[props::kScreenSizeTo] = static_cast<double>(to);
}

NodeDesc level_node(const NodeDesc& owner, int at, const MeshLevels& levels, std::size_t number) {
  const float radius = static_cast<float>(get_number(owner.props, props::kLodRadius).value_or(0.0));
  NodeDesc level;
  level.name = owner.name + kLevelMark + std::to_string(number);
  level.parent = at;
  level.mesh = levels[number - 1].mesh;
  level.props = drawn_props(owner);
  const float from = number < levels.size() ? levels[number].below : 0.0f;
  set_level_props(level.props, radius, from, levels[number - 1].below);
  level.props[props::kLodLevel] = static_cast<double>(number);
  return level;
}

void add_level_nodes(SceneDesc& scene, std::size_t node, const MeshLevels& levels) {
  const float radius = radius_of(scene.meshes[static_cast<std::size_t>(scene.nodes[node].mesh)]);
  set_level_props(scene.nodes[node].props, radius, levels.front().below, 0.0f);
  for (std::size_t number = 1; number <= levels.size(); ++number) {
    scene.nodes.push_back(level_node(scene.nodes[node], static_cast<int>(node), levels, number));
    scene.nodes[node].children.push_back(static_cast<int>(scene.nodes.size() - 1));
  }
}

}  // namespace

bool has_levels(const SceneDesc& scene, const NodeDesc& node) {
  const bool own = node.props.count(props::kLodRadius) > 0 || node.props.count(props::kLodLevel) > 0;
  return own || std::any_of(node.children.begin(), node.children.end(),
                            [&scene](int child) { return is_level(scene, child); });
}

Added add_levels(SceneDesc& scene, const std::filesystem::path& cache) {
  Added added;
  const std::vector<MeshLevels> made = add_meshes_levels(scene, cache, added);
  const std::size_t nodes = scene.nodes.size();
  for (std::size_t node = 0; node < nodes; ++node) {
    if (!takes_levels(scene, scene.nodes[node], made)) continue;
    add_level_nodes(scene, node, made[static_cast<std::size_t>(scene.nodes[node].mesh)]);
    ++added.objects;
  }
  return added;
}

std::string summary(const Added& added) {
  return std::to_string(added.meshes) + " meshes got " + std::to_string(added.levels) + " levels of detail (" +
         std::to_string(added.objects) + " objects)";
}

}  // namespace redgem::auto_lods
