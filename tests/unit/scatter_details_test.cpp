#include "render/scatter_details.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

#include "render/instance_batches.hpp"
#include "render/level_span.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr int kBase = 0;
constexpr int kMid = 1;
constexpr int kBaseHalf = 2;
constexpr int kBaseQuarter = 3;
constexpr int kMidHalf = 4;
constexpr float kTan = 0.5f;     // of half the view's field of view
constexpr float kRadius = 1.0f;  // of the meshes' bounding spheres
constexpr float kFade = 2.0f;
constexpr float kMidFrom = 40.0f;
constexpr float kEnd = 100.0f;

// A detail drawn from `meters` away (for copies of scale 1).
ScatterDetail at(int mesh, float meters) { return {mesh, kRadius / (meters * kTan), kRadius}; }

// The same, made as the game loaded.
ScatterDetail made_at(int mesh, float meters) {
  ScatterDetail detail = at(mesh, meters);
  detail.made = true;
  return detail;
}

ScatterSet grass(std::vector<ScatterDetail> base, std::vector<ScatterDetail> mid) {
  ScatterSet set;
  set.mesh = kBase;
  set.details = std::move(base);
  set.lods = {{kMid, kMidFrom, std::move(mid)}};
  set.fade = kFade;
  set.visible_to = kEnd;
  return set;
}

// Whether two points are the same, axis by axis.
bool same(Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

}  // namespace

TEST_CASE("a detail's distance is where a copy shows it at its size on screen") {
  const ScatterDetail detail = at(kBaseHalf, 10.0f);
  CHECK(detail_distance(detail, 1.0f, kTan) == doctest::Approx(10.0f));
  CHECK(detail_distance(detail, 2.0f, kTan) == doctest::Approx(20.0f));  // a copy twice as big
  CHECK(std::isinf(detail_distance({kBaseHalf, 0.0f, kRadius}, 1.0f, kTan)));
}

TEST_CASE("a set without details is drawn with its own levels alone") {
  const std::vector<DrawnLevel> levels = drawn_levels(grass({}, {}), 1.0f, kTan);
  REQUIRE(levels.size() == 2);
  CHECK(levels[0].mesh == kBase);
  CHECK(levels[0].span.from == 0.0f);
  CHECK(levels[0].span.to == kMidFrom + kFade);
  CHECK_FALSE(levels[0].span.switch_in);
  CHECK(levels[0].span.switch_out);
  CHECK(levels[1].mesh == kMid);
  CHECK(levels[1].span.from == kMidFrom);
  CHECK(levels[1].span.to == kEnd);
  CHECK(levels[1].span.switch_in);
  CHECK_FALSE(levels[1].span.switch_out);  // the set's own end stays put
  CHECK_FALSE(levels[1].made);
}

TEST_CASE("made levels fill each own level's stretch from where their error is small enough") {
  const ScatterSet set = grass({at(kBaseHalf, 10.0f), at(kBaseQuarter, 25.0f)}, {at(kMidHalf, 60.0f)});
  const std::vector<DrawnLevel> levels = drawn_levels(set, 1.0f, kTan);
  REQUIRE(levels.size() == 5);
  const int meshes[] = {kBase, kBaseHalf, kBaseQuarter, kMid, kMidHalf};
  const float starts[] = {0.0f, 10.0f, 25.0f, kMidFrom, 60.0f};
  const std::size_t sources[] = {0, 0, 0, 1, 1};
  for (std::size_t level = 0; level < levels.size(); ++level) {
    CHECK(levels[level].mesh == meshes[level]);
    CHECK(levels[level].span.from == doctest::Approx(starts[level]));
    CHECK(levels[level].source == sources[level]);
    CHECK(levels[level].made == (meshes[level] != kBase && meshes[level] != kMid));
  }
  CHECK(levels[1].span.to == doctest::Approx(25.0f + kFade));  // overlapping the next over the fade
  CHECK(levels.back().span.to == kEnd);
}

