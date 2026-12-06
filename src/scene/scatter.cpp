#include "scene/scatter.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

#include "scene/dice.hpp"
#include "scene/scene.hpp"

namespace redgem {
namespace {

constexpr float kFullTurn = kTwo * kPi;  // radians
constexpr float kLevel = 1e-6f;          // how little a ground may lean and still count as level

// The turn that leans the vertical over to `normal` (none on level ground).
Quat lean_to(Vec3 normal) {
  const Vec3 axis = cross(Vec3::up(), normal);
  const float sine = length(axis);
  if (sine <= kLevel) return Quat::identity();
  return quat_from_axis_angle(axis / sine, std::atan2(sine, dot(Vec3::up(), normal)));
}

// What is under a point of the box: the ground, or the box's bottom when there is no ground.
std::optional<GroundHit> under(const ScatterRequest& request, const GroundProbe& ground, float x, float z) {
  if (!ground) return GroundHit{{x, request.low.y, z}, Vec3::up()};
  return ground({x, request.high.y, z}, request.high.y - request.low.y);
}

// A copy at (x, z) of the box, turned and scaled at random.
std::optional<Transform> place_at(Dice& dice, const ScatterRequest& request, const GroundProbe& ground, float x,
                                  float z) {
  const Quat turn = quat_from_axis_angle(Vec3::up(), dice.between(0.0f, kFullTurn));
  const float scale = dice.between(request.smallest, request.largest);
  const std::optional<GroundHit> hit = under(request, ground, x, z);
  if (!hit) return std::nullopt;
  Transform place;
  place.position = hit->point;
  place.rotation = request.align ? lean_to(hit->normal) * turn : turn;
  place.scale = Vec3::one() * scale;
  return place;
}

std::optional<Transform> place_one(Dice& dice, const ScatterRequest& request, const GroundProbe& ground) {
  const float x = dice.between(request.low.x, request.high.x);
  const float z = dice.between(request.low.z, request.high.z);
  return place_at(dice, request, ground, x, z);
}

// Past this many cells along, a grid is over any budget: counted no further.
constexpr auto kMostCellsAlong = static_cast<float>(kMaxScatteredCopies);

// How many cells about `spacing` meters a side `extent` meters holds (one at least).
std::size_t cells_along(float extent, float spacing) {
  const float cells = std::min(extent / spacing, kMostCellsAlong);
  return std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(cells)));
}

// A grid over the box: its cells, as near `spacing` meters a side as fit it evenly.
struct Grid {
  std::size_t columns = 1;
  std::size_t rows = 1;
  float width = 0.0f;  // meters a cell
  float depth = 0.0f;
};

Grid grid_of(const ScatterRequest& request, float spacing) {
  Grid grid;
  grid.columns = cells_along(request.high.x - request.low.x, spacing);
  grid.rows = cells_along(request.high.z - request.low.z, spacing);
  grid.width = (request.high.x - request.low.x) / static_cast<float>(grid.columns);
  grid.depth = (request.high.z - request.low.z) / static_cast<float>(grid.rows);
  return grid;
}

// A copy somewhere in the cell (column, row) of the grid.
std::optional<Transform> place_in_cell(Dice& dice, const ScatterRequest& request, const GroundProbe& ground,
                                       const Grid& grid, std::size_t column, std::size_t row) {
  const float x = request.low.x + (static_cast<float>(column) + dice.next()) * grid.width;
  const float z = request.low.z + (static_cast<float>(row) + dice.next()) * grid.depth;
  return place_at(dice, request, ground, x, z);
}

// Whether an object is a level of detail of its parent, drawn below some size on screen.
bool detail_level(const GameObject& object) {
  return object.mesh != kNoIndex && object.screen_level.radius > 0.0f && std::isfinite(object.screen_level.to);
}

ScatterDetail detail_of(int mesh, const ScreenLevel& level) { return {mesh, level.to, level.radius, level.made}; }

}  // namespace

std::vector<ScatterDetail> scatter_details(const Scene& scene, const GameObject& object) {
  std::vector<ScatterDetail> details;
  for (const ObjectId child : object.children) {
    const GameObject& level = scene.at(child);
    if (detail_level(level)) details.push_back(detail_of(level.mesh, level.screen_level));
  }
  std::sort(details.begin(), details.end(),
            [](const ScatterDetail& a, const ScatterDetail& b) { return a.below > b.below; });
  return details;
}

std::vector<Transform> scatter_places(const ScatterRequest& request, const GroundProbe& ground) {
  Dice dice(request.seed);
  std::vector<Transform> places;
  places.reserve(request.count);
  for (std::size_t i = 0; i < request.count; ++i) {
    if (const std::optional<Transform> place = place_one(dice, request, ground)) places.push_back(*place);
  }
  return places;
}

std::size_t grid_cells(const ScatterRequest& request, float spacing) {
  const Grid grid = grid_of(request, spacing);
  return grid.columns * grid.rows;
}

std::vector<Transform> grid_places(const ScatterRequest& request, float spacing, const GroundProbe& ground) {
  Dice dice(request.seed);
  const Grid grid = grid_of(request, spacing);
  std::vector<Transform> places;
  for (std::size_t row = 0; row < grid.rows; ++row) {
    for (std::size_t column = 0; column < grid.columns; ++column) {
      if (const auto place = place_in_cell(dice, request, ground, grid, column, row)) places.push_back(*place);
    }
  }
  return places;
}

void scale_places(std::vector<Transform>& places, Vec3 scale) {
  for (Transform& place : places) place.scale = hadamard(place.scale, scale);
}

std::vector<ScatterLevel> scatter_levels(const ScatterSet& set) {
  std::vector<ScatterLevel> levels;
  ScatterLevel level{set.mesh, set.visible_from, set.visible_to};
  for (const ScatterLod& lod : set.lods) {
    level.to = lod.from + set.fade;
    levels.push_back(level);
    level = {lod.mesh, lod.from, set.visible_to};
  }
  levels.push_back(level);
  return levels;
}

// --- A scene's sets -----------------------------------------------------------------------------

int Scattered::add(ScatterSet set) {
  if (records() + set.places.size() * (set.lods.size() + 1) > kMaxScatteredCopies) return 0;
  set.id = next_id_++;
  sets_.push_back(std::move(set));
  changed();
  return sets_.back().id;
}

bool Scattered::remove(int id) {
  const auto found = std::find_if(sets_.begin(), sets_.end(), [id](const ScatterSet& set) { return set.id == id; });
  if (found == sets_.end()) return false;
  sets_.erase(found);
  changed();
  return true;
}

void Scattered::clear() {
  sets_.clear();
  changed();
}

std::size_t Scattered::copies() const {
  std::size_t total = 0;
  for (const ScatterSet& set : sets_) total += set.places.size();
  return total;
}

std::size_t Scattered::records() const {
  std::size_t total = 0;
  for (const ScatterSet& set : sets_) total += set.places.size() * (set.lods.size() + 1);
  return total;
}

void Scattered::changed() {
  // For the whole process, not one scene (see version()).
  static std::atomic<std::uint64_t> last{0};
  version_ = ++last;
}

}  // namespace redgem
