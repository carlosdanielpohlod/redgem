#pragma once

#include "scene/animation/animation_graph_player.hpp"

namespace redgem {

// Sorts and indexes a complete rectangular grid once; points laid out any other way are
// triangulated (see animation_blend_triangles.hpp). One-dimensional states are left alone.
bool compile_blend_grid(CompiledAnimationState& state);
// A two-dimensional blend's clips and weights at the parameters `first` and `second`.
std::vector<AnimationGraphSample> blend_2d_samples(const CompiledAnimationState& state, float first, float second,
                                                   double phase);
// Adds point `index` of the state with `weight` (none when it rounds to 0), at `phase` of its clip.
void add_blend_sample(std::vector<AnimationGraphSample>& result, const CompiledAnimationState& state, std::size_t index,
                      double weight, double phase);

}  // namespace redgem
