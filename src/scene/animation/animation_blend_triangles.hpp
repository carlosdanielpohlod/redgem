#pragma once

#include <vector>

#include "scene/animation/animation_graph_player.hpp"

namespace redgem {

// The triangles between a two-dimensional blend's points (near Delaunay's) and the edges round them,
// worked out once. False when two points are the same or all lie on one line.
bool compile_blend_triangles(CompiledAnimationState& state);
// Inside the triangles, the three points of the one round (`first`, `second`), by where it is in
// it; outside them, the two ends of the nearest edge round them, by where along it is nearest.
std::vector<AnimationGraphSample> triangle_samples(const CompiledAnimationState& state, float first, float second,
                                                   double phase);

}  // namespace redgem
