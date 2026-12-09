// Grass natives: fields of blades the graphics card grows (scene/blade_look.hpp), drawn as
// scattered copies of a blade mesh, one to each cell of a grid over the ground (scatter.hpp).

#include <mruby.h>
#include <mruby/array.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "scene/blade_levels.hpp"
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
constexpr int kLookNumbers = 35;  // see LookAt; a card look's cells may follow (see read_cells)
constexpr int kLevelParts = 3;    // a share of the blades, their segments, and the distance it takes over
constexpr int kMostLevels = 3;
constexpr int kAnswerParts = 2;  // an id and how many copies (cells) were placed
constexpr mrb_int kNoField = 0;  // the id of no set of copies (Scattered::add's nothing)
constexpr mrb_int kNoCells = 0;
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
constexpr mrb_float kMostTufts = 64.0;
constexpr mrb_float kMostSpikelets = 16.0;
constexpr mrb_float kShortestStems = 1.0;  // times the blades' length: stems stand no lower
constexpr mrb_float kLongestStems = 3.0;
constexpr mrb_float kBrightestTint = 2.0;
constexpr int kChannels = 3;                // a tint's red, green and blue
constexpr mrb_float kMostCardCells = 16.0;  // columns or rows of an atlas
constexpr mrb_float kOneCell = 1.0;         // the fewest rows of an atlas
constexpr mrb_float kNarrowestCard = 0.01;  // times its length
constexpr mrb_float kWidestCard = 8.0;
// Where each of the look's numbers is (Grass.look_numbers).
enum LookAt {
  kBlades,
  kSegments,
  kRadius,
  kShortest,
  kLongest,
  kWidth,
  kTilt,
  kCurl,
  kRootShade,
  kTufts,
  kTuftRadius,
  kFan,
  kTuftHeights,
  kStems,
  kHead,
  kHeadWidth,
  kStemLength,
  kSpikelets,
  kSpikeletLength,
  kSpread,
  kDry,
  kHeart,
  kBrightness,
  kDryTips,
  kHeadTint,
  kDryTint = kHeadTint + kChannels,
  kCardColumns = kDryTint + kChannels,
  kCardRows,
  kCardAspect,
  kLeastTilt,
  kCrossed,
  kCellLooks  // where each cell's [weight, least lean, most lean] start, when given
};
constexpr auto kCellNumbers = static_cast<mrb_int>(kFloatsPerCellLook);
constexpr int kCardPair = 2;  // crossed cards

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

// How they lean and curl (a card either way), and how dark their roots are.
void read_bends(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  const mrb_float least_curl = blades.draws_cards() ? -kHalfTurn : kNothing;
  blades.tilt = static_cast<float>(from_to(mrb, look_number(mrb, look, kTilt), kNothing, kRightAngle, "tilt"));
  blades.curl = static_cast<float>(from_to(mrb, look_number(mrb, look, kCurl), least_curl, kHalfTurn, "curl"));
  blades.root_shade =
      static_cast<float>(from_to(mrb, look_number(mrb, look, kRootShade), kNoShare, kWholeShare, "root_shade"));
}

mrb_float share_at(mrb_state* mrb, mrb_value look, LookAt at, const char* name) {
  return from_to(mrb, look_number(mrb, look, at), kNoShare, kWholeShare, name);
}

// How many tufts a patch has, how wide they are, how their blades fan out and how their heights differ.
void read_tufts(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  blades.tufts =
      static_cast<int>(std::lround(from_to(mrb, look_number(mrb, look, kTufts), kNothing, kMostTufts, "tufts")));
  blades.tuft_radius = static_cast<float>(at_least(mrb, look_number(mrb, look, kTuftRadius), kNothing, "tuft_radius"));
  blades.fan = static_cast<float>(from_to(mrb, look_number(mrb, look, kFan), kNothing, kRightAngle, "fan"));
  blades.tuft_heights = static_cast<float>(share_at(mrb, look, kTuftHeights, "tuft_heights"));
}

