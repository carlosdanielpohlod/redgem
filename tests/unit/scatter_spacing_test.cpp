// Scatter.place's spacing:, apart_from: and clumps: as the scene works them out: copies that keep
// their distance from each other and from other sets, and copies that gather in patches.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include "scene/scatter.hpp"
#include "scene/scatter_spacing.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::kTolerance;

namespace {

constexpr std::size_t kTries = 2000;
constexpr std::uint32_t kSeed = 11;
constexpr std::uint32_t kOtherSeed = 12;
constexpr Vec3 kLow{-20.0f, 0.0f, -10.0f};
constexpr Vec3 kHigh{20.0f, 30.0f, 10.0f};
constexpr float kSpacing = 3.0f;  // meters: far more tries than a 40 by 20 m box has room for
constexpr float kClumpSize = 8.0f;
constexpr float kClumpShare = 0.3f;
constexpr float kCountCell = 4.0f;  // meters a side of the cells copies are counted in
// How much more unevenly clumped copies spread over those cells than copies spread anywhere: the
// spread of their counts against their mean, twice as large at least.
constexpr float kMoreUneven = 2.0f;

ScatterRequest request(std::uint32_t seed = kSeed) {
  ScatterRequest asked;
  asked.count = kTries;
  asked.low = kLow;
  asked.high = kHigh;
  asked.seed = seed;
  return asked;
}

ScatterRequest spaced(std::uint32_t seed = kSeed) {
  ScatterRequest asked = request(seed);
  asked.spacing = kSpacing;
  return asked;
}

ScatterRequest clumped(std::uint32_t seed = kSeed) {
  ScatterRequest asked = request(seed);
  asked.clumps = {kClumpSize, kClumpShare};
  return asked;
}

float ground_distance(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }

// The least distance on the ground between two copies, of one list or of the two.
float nearest_pair(const std::vector<Transform>& places) {
  float nearest = std::numeric_limits<float>::infinity();
  for (std::size_t i = 0; i < places.size(); ++i) {
    for (std::size_t j = i + 1; j < places.size(); ++j)
      nearest = std::min(nearest, ground_distance(places[i].position, places[j].position));
  }
  return nearest;
}

float nearest_between(const std::vector<Transform>& ones, const std::vector<Vec3>& others) {
  float nearest = std::numeric_limits<float>::infinity();
  for (const Transform& one : ones) {
    for (const Vec3& other : others) nearest = std::min(nearest, ground_distance(one.position, other));
  }
  return nearest;
}

std::vector<Vec3> positions_of(const std::vector<Transform>& places) {
  std::vector<Vec3> positions;
  positions.reserve(places.size());
  for (const Transform& place : places) positions.push_back(place.position);
  return positions;
}

bool same_places(const std::vector<Transform>& a, const std::vector<Transform>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!approx_equal(a[i].position, b[i].position, kTolerance)) return false;
  }
  return true;
}

// Whether every place of `some` is one of `all`, in the same order.
bool in_order_within(const std::vector<Transform>& some, const std::vector<Transform>& all) {
  std::size_t at = 0;
  for (const Transform& place : some) {
    while (at < all.size() && !approx_equal(all[at].position, place.position, kTolerance)) ++at;
    if (at == all.size()) return false;
    ++at;
  }
  return true;
}

// How many copies stand in each cell kCountCell meters a side of the box.
std::vector<float> counts_by_cell(const std::vector<Transform>& places) {
  const auto columns = static_cast<std::size_t>((kHigh.x - kLow.x) / kCountCell);
  const auto rows = static_cast<std::size_t>((kHigh.z - kLow.z) / kCountCell);
  std::vector<float> counts(columns * rows, 0.0f);
  for (const Transform& place : places) {
    const auto column = std::min(columns - 1, static_cast<std::size_t>((place.position.x - kLow.x) / kCountCell));
    const auto row = std::min(rows - 1, static_cast<std::size_t>((place.position.z - kLow.z) / kCountCell));
    counts[row * columns + column] += 1.0f;
  }
  return counts;
}