TEST_CASE("a made level never crosses into the next own level, nor starts before its own level shows") {
  // The base's lightest detail would be good from 39 m: it could not finish fading in before 40.
  const ScatterSet set = grass({at(kBaseHalf, 0.5f), at(kBaseQuarter, 39.0f)}, {});
  const std::vector<DrawnLevel> levels = drawn_levels(set, 1.0f, kTan);
  REQUIRE(levels.size() == 3);
  CHECK(levels[1].mesh == kBaseHalf);
  CHECK(levels[1].span.from == doctest::Approx(kFade));  // the base is drawn for a fade at least
  CHECK(levels[2].mesh == kMid);
}

TEST_CASE("a lighter level good where the one before starts takes its place") {
  const ScatterSet set = grass({at(kBaseHalf, 10.0f), at(kBaseQuarter, 9.0f)}, {});
  const std::vector<DrawnLevel> levels = drawn_levels(set, 1.0f, kTan);
  REQUIRE(levels.size() == 3);
  CHECK(levels[1].mesh == kBaseQuarter);
  CHECK(levels[1].span.from == doctest::Approx(10.0f));
}

TEST_CASE("the largest copy places the levels") {
  ScatterSet set = grass({}, {});
  CHECK(largest_scale(set) == 1.0f);
  set.places = {Transform{{}, {}, Vec3::one()}, Transform{{}, {}, Vec3{1.0f, 3.0f, 1.0f}}};
  CHECK(largest_scale(set) == 3.0f);
}

TEST_CASE("a pass's level scale moves switch ends and leaves the set's own ends") {
  const LevelSpan span{10.0f, 40.0f, true, false};
  constexpr float kBias = 2.0f;
  const LevelSpan coarser = scaled(span, kBias);
  CHECK(coarser.from == doctest::Approx(10.0f / kBias));
  CHECK(coarser.to == 40.0f);
  CHECK(said_from(span) == -10.0f);
  CHECK(said_to(span) == 40.0f);
  const LevelSpan wide = widened(span, 15.0f);
  CHECK(wide.from == 0.0f);
  CHECK(wide.to == 55.0f);
}

TEST_CASE("copies drawn over other distances than their records' go in batches of their own") {
  constexpr int kGrass = 3;
  constexpr int kMade = 0;
  InstanceBatches batches;
  batches.start();
  batches.add_run(kGrass, 0, 2);
  batches.add_run(kGrass, 2, 2, kMade);
  batches.add_scattered(kGrass, 4, kMade);
  batches.add_run(kGrass, 5, 1);
  REQUIRE(batches.batches().size() == 3);
  CHECK(batches.batches()[0].range == kOwnRange);
  CHECK(batches.batches()[1].range == kMade);
  CHECK(batches.batches()[1].count == 3);
  CHECK(batches.batches()[2].range == kOwnRange);
}

TEST_CASE("a shipped level that cuts too little gives way to the levels made for the one before") {
  constexpr int kFar = 5;
  // Triangles by mesh: base, mid, base's half, base's quarter, mid's half, far.
  const std::vector<std::size_t> triangles{6489, 4882, 3244, 649, 2441, 3588};
  ScatterSet set = grass({at(kBaseHalf, 10.0f), at(kBaseQuarter, 25.0f)}, {at(kMidHalf, 60.0f)});
  set.lods.push_back({kFar, kEnd - kFade * 2.0f, {}});
  CHECK(weak_level(4882, 6489));
  CHECK_FALSE(weak_level(649, 6489));
  // The mid level keeps 75% of the base, the far one 73% of the mid: the base's quarter is lighter
  // than both, so it is drawn on to the set's end.
  CHECK(strong_levels(set, triangles).lods.empty());
}

TEST_CASE("a shipped level is kept where it cuts enough, or where nothing made is lighter") {
  constexpr int kCards = 5;
  const std::vector<std::size_t> triangles{6489, 4882, 3244, 649, 2441, 120};
  ScatterSet set = grass({at(kBaseHalf, 10.0f), at(kBaseQuarter, 25.0f)}, {});
  set.lods.push_back({kCards, kEnd - kFade * 2.0f, {}});
  const ScatterSet strong = strong_levels(set, triangles);
  REQUIRE(strong.lods.size() == 1);  // the mid gives way; the far cards cut enough
  CHECK(strong.lods.front().mesh == kCards);
  const ScatterSet bare = grass({}, {});  // the base got no levels made: its weak mid is all there is
  CHECK(strong_levels(bare, triangles).lods.size() == 1);
  CHECK(strong_levels(set, {}).lods.size() == 2);  // meshes not known: every level kept
}

