#include "scene/river_field.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

#include "scene/flow_path.hpp"

namespace redgem {
namespace {

// A texel is this share of the river's mean width, within these sizes (meters): a rock a meter
// across is several texels, and a wide river is still only a few dozen across.
constexpr float kTexelShare = 1.0f / 32.0f;
constexpr float kFinestTexel = 0.12f;
constexpr float kCoarsestTexel = 0.6f;
// The stream function is relaxed this many sweeps for each texel across (within these bounds), each
// sweep overshooting by this much (successive over-relaxation: far fewer sweeps than plain averaging).
constexpr int kSweepsPerColumn = 4;
constexpr int kLeastSweeps = 80;
constexpr int kMostSweeps = 400;
constexpr float kOverRelax = 1.8f;
// A stone of fewer texels than this, standing on its own, is run over: too small to part the water.
constexpr std::size_t kLeastRockTexels = 5;
// Foam: made within this many meters of rock, as much a second as the water's speed past it says (at
// kBreakSpeed, kRockFoam; at most kMostBreak times that), all of it where the water runs straight into
// the rock, kGlancing of it where it runs past (along a bank) and kLee of it where it runs away from
// the rock (the eddy behind it churns it white); and in white water, as much as keeps
// the share of it the river's whiteness says white (kMostWhite at the most) once it has gathered:
// kRapidsShare of the square of its whiteness (a little whiteness only flecks it, as foam only
// gathers once the water breaks well, and even rapids show dark water between their foam).
constexpr float kRockReach = 0.35f;
constexpr float kRockFoam = 1.5f;
constexpr float kGlancing = 0.05f;
constexpr float kLee = 0.6f;
constexpr float kBreakSpeed = 1.5f;  // m/s
constexpr float kMostBreak = 3.0f;
constexpr float kMostWhite = 0.95f;
constexpr float kRapidsShare = 0.5f;
// How long foam and churn last (seconds, to a third of what they were), and how much of each the
// water carries makes it all white or boiling (each fades in as 1 - e^-(amount * gain)).
constexpr float kFoamLife = 4.0f;
constexpr float kChurnLife = 1.0f;
constexpr float kFoamGain = 1.0f;
constexpr float kChurnGain = 2.0f;
constexpr float kChurnFromRock = 1.5f;  // of the foam rock makes, the churn it makes
// Foam is carried for this many of its lives before the field is kept (by then it has settled), in
// at most this many steps, each moving it at most a texel.
constexpr float kFoamSettle = 3.0f;
constexpr int kMostFoamSteps = 600;
constexpr float kCourant = 1.0f;
constexpr int kNeighbors = 4;
constexpr float kLeftStream = 0.0f;  // the stream function along the left bank and the right one
constexpr float kRightStream = 1.0f;
constexpr int kNoIsland = -1;
constexpr int kBothWays = 2;  // a reach out from a cell, either way

enum class Cell : std::uint8_t { Water, Rock, LeftBank, RightBank };

bool solid(Cell cell) { return cell != Cell::Water; }

// The river cut into texels: what each is, and each row's flow.
struct Grid {
  int columns = 0;
  int rows = 0;
  float texel = 1.0f;
  float step = 1.0f;
  float across_start = 0.0f;
  std::vector<Cell> cells;
  std::vector<float> discharge;  // per row: m/s times meters wide, what flows past
  std::vector<float> speed;      // per row: m/s
  std::vector<float> white;      // per row: 0 to 1
  std::vector<float> half_width;

