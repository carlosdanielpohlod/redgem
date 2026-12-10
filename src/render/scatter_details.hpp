#pragma once

// Which mesh a set of scattered copies (scene/scatter.hpp) is drawn with at each distance: its
// own levels (the base mesh, then each of `lods` from its distance on), and between them the
// levels of detail made for those meshes when they loaded (ScatterDetail), each from where its
// error on screen is small enough. A set's own levels keep their distances; a made level only
// fills the stretch of the level it was made from, and finishes fading in before the next own
// level begins. Adjacent levels overlap for the set's `fade` meters, through the dither. Pure: no
// window needed, so it can be tested.

#include <cstddef>
#include <vector>

#include "render/level_span.hpp"
#include "render/screen_levels.hpp"
#include "scene/scatter.hpp"

namespace redgem::render_math {

// One level a set is drawn with: its mesh, its distances, and which of the set's own levels it
// belongs to (0 the base mesh, then each lod). Every level of a set draws the same records, one a
// copy: the first level's, each other over its own distances (a level range).
struct DrawnLevel {
  int mesh = kNoIndex;
  LevelSpan span;
  std::size_t source = 0;
  bool made = false;  // a level of detail made for the source's mesh
};

// The distance at which a copy `scale` times its mesh's size shows `detail` (for a view whose
// half field of view has tangent `tan_half_fov`).
float detail_distance(const ScatterDetail& detail, float scale, float tan_half_fov);

// Every level of a set, nearest first. `scale` is the largest of its copies' scales. A level made
// as the game loaded (ScatterDetail::made) takes over at `made_reach` of its distance
// (QualityCaps::level_detail). With an `impostor` mesh, a set that asks for one (ScatterSet's
// impostor) is drawn with it from its distance on, past every own level finished fading in: a
// level drawn from the last own level's records.
std::vector<DrawnLevel> drawn_levels(const ScatterSet& set, float scale, float tan_half_fov,
                                     float made_reach = kFullReach, int impostor = kNoIndex);

// Where a set's impostor takes over: its own distance, or once its last own level has faded in.
float impostor_from(const ScatterSet& set);
// The set with its impostor starting at `from` when that is farther than it asked (where the
// impostor is sharp), its last own level moved out as far: that level keeps the length it was
// given before the impostor, instead of being drawn over the gap (a far level of a few leaves,
// made to show a few meters, would leave the trees bare there); the level before it holds till then.
ScatterSet impostor_moved_out(ScatterSet set, float from);

// The bounds holding the meshes of all of a set's own levels (`bounds` by mesh index, in each
// mesh's own space), which share its copies' records and cells. Not valid when it has none.
Bounds levels_bounds(const ScatterSet& set, const std::vector<Bounds>& bounds);

// The longest axis of the largest copy's scale (1 for a set of none).
float largest_scale(const ScatterSet& set);

// The set without the levels made for its meshes that are drawn see-through (by mesh index, in
// `see_through`): see-through copies are drawn by their own records' distances alone.
ScatterSet opaque_details(ScatterSet set, const std::vector<bool>& see_through);

// A set's own level that keeps more than this share of the triangles of the level before it cuts
// too little: weak.
inline constexpr float kWeakLevelShare = 0.6f;

// The largest copies, in meters of bounding-sphere radius, whose weak own levels give way: grass,
// ferns and shrubs. A tree's shipped levels keep its canopy as its artist drew it.
inline constexpr float kMostPlantRadius = 2.0f;

// Whether a level of `lighter` triangles cuts too little from one of `heavier`.
bool weak_level(std::size_t lighter, std::size_t heavier);

// The set without its weak own levels (each beside the shipped level before it) where a level
// made for the last level kept is lighter: that one's made levels go on in their stretch instead.
// Only for sets of small plants (kMostPlantRadius); others keep every own level. `triangles`
// holds each mesh's triangles (by mesh index); a level of a mesh it does not hold is kept.
ScatterSet strong_levels(ScatterSet set, const std::vector<std::size_t>& triangles);

}  // namespace redgem::render_math
