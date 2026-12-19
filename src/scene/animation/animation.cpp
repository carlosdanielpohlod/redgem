#include "scene/animation/animation.hpp"

#include <algorithm>
#include <cmath>

#include "scene/animation/cubic_spline.hpp"

namespace redgem {
namespace {

constexpr std::size_t kVectorComponents = 3;
constexpr std::size_t kQuaternionComponents = 4;

std::size_t components_of(AnimationPath path) {
  return path == AnimationPath::Rotation ? kQuaternionComponents : kVectorComponents;
}

// The two keys around a time, and how far from the first to the second that time is (0 to 1).
struct KeyPair {
  std::size_t previous = 0;
  std::size_t next = 0;
  float blend = 0.0f;
};

KeyPair keys_around(const std::vector<float>& times, std::size_t keys, float time) {
  const auto after = std::upper_bound(times.begin(), times.begin() + static_cast<std::ptrdiff_t>(keys), time);
  KeyPair pair;
  pair.next = std::min(static_cast<std::size_t>(after - times.begin()), keys - 1);
  pair.previous = pair.next == 0 ? 0 : pair.next - 1;
  const float span = times[pair.next] - times[pair.previous];
  pair.blend = span > 0.0f ? std::clamp((time - times[pair.previous]) / span, 0.0f, 1.0f) : 0.0f;
  return pair;
}

// Quaternions q and -q are the same rotation: -1 when one of two must be flipped so that a blend
// between them takes the short way.
float short_way_sign(float alignment) { return alignment < 0.0f ? -1.0f : 1.0f; }

// `blend` of the way from `a` to `b` (taken as `b * sign`), float by float.
ChannelValue blended(const float* a, const float* b, float sign, float blend, std::size_t width) {
  ChannelValue out{};
  for (std::size_t i = 0; i < width; ++i) out[i] = a[i] + (b[i] * sign - a[i]) * blend;
  return out;
}

// Scaled to length 1 (all zeros stay so).
ChannelValue normalized(ChannelValue value) {
  float length_squared = 0.0f;
  for (const float component : value) length_squared += component * component;
  const float scale = length_squared > 0.0f ? 1.0f / std::sqrt(length_squared) : 0.0f;
  for (float& component : value) component *= scale;
  return value;
}

ChannelValue blended_rotation(const float* a, const float* b, float blend) {
  const float alignment =
      a[kXOffset] * b[kXOffset] + a[kYOffset] * b[kYOffset] + a[kZOffset] * b[kZOffset] + a[kWOffset] * b[kWOffset];
  return normalized(blended(a, b, short_way_sign(alignment), blend, kQuaternionComponents));
}

constexpr std::size_t kSplineTangentsPerKey = 2;  // in-tangent and out-tangent

// Whether the stretch around a time is joined by the channel's cubic spline: it carries tangents
// for every key, and the time is not held on the first or only key.
bool on_spline(const AnimationChannel& channel, std::size_t keys, std::size_t width, const KeyPair& around) {
  return around.previous != around.next && spline_tangents_fit(channel.spline_tangents, keys, width);
}

// The spline's value at the stretch around a time, written to `out` (`width` floats).
void spline_between(const AnimationChannel& channel, const KeyPair& around, std::size_t width, float* out) {
  const float span = channel.times[around.next] - channel.times[around.previous];
  spline_value_at(&channel.values[around.previous * width],
                  &channel.spline_tangents[around.previous * kSplineTangentsPerKey * width], width, span,
                  around.blend, out);
}

}  // namespace

ChannelValue sample_channel(const AnimationChannel& channel, float time) {
  const std::size_t width = components_of(channel.path);
  const std::size_t keys = std::min(channel.times.size(), channel.values.size() / width);
  if (keys == 0) return ChannelValue{};
  // The two keys around `time`.
  const KeyPair around = keys_around(channel.times, keys, time);
  if (on_spline(channel, keys, width, around)) {
    ChannelValue value{};
    spline_between(channel, around, width, value.data());
    return channel.path == AnimationPath::Rotation ? normalized(value) : value;
  }
  const float* a = &channel.values[around.previous * width];
  const float* b = &channel.values[around.next * width];
  if (channel.path == AnimationPath::Rotation) return blended_rotation(a, b, around.blend);
  return blended(a, b, 1.0f, around.blend, width);
}

std::vector<float> sample_weights(const AnimationChannel& channel, float time) {
  const std::size_t keys = channel.times.size();
  if (keys == 0) return {};
  const std::size_t width = channel.values.size() / keys;
  const KeyPair around = keys_around(channel.times, keys, time);
  std::vector<float> weights(width);
  if (on_spline(channel, keys, width, around)) {
    spline_between(channel, around, width, weights.data());
    return weights;
  }
  for (std::size_t i = 0; i < width; ++i) {
    const float a = channel.values[around.previous * width + i];
    weights[i] = a + (channel.values[around.next * width + i] - a) * around.blend;
  }
  return weights;
}

void lay_weights_over(std::vector<float>& weights, const std::vector<float>& to, float share) {
  const std::size_t count = std::min(weights.size(), to.size());
  const float kept = std::min(share, 1.0f);
  for (std::size_t i = 0; i < count; ++i) weights[i] += (to[i] - weights[i]) * kept;
}

namespace {

// A clip's pose with all its weight replaces what is there; with less it moves it that share of
// the way.
template <typename Value>
Value laid_over(Value current, Value to, float weight) {
  return weight >= 1.0f ? to : mix(current, to, weight);
}

// Where in a clip `time` seconds of playing it is.
float clip_time(const AnimationDesc& clip, float time, bool loop) {
  if (clip.duration <= 0.0f) return 0.0f;
  if (loop) return std::fmod(std::max(time, 0.0f), clip.duration);
  return std::clamp(time, 0.0f, clip.duration);
}

// A clip being laid over a scene at one moment.
struct Playback {
  const AnimationDesc& clip;
  float time = 0.0f;
  const PoseOptions& options;