  std::size_t index(int column, int row) const {
    return static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column);
  }
  float offset(int column) const { return across_start + (static_cast<float>(column) + kHalf) * texel; }
  bool water(int column, int row) const { return !solid(cells[index(column, row)]); }
};

float mean_path_width(const std::vector<FlowPoint>& path) {
  float total = 0.0f;
  for (const FlowPoint& point : path) total += point.width;
  return path.empty() ? 1.0f : total / static_cast<float>(path.size());
}

float widest(const std::vector<FlowSample>& samples) {
  float most = 0.0f;
  for (const FlowSample& sample : samples) most = std::max(most, sample.width);
  return most;
}

// The river taken every texel along, or at wider steps where it is too long for kMostFieldRows.
std::vector<FlowSample> field_samples(const RiverShape& river, float texel) {
  std::vector<FlowSample> samples = sample_flow_path(river.path, texel);
  if (samples.size() <= static_cast<std::size_t>(kMostFieldRows)) return samples;
  const float length = samples.back().distance;
  samples = sample_flow_path(river.path, length / static_cast<float>(kMostFieldRows - 1));
  samples.resize(std::min(samples.size(), static_cast<std::size_t>(kMostFieldRows)));  // (rounding)
  return samples;
}

// A row's water is at least as wide as half a texel either side of the middle column: a river
// narrower than a texel still runs between its banks, never one bank touching the other.
Cell cell_kind(const Grid& grid, const FlowSample& sample, int column, const SolidAt& solid_at) {
  const float offset = grid.offset(column);
  const float half = std::max(sample.width * kHalf, grid.texel * kHalf);
  if (offset < -half) return Cell::LeftBank;
  if (offset > half) return Cell::RightBank;
  const bool rock = solid_at && solid_at(sample.point + sample.across * offset);
  return rock ? Cell::Rock : Cell::Water;
}

void add_row(Grid& grid, const RiverShape& river, const FlowSample& sample, const SolidAt& solid_at) {
  const FlowState flow = river_flow(river, sample, mean_path_width(river.path));
  grid.discharge.push_back(flow.speed * sample.width);
  grid.speed.push_back(flow.speed);
  grid.white.push_back(std::clamp(flow.white, 0.0f, 1.0f));
  grid.half_width.push_back(sample.width * kHalf);
  for (int column = 0; column < grid.columns; ++column) grid.cells.push_back(cell_kind(grid, sample, column, solid_at));
}

// --- Rock the water runs on over, and rock that is bank -------------------------------------------
// Rock from bank to bank is ground over the water (the river runs under it, out of sight), not a
// dam; and a stone too small for the field to part the water round it would only foam in flecks:
// the water runs on over both. Rock joined to one bank is more of that bank (its ground reaching
// out where the river is drawn wider than its bed): the water runs along it as along a bank.

constexpr std::array<std::array<int, 2>, kNeighbors> kSides{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};

bool inside(const Grid& grid, int column, int row) {
  return column >= 0 && column < grid.columns && row >= 0 && row < grid.rows;
}

// The cells beside `cell` (not past the grid's edges).
std::vector<std::size_t> beside(const Grid& grid, std::size_t cell) {
  const int column = static_cast<int>(cell % static_cast<std::size_t>(grid.columns));
  const int row = static_cast<int>(cell / static_cast<std::size_t>(grid.columns));
  std::vector<std::size_t> cells;
  for (const auto& side : kSides) {
    if (inside(grid, column + side[0], row + side[1])) cells.push_back(grid.index(column + side[0], row + side[1]));
  }
  return cells;
}

// A run of rock joined side to side, and which banks it meets.
struct RockGroup {
  std::vector<std::size_t> cells;
  bool left = false;
  bool right = false;
};

void meet_rock(const Grid& grid, RockGroup& group, std::vector<bool>& seen, std::size_t next,
               std::vector<std::size_t>& open) {
  const Cell kind = grid.cells[next];
  group.left = group.left || kind == Cell::LeftBank;
  group.right = group.right || kind == Cell::RightBank;
  if (kind == Cell::Rock && !seen[next]) {
    seen[next] = true;
    open.push_back(next);
  }
}

RockGroup rock_group(const Grid& grid, std::vector<bool>& seen, std::size_t seed) {
  RockGroup group;
  std::vector<std::size_t> open{seed};
  seen[seed] = true;
  while (!open.empty()) {
    const std::size_t cell = open.back();
    open.pop_back();
    group.cells.push_back(cell);
    for (const std::size_t next : beside(grid, cell)) meet_rock(grid, group, seen, next, open);
  }
  return group;
}

bool crosses(const RockGroup& group) { return group.left && group.right; }
bool on_its_own(const RockGroup& group) { return !group.left && !group.right; }
bool too_small(const RockGroup& group) { return group.cells.size() < kLeastRockTexels; }
bool runs_over(const RockGroup& group) { return crosses(group) || too_small(group); }

// What a group of rock is taken as: water run over, the bank it is joined to, or rock.
Cell taken_as(const RockGroup& group) {
  if (runs_over(group)) return Cell::Water;
  if (on_its_own(group)) return Cell::Rock;
  return group.left ? Cell::LeftBank : Cell::RightBank;
}

void sort_rock(Grid& grid) {
  std::vector<bool> seen(grid.cells.size(), false);
  for (std::size_t cell = 0; cell < grid.cells.size(); ++cell) {
    if (grid.cells[cell] != Cell::Rock || seen[cell]) continue;
    const RockGroup group = rock_group(grid, seen, cell);
    const Cell kind = taken_as(group);
    for (const std::size_t rock : group.cells) grid.cells[rock] = kind;
  }
}

Grid make_grid(const RiverShape& river, const SolidAt& solid_at) {
  Grid grid;
  const float texel = std::clamp(mean_path_width(river.path) * kTexelShare, kFinestTexel, kCoarsestTexel);
  const std::vector<FlowSample> samples = field_samples(river, texel);
  const float span = widest(samples) + kTwo * kRiverSkirtOut;
  grid.columns = std::clamp(static_cast<int>(std::ceil(span / texel)), 1, kMostFieldColumns);
  grid.rows = static_cast<int>(samples.size());
  grid.texel = span / static_cast<float>(grid.columns);
  grid.step = samples.size() > 1 ? samples.back().distance / static_cast<float>(samples.size() - 1) : texel;
  grid.across_start = -span * kHalf;
  for (const FlowSample& sample : samples) add_row(grid, river, sample, solid_at);
  sort_rock(grid);
  return grid;
}

// --- The stream function -------------------------------------------------------------------------
// It is 0 along the left bank and 1 along the right one; the water runs along its lines, as fast as
// they are close together. Rock joined to a bank takes the bank's value; a rock on its own takes the
// mean of the water round it, so the water parts round it both ways.

struct Island {
  std::vector<std::size_t> cells;
  std::vector<std::size_t> shore;  // the water next to it
  bool fixed = false;
  float value = 0.0f;
};

// Notes what a cell of an island is (a bank fixes the island's value) and where it may grow.
void note_cell(const Grid& grid, Island& island, std::size_t cell) {
  island.cells.push_back(cell);
  const Cell kind = grid.cells[cell];
  if (kind == Cell::LeftBank || kind == Cell::RightBank) {
    island.value = kind == Cell::LeftBank ? kLeftStream : kRightStream;
    island.fixed = true;
  }
}

// A cell beside an island's: water is its shore, solid not labelled yet is more of it, to grow from.
void meet_cell(const Grid& grid, Island& island, std::vector<int>& labels, std::size_t next, int label,
               std::vector<std::size_t>& open) {
  if (!solid(grid.cells[next])) {
    island.shore.push_back(next);
  } else if (labels[next] == kNoIsland) {
    labels[next] = label;
    open.push_back(next);
  }
}

// The solid cells joined to `seed`, labelled `label`, and the water round them.
Island grow_island(const Grid& grid, std::vector<int>& labels, std::size_t seed, int label) {
  Island island;
  std::vector<std::size_t> open{seed};
  labels[seed] = label;
  while (!open.empty()) {
    const std::size_t cell = open.back();
    open.pop_back();
    note_cell(grid, island, cell);
    for (const std::size_t next : beside(grid, cell)) meet_cell(grid, island, labels, next, label, open);
  }
  return island;
}

std::vector<Island> find_islands(const Grid& grid) {
  std::vector<Island> islands;
  std::vector<int> labels(grid.cells.size(), kNoIsland);
  for (std::size_t cell = 0; cell < grid.cells.size(); ++cell) {
    if (solid(grid.cells[cell]) && labels[cell] == kNoIsland)
      islands.push_back(grow_island(grid, labels, cell, static_cast<int>(islands.size())));
  }
  return islands;
}

// The stream function of the river's even flow: its share of the width from the left bank.
std::vector<float> even_stream(const Grid& grid) {
  std::vector<float> stream(grid.cells.size());
  for (int row = 0; row < grid.rows; ++row) {
    const float half = std::max(grid.half_width[static_cast<std::size_t>(row)], kEpsilon);
    for (int column = 0; column < grid.columns; ++column)
      stream[grid.index(column, row)] = std::clamp((grid.offset(column) + half) / (kTwo * half), 0.0f, 1.0f);
  }
  return stream;
}

std::size_t clamped(const Grid& grid, int column, int row) {
  return grid.index(std::clamp(column, 0, grid.columns - 1), std::clamp(row, 0, grid.rows - 1));
}

// The stream function a water cell takes from its four neighbors (texels as wide as they are long
// or not).
float relaxed(const Grid& grid, const std::vector<float>& stream, int column, int row) {
  const float across = 1.0f / (grid.texel * grid.texel);
  const float along = 1.0f / (grid.step * grid.step);
  const float sides = stream[clamped(grid, column - 1, row)] + stream[clamped(grid, column + 1, row)];
  const float ends = stream[clamped(grid, column, row - 1)] + stream[clamped(grid, column, row + 1)];
  return (sides * across + ends * along) / (kTwo * (across + along));
}

// One sweep over the water (not its first row nor its last: the even flow comes in and goes out).
void sweep(const Grid& grid, std::vector<float>& stream) {
  for (int row = 1; row + 1 < grid.rows; ++row) {
    for (int column = 0; column < grid.columns; ++column) {
      if (!grid.water(column, row)) continue;
      float& here = stream[grid.index(column, row)];
      here += kOverRelax * (relaxed(grid, stream, column, row) - here);
    }
  }
}

// Each rock on its own takes the mean of the water round it; rock joined to a bank, the bank's.
float shore_mean(const Island& island, const std::vector<float>& stream) {
  float sum = 0.0f;
  for (const std::size_t cell : island.shore) sum += stream[cell];
  return sum / static_cast<float>(island.shore.size());
}

bool floats_free(const Island& island) { return !island.fixed && !island.shore.empty(); }

void settle_islands(std::vector<Island>& islands, std::vector<float>& stream) {
  for (Island& island : islands) {
    if (floats_free(island)) island.value = shore_mean(island, stream);
    for (const std::size_t cell : island.cells) stream[cell] = island.value;
  }
}

std::vector<float> stream_function(const Grid& grid) {
  std::vector<float> stream = even_stream(grid);
  std::vector<Island> islands = find_islands(grid);
  const int sweeps = std::clamp(grid.columns * kSweepsPerColumn, kLeastSweeps, kMostSweeps);
  for (int i = 0; i < sweeps; ++i) {
    settle_islands(islands, stream);
    sweep(grid, stream);
  }
  settle_islands(islands, stream);
  return stream;
}

// How much the stream function changes a meter across and along at a cell (one-sided at the edges).
float stream_across(const Grid& grid, const std::vector<float>& stream, int column, int row) {
  const int left = std::max(column - 1, 0);
  const int right = std::min(column + 1, grid.columns - 1);
  const float span = static_cast<float>(std::max(right - left, 1)) * grid.texel;
  return (stream[grid.index(right, row)] - stream[grid.index(left, row)]) / span;
}
float stream_along(const Grid& grid, const std::vector<float>& stream, int column, int row) {
  const int before = std::max(row - 1, 0);
  const int after = std::min(row + 1, grid.rows - 1);
  const float span = static_cast<float>(std::max(after - before, 1)) * grid.step;
  return (stream[grid.index(column, after)] - stream[grid.index(column, before)]) / span;
}

// The velocity of a water cell: along the stream function's lines, as fast as they are close (at
// most kMostFlowSpeed).
FlowFieldTexel velocity_at(const Grid& grid, const std::vector<float>& stream, int column, int row) {
  const float discharge = grid.discharge[static_cast<std::size_t>(row)];
  const float across = -discharge * stream_along(grid, stream, column, row);
  const float along = discharge * stream_across(grid, stream, column, row);
  const float slowed = std::min(1.0f, kMostFlowSpeed / std::max(std::hypot(across, along), kEpsilon));
  return {across * slowed, along * slowed, 0.0f, 0.0f};
}

std::vector<FlowFieldTexel> velocities(const Grid& grid) {
  const std::vector<float> stream = stream_function(grid);
  std::vector<FlowFieldTexel> texels(grid.cells.size());
  for (int row = 0; row < grid.rows; ++row) {
    for (int column = 0; column < grid.columns; ++column) {
      if (grid.water(column, row)) texels[grid.index(column, row)] = velocity_at(grid, stream, column, row);
    }
  }
  return texels;
}

// --- Foam -----------------------------------------------------------------------------------------

// How close rock standing in the water is round a water cell (0 none within kRockReach, 1 all round
// it) and which way (meters, toward it, weighted to the nearest); and how close bank is.
struct RockNear {
  float share = 0.0f;
  float across = 0.0f;
  float along = 0.0f;
  float bank = 0.0f;
};

Cell cell_at(const Grid& grid, int column, int row) {
  return inside(grid, column, row) ? grid.cells[grid.index(column, row)] : Cell::Water;
}

// Adds what is `columns` and `rows` texels from a water cell to `near`.
void add_rock(const Grid& grid, RockNear& near, int columns, int rows, Cell kind) {
  if (kind != Cell::Rock) {
    near.bank += solid(kind) ? 1.0f : 0.0f;
    return;
  }
  const float across = static_cast<float>(columns) * grid.texel;
  const float along = static_cast<float>(rows) * grid.step;
  const float weight = 1.0f / std::max(across * across + along * along, kEpsilon);
  near = {near.share + 1.0f, near.across + across * weight, near.along + along * weight, near.bank};
}

RockNear rock_near(const Grid& grid, int column, int row) {
  const int reach_across = std::max(1, static_cast<int>(std::lround(kRockReach / grid.texel)));
  const int reach_along = std::max(1, static_cast<int>(std::lround(kRockReach / grid.step)));
  RockNear near;
  for (int r = -reach_along; r <= reach_along; ++r) {
    for (int c = -reach_across; c <= reach_across; ++c) {
      add_rock(grid, near, c, r, cell_at(grid, column + c, row + r));
    }
  }
  const auto window = static_cast<float>((kBothWays * reach_across + 1) * (kBothWays * reach_along + 1));
  near.share /= window;
  near.bank /= window;
  return near;
}

// How straight the water runs into the rock near it: 1 head on, 0 past it, -1 straight away.
float impact(const RockNear& near, const FlowFieldTexel& velocity) {
  const float toward = std::hypot(near.across, near.along);
  const float speed = std::hypot(velocity.across, velocity.along);
  if (toward <= kEpsilon || speed <= kEpsilon) return 0.0f;
  return (near.across * velocity.across + near.along * velocity.along) / (toward * speed);
}

// The foam a second white water makes: as much as fades in a second of what keeps it as white as
// it shows.
float rapids_foam(float white) {
  const float shown = std::min(white * white * kRapidsShare, kMostWhite);
  return -std::log(1.0f - shown) / (kFoamGain * kFoamLife);
}

// How much of kRockFoam rock or bank this near makes.
float nearness(float share) { return std::min(share * kTwo, 1.0f); }

// The foam (and churn) a second a water cell makes: where it breaks on rock, glances along a bank,
// and in white water.
std::pair<float, float> foam_made(const Grid& grid, const std::vector<FlowFieldTexel>& flow, int column, int row) {
  const std::size_t r = static_cast<std::size_t>(row);
  const float rapids = rapids_foam(grid.white[r]);
  const RockNear near = rock_near(grid, column, row);
  const float pace = std::min(grid.speed[r] / kBreakSpeed, kMostBreak);
  const float into = impact(near, flow[grid.index(column, row)]);
  const float breaks = kGlancing + (1.0f - kGlancing) * std::max(into, 0.0f) + kLee * std::max(-into, 0.0f);
  const float rock = kRockFoam * pace * (nearness(near.share) * breaks + nearness(near.bank) * kGlancing);
  return {rapids + rock, rapids + rock * kChurnFromRock};
}

// Where a water cell's water was a moment `dt` ago, as the four texels round there and how much of
// each (the solid ones none: the rest share it).
struct Upstream {
  std::array<std::size_t, kNeighbors> cells{};
  std::array<float, kNeighbors> weights{};
};

// The solid texels of `up` get none of it: the rest share it all (none when all are solid).
void leave_out_solid(const Grid& grid, Upstream& up) {
  float total = 0.0f;
  for (std::size_t i = 0; i < up.cells.size(); ++i) {
    if (solid(grid.cells[up.cells[i]])) up.weights[i] = 0.0f;
    total += up.weights[i];
  }
  for (float& weight : up.weights) weight = total > kEpsilon ? weight / total : 0.0f;
}

Upstream upstream_of(const Grid& grid, const FlowFieldTexel& velocity, int column, int row, float dt) {
  const float c = std::clamp(static_cast<float>(column) - velocity.across * dt / grid.texel, 0.0f,
                             static_cast<float>(grid.columns - 1));
  const float r =
      std::clamp(static_cast<float>(row) - velocity.along * dt / grid.step, 0.0f, static_cast<float>(grid.rows - 1));
  const int c0 = static_cast<int>(c);
  const int r0 = static_cast<int>(r);
  const float fc = c - static_cast<float>(c0);
  const float fr = r - static_cast<float>(r0);
  Upstream up;
  up.cells = {clamped(grid, c0, r0), clamped(grid, c0 + 1, r0), clamped(grid, c0, r0 + 1),
              clamped(grid, c0 + 1, r0 + 1)};
  up.weights = {(1.0f - fc) * (1.0f - fr), fc * (1.0f - fr), (1.0f - fc) * fr, fc * fr};
  leave_out_solid(grid, up);
  return up;
}

// What foam needs to be carried along: each water cell, where its water comes from and what it makes.
struct Carrier {
  std::size_t cell = 0;
  Upstream from;
  float foam = 0.0f;
  float churn = 0.0f;
};

float fastest(const Grid& grid, const std::vector<FlowFieldTexel>& flow) {
  float most = kEpsilon;
  for (const FlowFieldTexel& texel : flow)
    most = std::max({most, std::fabs(texel.across) / grid.texel, std::fabs(texel.along) / grid.step});
  return most;  // texels a second
}

std::vector<Carrier> carriers(const Grid& grid, const std::vector<FlowFieldTexel>& flow, float dt) {
  std::vector<Carrier> all;
  for (int row = 0; row < grid.rows; ++row) {
    for (int column = 0; column < grid.columns; ++column) {
      if (!grid.water(column, row)) continue;
      const std::size_t cell = grid.index(column, row);
      const auto [foam, churn] = foam_made(grid, flow, column, row);
      all.push_back({cell, upstream_of(grid, flow[cell], column, row, dt), foam * dt, churn * dt});
    }
  }
  return all;
}

float carried(const std::vector<float>& amounts, const Upstream& from) {
  float sum = 0.0f;
  for (std::size_t i = 0; i < from.cells.size(); ++i) sum += amounts[from.cells[i]] * from.weights[i];
  return sum;
}

// How much foam and churn each texel carries.
struct Amounts {
  std::vector<float> foam;
  std::vector<float> churn;
};

// One step: each water cell takes what was upstream of it, fading, and adds what it makes.
void carry(const std::vector<Carrier>& all, Amounts& amounts, float foam_kept, float churn_kept) {
  Amounts next = amounts;
  for (const Carrier& carrier : all) {
    next.foam[carrier.cell] = carried(amounts.foam, carrier.from) * foam_kept + carrier.foam;
    next.churn[carrier.cell] = carried(amounts.churn, carrier.from) * churn_kept + carrier.churn;
  }
  amounts = std::move(next);
}

// Solid texels next to water take the most foam and churn of the water beside them, and its mean
// velocity, so reading the field between texels neither fades foam out where it meets rock nor
// stops the water short of it.
void spread_into_cell(const Grid& grid, std::vector<FlowFieldTexel>& texels, std::size_t cell) {
  FlowFieldTexel& here = texels[cell];
  float waters = 0.0f;
  for (const std::size_t next : beside(grid, cell)) {
    if (solid(grid.cells[next])) continue;
    here = {here.across + texels[next].across, here.along + texels[next].along, std::max(here.foam, texels[next].foam),
            std::max(here.churn, texels[next].churn)};
    waters += 1.0f;
  }
  if (waters > 0.0f) here = {here.across / waters, here.along / waters, here.foam, here.churn};
}

void spread_into_rock(const Grid& grid, std::vector<FlowFieldTexel>& texels) {
  for (std::size_t cell = 0; cell < grid.cells.size(); ++cell) {
    if (solid(grid.cells[cell])) spread_into_cell(grid, texels, cell);
  }
}

void add_foam(const Grid& grid, std::vector<FlowFieldTexel>& texels) {
  const float dt = std::max(kCourant / fastest(grid, texels), kFoamSettle * kFoamLife / kMostFoamSteps);
  const int steps = static_cast<int>(std::ceil(kFoamSettle * kFoamLife / dt));
  const std::vector<Carrier> all = carriers(grid, texels, dt);
  Amounts amounts{std::vector<float>(texels.size()), std::vector<float>(texels.size())};
  for (int i = 0; i < steps; ++i) carry(all, amounts, std::exp(-dt / kFoamLife), std::exp(-dt / kChurnLife));
  for (std::size_t cell = 0; cell < texels.size(); ++cell) {
    texels[cell].foam = 1.0f - std::exp(-amounts.foam[cell] * kFoamGain);
    texels[cell].churn = 1.0f - std::exp(-amounts.churn[cell] * kChurnGain);
  }
  spread_into_rock(grid, texels);
}

}  // namespace

const FlowFieldTexel& FlowField::at(int column, int row) const {
  const int c = std::clamp(column, 0, columns - 1);
  const int r = std::clamp(row, 0, rows - 1);
  return texels[static_cast<std::size_t>(r) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(c)];
}

const FlowFieldTexel& FlowField::near(float across, float along) const {
  const auto column = static_cast<int>(std::floor((across - across_start) / texel));
  return at(column, static_cast<int>(std::lround(along / step)));
}

FlowField river_field(const RiverShape& river, const SolidAt& solid_at) {
  const Grid grid = make_grid(river, solid_at);
  FlowField field{grid.columns, grid.rows, grid.texel, grid.step, grid.across_start, velocities(grid)};
  if (grid.rows > 0) add_foam(grid, field.texels);
  return field;
}

}  // namespace redgem
