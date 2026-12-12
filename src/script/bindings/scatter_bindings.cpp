// Scatter natives: copies of an object's mesh in great numbers, only drawn (scene/scatter.hpp).

#include <mruby.h>
#include <mruby/array.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "scene/blade_mesh.hpp"
#include "scene/ground/ground_weights.hpp"
#include "scene/impostor.hpp"
#include "scene/scatter.hpp"
#include "scene/scatter_looks.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/scatter_args.hpp"
#include "script/bindings/bindings.hpp"
#include "script/bindings/terrain_lookup.hpp"
#include "script/script_host.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr mrb_float kLargestSeed = 4294967295.0;  // seeds are 32-bit
constexpr mrb_float kOneCopy = 1.0;
constexpr mrb_float kNoScale = 0.0;
constexpr mrb_float kNoVariation = 0.0;
constexpr mrb_float kFullVariation = 1.0;
constexpr mrb_float kNoFade = 0.0;
constexpr mrb_float kAsModelled = 0.0;  // normals as the mesh has them
constexpr mrb_float kStraightUp = 1.0;
constexpr mrb_float kNoShare = 0.0;
constexpr mrb_float kWholeSpot = 1.0;
constexpr int kPlaceArgs = 21;
constexpr int kLodParts = 2;     // a template and the distance where it starts taking over
constexpr int kMostLods = 3;     // base plus three replacements keeps record memory bounded
constexpr int kAnswerParts = 2;  // what Scatter.__place answers: an id and a count
constexpr auto kMostCopies = static_cast<int>(kMaxScatteredCopies);

// What Scatter.__place is given: the template, what copies stand on, how they are placed and how
// they look.
struct PlaceArgs {
  mrb_value source;
  mrb_value ground;
  mrb_value lods;
  mrb_value layer;
  mrb_float least = 0.0;
  mrb_value cover_from{};  // nil: not given
  ScatterRequest request;
  ScatterLooks looks;
  float fade = 0.0f;
  float normals_up = 0.0f;
  mrb_value impostor_from{};  // nil: no impostor
  mrb_int impostor_atlas = kDefaultImpostorAtlas;
  mrb_value impostor_views{};  // nil: as many as the atlas holds, up to the usual
};

// tints, tint_variation, fade, normals_up: how the copies look.
void set_looks(mrb_state* mrb, PlaceArgs& args, mrb_value tints, mrb_float variation, mrb_float fade,
               mrb_float normals_up) {
  args.looks.tints = tints_arg(mrb, tints);
  args.looks.tint_variation =
      static_cast<float>(from_to(mrb, variation, kNoVariation, kFullVariation, "tint_variation"));
  args.fade = static_cast<float>(at_least(mrb, fade, kNoFade, "fade"));
  args.normals_up = static_cast<float>(from_to(mrb, normals_up, kAsModelled, kStraightUp, "normals_up"));
}

// The numbers Scatter.__place is given for where and how big the copies are, before they are checked.
struct PlaceNumbers {
  mrb_float count = 0.0;
  mrb_float seed = 0.0;
  mrb_float smallest = 1.0;
  mrb_float largest = 1.0;
  mrb_bool align = false;
};

// count, seed, smallest, largest, align: how many copies are placed, and how.
void set_request(mrb_state* mrb, ScatterRequest& request, const PlaceNumbers& numbers) {
  request.count = static_cast<std::size_t>(from_to(mrb, numbers.count, kOneCopy, kMaxScatteredCopies, "the count"));
  request.seed = static_cast<std::uint32_t>(from_to(mrb, numbers.seed, 0.0, kLargestSeed, "the seed"));
  request.smallest = static_cast<float>(more_than(mrb, numbers.smallest, kNoScale, "the smallest scale"));
  request.largest = static_cast<float>(at_least(mrb, numbers.largest, numbers.smallest, "the largest scale"));
  request.align = numbers.align;
}

// What Scatter.__place's spread holds, in order (see Scatter.spread): spacing or nil, the ids of
// the sets to keep apart from, and the clumps' size and share, or nil.
constexpr mrb_int kSpacingAt = 0;
constexpr mrb_int kApartAt = 1;
constexpr mrb_int kClumpSizeAt = 2;
constexpr mrb_int kClumpShareAt = 3;
constexpr mrb_int kSpreadParts = 4;
// Meters: the least spacing: and clumps' size taken. Less keeps no copy apart nor gathers any
// (a float rounds it toward nothing), and its cells would be too many to tell apart.
constexpr mrb_float kLeastSpread = 0.01;
constexpr mrb_float kNoGround = 0.0;
constexpr mrb_float kAllGround = 1.0;

