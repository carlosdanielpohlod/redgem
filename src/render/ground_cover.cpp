#include "render/ground_cover.hpp"

#include <algorithm>
#include <cstddef>

namespace redgem::render_math {
namespace {

constexpr std::size_t kRed = 0;
constexpr std::size_t kGreen = 1;
constexpr std::size_t kBlue = 2;
constexpr std::size_t kCovered = 3;
constexpr std::size_t kFrom = 0;
constexpr std::size_t kTo = 1;

bool on_a_layer(const CoverShare& share) { return share.layer >= 0 && share.layer < kMaxTerrainLayers; }

// The weighted sums of every set on each layer, and each layer's range.
struct LayerSums {
  std::array<Vec3, kMaxTerrainLayers> color{};
  std::array<float, kMaxTerrainLayers> weight{};
  std::array<float, kMaxTerrainLayers> from{};
  std::array<float, kMaxTerrainLayers> to{};
};

void add(LayerSums& sums, const CoverShare& share) {
  const auto layer = static_cast<std::size_t>(share.layer);
  const bool first = sums.weight[layer] <= 0.0f;
  sums.color[layer] = sums.color[layer] + share.color * share.weight;
  sums.weight[layer] += share.weight;
  sums.from[layer] = first ? share.from : std::min(sums.from[layer], share.from);
  sums.to[layer] = first ? share.to : std::max(sums.to[layer], share.to);
}

void write_layer(GroundCover& cover, const LayerSums& sums, std::size_t layer) {
  if (sums.weight[layer] <= 0.0f) return;
  const Vec3 color = sums.color[layer] * (1.0f / sums.weight[layer]);
  float* at = &cover.colors[layer * kCoverNumbers];
  at[kRed] = color.x;
  at[kGreen] = color.y;
  at[kBlue] = color.z;
  at[kCovered] = kWholeCover;
  cover.ranges[layer * kRangeNumbers + kFrom] = sums.from[layer];
  cover.ranges[layer * kRangeNumbers + kTo] = sums.to[layer];
}

}  // namespace

GroundCover ground_cover(int node, const std::vector<CoverShare>& shares) {
  LayerSums sums;
  for (const CoverShare& share : shares) {
    if (on_a_layer(share) && share.weight > 0.0f) add(sums, share);
  }
  GroundCover cover;
  cover.node = node;
  for (std::size_t layer = 0; layer < kMaxTerrainLayers; ++layer) write_layer(cover, sums, layer);
  return cover;
}

float covered_ground(const ScatterSet& set, const Bounds& bounds) {
  const Vec3 size = bounds.max - bounds.min;
  float total = 0.0f;
  for (const Transform& place : set.places) total += size.x * place.scale.x * size.z * place.scale.z;
  return total;
}

CoverSource cover_source(const ScatterSet& set, int mesh, const Bounds& bounds) {
  CoverSource source;
  source.node = set.cover_node;
  source.mesh = mesh;
  source.share = {set.cover_layer, mean_tint(set), covered_ground(set, bounds), set.visible_to - set.fade,
                  set.visible_to};
  return source;
}

Vec3 mean_tint(const ScatterSet& set) {
  if (set.tints.empty()) return set.tint;
  Vec3 sum;
  for (const Vec3& tint : set.tints) sum = sum + tint;
  return hadamard(set.tint, sum * (1.0f / static_cast<float>(set.tints.size())));
}

}  // namespace redgem::render_math
