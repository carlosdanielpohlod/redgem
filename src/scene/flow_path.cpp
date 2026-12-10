#include "scene/flow_path.hpp"

#include <algorithm>
#include <cmath>

namespace redgem {
namespace {

constexpr int kDenseSteps = 16;         // points of the curve between two given ones, before even steps
constexpr float kLeastRun = 1e-4f;      // meters across the ground: less is a straight drop
constexpr float kLeastSpacing = 0.05f;  // meters between steps, at least
constexpr float kMonotoneLimit = 3.0f;  // the steepest a height tangent may be, in secants (Fritsch-Carlson)
constexpr float kCubicTwo = 2.0f;       // (the cubic Hermite basis' own numbers)
constexpr float kCubicThree = 3.0f;
constexpr float kLeastBend = 0.4f;      // meters: a sheet's bends are rounded off about this wide
constexpr float kHuggingBend = 0.15f;   // and a sheet's that hugs a stepped face, this wide
constexpr float kPassesPerStep = 2.0f;  // passes of the 1-2-1 filter for each squared step of that width
constexpr float kFilterSide = 0.25f;    // (the 1-2-1 filter's weights)
constexpr float kFilterMiddle = 0.5f;
constexpr std::size_t kPieceEnds = 2;  // a piece of a curve runs between two points
constexpr Vec3 kUp{0.0f, 1.0f, 0.0f};
constexpr Vec3 kRight{1.0f, 0.0f, 0.0f};  // across a straight drop with no run to follow

// The cubic Hermite basis at `t`: how much of the start, its tangent, the end and its tangent.
struct Hermite {
  float start, start_tangent, end, end_tangent;
};
Hermite hermite(float t) {
  const float t2 = t * t;
  const float t3 = t2 * t;
  return {kCubicTwo * t3 - kCubicThree * t2 + 1.0f, t3 - kCubicTwo * t2 + t, kCubicThree * t2 - kCubicTwo * t3,
          t3 - t2};
}

Vec3 hermite_point(Vec3 from, Vec3 from_tangent, Vec3 to, Vec3 to_tangent, float t) {
  const Hermite basis = hermite(t);
  return from * basis.start + from_tangent * basis.start_tangent + to * basis.end + to_tangent * basis.end_tangent;
}

float hermite_value(float from, float from_tangent, float to, float to_tangent, float t) {
  const Hermite basis = hermite(t);
  return from * basis.start + from_tangent * basis.start_tangent + to * basis.end + to_tangent * basis.end_tangent;
}

Vec3 point_at(const std::vector<FlowPoint>& points, std::ptrdiff_t index) {
  const auto last = static_cast<std::ptrdiff_t>(points.size()) - 1;
  return points[static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(index, 0, last))].point;
}

// Which way the curve runs at a point: from the one before toward the one after.
Vec3 spline_direction(const std::vector<FlowPoint>& points, std::size_t index) {
  const auto at = static_cast<std::ptrdiff_t>(index);
  const Vec3 run = point_at(points, at + 1) - point_at(points, at - 1);
  return length(run) > kEpsilon ? normalize(run) : Vec3{};
}

// The tangents of the piece from point `index` to the next: each end's direction, as long as the
// piece. Points spaced unevenly (a long reach, then short steps over a lip) never make the curve
// overshoot or loop, and its direction runs on smoothly from one piece to the next.
struct PieceTangents {
  Vec3 from, to;
};
PieceTangents piece_tangents(const std::vector<FlowPoint>& points, std::size_t index) {
  const float chord = length(points[index + 1].point - points[index].point);
  return {spline_direction(points, index) * chord, spline_direction(points, index + 1) * chord};
}

bool same_sign(float a, float b) { return a * b > 0.0f; }

// The height's tangent at a point, kept from overshooting: none where the path turns from going
// down to going up (or is level on one side), and no steeper than a few times either side's.
float height_tangent(const std::vector<FlowPoint>& points, std::size_t index) {
  const auto at = static_cast<std::ptrdiff_t>(index);
  const float before = point_at(points, at).y - point_at(points, at - 1).y;
  const float after = point_at(points, at + 1).y - point_at(points, at).y;
  if (index == 0) return after;
  if (index + 1 == points.size()) return before;
  if (!same_sign(before, after)) return 0.0f;
  const float limit = kMonotoneLimit * std::min(std::fabs(before), std::fabs(after));
  return std::clamp((before + after) * kHalf, -limit, limit);
}

using CurvePoint = Vec3 (*)(const std::vector<FlowPoint>&, std::size_t, float);

// A river's curve between point `index` and the next, `t` of the way: a smooth spline across the
// ground, the monotone cubic up and down.
Vec3 river_point(const std::vector<FlowPoint>& points, std::size_t index, float t) {
  const PieceTangents tangents = piece_tangents(points, index);
  const Vec3 ground = hermite_point(points[index].point, tangents.from, points[index + 1].point, tangents.to, t);
  const float height = hermite_value(points[index].point.y, height_tangent(points, index), points[index + 1].point.y,
                                     height_tangent(points, index + 1), t);
  return {ground.x, height, ground.z};
}

// A falling sheet's: the smooth spline in all three axes.
Vec3 fall_point(const std::vector<FlowPoint>& points, std::size_t index, float t) {
  const PieceTangents tangents = piece_tangents(points, index);
  return hermite_point(points[index].point, tangents.from, points[index + 1].point, tangents.to, t);
}

// A hugging sheet's: straight from one point to the next.
Vec3 straight_point(const std::vector<FlowPoint>& points, std::size_t index, float t) {
  return mix(points[index].point, points[index + 1].point, t);
}

// The curve as many short straight pieces (kDenseSteps between two given points), with the width
// going evenly from one point's to the next's.
std::vector<FlowPoint> dense_curve(const std::vector<FlowPoint>& points, CurvePoint curve) {
  std::vector<FlowPoint> dense;
  for (std::size_t index = 0; index + 1 < points.size(); ++index) {
    for (int step = 0; step < kDenseSteps; ++step) {
      const float t = static_cast<float>(step) / static_cast<float>(kDenseSteps);
      dense.push_back(
          {curve(points, index, t), points[index].width + (points[index + 1].width - points[index].width) * t});
    }
  }
  dense.push_back(points.back());
  return dense;
}

float curve_length(const std::vector<FlowPoint>& dense) {
  float total = 0.0f;
  for (std::size_t i = 1; i < dense.size(); ++i) total += length(dense[i].point - dense[i - 1].point);
  return total;
}

// The point `distance` meters along the dense curve, walking on from piece `piece` (already
// `walked` meters along at its start).
FlowPoint walk_to(const std::vector<FlowPoint>& dense, float distance, std::size_t& piece, float& walked) {
  while (piece + kPieceEnds < dense.size() && walked + length(dense[piece + 1].point - dense[piece].point) < distance) {
    walked += length(dense[piece + 1].point - dense[piece].point);
    ++piece;
  }
  const float span = std::max(length(dense[piece + 1].point - dense[piece].point), kEpsilon);
  const float t = std::clamp((distance - walked) / span, 0.0f, 1.0f);
  return {mix(dense[piece].point, dense[piece + 1].point, t),
          dense[piece].width + (dense[piece + 1].width - dense[piece].width) * t};
}

// The dense curve taken at `count` even steps, its first and last points included.
std::vector<FlowSample> even_steps(const std::vector<FlowPoint>& dense, float total, std::size_t count) {
  std::vector<FlowSample> samples;
  std::size_t piece = 0;
  float walked = 0.0f;
  for (std::size_t step = 0; step <= count; ++step) {
    const float distance = total * static_cast<float>(step) / static_cast<float>(count);
    const FlowPoint at = walk_to(dense, distance, piece, walked);
    samples.push_back({at.point, {}, {}, at.width, distance, 0.0f});
  }
  return samples;
}

Vec3 level(Vec3 v) { return {v.x, 0.0f, v.z}; }

// Level, to the right of a flow going `along` (or of the last one, for a straight drop).
Vec3 across_of(Vec3 along, Vec3 previous) {
  const Vec3 run = level(along);
  if (length(run) <= kLeastRun) return previous;
  return normalize(cross(run, kUp));
}

// Each step's directions and drop, from its neighbours (the ends from the step beside them).
void orient(std::vector<FlowSample>& samples) {
  Vec3 across = kRight;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    const FlowSample& before = samples[i == 0 ? 0 : i - 1];
    const FlowSample& after = samples[std::min(i + 1, samples.size() - 1)];
    samples[i].along = normalize(after.point - before.point);
    across = across_of(samples[i].along, across);
    samples[i].across = across;
    samples[i].drop = drop_per_meter(before.point, after.point);
  }
}