TEST_CASE("levels drawn see-through are left out of a set's made levels") {
  const std::vector<bool> see_through{false, false, true, false, false};
  const ScatterSet set =
      opaque_details(grass({at(kBaseHalf, 10.0f), at(kBaseQuarter, 25.0f)}, {at(kMidHalf, 60.0f)}), see_through);
  REQUIRE(set.details.size() == 1);
  CHECK(set.details.front().mesh == kBaseQuarter);
  CHECK(set.lods.front().details.size() == 1);
}

TEST_CASE("levels made for the base fill the stretch of a shipped level that gave way") {
  const std::vector<std::size_t> triangles{6489, 4882, 3244, 649, 2441};
  const ScatterSet set = strong_levels(grass({at(kBaseHalf, 10.0f), at(kBaseQuarter, 60.0f)}, {}), triangles);
  const std::vector<DrawnLevel> levels = drawn_levels(set, 1.0f, kTan);
  REQUIRE(levels.size() == 3);
  CHECK(levels[2].mesh == kBaseQuarter);  // past where the mid began, at 40 m
  CHECK(levels[2].span.from == doctest::Approx(60.0f));
  CHECK(levels[2].span.to == kEnd);
}

TEST_CASE("a lower quality draws the levels made as the game loaded nearer, and saved ones where they were") {
  const ScatterSet set = grass({made_at(kBaseHalf, 10.0f), at(kBaseQuarter, 30.0f)}, {});
  constexpr float kHalfReach = 0.5f;
  const std::vector<DrawnLevel> levels = drawn_levels(set, 1.0f, kTan, kHalfReach);
  REQUIRE(levels.size() == 4);
  CHECK(levels[1].span.from == doctest::Approx(5.0f));
  CHECK(levels[2].span.from == doctest::Approx(30.0f));
  CHECK(drawn_levels(set, 1.0f, kTan)[1].span.from == doctest::Approx(10.0f));
}

TEST_CASE("a tree keeps its weak shipped levels: only small plants' give way") {
  const std::vector<std::size_t> triangles{6489, 4882, 3244, 649, 2441};
  ScatterSet tree = grass({at(kBaseHalf, 10.0f), at(kBaseQuarter, 25.0f)}, {});
  constexpr float kTreeScale = kMostPlantRadius * 2.0f;  // of the meshes' 1 m bounding spheres
  tree.places = {Transform{{}, {}, Vec3::one() * kTreeScale}};
  CHECK(strong_levels(tree, triangles).lods.size() == 1);
  tree.places = {Transform{}};
  CHECK(strong_levels(tree, triangles).lods.empty());
}

TEST_CASE("a set's own levels share cells that hold every one of their meshes") {
  constexpr Vec3 kBaseLow{-1.0f, 0.0f, -1.0f};
  constexpr Vec3 kBaseHigh{1.0f, 2.0f, 1.0f};
  constexpr Vec3 kMidLow{-3.0f, -1.0f, 0.0f};
  constexpr Vec3 kMidHigh{0.0f, 1.0f, 4.0f};
  Bounds base;
  base.include(kBaseLow);
  base.include(kBaseHigh);
  Bounds mid;
  mid.include(kMidLow);
  mid.include(kMidHigh);
  ScatterSet set = grass({}, {});
  set.lods.clear();
  const Bounds held = levels_bounds(set, {base, mid});
  CHECK(same(held.min, kBaseLow));
  CHECK(same(held.max, kBaseHigh));
  set.lods.push_back({kNoIndex, kMidFrom, {}});  // (a level of no mesh adds nothing)
  CHECK(same(levels_bounds(set, {base, mid}).max, kBaseHigh));
  set.lods.front().mesh = kMid;
  const Bounds both = levels_bounds(set, {base, mid});
  CHECK(same(both.min, Vec3{kMidLow.x, kMidLow.y, kBaseLow.z}));
  CHECK(same(both.max, Vec3{kBaseHigh.x, kBaseHigh.y, kMidHigh.z}));
  CHECK_FALSE(levels_bounds(set, {}).valid);
}