// How unevenly copies spread over the cells: the spread of their counts against their mean.
float unevenness(const std::vector<Transform>& places) {
  const std::vector<float> counts = counts_by_cell(places);
  float mean = 0.0f;
  for (const float count : counts) mean += count / static_cast<float>(counts.size());
  float variance = 0.0f;
  for (const float count : counts) variance += (count - mean) * (count - mean) / static_cast<float>(counts.size());
  return std::sqrt(variance) / mean;
}

constexpr int kField = 100;  // meters a side of the ground clumps' chances are sampled over, one a meter

constexpr float kSmallShare = 0.1f;
constexpr float kLargeShare = 0.7f;
constexpr float kShareSlack = 0.08f;  // how far from its share a field of a few dozen patches may be

// The share of a field's tries clumps keep: their mean chance over it.
float kept_share(const ScatterClumps& clumps) {
  const ClumpField field = clump_field(clumps, kSeed);
  float kept = 0.0f;
  for (int x = 0; x < kField; ++x) {
    for (int z = 0; z < kField; ++z) kept += clump_chance(field, static_cast<float>(x), static_cast<float>(z));
  }
  return kept / static_cast<float>(kField * kField);
}

struct ChanceRange {
  float least = 1.0f;
  float most = 0.0f;
};

// The least and the most chance a try is kept with, over a field of many patches.
ChanceRange chances_over_field(const ScatterClumps& clumps) {
  const ClumpField field = clump_field(clumps, kSeed);
  ChanceRange range;
  for (int x = 0; x < kField; ++x) {
    for (int z = 0; z < kField; ++z) {
      const float chance = clump_chance(field, static_cast<float>(x), static_cast<float>(z));
      range.least = std::min(range.least, chance);
      range.most = std::max(range.most, chance);
    }
  }
  return range;
}

}  // namespace

TEST_CASE("spaced copies never stand closer than the spacing, and a crowded box places fewer") {
  const std::vector<Transform> places = scatter_places(spaced(), {});
  CHECK(nearest_pair(places) >= kSpacing);
  CHECK(places.size() < kTries);
  CHECK_FALSE(places.empty());
}

TEST_CASE("spacing only leaves out tries: the copies kept are where they would have stood without it") {
  CHECK(in_order_within(scatter_places(spaced(), {}), scatter_places(request(), {})));
}

TEST_CASE("spaced copies keep the spacing from other sets' copies too") {
  const std::vector<Vec3> firs = positions_of(scatter_places(spaced(), {}));
  ScatterRequest birches = spaced(kOtherSeed);
  birches.apart_from = firs;
  const std::vector<Transform> placed = scatter_places(birches, {});
  CHECK(nearest_pair(placed) >= kSpacing);
  CHECK(nearest_between(placed, firs) >= kSpacing);
  CHECK(placed.size() < scatter_places(spaced(kOtherSeed), {}).size());
}

TEST_CASE("the same seed spaces and clumps copies the same, another seed otherwise") {
  CHECK(same_places(scatter_places(spaced(), {}), scatter_places(spaced(), {})));
  CHECK_FALSE(same_places(scatter_places(spaced(), {}), scatter_places(spaced(kOtherSeed), {})));
  CHECK(same_places(scatter_places(clumped(), {}), scatter_places(clumped(), {})));
  CHECK_FALSE(same_places(scatter_places(clumped(), {}), scatter_places(clumped(kOtherSeed), {})));
}

TEST_CASE("clumped copies gather in patches, leaving ground between them bare") {
  const std::vector<Transform> anywhere = scatter_places(request(), {});
  const std::vector<Transform> clumps = scatter_places(clumped(), {});
  CHECK(clumps.size() < anywhere.size());
  CHECK(unevenness(clumps) > kMoreUneven * unevenness(anywhere));
}

TEST_CASE("a clump's chance of keeping a try is full in its heart and none between patches") {
  const ChanceRange range = chances_over_field({kClumpSize, kClumpShare});
  CHECK(range.least == 0.0f);
  CHECK(range.most == 1.0f);
}

TEST_CASE("clumps covering the whole box keep every try") {
  CHECK(chances_over_field({kClumpSize, 1.0f}).least == 1.0f);
}

TEST_CASE("clumps cover about their share of the ground") {
  for (const float share : {kSmallShare, kClumpShare, kLargeShare}) {
    CHECK_MESSAGE(std::abs(kept_share({kClumpSize, share}) - share) < kShareSlack, share);
  }
}
