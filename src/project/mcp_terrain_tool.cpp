#include "project/mcp_terrain_tool.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <utility>

#include "app/terrain_files.hpp"
#include "core/safe_path.hpp"
#include "core/config.hpp"
#include "editor/document/scene_document.hpp"
#include "project/project_json_files.hpp"
#include "project/scene_command.hpp"
#include "project/scene_lookup.hpp"
#include "project/tool_commands.hpp"
#include "scene/ground/ground_brush.hpp"
#include "scene/ground/terrain_layers.hpp"
#include "scene/ground/terrain_layers_file.hpp"
#include "scene/property.hpp"
#include "scene/props.hpp"
#include "scene/transform.hpp"

namespace redgem::tools::mcp {
namespace {

namespace fs = std::filesystem;
using Lines = std::vector<std::string>;

constexpr int kIndent = 2;
// The brush as the editor's starts (editor/editor_config.hpp), and how far one call goes.
constexpr double kDefaultBrushRadius = 6.0;  // meters, in the scene
constexpr double kDefaultBrushStrength = 1.0;
constexpr double kMostBrushRadius = 1000.0;  // meters, in the scene
constexpr const char* kLayersExtension = ".json";
constexpr std::uintmax_t kMaxLayersFileBytes = 1024u * 1024u;  // as the game reads one (app/terrain_files.cpp)

std::invalid_argument wrong(const std::string& what) { return std::invalid_argument(what); }

std::string joined(const Lines& lines) {
  std::string text;
  for (const auto& line : lines) text += line + "\n";
  return text;
}

// Whether a name can be a layers file of terrains/ itself, as the game takes one.
bool layers_file_name(const std::string& name) { return safe_asset_name(name) && name.find('/') == std::string::npos; }

std::string checked_name(const std::string& name) {
  if (!layers_file_name(name)) throw wrong("the layers' name must be a file name of terrains/, not " + name);
  return name;
}

// The layers files of the game, by name ("beach"), sorted.
Lines layers_files(const fs::path& game) {
  Lines names;
  std::error_code missing;
  for (const auto& file : fs::directory_iterator(game / config::kTerrainsDirName, missing)) {
    if (file.path().extension() == kLayersExtension) names.push_back(file.path().stem().string());
  }
  std::sort(names.begin(), names.end());
  return names;
}

// The scene's object the call names, in its saved scene.
struct OpenObject {
  SceneDocument document;
  int index = kNoIndex;
};

OpenObject open_object(const Options& options, const Json& args) {
  std::string error;
  const auto file = named_scene_file(options.game, args.value("scene", std::string(config::kMainSceneName)), error);
  if (!file) throw wrong(error);
  auto opened = SceneDocument::open(*file);
  if (const auto* problem = std::get_if<std::string>(&opened)) throw wrong(*problem);
  SceneDocument document = std::move(std::get<SceneDocument>(opened));
  const FoundObject found = find_object(document.desc(), args["object"].get<std::string>());
  if (found.index == kNoIndex) throw wrong(found.error);
  return OpenObject{std::move(document), found.index};
}

// The name of the layers an object names with its terrain_layers property.
std::string layers_named_by(const NodeDesc& node, const std::string& object) {
  const auto name = get_string(node.props, props::kTerrainLayers);
  if (!name) throw wrong(object + " names no layers: give it prop.terrain_layers=<name>");
  return checked_name(*name);
}

// The name of the layers the scene's object names with its terrain_layers property.
std::string named_by_object(const Options& options, const Json& args) {
  const OpenObject opened_object = open_object(options, args);
  return layers_named_by(opened_object.document.node(opened_object.index), args["object"].get<std::string>());
}

// Where an object is in the scene, its parents' places taken in.
Transform scene_world_transform(const SceneDesc& desc, int index) {
  const NodeDesc& node = desc.nodes[static_cast<std::size_t>(index)];
  if (node.parent == kNoIndex) return node.local;
  return combine(scene_world_transform(desc, node.parent), node.local);
}

// Whether a call names its layers twice: by name and by the object that names them.
bool names_both(const Json& args) { return args.contains("name") && args.contains("object"); }

std::string layers_name(const Options& options, const Json& args) {
  if (names_both(args)) throw wrong("give name or object, not both");
  if (args.contains("object")) return named_by_object(options, args);
  return checked_name(args.value("name", std::string()));
}

// Whether the call asks about every layers file: it names neither a file nor an object.
bool lists_all(const Json& args) { return !args.contains("name") && !args.contains("object"); }

Json layers(const Options& options, const Json& args) {
  if (lists_all(args)) return tool_result(joined(layers_files(options.game)));
  const std::string name = layers_name(options, args);
  const fs::path file = options.game / terrain_layers_path(name);
  if (!fs::exists(file)) throw wrong("the game has no " + terrain_layers_path(name));
  if (fs::file_size(file) > kMaxLayersFileBytes) throw wrong(terrain_layers_path(name) + " is larger than 1 MiB");
  return tool_result(terrain_layers_path(name) + ":\n" + project_files::read_object(file).dump(kIndent));
}

// The layers `content` declares, read as the game reads a layers file; throws what is wrong.
TerrainLayers declared(const Json& content) {
  TerrainLayers layers;
  const std::string error = read_terrain_layers(content, layers);
  if (!error.empty()) throw wrong("not written, as the game could not read it: " + error);
  return layers;
}

Lines layer_names(const TerrainLayers& layers) {
  Lines names;
  names.reserve(layers.layers.size());
  for (const auto& layer : layers.layers) names.push_back(layer.name);
  return names;
}

// The layer names of the file there now (none when there is none, or it cannot be read).
Lines layer_names_of(const fs::path& file) {
  try {
    return layer_names(declared(project_files::read_object(file)));
  } catch (const std::exception&) {
    return {};
  }
}

// Weights painted for other layers (or in another order) no longer fit: they go, to be painted again.
std::string drop_stale_weights(const Options& options, const std::string& name) {
  std::error_code ignored;
  for (int picture = 0; picture < kSplatPictures; ++picture)
    fs::remove(options.game / splat_picture_path(name, picture), ignored);
  return "; its layers changed, so its weights were taken away: paint it again with action=paint";
}

// Whether a call would replace a file without saying it means to.
bool replaces_unconfirmed(const fs::path& file, const Json& args) {
  return fs::exists(file) && !args.value("confirm", false);
}

Json set_layers(const Options& options, const Json& args) {
  const std::string name = checked_name(args.value("name", std::string()));
  if (!args.contains("content")) throw wrong("set_layers needs content: the whole layers file, as JSON");
  const fs::path file = options.game / terrain_layers_path(name);
  if (replaces_unconfirmed(file, args))
    throw wrong(terrain_layers_path(name) + " is there; replacing it needs confirm=true");
  const Lines before = layer_names_of(file);
  const Lines after = layer_names(declared(args["content"]));
  project_files::write_checked(file, args["content"], [] { return project_files::Findings{}; });
  const bool stale = !before.empty() && before != after;
  return tool_result("wrote " + terrain_layers_path(name) + (stale ? drop_stale_weights(options, name) : "") +
                     "; paint an object that names it with action=paint");
}

Json paint(const Options& options, const Json& args) {
  if (!args.contains("object")) throw wrong("paint needs object: the terrain to paint");
  Lines words{kSceneCommand, "paint", options.game.string(), args["object"].get<std::string>()};
  if (args.contains("scene")) words.insert(words.end(), {"--scene", args["scene"].get<std::string>()});
  const auto result = run_tool_command(words);
  if (!result) throw std::logic_error("missing scene paint");
  return tool_result(result->out + result->err, result->exit_code != 0);
}

// The layer of `layers` the call names, by its name.
int layer_index(const TerrainLayers& layers, const std::string& layer) {
  const int index = ::redgem::layer_named(layers, layer);
  if (index != kNoLayer) return index;
  const Lines known = layer_names(layers);
  std::string names;
  for (const std::string& name : known) names += (names.empty() ? "" : ", ") + name;
  throw wrong(layers.name + " has no layer " + layer + " (its layers: " + names + ")");
}

// A number of the call, held to its range: outside it, what is wrong.
double number_in(const Json& args, const std::string& key, double fallback, double low, double high,
                 const char* range) {
  const double value = args.contains(key) ? args.at(key).get<double>() : fallback;
  if (value < low || value > high) throw wrong(key + " must be " + range + ", not " + args.at(key).dump());
  return value;
}

// The brush's numbers: its radius and strength in the scene, and how it fades at the rim.
struct BrushNumbers {
  double radius = kDefaultBrushRadius;
  double strength = kDefaultBrushStrength;
  double falloff = kDefaultBrushFalloff;
};

BrushNumbers brush_numbers(const Json& args) {
  BrushNumbers numbers;
  numbers.radius = number_in(args, "radius", kDefaultBrushRadius, 0.0, kMostBrushRadius, "more than 0, at most 1000");
  if (numbers.radius == 0.0) throw wrong("radius must be more than 0, not 0");
  numbers.strength = number_in(args, "strength", kDefaultBrushStrength, 0.0, 1.0, "more than 0, at most 1");
  if (numbers.strength == 0.0) throw wrong("strength must be more than 0, not 0");
  numbers.falloff = number_in(args, "falloff", kDefaultBrushFalloff, 0.0, 1.0, "0 to 1");
  return numbers;
}

// Where the brush's middle is in the scene: its [x, z], at the object's own height.
Vec3 brush_center(const Json& args, const Transform& world) {
  Vec3 center;
  center.x = static_cast<float>(args.at("center").at(std::size_t{0}).get<double>());
  center.y = world.position.y;
  center.z = static_cast<float>(args.at("center").at(std::size_t{1}).get<double>());
  return center;
}

// The brush the call asks for, in the mesh's own space as brush_layer takes it: the center and the
// radius are the scene's meters, turned into the object's space as the editor's brush turns them
// (editor/editor_logic.cpp local_brush), whatever the object's place and scale.
LayerBrush brush_of(const Json& args, const TerrainLayers& layers, const Transform& world) {
  const BrushNumbers numbers = brush_numbers(args);
  const Vec3 offset = rotate(conjugate(world.rotation), brush_center(args, world) - world.position);
  LayerBrush stroke;
  stroke.x = offset.x / world.scale.x;
  stroke.z = offset.z / world.scale.z;
  stroke.radius = static_cast<float>(numbers.radius) / std::fabs(world.scale.x);
  if (!std::isfinite(stroke.x) || !std::isfinite(stroke.z) || !std::isfinite(stroke.radius))
    throw wrong("the object is scaled flat, so a brush in the scene has no size on it");
  stroke.strength = static_cast<float>(numbers.strength);
  stroke.falloff = static_cast<float>(numbers.falloff);
  stroke.layer = layer_index(layers, args.at("layer").get<std::string>());
  return stroke;
}

// The weights files a layers file's weights are written in.
std::string weights_files(const TerrainLayers& layers) {
  std::string files = splat_picture_path(layers.name, 0);
  if (layers.layers.size() > static_cast<std::size_t>(kLayersPerSplatPicture))
    files += " " + splat_picture_path(layers.name, 1);
  return files;
}

// What a brush call must name, before anything is opened or written.
void brush_needs(const Json& args) {
  if (!args.contains("object")) throw wrong("brush needs object: the terrain to paint");
  if (!args.contains("layer")) throw wrong("brush needs layer: the name of the layer to paint");
  if (!args.contains("center")) throw wrong("brush needs center: [x, z] in the scene, in meters");
}

// The layers and saved weights of the object, read as the game reads them.
TerrainLayers saved_layers(const Options& options, const NodeDesc& node, const std::string& object) {
  std::string error;
  auto layers = read_terrain_files(options.game, layers_named_by(node, object), TerrainReading::Weights, error);
  if (!layers) throw wrong(error);
  return std::move(*layers);
}

// The brushed weights written beside the layers file, and what the call answers.
Json write_brushed(const Options& options, const Json& args, const std::string& object, std::size_t texels,
                   const TerrainLayers& layers) {
  std::string error;
  if (!write_splat_pictures(options.game, layers, error)) return tool_result(error, true);
  return tool_result("painted " + args.at("layer").get<std::string>() + " on " + object + ": " +
                     std::to_string(texels) + " texels changed; weights in " + weights_files(layers) + "\n");
}

// Paints one layer into the object's saved weights with a round brush, as the editor's layer brush
// does, and writes the weights beside the layers file. The scene itself is not changed.
Json brush_action(const Options& options, const Json& args) {
  brush_needs(args);
  const std::string object = args.at("object").get<std::string>();
  const OpenObject opened_object = open_object(options, args);
  const SceneDesc& desc = opened_object.document.desc();
  const NodeDesc& node = desc.nodes[static_cast<std::size_t>(opened_object.index)];
  if (!is_index_of(node.mesh, desc.meshes.size())) throw wrong(object + " has no mesh to paint layers over");
  TerrainLayers layers = saved_layers(options, node, object);
  const LayerBrush stroke = brush_of(args, layers, scene_world_transform(desc, opened_object.index));
  const std::size_t texels = brush_layer(layers, desc.meshes[static_cast<std::size_t>(node.mesh)].bounds, stroke);
  if (texels == std::size_t{0})
    throw wrong("the brush changed no weights on " + object +
                ": its center may miss the terrain, or its strength is too faint; nothing was written");
  return write_brushed(options, args, object, texels, layers);
}

using Action = Json (*)(const Options&, const Json&);
struct Known {
  const char* name;
  Action run;
  bool reads;
};
constexpr Known kActions[] = {
    {"layers", layers, true},
    {"set_layers", set_layers, false},
    {"paint", paint, false},
    {"brush", brush_action, false},
};

const Known* action_named(const std::string& name) {
  const auto* found = std::find_if(std::begin(kActions), std::end(kActions),
                                   [&name](const Known& known) { return name == known.name; });
  return found == std::end(kActions) ? nullptr : found;
}

}  // namespace

Json terrain_tool(const Options& options, const Json& args) {
  const Known* action = action_named(args.at("action").get<std::string>());
  if (action == nullptr) throw wrong("unknown terrain action");
  if (options.read_only && !action->reads) throw wrong("read-only mode only reads the layers");
  return action->run(options, args);
}

bool reads_terrain(const std::string& action) {
  const Known* known = action_named(action);
  return known != nullptr && known->reads;
}

}  // namespace redgem::tools::mcp