// How many blades are seed stems, and their heads and length.
void read_stems(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  blades.stems = static_cast<float>(share_at(mrb, look, kStems, "stems"));
  blades.head = static_cast<float>(share_at(mrb, look, kHead, "head"));
  blades.head_width = static_cast<float>(at_least(mrb, look_number(mrb, look, kHeadWidth), kNothing, "head_width"));
  blades.stem_length = static_cast<float>(
      from_to(mrb, look_number(mrb, look, kStemLength), kShortestStems, kLongestStems, "stem_length"));
}

// How many spikelets a stem's head branches into, how long they are and how far they splay.
void read_heads(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  blades.spikelets = static_cast<int>(
      std::lround(from_to(mrb, look_number(mrb, look, kSpikelets), kNothing, kMostSpikelets, "spikelets")));
  blades.spikelet_length = static_cast<float>(share_at(mrb, look, kSpikeletLength, "spikelet_length"));
  blades.spread = static_cast<float>(from_to(mrb, look_number(mrb, look, kSpread), kNothing, kRightAngle, "spread"));
}

Vec3 tint_at(mrb_state* mrb, mrb_value look, int first, const char* name) {
  Vec3 tint;
  const std::array<float*, kChannels> channels{&tint.x, &tint.y, &tint.z};
  for (int channel = 0; channel < kChannels; ++channel) {
    const mrb_float value = mrb_as_float(mrb, mrb_ary_ref(mrb, look, first + channel));
    *channels[channel] = static_cast<float>(from_to(mrb, value, kNothing, kBrightestTint, name));
  }
  return tint;
}

// How many blades are dry, how dark a tuft's heart is, how blades' brightness differs, how much of
// the others' tips is dry, and the tints.
void read_tones(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  blades.dry = static_cast<float>(share_at(mrb, look, kDry, "dry"));
  blades.heart = static_cast<float>(share_at(mrb, look, kHeart, "heart"));
  blades.brightness = static_cast<float>(share_at(mrb, look, kBrightness, "brightness"));
  blades.dry_tips = static_cast<float>(share_at(mrb, look, kDryTips, "dry_tips"));
  blades.head_tint = tint_at(mrb, look, kHeadTint, "head_tint");
  blades.dry_tint = tint_at(mrb, look, kDryTint, "dry_tint");
}

// How many columns and rows of cells an atlas has: none (blades), or at least one of each.
int cells_at(mrb_state* mrb, mrb_value look, LookAt at, mrb_float least, const char* name) {
  return static_cast<int>(std::lround(from_to(mrb, look_number(mrb, look, at), least, kMostCardCells, name)));
}

mrb_float cell_number(mrb_state* mrb, mrb_value look, mrb_int at) {
  return mrb_as_float(mrb, mrb_ary_ref(mrb, look, at));
}

// Whether the look's list holds no cells' looks, or one for every cell of the atlas (the most the
// shader takes: kMostCellLooks).
bool cells_fit(mrb_int given, const CardAtlas& atlas) {
  const int cells = atlas.columns * atlas.rows;
  return given == 0 || (cells <= kMostCellLooks && given == static_cast<mrb_int>(cells) * kCellNumbers);
}

// One cell's [weight, least lean, most lean], its weight added to those before it.
void read_cell(mrb_state* mrb, mrb_value look, mrb_int at, float& total, std::vector<float>& cells) {
  total += static_cast<float>(at_least(mrb, cell_number(mrb, look, at), kNothing, "a cell's weight"));
  const mrb_float least = from_to(mrb, cell_number(mrb, look, at + 1), kNothing, kRightAngle, "a cell's lie");
  const mrb_float most = from_to(mrb, cell_number(mrb, look, at + 2), least, kRightAngle, "a cell's lie");
  cells.insert(cells.end(), {total, static_cast<float>(least), static_cast<float>(most)});
}

