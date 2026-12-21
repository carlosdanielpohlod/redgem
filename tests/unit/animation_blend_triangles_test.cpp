// Two-dimensional blends whose clips do not stand on a rectangular grid: the three clips of the
// triangle around the parameters, or the two of the nearest outer edge outside them.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <string>
#include <vector>

#include "net/animation_codec.hpp"
#include "scene/animation/animation_graph_player.hpp"

using namespace redgem;

namespace {
constexpr float kThird = 1.0f / 3.0f;
constexpr float kMidway = 0.5f;
constexpr float kFar = 10.0f;

// Idle in the middle, and walks forward, left and right round it (no grid: four points, no rows).
struct FreeStage {
  AnimationGraphDefinition graph;
  std::vector<AnimationDesc> clips;
  AnimationGraphPlayer player;
  std::string error;

  FreeStage() {
    for (const char* name : {"Idle", "Forward", "Left", "Right"}) clips.push_back({name, 1.0f, {}, {}});
    graph.initial = "Move";
    graph.parameters = {{"x", 0.0f}, {"y", 0.0f}};
    graph.states = {{"Move", "x", {{0, "Idle", 0}, {0, "Forward", 1}, {-1, "Left", 0}, {1, "Right", 0}}, true, 1, "y"}};
  }
  void use() { REQUIRE_MESSAGE(player.reset(graph, clips, error), error); }
  std::vector<AnimationGraphSample> at(float x, float y) {
    player.set("x", x);
    player.set("y", y);
    return player.frame().to;
  }
};

float weight_of(const std::vector<AnimationGraphSample>& samples, std::size_t clip) {
  float weight = 0.0f;
  for (const AnimationGraphSample& sample : samples) weight += sample.clip == clip ? sample.weight : 0.0f;
  return weight;
}

float total(const std::vector<AnimationGraphSample>& samples) {
  return std::accumulate(samples.begin(), samples.end(), 0.0f,
                         [](float sum, const AnimationGraphSample& sample) { return sum + sample.weight; });
}
}  // namespace

TEST_CASE("a two dimensional blend off a grid plays the clip whose point the parameters are on") {
  FreeStage stage;
  stage.use();
  const auto forward = stage.at(0.0f, 1.0f);
  REQUIRE(forward.size() == 1);
  CHECK(forward[0].clip == 1);
  CHECK(forward[0].weight == doctest::Approx(1.0f));
  CHECK(weight_of(stage.at(0.0f, 0.0f), 0) == doctest::Approx(1.0f));
}

TEST_CASE("inside a triangle of its points a two dimensional blend mixes the three by where it is") {
  FreeStage stage;
  stage.use();
  const auto samples = stage.at(kThird, kThird);  // the middle of Idle, Forward and Right
  REQUIRE(samples.size() == 3);
  CHECK(weight_of(samples, 0) == doctest::Approx(kThird));
  CHECK(weight_of(samples, 1) == doctest::Approx(kThird));
  CHECK(weight_of(samples, 3) == doctest::Approx(kThird));
  CHECK(total(samples) == doctest::Approx(1.0f));
}

TEST_CASE("outside its points a two dimensional blend mixes the two ends of the nearest outer edge") {
  FreeStage stage;
  stage.use();
  const auto samples = stage.at(kFar, kFar);  // straight out from the middle of the edge from Forward to Right
  REQUIRE(samples.size() == 2);
  CHECK(weight_of(samples, 1) == doctest::Approx(kMidway));
  CHECK(weight_of(samples, 3) == doctest::Approx(kMidway));
  const auto below = stage.at(-kMidway, -kFar);  // under the middle of the edge from Left to Idle
  CHECK(total(below) == doctest::Approx(1.0f));
  CHECK(weight_of(below, 0) == doctest::Approx(kMidway));
  CHECK(weight_of(below, 2) == doctest::Approx(kMidway));
}

TEST_CASE("a two dimensional blend off a grid changes smoothly as its parameters cross from one triangle to the next") {
  constexpr float kStep = 0.001f;
  FreeStage stage;
  stage.use();
  const auto left = stage.at(-kStep, kMidway);  // across the edge from Idle to Forward
  const auto right = stage.at(kStep, kMidway);
  for (std::size_t clip = 0; clip < stage.clips.size(); ++clip)
    CHECK(weight_of(left, clip) == doctest::Approx(weight_of(right, clip)).epsilon(kStep * 4));
}

TEST_CASE("a two dimensional blend of many points off a grid never sends more clips than the network carries") {
  FreeStage stage;
  auto& points = stage.graph.states[0].points;
  constexpr int kRing = 9;
  constexpr float kRingRadius = 2.0f;
  constexpr float kRingShift = 0.1f;  // (so that no ring point sits on a walk's)
  constexpr float kFullTurn = 6.2831853f;
  for (int i = 0; i < kRing; ++i) {
    const float turn = static_cast<float>(i) * kFullTurn / kRing;
    points.push_back({kRingRadius * std::cos(turn), "Idle", kRingRadius * std::sin(turn) + kRingShift});
  }
  stage.use();
  constexpr int kLooks = 17;      // each way, over the ring and past it
  constexpr float kReach = 3.0f;  // from the middle, each way
  for (int across = 0; across < kLooks; ++across) {
    for (int up = 0; up < kLooks; ++up) {
      const float x = -kReach + 2.0f * kReach * static_cast<float>(across) / (kLooks - 1);
      const float y = -kReach + 2.0f * kReach * static_cast<float>(up) / (kLooks - 1);
      const auto samples = stage.at(x, y);
      CHECK(samples.size() <= net::kMaxBlendClips);
      CHECK(total(samples) == doctest::Approx(1.0f));
    }
  }
}

