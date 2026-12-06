// Grass natives: fields of blades the graphics card grows (scene/blade_look.hpp), drawn as
// scattered copies of a blade mesh, one to each cell of a grid over the ground (scatter.hpp).

#include <mruby.h>
#include <mruby/array.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "scene/blade_mesh.hpp"
#include "scene/scatter.hpp"
#include "scene/scatter_looks.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"
#include "script/bindings/scatter_args.hpp"
#include "script/script_host.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr int kFieldArgs = 17;
constexpr int kLookNumbers = 9;  // blades, segments, radius, shortest, longest, width, tilt, curl, root shade
constexpr int kLevelParts = 3;   // a share of the blades, their segments, and the distance it takes over
constexpr int kMostLevels = 3;
constexpr int kAnswerParts = 2;  // an id and how many copies (cells) were placed
constexpr mrb_float kLargestSeed = 4294967295.0;
constexpr mrb_float kLeastSpacing = 0.05;  // meters
constexpr mrb_float kNoShare = 0.0;
constexpr mrb_float kWholeShare = 1.0;
constexpr mrb_float kNoScale = 0.0;
constexpr mrb_float kNothing = 0.0;
constexpr mrb_float kRightAngle = kPi / 2.0;
constexpr mrb_float kHalfTurn = kPi;
constexpr mrb_float kLeastBlade = 0.01;  // meters
constexpr auto kMostCopies = static_cast<int>(kMaxScatteredCopies);
enum LookAt { kBlades, kSegments, kRadius, kShortest, kLongest, kWidth, kTilt, kCurl, kRootShade };

SceneDesc& scene_desc(mrb_state* mrb) {
  return required(mrb, context(mrb).scene_desc, "Grass.field needs a running game");
}

mrb_float look_number(mrb_state* mrb, mrb_value look, LookAt at) {
  return mrb_as_float(mrb, mrb_ary_ref(mrb, look, static_cast<mrb_int>(at)));
}

// How many blades, of how many segments.
void read_counts(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  blades.blades = static_cast<int>(from_to(mrb, look_number(mrb, look, kBlades), 1.0, kMostBlades, "blades"));
  blades.segments =
      static_cast<int>(from_to(mrb, look_number(mrb, look, kSegments), 1.0, kMostBladeSegments, "segments"));
}

// How long and wide the blades are, and how far from the copy's origin they stand.
void read_sizes(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  blades.radius = static_cast<float>(at_least(mrb, look_number(mrb, look, kRadius), kNothing, "radius"));
  blades.shortest = static_cast<float>(at_least(mrb, look_number(mrb, look, kShortest), kLeastBlade, "length"));
  blades.longest = static_cast<float>(at_least(mrb, look_number(mrb, look, kLongest), blades.shortest, "length"));
  blades.width = static_cast<float>(more_than(mrb, look_number(mrb, look, kWidth), kNothing, "width"));
}

// How they lean and curl, and how dark their roots are.
void read_bends(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  blades.tilt = static_cast<float>(from_to(mrb, look_number(mrb, look, kTilt), kNothing, kRightAngle, "tilt"));
  blades.curl = static_cast<float>(from_to(mrb, look_number(mrb, look, kCurl), kNothing, kHalfTurn, "curl"));
  blades.root_shade =
      static_cast<float>(from_to(mrb, look_number(mrb, look, kRootShade), kNoShare, kWholeShare, "root_shade"));
}

// The blades' look, as Grass.field hands it on: [blades, segments, radius, shortest, longest,
// width, tilt, curl, root_shade].
BladeLook look_arg(mrb_state* mrb, mrb_value look) {
  if (!is_list(look) || RARRAY_LEN(look) != kLookNumbers)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a blade look has 9 numbers");
  BladeLook blades;
  read_counts(mrb, look, blades);
  read_sizes(mrb, look, blades);
  read_bends(mrb, look, blades);
  return blades;
}

// A lighter level: `share` of the blades, each as much wider as keeps the ground they cover.
BladeLook lighter(const BladeLook& look, float share, int segments) {
  BladeLook level = look;
  level.blades = std::max(1, static_cast<int>(std::lround(static_cast<float>(look.blades) * share)));
  level.segments = segments;
  level.widen = look.widen / std::sqrt(share);
  return level;
}

// A blade mesh in the running scene's description (the renderer puts it on the card next frame).
int add_blade_mesh(mrb_state* mrb, const std::string& name, const BladeLook& look, int material) {
  SceneDesc& desc = scene_desc(mrb);
  desc.meshes.push_back(blade_mesh(name, look, material));
  return static_cast<int>(desc.meshes.size() - 1);
}

