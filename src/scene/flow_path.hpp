#pragma once

// The path flowing water follows (scene/flowing_water.hpp): a smooth curve through the points a
// script gives, taken at even steps along it. Pure: no window needed.
//
// Across the ground the curve is a Catmull-Rom spline through the points. Its height is a monotone
// cubic through theirs, so water given only downhill points never runs uphill between them, and a
// sudden drop between two points stays a short steep step (a cascade).

#include <vector>

#include "core/math.hpp"

namespace redgem {

inline constexpr std::size_t kLeastFlowPoints = 2;
inline constexpr std::size_t kMostFlowPoints = 256;
inline constexpr std::size_t kMostFlowSamples = 8192;  // steps along one path, at most

// A point a script gives: where the middle of the water's surface is, and how wide it is there.
struct FlowPoint {
  Vec3 point;
  float width = 1.0f;
};

// The curve at one step: its point, its direction (along: in 3D, down a slope; across: level, to
// the right of the flow), its width, how far along the curve it is (meters) and how many meters it
// drops for each meter it runs across the ground (0 where it climbs or stays level).
struct FlowSample {
  Vec3 point;
  Vec3 along;
  Vec3 across;
  float width = 1.0f;
  float distance = 0.0f;
  float drop = 0.0f;
};

// The curve through `points` taken about every `spacing` meters along it, first and last points
// included; at most kMostFlowSamples steps (longer paths are taken at wider steps).
std::vector<FlowSample> sample_flow_path(const std::vector<FlowPoint>& points, float spacing);

// The same curve through 3D points (a falling sheet): a smooth spline in all three axes, its bends
// then rounded off about 0.4 m wide, so no corner shows where it turns over a lip.
std::vector<FlowSample> sample_fall_path(const std::vector<FlowPoint>& points, float spacing);

// The same points joined by straight runs, their bends rounded off only about 0.15 m wide: a sheet
// that hugs a stepped rock face, down each wall and out over each ledge.
std::vector<FlowSample> sample_hugging_path(const std::vector<FlowPoint>& points, float spacing);

// How much a path drops over how far it runs across the ground: 0 for a level or climbing one.
float drop_per_meter(Vec3 from, Vec3 to);

}  // namespace redgem
