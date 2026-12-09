// What every frame does: the clips move on and the objects are posed.

#include <iterator>
#include <memory>
#include <vector>

#include "scene/animation/animation.hpp"
#include "scene/animation/animation_player.hpp"

namespace redgem {
namespace {

constexpr std::uint64_t kAnimationPaths = 4;  // translation, rotation, scale, weights

// What tells one animated part of one object from every other.
std::uint64_t part_key(ObjectId object, AnimationPath path) {
  return static_cast<std::uint64_t>(object) * kAnimationPaths + static_cast<std::uint64_t>(path);
}

// Copies the part of a pose that `path` is about.
void copy_part(const Transform& from, AnimationPath path, Transform& to) {
  if (path == AnimationPath::Translation) to.position = from.position;
  if (path == AnimationPath::Rotation) to.rotation = from.rotation;
  if (path == AnimationPath::Scale) to.scale = from.scale;
}

}  // namespace

void AnimationPlayer::advance(float dt, Scene& scene) {
  if (clips_ == nullptr) return;
  posed_.clear();
  forget_departed(scene);
  scene_spans_.resize(clocks_.size());
  for (std::size_t i = 0; i < clocks_.size(); ++i) scene_spans_[i] = advance_spanning(clocks_[i], duration_of(i), dt);
  pose_followers(scene);
  queue_scene_events(scene);
  advance_characters(dt, scene);
}

void AnimationPlayer::advance_characters(float dt, Scene& scene) {
  for (auto entry = owned_.begin(); entry != owned_.end();) {
    const ObjectId character = scene.resolve(entry->first);
    const bool done = character == kNoObject || advance_own(character, entry->second, dt, scene);
    if (!done) follow_up(character, entry->second, scene);
    entry = done ? owned_.erase(entry) : std::next(entry);
  }
}

void AnimationPlayer::pose_followers(Scene& scene) {
  // Characters with a clip of their own are left out of the scene's.
  PoseOptions everyone_else;
  if (!owned_.empty()) everyone_else.wanted = follows_the_scene(scene);
  apply_scene_clips(scene, everyone_else);
}

// Whether an object follows the scene's clips (no character has clips of its own for it), found out
// once an object: every clip asks again for each of its channels.
std::function<bool(ObjectId)> AnimationPlayer::follows_the_scene(const Scene& scene) const {
  auto known = std::make_shared<std::vector<Answer>>(scene.size(), Answer::Unknown);
  return [this, &scene, known](ObjectId object) {
    Answer& answer = (*known)[static_cast<std::size_t>(object)];
    if (answer == Answer::Unknown) answer = owner_of(scene, object) == kNoObject ? Answer::Yes : Answer::No;
    return answer == Answer::Yes;
  };
}

void AnimationPlayer::apply_scene_clips(Scene& scene, PoseOptions options) const {
  for (std::size_t i = 0; i < clocks_.size(); ++i) {
    if (!clocks_[i].posing) continue;
    options.loop = clocks_[i].loop;
    apply_animation((*clips_)[i], clocks_[i].time, scene, options);
  }
}

void AnimationPlayer::advance_track(std::optional<Track>& track, float dt) const {
  if (track) track->span = advance_spanning(track->clock, duration_of(track->clip), dt);
}

bool AnimationPlayer::advance_own(ObjectId character, Own& own, float dt, Scene& scene) {
  if (has_graph(own)) {
    advance_graph(character, own, dt, scene);
    return false;
  }
  return advance_manual_own(character, own, dt, scene);
}

bool AnimationPlayer::advance_manual_own(ObjectId character, Own& own, float dt, Scene& scene) {
  for (std::optional<Track>* track : {&own.from, &own.to, &own.layer}) advance_track(*track, dt);
  own.faded += dt;
  const bool arrived = fade_arrived(own);
  if (!arrived) pose_character(character, own.from, kWhole, scene);
  pose_character(character, own.to, arrived ? kWhole : own.faded / own.fade, scene);
  if (own.layer) pose_character(character, own.layer, own.layer_weight, scene);
  if (!arrived) return false;
  own.from = own.to;
  // Back with the scene's clips and nothing laid over them: nothing of its own is left.
  const bool only_follows_the_scene = !own.to && !own.layer;
  return only_follows_the_scene;
}

void AnimationPlayer::pose_character(ObjectId character, const std::optional<Track>& track, float weight,
                                     Scene& scene) {
  PoseOptions options = character_options(character, weight, scene);
  if (!track) return apply_scene_clips(scene, options);
  options.loop = track->clock.loop;
  options.offsets = false;  // its own clip, at its own time
  apply_animation((*clips_)[track->clip], track->clock.time, scene, options);
}

PoseOptions AnimationPlayer::character_options(ObjectId character, float weight, const Scene& scene) {
  PoseOptions options;
  options.weight = weight;
  options.nodes = clip_nodes(scene, character);
  options.wanted = [this, &scene, character](ObjectId object) { return owner_of(scene, object) == character; };
  options.before = [this, &scene, weight](ObjectId object, AnimationPath path, Transform& local) {
    before_posing(scene, object, path, local, weight);
  };
  options.before_weighing = [this, weight](GameObject& object) { before_weighing(object, weight); };
  return options;
}

void AnimationPlayer::before_posing(const Scene& scene, ObjectId object, AnimationPath path, Transform& local,
                                    float weight) {
  if (weight < kWhole) {
    steady_base(scene, object, path, local);
  } else {
    posed_.insert(part_key(object, path));
  }
}

void AnimationPlayer::before_weighing(GameObject& object, float weight) {
  const bool first_this_frame = posed_.insert(part_key(object.id, AnimationPath::Weights)).second;
  if (first_this_frame && weight < kWhole) object.morph_weights = object.morph_rest;
}

void AnimationPlayer::steady_base(const Scene& scene, ObjectId object, AnimationPath path, Transform& local) {
  if (!posed_.insert(part_key(object, path)).second) return;  // already posed this frame: blend from that
  // A copy rests as the object it copies does.
  const ObjectId original = scene.at(object).copy_of != kNoObject ? scene.at(object).copy_of : object;
  if (!is_index_of(original, rest_.size())) return;
  copy_part(rest_[static_cast<std::size_t>(original)], path, local);
}

}  // namespace redgem