// Each cell's share of the cards and how it lies (see CardAtlas::cells), when the look gives them.
void read_cells(mrb_state* mrb, mrb_value look, CardAtlas& atlas) {
  const mrb_int given = RARRAY_LEN(look) - kCellLooks;
  if (!cells_fit(given, atlas))
    mrb_raise(mrb, E_ARGUMENT_ERROR, "GroundCover.field: weights: and lies: give one of each cell, at most 32 cells");
  float total = 0.0f;
  for (mrb_int at = kCellLooks; at < RARRAY_LEN(look); at += kCellNumbers) read_cell(mrb, look, at, total, atlas.cells);
  if (given > 0 && total <= 0.0f) mrb_raise(mrb, E_ARGUMENT_ERROR, "GroundCover.field: weights: are all 0");
  for (std::size_t at = 0; at < atlas.cells.size(); at += kFloatsPerCellLook) atlas.cells[at] /= total;
}

// The rest of a card look's atlas (its columns read first: they say whether the look draws cards):
// its rows, the cards' width for their length, the least they lean (no more than the most, tilt),
// whether they stand crossed, and each cell's look.
void read_cards(mrb_state* mrb, mrb_value look, BladeLook& blades) {
  CardAtlas& atlas = blades.cards;
  if (!blades.draws_cards()) return;
  atlas.rows = cells_at(mrb, look, kCardRows, kOneCell, "atlas rows");
  atlas.aspect =
      static_cast<float>(from_to(mrb, look_number(mrb, look, kCardAspect), kNarrowestCard, kWidestCard, "aspect"));
  atlas.least_tilt = static_cast<float>(from_to(mrb, look_number(mrb, look, kLeastTilt), kNothing, blades.tilt, "lie"));
  atlas.crossed = look_number(mrb, look, kCrossed) > kNothing;
  read_cells(mrb, look, atlas);
}

bool look_list(mrb_value look) { return is_list(look) && RARRAY_LEN(look) >= kLookNumbers; }

// Whether a look that draws blades, not cards, brings cells' looks it cannot use.
bool blades_with_cells(mrb_value look, const BladeLook& blades) {
  return !blades.draws_cards() && RARRAY_LEN(look) != kLookNumbers;
}

// The blades' look, as Grass.field hands it on (Grass.look_numbers: see LookAt).
BladeLook look_arg(mrb_state* mrb, mrb_value look) {
  if (!look_list(look)) mrb_raise(mrb, E_ARGUMENT_ERROR, "a blade look has 35 numbers, then its cells'");
  BladeLook blades;
  blades.cards.columns = cells_at(mrb, look, kCardColumns, kNothing, "atlas columns");
  if (blades_with_cells(look, blades)) mrb_raise(mrb, E_ARGUMENT_ERROR, "Grass.field: cell_looks: need an atlas");
  read_counts(mrb, look, blades);
  read_sizes(mrb, look, blades);
  read_bends(mrb, look, blades);
  read_cards(mrb, look, blades);
  read_tufts(mrb, look, blades);
  read_stems(mrb, look, blades);
  read_heads(mrb, look, blades);
  read_tones(mrb, look, blades);
  return blades;
}

// How many blades a level keeps together: crossed cards in pairs, else one by one.
int kept_together(const BladeLook& look) { return look.cards.crossed ? kCardPair : 1; }