TEST_CASE("three points make a two dimensional blend; points all on one line do not") {
  FreeStage stage;
  auto& points = stage.graph.states[0].points;
  points.pop_back();  // Idle, Forward, Left: a triangle
  stage.use();
  CHECK(total(stage.at(-kMidway, kMidway)) == doctest::Approx(1.0f));
  constexpr float kFurther = 2.0f;
  points = {{0, "Idle", 0}, {1, "Forward", 1}, {kFurther, "Left", kFurther}};
  CHECK_FALSE(stage.player.reset(stage.graph, stage.clips, stage.error));
}

namespace {
// Whether every spot of the box round the points is in exactly as much of one triangle as the
// weights say: they sum to 1 and use at most three clips, wherever the parameters are.
constexpr int kLooks = 23;  // each way across the box

float look(float low, float high, int at) { return low + (high - low) * static_cast<float>(at) / (kLooks - 1); }

constexpr float kWeightTolerance = 1e-5f;

// Whether a blend uses at most a triangle's clips, with weights that sum to 1.
bool fits(const std::vector<AnimationGraphSample>& samples) {
  return samples.size() <= kBlendCorners && std::abs(total(samples) - 1.0f) < kWeightTolerance;
}

// How many spots of the box from `low` to `high` each way blend otherwise.
int misfits(FreeStage& stage, float low, float high) {
  int count = 0;
  for (int across = 0; across < kLooks; ++across) {
    for (int up = 0; up < kLooks; ++up) count += fits(stage.at(look(low, high, across), look(low, high, up))) ? 0 : 1;
  }
  return count;
}

float area_of(const CompiledAnimationState& state, const BlendTriangle& t) {
  constexpr float kHalf = 0.5f;  // of the parallelogram the corners make
  const auto [a, b, c] = t;
  const auto& pa = state.points[a];
  const auto& pb = state.points[b];
  const auto& pc = state.points[c];
  return kHalf * std::abs((pb.threshold - pa.threshold) * (pc.second_threshold - pa.second_threshold) -
                          (pb.second_threshold - pa.second_threshold) * (pc.threshold - pa.threshold));
}
}  // namespace

TEST_CASE("a nearly flat triangle at the edge of the points still mixes its three clips inside it") {
  constexpr float kSliver = 0.001f;
  FreeStage stage;
  stage.graph.states[0].points = {{0, "Idle", 0}, {1, "Forward", 0}, {kMidway, "Left", kSliver}, {kMidway, "Right", 1}};
  stage.use();
  const auto samples = stage.at(kMidway, kSliver * kMidway);  // inside the sliver
  CHECK(samples.size() == 3);
  CHECK(total(samples) == doctest::Approx(1.0f));
}

TEST_CASE("points nearly on one circle, as in a grid with uneven steps and a corner missing, are not overlapped") {
  constexpr float kWide = 3.0f;
  FreeStage stage;
  auto& points = stage.graph.states[0].points;
  points.clear();
  for (const float y : {0.0f, 1.0f, kWide}) {
    for (const float x : {0.0f, 1.0f, kWide}) {
      if (x != kWide || y != kWide) points.push_back({x, "Idle", y});  // (the far corner missing)
    }
  }
  stage.use();
  const AnimationGraphCompilation compiled = compile_animation_graph(stage.graph, stage.clips);
  const AnimationGraph graph = compiled.graph.value_or(AnimationGraph{});
  REQUIRE(graph.states.size() == 1);
  const CompiledAnimationState& state = graph.states[0];
  constexpr std::size_t kTriangles = 7;  // 2n - 2 - h, for 8 points of which 7 are on the edge
  constexpr float kHullArea = kWide * kWide - (kWide - 1.0f) * (kWide - 1.0f) * kMidway;  // less the cut corner
  CHECK(state.triangles.size() == kTriangles);
  float area = 0.0f;  // as much as the hull's: no two triangles overlap
  for (const BlendTriangle& t : state.triangles) area += area_of(state, t);
  CHECK(area == doctest::Approx(kHullArea));
  CHECK(misfits(stage, -1.0f, kWide + 1.0f) == 0);
}

TEST_CASE("a point just past a short steep edge of the others is still a corner of a triangle, and plays there") {
  constexpr float kShortEdge = 0.001f;  // from (1, 0) up to (1, kShortEdge)
  constexpr float kJustPast = 2.4e-7f;  // two steps of a float at 1: past the edge by hardly anything
  FreeStage stage;
  stage.graph.states[0].points = {{0, "Idle", 0},
                                  {0, "Idle", 1},
                                  {1, "Forward", 0},
                                  {1, "Left", kShortEdge},
                                  {1 + kJustPast, "Right", kShortEdge * kMidway}};
  stage.use();
  const auto samples = stage.at(1 + kJustPast, kShortEdge * kMidway);
  CHECK(weight_of(samples, 3) == doctest::Approx(1.0f));
}