bool spread_shaped(mrb_value spread) { return is_list(spread) && RARRAY_LEN(spread) == kSpreadParts; }

const ScatterSet* set_by_id(const Scattered& scattered, mrb_int id) {
  for (const ScatterSet& set : scattered.sets()) {
    if (set.id == id) return &set;
  }
  return nullptr;
}

// Where the copies of the sets apart_from: names stand, checked before any copies are placed.
std::vector<Vec3> apart_from_arg(mrb_state* mrb, mrb_value ids) {
  if (!is_list(ids)) mrb_raise(mrb, E_ARGUMENT_ERROR, "apart_from: must be a list of Scatter sets");
  std::vector<Vec3> standing;
  for (mrb_int i = 0; i < RARRAY_LEN(ids); ++i) {
    const ScatterSet* set = set_by_id(scene(mrb).scattered(), mrb_as_int(mrb, mrb_ary_ref(mrb, ids, i)));
    if (set == nullptr) mrb_raise(mrb, E_ARGUMENT_ERROR, "apart_from: holds a set that was removed");
    for (const Transform& place : set->places) standing.push_back(place.position);
  }
  return standing;
}

ScatterClumps clumps_arg(mrb_state* mrb, mrb_value size, mrb_value share) {
  if (mrb_nil_p(size)) return {};
  ScatterClumps clumps;
  clumps.size = static_cast<float>(at_least(mrb, mrb_as_float(mrb, size), kLeastSpread, "clumps' size"));
  const mrb_float asked = more_than(mrb, mrb_as_float(mrb, share), kNoGround, "clumps' share");
  clumps.share = static_cast<float>(from_to(mrb, asked, kNoGround, kAllGround, "clumps' share"));
  return clumps;
}

// spacing:, apart_from: and clumps: how the copies share the ground.
void set_spread(mrb_state* mrb, ScatterRequest& request, mrb_value spread) {
  if (!spread_shaped(spread)) mrb_raise(mrb, E_ARGUMENT_ERROR, "Scatter.__place's spread must be four entries");
  const mrb_value spacing = mrb_ary_ref(mrb, spread, kSpacingAt);
  if (!mrb_nil_p(spacing))
    request.spacing = static_cast<float>(at_least(mrb, mrb_as_float(mrb, spacing), kLeastSpread, "spacing"));
  request.apart_from = apart_from_arg(mrb, mrb_ary_ref(mrb, spread, kApartAt));
  request.clumps = clumps_arg(mrb, mrb_ary_ref(mrb, spread, kClumpSizeAt), mrb_ary_ref(mrb, spread, kClumpShareAt));
}

// Scatter.__place(template, count, corner, corner, ground, seed, smallest, largest, align, layer,
//                 least, spread, tints, tint_variation, fade, normals_up, lods, cover_from, impostor_from,
//                 impostor_atlas, impostor_views)
PlaceArgs place_args(mrb_state* mrb) {
  PlaceArgs args{};
  mrb_value first, second, spread, tints;
  PlaceNumbers numbers;
  mrb_float variation = 0.0, fade = 0.0, normals_up = 0.0;
  mrb_get_args(mrb, "ofooofffbofoofffoooio", &args.source, &numbers.count, &first, &second, &args.ground, &numbers.seed,
               &numbers.smallest, &numbers.largest, &numbers.align, &args.layer, &args.least, &spread, &tints,
               &variation, &fade, &normals_up, &args.lods, &args.cover_from, &args.impostor_from, &args.impostor_atlas,
               &args.impostor_views);
  set_looks(mrb, args, tints, variation, fade, normals_up);
  set_request(mrb, args.request, numbers);
  args.least = from_to(mrb, args.least, kNoShare, kWholeSpot, "least");
  set_box(mrb, args.request, first, second);
  set_spread(mrb, args.request, spread);
  return args;
}

constexpr const char* kLodDistance =
    "lod distance (each level fades in over fade: meters, and the next may take over only once it has)";