// A lighter level: `share` of the blades (how much wider they are is thin_levels'), in `segments`,
// whole pairs of crossed cards.
BladeLook lighter(const BladeLook& look, float share, int segments) {
  BladeLook level = look;
  const int together = kept_together(look);
  const int whole_groups = look.blades / together;  // (a lone last card of a pair is left out)
  const auto groups = static_cast<float>(whole_groups);
  level.blades = std::max(1, static_cast<int>(std::lround(groups * share))) * together;
  level.segments = segments;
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

// One lighter level, [share of the blades, segments, meters], read and checked on its own.
BladeLevel level_arg(mrb_state* mrb, mrb_value triple, const BladeLook& look) {
  if (!is_list(triple) || RARRAY_LEN(triple) != kLevelParts)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "each Grass level is [share of the blades, segments, distance]");
  const mrb_float share = mrb_as_float(mrb, mrb_ary_ref(mrb, triple, 0));
  const auto kept = static_cast<float>(
      more_than(mrb, from_to(mrb, share, kNoShare, kWholeShare, "a level's share"), kNoShare, "a level's share"));
  const auto segments = static_cast<int>(
      from_to(mrb, mrb_as_float(mrb, mrb_ary_ref(mrb, triple, 1)), 1.0, kMostBladeSegments, "a level's segments"));
  const auto from = static_cast<float>(
      more_than(mrb, mrb_as_float(mrb, mrb_ary_ref(mrb, triple, 2)), kNothing, "a level's distance"));
  return {lighter(look, kept, segments), from};
}

bool more_than_before(const BladeLook& level, const BladeLook& before) {
  return level.blades > before.blades || level.segments > before.segments;
}

// A level fits after `before`: no more blades nor segments, and far enough on for the one before to
// thin out toward it, and for it to thin out before the field's end (blades thin past where a
// level crosses over in, `fade` meters).
void check_level(mrb_state* mrb, const BladeLevel& level, const BladeLevel& before, float fade, float end) {
  if (more_than_before(level.look, before.look))
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a Grass level has more blades or segments than the one before");
  if (level.from <= fully_drawn_from(before.from, fade))
    mrb_raise(mrb, E_ARGUMENT_ERROR,
              "a Grass level starts within `fade:` meters of the one before (a level fades in over them, and "
              "the next may take over only once it has: no more than two levels cross-fade at once)");
  if (level.from + fade >= end) mrb_raise(mrb, E_ARGUMENT_ERROR, "a Grass level starts too near where the field ends");
}

