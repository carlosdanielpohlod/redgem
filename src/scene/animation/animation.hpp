#pragma once

#include <array>
#include <functional>
#include <vector>

#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {

// A channel's value: 3 floats for translation and scale, 4 for a rotation (the last one unused
// otherwise).
inline constexpr std::size_t kMaxChannelFloats = 4;
using ChannelValue = std::array<float, kMaxChannelFloats>;

// The value of a channel at `time` seconds (clamped to its first and last keys): 3 floats for
// translation and scale, a normalized quaternion (x y z w) for rotation. Keys are interpolated
// linearly (rotations along the shortest arc), or on their cubic Hermite curve when the channel
// carries spline tangents (a rotation's curve is then scaled back to length 1, as glTF says).
ChannelValue sample_channel(const AnimationChannel& channel, float time);

// The shape-key weights of a weights channel at `time` seconds (clamped to its first and last
// keys), one per shape key, interpolated as sample_channel interpolates. Empty for a channel
// without keys.
std::vector<float> sample_weights(const AnimationChannel& channel, float time);

// `weights` moved `share` of the way to `to` (all the way at 1 or more), as far as both go.
void lay_weights_over(std::vector<float>& weights, const std::vector<float>& to, float share);

// Poses the nodes a clip animates as they are `time` seconds into it, looping. Nodes that no
// longer exist are skipped. Copies of those nodes (Scene::clone) are posed too, each as far
// ahead in the clip as the animation_offset of its copy's root says.
// Without `loop`, times past the end hold the clip's last pose.
void apply_animation(const AnimationDesc& clip, float time, Scene& scene, bool loop = true);

// How a clip is laid over the poses objects already have.
struct PoseOptions {
  bool loop = true;
  // 1 replaces the pose; less moves it that share of the way (blending two clips, or fading
  // from one to the next).
  float weight = 1.0f;
  // Whether copies run ahead by their root's animation_offset.
  bool offsets = true;
  // Which objects to pose; all of the clip's when empty.
  std::function<bool(ObjectId)> wanted;
  // Called before each channel is laid on an object, with what it is about to change (the
  // player uses it to give blends a steady pose to start from).
  std::function<void(ObjectId, AnimationPath, Transform&)> before;
  // The same for a weights channel, with the object whose shape keys it is about to move.
  std::function<void(GameObject&)> before_weighing;
  // Only the clip's weights channels: its placements are laid some other way (animation graphs).
  bool only_shape_keys = false;
  // When not empty, only the channels of these nodes of the loaded scene (sorted, each once) are
  // laid: a character's (clip_nodes), so posing one costs what its own nodes do, not every node the
  // clip moves. `wanted` still says which of their objects are posed.
  std::vector<int> nodes;
};

// The nodes of the loaded scene whose channels move `root` and what it holds, sorted, each once:
// their own, or for copies (Scene::clone) the ones they were copied from.
std::vector<int> clip_nodes(const Scene& scene, ObjectId root);
void apply_animation(const AnimationDesc& clip, float time, Scene& scene, const PoseOptions& options);

}  // namespace redgem