// One replacement, checked before any copies are placed.
ScatterLod lod_arg(mrb_state* mrb, mrb_value pair, float previous, float end, float fade) {
  if (!is_list(pair)) mrb_raise(mrb, E_ARGUMENT_ERROR, "each lod must be a [template, distance] pair");
  if (RARRAY_LEN(pair) != kLodParts) mrb_raise(mrb, E_ARGUMENT_ERROR, "each lod must have two entries");
  const auto distance = static_cast<float>(mrb_as_float(mrb, mrb_ary_ref(mrb, pair, 1)));
  const auto from = static_cast<float>(more_than(mrb, distance, fully_drawn_from(previous, fade), kLodDistance));
  if (from + fade >= end) mrb_raise(mrb, E_ARGUMENT_ERROR, "lod transition exceeds visible_to");
  const GameObject& level = template_arg(mrb, mrb_ary_ref(mrb, pair, 0));
  return {level.mesh, from, scatter_details(scene(mrb), level)};
}

bool covers(const PlaceArgs& args) { return !mrb_nil_p(args.cover_from); }

constexpr const char* kImpostorDistance =
    "impostor_from (the last level fades in over fade: meters, and the impostor may take over only once it has)";

// How many pictures along each side of the atlas's grid: as asked, checked, or the usual number
// the atlas holds.
int impostor_views_arg(mrb_state* mrb, const PlaceArgs& args, int atlas) {
  if (mrb_nil_p(args.impostor_views)) return fitted_impostor_views(kDefaultImpostorViews, atlas);
  const auto views = static_cast<int>(mrb_as_int(mrb, args.impostor_views));
  if (!impostor_views_allowed(views, atlas))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "impostor_views must be %d to %d, each picture at least %d pixels across",
               kFewestImpostorViews, kMostImpostorViews, kSmallestImpostorView);
  return views;
}

// Where the copies are drawn as impostors (none unless asked), checked: once the last of their
// levels (from `last_from`) has faded in, and before they end at `end`.
ImpostorDesc impostor_arg(mrb_state* mrb, const PlaceArgs& args, float last_from, float end) {
  if (!impostor_atlas_allowed(static_cast<int>(args.impostor_atlas)))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "impostor_atlas must be a power of two from %d to %d", kSmallestImpostorAtlas,
               kLargestImpostorAtlas);
  ImpostorDesc impostor;
  impostor.atlas = static_cast<int>(args.impostor_atlas);
  impostor.views = impostor_views_arg(mrb, args, impostor.atlas);
  if (mrb_nil_p(args.impostor_from)) return impostor;
  const mrb_float asked = mrb_as_float(mrb, args.impostor_from);
  impostor.from = static_cast<float>(more_than(mrb, asked, fully_drawn_from(last_from, args.fade), kImpostorDistance));
  if (impostor.from + args.fade >= end) mrb_raise(mrb, E_ARGUMENT_ERROR, "impostor transition exceeds visible_to");
  return impostor;
}

// How far the copies are drawn: to the template's visible_to, or to cover_from when it is nearer
// (where the ground's layer takes over).
float drawn_to(mrb_state* mrb, const PlaceArgs& args, const GameObject& object) {
  if (!covers(args)) return object.visible_to;
  const mrb_float asked = mrb_as_float(mrb, args.cover_from);
  const auto cover = static_cast<float>(more_than(mrb, asked, object.visible_from + args.fade, "cover_from"));
  return std::min(object.visible_to, cover);
}

// Validates the whole chain before placing any copies, so errors change no scene.
std::vector<ScatterLod> lods_arg(mrb_state* mrb, const PlaceArgs& args, const GameObject& object, float end) {
  std::vector<ScatterLod> lods;
  if (mrb_nil_p(args.lods)) return lods;
  if (!is_list(args.lods)) mrb_raise(mrb, E_ARGUMENT_ERROR, "lods must be a list of [template, distance] pairs");
  if (RARRAY_LEN(args.lods) > kMostLods) mrb_raise(mrb, E_ARGUMENT_ERROR, "lods holds at most three replacements");
  float previous = object.visible_from;
  for (mrb_int i = 0; i < RARRAY_LEN(args.lods); ++i) {
    lods.push_back(lod_arg(mrb, mrb_ary_ref(mrb, args.lods, i), previous, end, args.fade));
    previous = lods.back().from;
  }
  return lods;
}

// The places scaled by the template's own scale, which mirrors the set when it is negative.
void place_as_template(mrb_state* mrb, const GameObject& object, ScatterSet& set, std::vector<Transform>& places) {
  const Transform template_world = scene(mrb).world_transform(object.id);
  scale_places(places, template_world.scale);
  set.mirrored = mirrors(template_world);
}

