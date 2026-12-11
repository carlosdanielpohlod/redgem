#include "render/scatter_chunks.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>

#include "render/culling.hpp"

namespace redgem::render_math {
namespace {

// Whether a set's copies switch between levels (its own or made ones): they are then judged by
// their origins, as the shader's cross-fade is.
bool switches_levels(const ScatterSet& set) { return !set.lods.empty() || !set.details.empty(); }

using Cell = std::pair<int, int>;  // which cell, along x and along z

constexpr float kBehindEverything = std::numeric_limits<float>::max();  // a copy of no known cell
// A copy lies within twice its cell's largest radius of the center it is judged by: its sphere's
// center, or its origin, which its sphere encloses (see lay_out_level).
constexpr float kCopyReach = 2.0f;

Cell cell_of(Vec3 position) {
  return {static_cast<int>(std::floor(position.x / kScatterCell)),
          static_cast<int>(std::floor(position.z / kScatterCell))};
}

// The copies `order[first..last)`, all of one cell, as a chunk.
ScatterChunk chunk_of(const std::vector<std::size_t>& order, const std::vector<BoundingSphere>& spheres,
                      std::size_t first, std::size_t last) {
  Bounds box;
  ScatterChunk chunk{first, last - first, {}, 0.0f};
  for (std::size_t at = first; at < last; ++at) {
    const BoundingSphere& copy = spheres[order[at]];
    box.include(copy.center - Vec3::one() * copy.radius);
    box.include(copy.center + Vec3::one() * copy.radius);
    chunk.largest_copy = std::max(chunk.largest_copy, copy.radius);
  }
  chunk.sphere = {box.center(), length(box.max - box.min) * kHalf};
  return chunk;
}

// Where the run of copies of `order[first]`'s cell ends.
std::size_t end_of_cell(const std::vector<std::size_t>& order, const std::vector<Cell>& cells, std::size_t first) {
  std::size_t last = first + 1;
  while (last < order.size() && cells[order[last]] == cells[order[first]]) ++last;
  return last;
}

// Whether no part of a sphere `distance` meters away lies within [from, to).
bool outside_range(float distance, float radius, float from, float to) {
  return distance - radius >= to || distance + radius < from;
}

// Whether all of a sphere `distance` meters away lies within [from, to).
bool inside_range(float distance, float radius, float from, float to) {
  return distance - radius >= from && distance + radius < to;
}

// Whether the copies at a cell's far side may look too small to draw (see chunk_worth_drawing).
bool partly_too_small(const View& view, const ScatterChunk& chunk) {
  const float farthest = length(chunk.sphere.center - view.viewer) + chunk.sphere.radius;
  return chunk.largest_copy < copy_angle(view) * farthest;
}

// Whether every copy of a cell is drawn: all in range and in view, and big enough to see from its
// far side.
bool drawn_whole(const View& view, const ScatterChunk& chunk, Reach reach) {
  if (reach != Reach::All) return false;
  return sphere_inside_frustum(view.frustum, chunk.sphere.center, chunk.sphere.radius) &&
         wholly_in_reach(view.reach, chunk.sphere.center, chunk.sphere.radius) && !partly_too_small(view, chunk);
}

// Whether any of a copy may show in the view (or, for a cascade of the sun's shadows, cast into
// what the camera sees), swaying in the wind as it does.
bool copy_in_view(const View& view, const ScatterChunk& chunk, Vec3 center) {
  const float reach = chunk.largest_copy * kCopyReach;  // (a cascade's reach has room for the sway)
  return sphere_in_frustum(view.frustum, center, reach + view.sway) && casts_into_view(view.reach, center, reach);
}

// Whether the copy at `center` (its place: for a set with levels of detail, its pivot) is in the
// set's range (`span`, as the view judges it), in view, and, as large as the cell's largest copy,
// big enough to see.
bool copy_drawn(const View& view, const LevelSpan& span, const ScatterChunk& chunk, Vec3 center) {
  if (outside_distance_range(center, view.viewer, span.from, span.to)) return false;
  if (!copy_in_view(view, chunk, center)) return false;
  return !too_small_to_see(center, chunk.largest_copy, view.viewer, copy_angle(view));
}

// The copies of one cell the view draws (see gather_set): all of them at once when all are in
// range and in view, and big enough, else one by one.
void gather_cell(InstanceBatches& batches, const View& view, const ScatterLayout& layout, const ScatterChunk& chunk,
                 const LevelSpan& span) {
  const Reach reach = reach_of(view, chunk, span.from, span.to);
  if (reach == Reach::None) return;
  if (drawn_whole(view, chunk, reach)) {
    batches.add_run(layout.mesh, chunk.first, chunk.count, layout.range, layout.mirrored);
    return;
  }
  for (std::size_t record = chunk.first; record < chunk.first + chunk.count; ++record) {
    const Vec3 center = layout.centers[record - layout.first];
    if (copy_drawn(view, span, chunk, center))
      batches.add_scattered(layout.mesh, record, layout.range, layout.mirrored);
  }
}

// --- Scattered see-through copies, cell by cell ----------------------------------------------------

std::size_t record_at(const std::vector<float>& records, std::size_t at) {
  return static_cast<std::size_t>(records[at]);
}

bool holds(const ScatterLayout& layout, std::size_t record) {
  return record >= layout.first && record < layout.first + layout.centers.size();
}

bool holds(const ScatterChunk* chunk, std::size_t record) {
  return chunk != nullptr && record >= chunk->first && record < chunk->first + chunk->count;
}

// The cell of a set its record `record` is in (the set's cells come in the order of their records).
const ScatterChunk* cell_in(const ScatterLayout& layout, std::size_t record) {
  const auto after =
      std::upper_bound(layout.chunks.begin(), layout.chunks.end(), record,
                       [](std::size_t wanted, const ScatterChunk& chunk) { return wanted < chunk.first; });
  return after == layout.chunks.begin() ? nullptr : &*std::prev(after);
}

// The cell record `record` is in, of whichever set has it; null when none does.
const ScatterChunk* cell_holding(const std::vector<ScatterLayout>& layouts, std::size_t record) {
  for (const ScatterLayout& layout : layouts) {
    if (holds(layout, record)) return cell_in(layout, record);
  }
  return nullptr;
}

float distance_squared_to(const ScatterChunk* cell, Vec3 viewer) {
  if (cell == nullptr) return kBehindEverything;
  const Vec3 apart = cell->sphere.center - viewer;
  return dot(apart, apart);
}

// Whether the copy at `index` is among the `density` kept: one more is kept each time the share
// of the copies so far, rounded up to a whole one, goes up. Rounding up (not down) keeps the first
// copy at any share, so a set of one is not lost, and still keeps that share of many.
bool kept(std::size_t index, float density) {
  const auto before = static_cast<double>(index) * density;
  return std::ceil(before + density) > std::ceil(before);
}

void thin_places(ScatterSet& set, const ScatterSet& from, float density) {
  set.places.clear();
  set.tints.clear();
  const bool tinted = from.tints.size() == from.places.size();
  for (std::size_t at = 0; at < from.places.size(); ++at) {
    if (!kept(at, density)) continue;
    set.places.push_back(from.places[at]);
    if (tinted) set.tints.push_back(from.tints[at]);
  }
}

// Every distance of a set `reach` (0..1) times as far: where it ends, its lighter meshes and its
// impostors take over.
void pull_in(ScatterSet& set, float reach) {
  set.visible_to *= reach;
  for (ScatterLod& lod : set.lods) lod.from *= reach;
  if (set.impostor.on()) set.impostor.from *= reach;
}

}  // namespace

ScatterSet thinned_set(const ScatterSet& set, float density, float reach) {
  ScatterSet thinned = set;
  if (density < 1.0f) thin_places(thinned, set, std::max(density, 0.0f));
  if (reach < 1.0f) pull_in(thinned, std::max(reach, 0.0f));
  return thinned;
}

std::vector<ScatterChunk> chunk_copies(const std::vector<Transform>& places, const Bounds& bounds,
                                       std::vector<std::size_t>& order) {
  std::vector<BoundingSphere> spheres;
  std::vector<Cell> cells;
  for (const Transform& place : places) {
    spheres.push_back(world_sphere(bounds, place));
    cells.push_back(cell_of(place.position));
  }
  order.resize(places.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  std::stable_sort(order.begin(), order.end(), [&cells](std::size_t a, std::size_t b) { return cells[a] < cells[b]; });
  std::vector<ScatterChunk> chunks;
  for (std::size_t first = 0; first < order.size(); first = chunks.back().first + chunks.back().count) {
    chunks.push_back(chunk_of(order, spheres, first, end_of_cell(order, cells, first)));
  }
  return chunks;
}

bool chunk_worth_drawing(const View& view, const ScatterChunk& chunk) {
  if (!sphere_in_frustum(view.frustum, chunk.sphere.center, chunk.sphere.radius)) return false;
  if (!casts_into_view(view.reach, chunk.sphere.center, chunk.sphere.radius)) return false;
  // Too small to see even from the nearest point of the cell (radius over distance, as for objects).
  const float nearest = std::max(length(chunk.sphere.center - view.viewer) - chunk.sphere.radius, 0.0f);
  return chunk.largest_copy >= copy_angle(view) * nearest && !shadowed_nearer(view, chunk.sphere);
}

Reach reach_of(const View& view, const ScatterChunk& chunk, float from, float to) {
  const float distance = length(chunk.sphere.center - view.viewer);
  if (outside_range(distance, chunk.sphere.radius, from, to)) return Reach::None;
  return inside_range(distance, chunk.sphere.radius, from, to) ? Reach::All : Reach::Some;
}

ScatterLayout lay_out_copies(const ScatterSet& set, const Bounds& bounds, std::size_t first,
                             std::vector<std::size_t>& order) {
  return lay_out_level(set, {set.mesh, set.visible_from, set.visible_to}, bounds, first, order);
}

ScatterLayout lay_out_level(const ScatterSet& set, const ScatterLevel& level, const Bounds& bounds, std::size_t first,
                            std::vector<std::size_t>& order) {
  const bool by_origin = switches_levels(set);
  Bounds coverage = bounds;
  if (by_origin) coverage.include(Vec3::zero());  // range tests must also enclose the shader's origin
  ScatterLayout layout{
      level.mesh, level.from, level.to, set.cast_shadow, first, chunk_copies(set.places, coverage, order), {}};
  for (ScatterChunk& chunk : layout.chunks) chunk.first += first;
  layout.mirrored = set.mirrored;
  for (const std::size_t copy : order) {
    layout.centers.push_back(by_origin ? set.places[copy].position : world_sphere(bounds, set.places[copy]).center);
  }
  return layout;
}

namespace {

// Whether a view draws cell number `key`: in its share of the casters, and worth drawing.
bool cell_drawn(const View& view, std::size_t key, const ScatterChunk& chunk) {
  return in_share(view, key) && chunk_worth_drawing(view, chunk);
}

}  // namespace

LevelSpan span_of(const ScatterLayout& layout) {
  return {layout.visible_from, layout.visible_to, layout.switch_in, layout.switch_out};
}

void gather_set(InstanceBatches& batches, const View& view, const ScatterLayout& layout) {
  const LevelSpan span = scaled(span_of(layout), view.level_scale);
  for (std::size_t cell = 0; cell < layout.chunks.size(); ++cell) {
    const ScatterChunk& chunk = layout.chunks[cell];
    if (cell_drawn(view, layout.first + cell, chunk)) gather_cell(batches, view, layout, chunk, span);
  }
}

void add_see_through_cells(std::vector<SeeThroughDraw>& draws, const std::vector<float>& records,
                           const std::vector<ScatterLayout>& layouts, const GatheredRun& run, Vec3 viewer) {
  const std::size_t end = run.first + run.count;
  for (std::size_t at = run.first; at < end;) {
    const ScatterChunk* cell = cell_holding(layouts, record_at(records, at));
    std::size_t last = at + 1;
    while (last < end && holds(cell, record_at(records, last))) ++last;
    draws.push_back({distance_squared_to(cell, viewer), run.mesh, run.pass_first + at, last - at, false, run.range});
    at = last;
  }
}

}  // namespace redgem::render_math