// The field's levels: its own look, nearest, then the lighter ones.
std::vector<BladeLevel> levels_arg(mrb_state* mrb, mrb_value lods, const BladeLook& look, float fade, float end) {
  std::vector<BladeLevel> levels{{look, 0.0f}};
  if (mrb_nil_p(lods)) return levels;
  if (!is_list(lods) || RARRAY_LEN(lods) > kMostLevels)
    mrb_raise(mrb, E_ARGUMENT_ERROR, "Grass levels are a list of at most three [share, segments, distance]");
  for (mrb_int i = 0; i < RARRAY_LEN(lods); ++i) {
    BladeLevel level = level_arg(mrb, mrb_ary_ref(mrb, lods, i), look);
    check_level(mrb, level, levels.back(), fade, end);
    levels.push_back(level);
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
  set.glow = object.glow;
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
void add_meshes(mrb_state* mrb, const GameObject& object, std::vector<BladeLevel> levels, ScatterSet& set) {
  thin_levels(levels, set.visible_to, set.fade);
  const int material = material_of(mrb, object);
  const std::string name = object.name + " blades";
  set.mesh = add_blade_mesh(mrb, name, levels.front().look, material);
  for (std::size_t at = 1; at < levels.size(); ++at) {
    const std::string level_name = name + " level " + std::to_string(at);
    set.lods.push_back({add_blade_mesh(mrb, level_name, levels[at].look, material), levels[at].from, {}});
  }
}

// Whether a field of `cells` cells would take more copies than the scene has left (checked
// before any cell is placed: a fine grid over a large area would take long to place, and longer
// to find too large). Its levels draw the same records: they take none of their own.
bool over_budget(mrb_state* mrb, std::size_t cells) {
  return scene(mrb).scattered().copies() + cells > kMaxScatteredCopies;
}

// The field's levels, the base one first, checked against where it ends and its drawing budget.
std::vector<BladeLevel> field_levels(mrb_state* mrb, const FieldArgs& args, float spacing, float end) {
  const auto fade = static_cast<float>(at_least(mrb, args.fade, kNothing, "fade"));
  std::vector<BladeLevel> levels = levels_arg(mrb, args.lods, look_arg(mrb, args.look), fade, end);
  if (over_budget(mrb, grid_cells(args.request, spacing)))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "a scene holds at most %d scattered copies", kMostCopies);
  return levels;
}

// The field: its cells placed on the ground, as a set of copies of its blade meshes.
ScatterSet field_set(mrb_state* mrb, const FieldArgs& args) {
  const GameObject& object = template_arg(mrb, args.source);
  const float spacing = static_cast<float>(at_least(mrb, args.spacing, kLeastSpacing, "spacing"));
  ScatterSet set;
  set.visible_from = object.visible_from;
  set.visible_to = drawn_to(mrb, args, object);
  std::vector<BladeLevel> levels = field_levels(mrb, args, spacing, set.visible_to);
  set.places = grid_places(args.request, spacing, probe_of(mrb, args));
  set_looks(mrb, args, object, set);
  set_cover(mrb, args, set);
  add_meshes(mrb, object, std::move(levels), set);
  return set;
}

// [no field, no cells].
mrb_value placed_none(mrb_state* mrb) {
  const mrb_value answer[] = {mrb_int_value(mrb, kNoField), mrb_int_value(mrb, kNoCells)};
  return mrb_ary_new_from_values(mrb, kAnswerParts, answer);
}

// -> [the field's id (a scatter set's), how many cells have blades].
mrb_value grass_field(mrb_state* mrb, mrb_value) {
  // (Its blades are meshes made for it, which the editor's scenery cannot add to the scene: none.)
  if (context(mrb).scenery_only) return placed_none(mrb);
  const BudgetPause pause(script_budget(mrb));
  ScatterSet set = field_set(mrb, field_args(mrb));
  const auto placed = static_cast<mrb_int>(set.places.size());
  const int id = scene(mrb).scattered().add(std::move(set));
  if (id == 0) mrb_raisef(mrb, E_ARGUMENT_ERROR, "a scene holds at most %d scattered copies", kMostCopies);
  const mrb_value answer[] = {mrb_int_value(mrb, id), mrb_int_value(mrb, placed)};
  return mrb_ary_new_from_values(mrb, kAnswerParts, answer);
}

// The meshes of the set of copies numbered `id` (its own and its levels', no copies), or none.
std::optional<ScatterSet> meshes_of_set(const Scattered& scattered, int id) {
  const std::vector<ScatterSet>& sets = scattered.sets();
  const auto found = std::find_if(sets.begin(), sets.end(), [id](const ScatterSet& set) { return set.id == id; });
  if (found == sets.end()) return std::nullopt;
  ScatterSet meshes;
  meshes.id = found->id;
  meshes.mesh = found->mesh;
  meshes.lods = found->lods;
  return meshes;
}

// Grass.__remove(id) -> true the first time: the field's copies go, and its blade meshes with them.
mrb_value grass_remove(mrb_state* mrb, mrb_value) {
  mrb_int id = 0;
  mrb_get_args(mrb, "i", &id);
  Scattered& scattered = scene(mrb).scattered();
  const std::optional<ScatterSet> gone = meshes_of_set(scattered, static_cast<int>(id));
  if (!gone || !scattered.remove(gone->id)) return mrb_false_value();
  empty_unused_blade_meshes(scene_desc(mrb), scattered.sets(), *gone);
  return mrb_true_value();
}

}  // namespace

void install_grass_bindings(mrb_state* mrb) {
  RClass* grass = mrb_define_class(mrb, "Grass", mrb->object_class);
  mrb_define_class_method(mrb, grass, "__field", grass_field, MRB_ARGS_REQ(kFieldArgs));
  mrb_define_class_method(mrb, grass, "__remove", grass_remove, MRB_ARGS_REQ(1));
}

}  // namespace redgem
