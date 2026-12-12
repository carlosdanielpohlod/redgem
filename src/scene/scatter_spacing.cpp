#include "scene/scatter_spacing.hpp"

#include <algorithm>
#include <cmath>

#include "scene/dice.hpp"

namespace redgem {
namespace {

// A cell's key: its column in the high half, its row in the low.
constexpr int kColumnShift = 32;
constexpr std::uint64_t kRowBits = 0xFFFFFFFFULL;
// Cells are as wide as the spacing, so a copy too near is in the cell of the spot or one beside it.
constexpr std::int64_t kReach = 1;
// What spreads columns and rows of the clumps' grid over the seeds of their random heights.
constexpr std::uint64_t kColumnMix = 0x9E3779B97F4A7C15ULL;
constexpr std::uint64_t kRowMix = 0xC2B2AE3D27D4EB4FULL;
constexpr float kThree = 3.0f;
// Of the noise's range (0 to 1), how much a patch's edge takes to thin out from full to nothing.
constexpr float kSoftEdge = 0.1f;
// How many cells (or squares of the clumps' grid) out from the origin are told apart: farther
// ones share the outermost, which a 64-bit cell number holds safely.
constexpr float kMostCells = 1073741824.0f;  // 2^30

float bounded(float cells) { return std::clamp(cells, -kMostCells, kMostCells); }

std::uint64_t cell_key(std::int64_t column, std::int64_t row) {
  return (static_cast<std::uint64_t>(column) << kColumnShift) ^ (static_cast<std::uint64_t>(row) & kRowBits);
}

// A random height, 0 to 1, at a corner of the clumps' grid.
float corner_height(std::uint32_t seed, std::int64_t column, std::int64_t row) {
  const std::uint64_t mixed =
      seed ^ (static_cast<std::uint64_t>(column) * kColumnMix) ^ (static_cast<std::uint64_t>(row) * kRowMix);
  return Dice(mixed).next();
}

// 0 to 1 eased at both ends, so the noise has no creases along its grid.
float eased(float t) { return t * t * (kThree - kTwo * t); }

float mix(float a, float b, float t) { return a + (b - a) * t; }

// Noise over the ground, 0 to 1, changing smoothly over one unit: the heights at the corners of
// the grid's square (x, z) is in, blended.
float value_noise(std::uint32_t seed, float wide_x, float wide_z) {
  const float x = bounded(wide_x);
  const float z = bounded(wide_z);
  const float left = std::floor(x);
  const float near = std::floor(z);
  const auto column = static_cast<std::int64_t>(left);
  const auto row = static_cast<std::int64_t>(near);
  const float across = eased(x - left);
  const float front = mix(corner_height(seed, column, row), corner_height(seed, column + 1, row), across);
  const float back = mix(corner_height(seed, column, row + 1), corner_height(seed, column + 1, row + 1), across);
  return mix(front, back, eased(z - near));
}

}  // namespace

float clump_chance(const ScatterClumps& clumps, std::uint32_t seed, float x, float z) {
  const float noise = value_noise(seed, x / clumps.size, z / clumps.size);
  return std::clamp((clumps.share - noise) / kSoftEdge + kHalf, 0.0f, 1.0f);
}

ScatterClearance::ScatterClearance(float spacing, const std::vector<Vec3>& standing) : spacing_(spacing) {
  for (const Vec3& point : standing) take(point);
}

bool ScatterClearance::room_at(float x, float z) const {
  if (!keeps_room()) return true;
  const std::int64_t column = cell_of(x);
  const std::int64_t row = cell_of(z);
  for (std::int64_t across = -kReach; across <= kReach; ++across) {
    for (std::int64_t down = -kReach; down <= kReach; ++down) {
      if (!clear_in(column + across, row + down, {x, z})) return false;
    }
  }
  return true;
}

void ScatterClearance::take(Vec3 point) {
  if (!keeps_room()) return;
  cells_[cell_key(cell_of(point.x), cell_of(point.z))].push_back({point.x, point.z});
}

std::int64_t ScatterClearance::cell_of(float along) const {
  return static_cast<std::int64_t>(std::floor(bounded(along / spacing_)));
}

bool ScatterClearance::clear_in(std::int64_t column, std::int64_t row, Spot spot) const {
  const auto found = cells_.find(cell_key(column, row));
  if (found == cells_.end()) return true;
  return std::none_of(found->second.begin(), found->second.end(),
                      [&](const Spot& other) { return std::hypot(other.x - spot.x, other.z - spot.z) < spacing_; });
}

}  // namespace redgem
