#pragma once

#include <map>
#include <utility>

#include "scene/animation/animation_graph_player.hpp"

namespace redgem {

using AnimationChannelKey = std::pair<int, AnimationPath>;
using AnimationBlendLayout = std::map<AnimationChannelKey, std::vector<const AnimationChannel*>>;

// Clip channels must outlive this index, just as they outlive AnimationPlayer.
AnimationBlendLayout animation_blend_layout(const std::vector<AnimationDesc>& clips, std::size_t nodes);

// Builds a single pose of `nodes` (the scene's nodes, each once; every node when empty, as
// PoseOptions::nodes) from normalized sample weights: only their channels, so a character's pose
// costs what its own nodes do, not the whole scene's clips. A missing channel contributes its rest value, including
// when no current sample animates a channel that another scene clip contains.
AnimationDesc blended_animation(const std::vector<AnimationDesc>& clips,
                                const std::vector<AnimationGraphSample>& samples, const std::vector<Transform>& rest,
                                const AnimationBlendLayout& layout, const std::vector<int>& nodes);

}  // namespace redgem
