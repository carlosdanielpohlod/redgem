// What Scatter's and Grass's natives read alike (see scatter_args.hpp).

#include "script/bindings/scatter_args.hpp"

#include <mruby/array.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include "scene/ground/ground_weights.hpp"
#include "scene/scatter_looks.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"
#include "script/bindings/terrain_lookup.hpp"

namespace redgem::binding {
namespace {

constexpr Vec3 kDown{0.0f, -1.0f, 0.0f};
// Meters above the area's higher corner the rays to the ground start, and below its lower corner
// they still look: with a ground, the corners' heights hardly matter.
constexpr float kReach = 1000.0f;
constexpr auto kMostTints = static_cast<int>(kMaxScatterTints);

// Whether a ray down met the ground copies are to stand on before anything else.
bool met_the_ground(const std::optional<RaycastHit>& hit, ObjectId ground) {
  return hit.has_value() && hit->object == ground;
}

bool enough_of_layer(const LayerFilter& filter, Vec3 point) {
  const auto weights = ground_weights_at(*filter.layers, *filter.mesh, filter.world, point);
  return weights.has_value() && (*weights)[filter.layer] >= filter.least;
}

// The index of the layer named `name` of the ground's layers; raises when it has none of that name.
std::size_t layer_index(mrb_state* mrb, const TerrainLayers& layers, const std::string& name) {
  for (std::size_t i = 0; i < layers.layers.size(); ++i) {
    if (layers.layers[i].name == name) return i;
  }
  mrb_raisef(mrb, E_ARGUMENT_ERROR, "the ground has no layer named %s", name.c_str());
  return 0;
}

}  // namespace

// The object whose mesh is scattered: a GameObject, or the object of that name, with a mesh.
const GameObject& template_arg(mrb_state* mrb, mrb_value source) {
  const std::string name = is_game_object(mrb, source) ? std::string() : to_name(mrb, source);
  const ObjectId id = name.empty() ? alive_id(mrb, source) : scene(mrb).find(name);
  if (id == kNoObject) mrb_raisef(mrb, E_ARGUMENT_ERROR, "no object named %s to scatter", name.c_str());
  const GameObject& object = scene(mrb).at(id);
  if (object.mesh == kNoIndex) mrb_raisef(mrb, E_ARGUMENT_ERROR, "%s has no mesh to scatter", object.name.c_str());
  return object;
}

// What copies stand on: where a ray straight down meets `object` (nothing where it meets something
// else first). An empty probe without one.
GroundProbe ground_of(mrb_state* mrb, mrb_value object) {
  if (mrb_nil_p(object)) return {};
  const ObjectId ground = alive_id(mrb, object);
  const PhysicsWorld& world = required(mrb, context(mrb).physics, "Scatter.place on a ground needs the game's physics");
  return [&world, ground](Vec3 above, float depth) -> std::optional<GroundHit> {
    const Vec3 start{above.x, above.y + kReach, above.z};
    const std::optional<RaycastHit> hit = world.raycast(start, kDown, depth + kReach * kTwo, kNoObject);
    if (!met_the_ground(hit, ground)) return std::nullopt;
    return GroundHit{hit->point, hit->normal};
  };
}

// The probe, meeting the ground only where its layer takes enough of the spot.
GroundProbe on_layer(GroundProbe probe, const LayerFilter& filter) {
  return [probe = std::move(probe), filter](Vec3 above, float depth) -> std::optional<GroundHit> {
    std::optional<GroundHit> hit = probe(above, depth);
    if (hit.has_value() && !enough_of_layer(filter, hit->point)) return std::nullopt;
    return hit;
  };
}

// layer:, least: checked against the ground, before any copies are placed.
LayerFilter layer_filter(mrb_state* mrb, mrb_value ground, mrb_value layer, mrb_float least) {
  if (mrb_nil_p(ground)) mrb_raise(mrb, E_ARGUMENT_ERROR, "Scatter.place on a layer needs a ground");
  const GameObject& terrain = alive_object(mrb, ground);
  LayerFilter filter;
  filter.layers = terrain_layers_of(mrb, terrain);
  filter.mesh = terrain_mesh_of(mrb, terrain);
  if (filter.layers == nullptr || filter.mesh == nullptr)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "Scatter.place on a layer needs a ground with ground layers");
  filter.world = scene(mrb).world_transform(terrain.id);
  filter.layer = layer_index(mrb, *filter.layers, to_name(mrb, layer));
  filter.least = static_cast<float>(least);
  return filter;
}

bool is_list(mrb_value value) { return mrb_array_p(value); }

// A list of up to kMaxScatterTints colors (each [r, g, b] or a Vector3), or none for nil.
std::vector<Vec3> tints_arg(mrb_state* mrb, mrb_value list) {
  std::vector<Vec3> tints;
  if (mrb_nil_p(list)) return tints;
  if (!is_list(list)) mrb_raise(mrb, E_ARGUMENT_ERROR, "tints must be a list of colors");
  const mrb_int count = RARRAY_LEN(list);
  if (count > kMostTints) mrb_raisef(mrb, E_ARGUMENT_ERROR, "tints holds at most %d colors", kMostTints);
  for (mrb_int i = 0; i < count; ++i) tints.push_back(to_vec3(mrb, mrb_ary_ref(mrb, list, i)));
  return tints;
}

// The box between two corners, whichever way round they are given.
void set_box(mrb_state* mrb, ScatterRequest& request, mrb_value first, mrb_value second) {
  const Vec3 a = to_vec3(mrb, first);
  const Vec3 b = to_vec3(mrb, second);
  request.low = {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
  request.high = {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

}  // namespace redgem::binding