// The material the template's mesh is drawn with: the blades take their picture from it.
int material_of(mrb_state* mrb, const GameObject& object) {
  const SceneDesc& desc = scene_desc(mrb);
  if (!is_index_of(object.mesh, desc.meshes.size())) mrb_raise(mrb, E_ARGUMENT_ERROR, "Grass.field: no mesh");
  const MeshDesc& mesh = desc.meshes[static_cast<std::size_t>(object.mesh)];
  return mesh.primitives.empty() ? kNoIndex : mesh.primitives.front().material;
}

// What Grass.__field is given.
struct FieldArgs {
  mrb_value source;
  mrb_value ground;
  mrb_value layer;
  mrb_value look;
  mrb_value lods;
  mrb_value tints;
  mrb_value cover_from;
  mrb_float least = 0.0;
  mrb_float spacing = 1.0;
  mrb_float seed = 0.0;
  mrb_float smallest = 1.0;
  mrb_float largest = 1.0;
  mrb_float variation = 0.0;
  mrb_float fade = 0.0;
  mrb_float normals_up = 0.0;
  ScatterRequest request;
};

// Grass.__field(template, corner, corner, ground, spacing, seed, smallest, largest, layer, least,
//               look, lods, tints, tint_variation, fade, normals_up, cover_from)
FieldArgs field_args(mrb_state* mrb) {
  FieldArgs args{};
  mrb_value first, second;
  mrb_get_args(mrb, "ooooffffofooofffo", &args.source, &first, &second, &args.ground, &args.spacing, &args.seed,
               &args.smallest, &args.largest, &args.layer, &args.least, &args.look, &args.lods, &args.tints,
               &args.variation, &args.fade, &args.normals_up, &args.cover_from);
  set_box(mrb, args.request, first, second);
  args.request.seed = static_cast<std::uint32_t>(from_to(mrb, args.seed, 0.0, kLargestSeed, "the seed"));
  args.request.smallest = static_cast<float>(more_than(mrb, args.smallest, kNoScale, "the smallest scale"));
  args.request.largest = static_cast<float>(at_least(mrb, args.largest, args.smallest, "the largest scale"));
  args.request.align = true;
  return args;
}

// A lighter level of the field: its blades, and where it takes over.
struct FieldLevel {
  BladeLook look;
  float from = 0.0f;
};

// One lighter level, [share of the blades, segments, meters], checked before anything is made.
FieldLevel level_arg(mrb_state* mrb, mrb_value triple, const BladeLook& look, float previous, float end) {
  if (!is_list(triple) || RARRAY_LEN(triple) != kLevelParts)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "each Grass level is [share of the blades, segments, distance]");
  const mrb_float share = mrb_as_float(mrb, mrb_ary_ref(mrb, triple, 0));
  const auto kept = static_cast<float>(
      more_than(mrb, from_to(mrb, share, kNoShare, kWholeShare, "a level's share"), kNoShare, "a level's share"));
  const auto segments = static_cast<int>(
      from_to(mrb, mrb_as_float(mrb, mrb_ary_ref(mrb, triple, 1)), 1.0, kMostBladeSegments, "a level's segments"));
  const auto from = static_cast<float>(
      more_than(mrb, mrb_as_float(mrb, mrb_ary_ref(mrb, triple, 2)), previous, "a level's distance"));
  if (from >= end) mrb_raise(mrb, E_ARGUMENT_ERROR, "a Grass level starts past where the field ends");
  return {lighter(look, kept, segments), from};
}

std::vector<FieldLevel> levels_arg(mrb_state* mrb, mrb_value lods, const BladeLook& look, float end) {
  std::vector<FieldLevel> levels;
  if (mrb_nil_p(lods)) return levels;
  if (!is_list(lods) || RARRAY_LEN(lods) > kMostLevels)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "Grass levels are a list of at most three [share, segments, distance]");
  float previous = 0.0f;
  for (mrb_int i = 0; i < RARRAY_LEN(lods); ++i) {
    levels.push_back(level_arg(mrb, mrb_ary_ref(mrb, lods, i), look, previous, end));
    previous = levels.back().from;
  }
  return levels;
}

bool covers(const FieldArgs& args) { return !mrb_nil_p(args.cover_from); }

// How far the blades are drawn: to the template's visible_to, or to cover_from when nearer.
float drawn_to(mrb_state* mrb, const FieldArgs& args, const GameObject& object) {
  if (!covers(args)) return object.visible_to;
  const mrb_float asked = mrb_as_float(mrb, args.cover_from);
  return std::min(object.visible_to, static_cast<float>(more_than(mrb, asked, args.fade, "cover_from")));
}