// The set of copies of `object`: its mesh and look, at `places` scaled by its own scale, drawn up
// to `end` meters away.
ScatterSet set_of(mrb_state* mrb, const GameObject& object, const PlaceArgs& args, std::vector<Transform> places,
                  float end) {
  ScatterSet set;
  set.mesh = object.mesh;
  set.tint = object.tint;
  set.glow = object.glow;
  set.visible_from = object.visible_from;
  set.visible_to = end;
  set.cast_shadow = object.cast_shadow;
  set.sways = object.sways;
  place_as_template(mrb, object, set, places);
  set.tints = scatter_tints(args.looks, args.request.seed, places.size());
  set.places = std::move(places);
  set.fade = args.fade;
  set.normals_up = args.normals_up;
  return set;
}

// What copies stand on: the ground, and only its layer when one is named.
GroundProbe probe_of(mrb_state* mrb, const PlaceArgs& args) {
  if (mrb_nil_p(args.layer)) return ground_of(mrb, args.ground);
  const LayerFilter filter = layer_filter(mrb, args.ground, args.layer, args.least);
  return on_layer(ground_of(mrb, args.ground), filter);
}

// The ground layer that takes the copies' color past where they end (cover_from:), when asked.
void set_cover(mrb_state* mrb, const PlaceArgs& args, ScatterSet& set) {
  if (!covers(args)) return;
  const LayerFilter filter = layer_filter(mrb, args.ground, args.layer, args.least);
  set.cover_node = filter.layers->node;
  set.cover_layer = static_cast<int>(filter.layer);
}

// The copies Scatter.place asks for, placed, with their looks, replacements and cover.
ScatterSet placed_set(mrb_state* mrb, const PlaceArgs& args) {
  const GameObject& object = template_arg(mrb, args.source);
  const float end = drawn_to(mrb, args, object);
  const auto lods = lods_arg(mrb, args, object, end);
  const ImpostorDesc impostor = impostor_arg(mrb, args, lods.empty() ? object.visible_from : lods.back().from, end);
  ScatterSet set = set_of(mrb, object, args, scatter_places(args.request, probe_of(mrb, args)), end);
  set.details = scatter_details(scene(mrb), object);
  set.lods = lods;
  set.impostor = impostor;
  set_cover(mrb, args, set);
  return set;
}

// -> [the set's id, how many copies were placed].
mrb_value scatter_place(mrb_state* mrb, mrb_value) {
  // (Placing thousands of copies is the engine's time, not the script's.)
  const BudgetPause pause(script_budget(mrb));
  ScatterSet set = placed_set(mrb, place_args(mrb));
  const auto placed = static_cast<mrb_int>(set.places.size());
  const int id = scene(mrb).scattered().add(std::move(set));
  if (id == 0) mrb_raisef(mrb, E_ARGUMENT_ERROR, "a scene holds at most %d scattered copies", kMostCopies);
  const mrb_value answer[] = {mrb_int_value(mrb, id), mrb_int_value(mrb, placed)};
  return mrb_ary_new_from_values(mrb, kAnswerParts, answer);
}

mrb_value scatter_remove(mrb_state* mrb, mrb_value) {
  mrb_int id = 0;
  mrb_get_args(mrb, "i", &id);
  return mrb_bool_value(scene(mrb).scattered().remove(static_cast<int>(id)));
}

// Scatter.clear: every set goes, grass fields' blade meshes with them (scene/blade_mesh.hpp).
mrb_value scatter_clear(mrb_state* mrb, mrb_value) {
  Scattered& scattered = scene(mrb).scattered();
  const std::vector<ScatterSet> gone = scattered.sets();
  scattered.clear();
  if (context(mrb).scene_desc != nullptr) {
    for (const ScatterSet& set : gone) empty_unused_blade_meshes(*context(mrb).scene_desc, {}, set);
  }
  return mrb_nil_value();
}

}  // namespace

void install_scatter_bindings(mrb_state* mrb) {
  RClass* scatter = mrb_define_class(mrb, "Scatter", mrb->object_class);
  mrb_define_class_method(mrb, scatter, "__place", scatter_place, MRB_ARGS_REQ(kPlaceArgs));
  mrb_define_class_method(mrb, scatter, "__remove", scatter_remove, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, scatter, "clear", scatter_clear, MRB_ARGS_NONE());
}

}  // namespace redgem