// The curve taken at even steps (at least `spacing` meters apart), not yet oriented.
std::vector<FlowSample> sample_curve(const std::vector<FlowPoint>& points, float spacing, CurvePoint curve) {
  if (points.size() < kLeastFlowPoints) return {};
  const std::vector<FlowPoint> dense = dense_curve(points, curve);
  const float total = curve_length(dense);
  if (total <= kEpsilon) return {};
  const float step = std::max(spacing, kLeastSpacing);
  const auto count =
      std::clamp<std::size_t>(static_cast<std::size_t>(std::ceil(total / step)), 1, kMostFlowSamples - 1);
  return even_steps(dense, total, count);
}

// Each step pulled a little toward its neighbours (the ends stay where they are).
void smooth_once(std::vector<FlowSample>& samples) {
  Vec3 before = samples.front().point;
  for (std::size_t i = 1; i + 1 < samples.size(); ++i) {
    const Vec3 here = samples[i].point;
    samples[i].point = (before + samples[i + 1].point) * kFilterSide + here * kFilterMiddle;
    before = here;
  }
}

// The steps' bends rounded off `bend` meters wide (a Gaussian of the steps, by many 1-2-1 passes),
// and their distances along measured again.
void round_off(std::vector<FlowSample>& samples, float bend) {
  if (samples.size() < kLeastFlowPoints) return;
  const float steps = bend / std::max(samples[1].distance, kLeastSpacing);
  const int passes = static_cast<int>(kPassesPerStep * steps * steps);
  for (int pass = 0; pass < passes; ++pass) smooth_once(samples);
  for (std::size_t i = 1; i < samples.size(); ++i)
    samples[i].distance = samples[i - 1].distance + length(samples[i].point - samples[i - 1].point);
}

}  // namespace

float drop_per_meter(Vec3 from, Vec3 to) {
  const float run = length(level(to - from));
  const float drop = from.y - to.y;
  if (drop <= 0.0f) return 0.0f;
  return run <= kLeastRun ? drop / kLeastRun : drop / run;
}

std::vector<FlowSample> sample_flow_path(const std::vector<FlowPoint>& points, float spacing) {
  std::vector<FlowSample> samples = sample_curve(points, spacing, river_point);
  orient(samples);
  return samples;
}

std::vector<FlowSample> sample_fall_path(const std::vector<FlowPoint>& points, float spacing) {
  std::vector<FlowSample> samples = sample_curve(points, spacing, fall_point);
  round_off(samples, kLeastBend);
  orient(samples);
  return samples;
}

std::vector<FlowSample> sample_hugging_path(const std::vector<FlowPoint>& points, float spacing) {
  std::vector<FlowSample> samples = sample_curve(points, spacing, straight_point);
  round_off(samples, kHuggingBend);
  orient(samples);
  return samples;
}

}  // namespace redgem