// What the blades stand on: the ground, only its layer when one is named.
GroundProbe probe_of(mrb_state* mrb, const FieldArgs& args) {
  if (mrb_nil_p(args.ground)) mrb_raise(mrb, E_ARGUMENT_ERROR, "Grass.field needs a ground");
  if (mrb_nil_p(args.layer)) return ground_of(mrb, args.ground);
  return on_layer(ground_of(mrb, args.ground), layer_filter(mrb, args.ground, args.layer, args.least));
}

// How the copies look: their template's tint and switches, tints, fades and normals.
void set_looks(mrb_state* mrb, const FieldArgs& args, const GameObject& object, ScatterSet& set) {
  ScatterLooks looks;
  looks.tints = tints_arg(mrb, args.tints);
  looks.tint_variation = static_cast<float>(from_to(mrb, args.variation, kNoShare, kWholeShare, "tint_variation"));
  set.tint = object.tint;
  set.cast_shadow = object.cast_shadow;
  set.sways = object.sways;
  set.tints = scatter_tints(looks, args.request.seed, set.places.size());
  set.fade = static_cast<float>(at_least(mrb, args.fade, kNothing, "fade"));
  set.normals_up = static_cast<float>(from_to(mrb, args.normals_up, kNoShare, kWholeShare, "normals_up"));
}

// The ground layer that takes the blades' color past where they end (cover_from:), when asked.
void set_cover(mrb_state* mrb, const FieldArgs& args, ScatterSet& set) {
  if (!covers(args)) return;
  if (mrb_nil_p(args.layer)) mrb_raise(mrb, E_ARGUMENT_ERROR, "Grass.field: cover_from: needs a layer:");
  const LayerFilter filter = layer_filter(mrb, args.ground, args.layer, args.least);
  set.cover_node = filter.layers->node;
  set.cover_layer = static_cast<int>(filter.layer);
}

// The blade meshes of a field and its levels, made once everything else was checked.
void add_meshes(mrb_state* mrb, const GameObject& object, const BladeLook& look, const std::vector<FieldLevel>& levels,
                ScatterSet& set) {
  const int material = material_of(mrb, object);
  const std::string name = object.name + " blades";
  set.mesh = add_blade_mesh(mrb, name, look, material);
  for (const FieldLevel& level : levels) {
    const std::string level_name = name + " level " + std::to_string(set.lods.size() + 1);
    set.lods.push_back({add_blade_mesh(mrb, level_name, level.look, material), level.from, {}});
  }
}

// Whether a field of `cells` cells, each drawn once a level, would take more drawing records than
// the scene has left (checked before any cell is placed: a fine grid over a large area would
// take long to place, and longer to find too large).
bool over_budget(mrb_state* mrb, std::size_t cells, std::size_t levels) {
  return scene(mrb).scattered().records() + cells * (levels + 1) > kMaxScatteredCopies;
}

// The field: its cells placed on the ground, as a set of copies of its blade meshes.
ScatterSet field_set(mrb_state* mrb, const FieldArgs& args) {
  const GameObject& object = template_arg(mrb, args.source);
  const float spacing = static_cast<float>(at_least(mrb, args.spacing, kLeastSpacing, "spacing"));
  const BladeLook look = look_arg(mrb, args.look);
  ScatterSet set;
  set.visible_from = object.visible_from;
  set.visible_to = drawn_to(mrb, args, object);
  const std::vector<FieldLevel> levels = levels_arg(mrb, args.lods, look, set.visible_to);
  if (over_budget(mrb, grid_cells(args.request, spacing), levels.size()))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "a scene holds at most %d scatter drawing records, including LODs", kMostCopies);
  set.places = grid_places(args.request, spacing, probe_of(mrb, args));
  set_looks(mrb, args, object, set);
  set_cover(mrb, args, set);
  add_meshes(mrb, object, look, levels, set);
  return set;
}

// -> [the field's id (a scatter set's), how many cells have blades].
mrb_value grass_field(mrb_state* mrb, mrb_value) {
  const BudgetPause pause(script_budget(mrb));
  ScatterSet set = field_set(mrb, field_args(mrb));
  const auto placed = static_cast<mrb_int>(set.places.size());
  const int id = scene(mrb).scattered().add(std::move(set));
  if (id == 0)
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "a scene holds at most %d scatter drawing records, including LODs", kMostCopies);
  const mrb_value answer[] = {mrb_int_value(mrb, id), mrb_int_value(mrb, placed)};
  return mrb_ary_new_from_values(mrb, kAnswerParts, answer);
}

}  // namespace

void install_grass_bindings(mrb_state* mrb) {
  RClass* grass = mrb_define_class(mrb, "Grass", mrb->object_class);
  mrb_define_class_method(mrb, grass, "__field", grass_field, MRB_ARGS_REQ(kFieldArgs));
}

}  // namespace redgem