  bool wants(ObjectId object) const { return !options.wanted || options.wanted(object); }
};

void pose(const AnimationChannel& channel, const Playback& playback, float time, Transform& local) {
  const float weight = playback.options.weight;
  const ChannelValue value = sample_channel(channel, clip_time(playback.clip, time, playback.options.loop));
  // (A weights channel is not a placement: see weigh_shape_keys.)
  if (channel.path == AnimationPath::Translation)
    local.position = laid_over(local.position, vec3_from(value.data()), weight);
  if (channel.path == AnimationPath::Rotation)
    local.rotation = laid_over(local.rotation, quat_from(value.data()), weight);
  if (channel.path == AnimationPath::Scale) local.scale = laid_over(local.scale, vec3_from(value.data()), weight);
}

// A weights channel moves the object's shape keys, not its placement.
void weigh_shape_keys(const AnimationChannel& channel, const Playback& playback, float time, GameObject& object) {
  const float at = clip_time(playback.clip, time, playback.options.loop);
  if (playback.options.before_weighing) playback.options.before_weighing(object);
  lay_weights_over(object.morph_weights, sample_weights(channel, at), playback.options.weight);
}

void pose_object(const AnimationChannel& channel, const Playback& playback, float time, GameObject& object) {
  if (channel.path == AnimationPath::Weights) return weigh_shape_keys(channel, playback, time, object);
  if (playback.options.before) playback.options.before(object.id, channel.path, object.local);
  pose(channel, playback, time, object.local);
}

// Whether a channel is left alone: a placement, when only shape keys are wanted.
bool left_alone(const AnimationChannel& channel, const PoseOptions& options) {
  return options.only_shape_keys && channel.path != AnimationPath::Weights;
}

// Whether a channel's node is among those asked for (any, when none are).
bool among_nodes(const AnimationChannel& channel, const PoseOptions& options) {
  return options.nodes.empty() || std::binary_search(options.nodes.begin(), options.nodes.end(), channel.node);
}

bool laid(const AnimationChannel& channel, const PoseOptions& options) {
  return !left_alone(channel, options) && among_nodes(channel, options);
}

// The node of the loaded scene whose channels move an object: itself, or the one it is a copy of.
int clip_node(const GameObject& object) { return object.copy_of != kNoObject ? object.copy_of : object.id; }

void pose_original(const AnimationChannel& channel, const Playback& playback, Scene& scene) {
  const bool posed = scene.is_alive(channel.node) && playback.wants(channel.node);
  if (!posed) return;
  pose_object(channel, playback, playback.time, scene.at(channel.node));
}

// The root of a copy stays where it was put; what is inside it moves like the original.
bool moves_like_the_original(const GameObject& copy, const Playback& playback) {
  return copy.copy_root != copy.id && playback.wants(copy.id);
}

void pose_copies(const AnimationChannel& channel, const Playback& playback, Scene& scene) {
  for (const ObjectId copy : scene.copies_of(channel.node)) {
    GameObject& object = scene.at(copy);
    if (!moves_like_the_original(object, playback)) continue;
    const float ahead = playback.options.offsets ? scene.at(object.copy_root).animation_offset : 0.0f;
    pose_object(channel, playback, playback.time + ahead, object);
  }
}

}  // namespace

void apply_animation(const AnimationDesc& clip, float time, Scene& scene, bool loop) {
  PoseOptions options;
  options.loop = loop;
  apply_animation(clip, time, scene, options);
}

void apply_animation(const AnimationDesc& clip, float time, Scene& scene, const PoseOptions& options) {
  if (options.weight <= 0.0f) return;
  const Playback playback{clip, time, options};
  for (const AnimationChannel& channel : clip.channels) {
    if (!laid(channel, options)) continue;
    pose_original(channel, playback, scene);
    pose_copies(channel, playback, scene);
  }
}

std::vector<int> clip_nodes(const Scene& scene, ObjectId root) {
  std::vector<int> nodes;
  std::vector<ObjectId> open{root};
  while (!open.empty()) {
    const GameObject& object = scene.at(open.back());
    open.pop_back();
    nodes.push_back(clip_node(object));
    open.insert(open.end(), object.children.begin(), object.children.end());
  }
  std::sort(nodes.begin(), nodes.end());
  nodes.erase(std::unique(nodes.begin(), nodes.end()), nodes.end());
  return nodes;
}

}  // namespace redgem
