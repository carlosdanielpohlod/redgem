// The moments of the clips that scripts listen for (animation.on): which ones each advance went
// past, queued for the scripts' update: a character's own clips, or the scene's that pose it.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "scene/animation/animation_markers.hpp"
#include "scene/animation/animation_player.hpp"
#include "scene/animation/character_parts.hpp"

namespace redgem {
namespace {

// Drops what was kept for characters that are gone.
template <typename ByCharacter>
void erase_departed(const Scene& scene, ByCharacter& kept) {
  for (auto entry = kept.begin(); entry != kept.end();) {
    entry = scene.resolve(entry->first) == kNoObject ? kept.erase(entry) : std::next(entry);
  }
}

}  // namespace

std::uint32_t AnimationPlayer::listen_at(const Scene& scene, ObjectId object, const std::string& name, float at) {
  const auto index = find(name);
  if (!index) return kNoAnimationListener;
  return listen(scene, object, Listener{kNoAnimationListener, scene.handle(object), index, at, {}});
}

std::uint32_t AnimationPlayer::listen_marker(const Scene& scene, ObjectId object, const std::string& marker) {
  return listen(scene, object, Listener{kNoAnimationListener, scene.handle(object), std::nullopt, 0.0f, marker});
}

std::uint32_t AnimationPlayer::listen(const Scene& scene, ObjectId object, Listener listener) {
  listener.id = next_listener_++;
  listeners_[scene.handle(character_of(scene, object))].push_back(listener);
  return listener.id;
}

void AnimationPlayer::unlisten(std::uint32_t listener) {
  for (auto& [character, listeners] : listeners_) {
    const auto gone = [listener](const Listener& each) { return each.id == listener; };
    listeners.erase(std::remove_if(listeners.begin(), listeners.end(), gone), listeners.end());
  }
}

std::vector<AnimationEvent> AnimationPlayer::take_events() { return std::exchange(events_, {}); }

void AnimationPlayer::forget_scripts() {
  listeners_.clear();
  root_motion_.clear();
  events_.clear();
  motions_.clear();
}

void AnimationPlayer::forget_departed(const Scene& scene) {
  erase_departed(scene, listeners_);
  erase_departed(scene, root_motion_);
  for (auto& [character, listeners] : listeners_) {
    const auto gone = [&scene](const Listener& each) { return scene.resolve(each.object) == kNoObject; };
    listeners.erase(std::remove_if(listeners.begin(), listeners.end(), gone), listeners.end());
  }
}

// --- What a character showed in the last advance ----------------------------------------------

bool AnimationPlayer::fade_arrived(const Own& own) { return own.fade <= 0.0f || own.faded >= own.fade; }

AnimationPlayer::ClipStep AnimationPlayer::step_of(const Track& track, float weight) {
  return {track.clip, track.span, track.clock.loop, weight};
}

AnimationPlayer::CharacterSteps AnimationPlayer::steps_of(const Own& own) const {
  CharacterSteps steps;
  if (own.layer) steps.layer = step_of(*own.layer, own.layer_weight);
  if (own.graph) {
    graph_steps(*own.graph, steps);
  } else if (!own.received_graph) {
    manual_steps(own, steps);
  }
  return steps;
}

void AnimationPlayer::manual_steps(const Own& own, CharacterSteps& steps) {
  if (own.to) steps.to.push_back(step_of(*own.to, kWhole));
  if (fade_arrived(own)) return;
  if (own.from) steps.from.push_back(step_of(*own.from, kWhole));
  steps.blend = own.faded / own.fade;
}

void AnimationPlayer::graph_steps(const AnimationGraphPlayer& graph, CharacterSteps& steps) const {
  const AnimationGraphFrame frame = graph.frame();
  steps.to = sample_steps(frame.to, graph.current_span());
  if (const auto source = graph.source_span()) steps.from = sample_steps(frame.from, *source);
  steps.blend = frame.blend;
}

std::vector<AnimationPlayer::ClipStep> AnimationPlayer::sample_steps(const std::vector<AnimationGraphSample>& samples,
                                                                     ClockSpan phases) const {
  std::vector<ClipStep> steps;
  for (const AnimationGraphSample& sample : samples) {
    const double seconds = duration_of(sample.clip);
    const ClockSpan span{phases.from * seconds, phases.to * seconds, phases.laps};
    steps.push_back({sample.clip, span, sample.loop, sample.weight});
  }
  return steps;
}

// Only characters scripts listen to, or that root motion moves, are looked at after advancing.
bool AnimationPlayer::followed_up(ObjectHandle character) const {
  return listeners_.count(character) != 0 || root_motion_.count(character) != 0;
}

void AnimationPlayer::follow_up(ObjectId character, const Own& own, Scene& scene) {
  if (!followed_up(scene.handle(character))) return;
  const CharacterSteps steps = steps_of(own);
  queue_events(scene, character, steps);
  move_by_root(character, steps, scene);
}

// --- Events -----------------------------------------------------------------------------------

namespace {

template <typename Step>
bool lighter(const Step& a, const Step& b) {
  return a.weight < b.weight;
}

// A clip mixed over a character fires its events while it shows enough of it, unless it is the
// clip that leads already (whose events fire once). Returns the layer when it fires, else null.
template <typename Step>
const Step* firing_layer(const std::optional<Step>& layer, const Step* main, float least) {
  if (!layer.has_value() || layer->weight < least) return nullptr;
  const bool leads_already = main != nullptr && main->clip == layer->clip;
  return leads_already ? nullptr : &*layer;
}

// The clip that leads (the heaviest; the first of equals), or null when none plays.
template <typename Step>
const Step* leading_step(const std::vector<Step>& steps) {
  const auto lead = std::max_element(steps.begin(), steps.end(), lighter<Step>);
  return lead != steps.end() ? &*lead : nullptr;
}

// How far ahead of the scene's clocks a character's parts are posed: its copy's animation_offset.
double copy_offset(const Scene& scene, ObjectId character) {
  const ObjectId root = scene.at(character).copy_root;
  return root == kNoObject ? 0.0 : static_cast<double>(scene.at(root).animation_offset);
}

// A span moved `ahead` seconds on: a loop's start brought back into its first lap, a clip played
// once held at its ends (as its pose is).
ClipSpan run_ahead(ClipSpan span, double ahead) {
  if (ahead == 0.0 || span.duration <= 0.0) return span;
  span.from += ahead;
  span.to += ahead;
  const double lap = span.loop ? std::floor(span.from / span.duration) * span.duration : 0.0;
  span.from = span.loop ? span.from - lap : std::clamp(span.from, 0.0, span.duration);
  span.to = span.loop ? span.to - lap : std::clamp(span.to, 0.0, span.duration);
  return span;
}

// Whether two events are one moment heard twice: by one listener, at a marker of one name, from two
// clips shown at once (a walk and a run blended both stepping). A clip's own laps stay apart.
bool same_moment(const AnimationEvent& a, const AnimationEvent& b) {
  return a.listener == b.listener && a.name == b.name && a.clip != b.clip;
}

}  // namespace

void AnimationPlayer::queue_events(const Scene& scene, ObjectId character, const CharacterSteps& steps) {
  const auto found = listeners_.find(scene.handle(character));
  if (found == listeners_.end()) return;
  const ClipStep* main = leading_step(steps.to);
  const std::size_t first = events_.size();
  std::vector<std::size_t> heard;
  if (main != nullptr) queue_step_events(found->second, *main);
  if (main != nullptr) heard.push_back(main->clip);
  queue_side_events(found->second, steps.to, steps.blend, heard);
  queue_side_events(found->second, steps.from, kWhole - steps.blend, heard);
  drop_repeats(first);
  if (const ClipStep* layer = firing_layer(steps.layer, main, kLayerEventWeight))
    queue_step_events(found->second, *layer);
}

void AnimationPlayer::queue_side_events(const std::vector<Listener>& listeners, const std::vector<ClipStep>& side,
                                        float share, std::vector<std::size_t>& heard) {
  for (const ClipStep& step : side) {
    const bool shown_enough = step.weight * share >= kBlendEventWeight;
    const bool heard_already = std::find(heard.begin(), heard.end(), step.clip) != heard.end();
    if (!shown_enough || heard_already) continue;
    queue_step_events(listeners, step);
    heard.push_back(step.clip);
  }
}

void AnimationPlayer::queue_scene_events(const Scene& scene) {
  for (const auto& [handle, listeners] : listeners_) {
    const ObjectId character = scene.resolve(handle);
    const bool follows_scene = character != kNoObject && owned_.count(handle) == 0;
    if (follows_scene) queue_scene_clips(scene, character, listeners);
  }
}

void AnimationPlayer::queue_scene_clips(const Scene& scene, ObjectId character,
                                        const std::vector<Listener>& listeners) {
  const std::size_t first = events_.size();
  const double ahead = copy_offset(scene, character);
  for (std::size_t clip = 0; clip < clocks_.size(); ++clip) {
    if (poses_scene_clip(scene, clip, character)) {
      queue_step_events(listeners, {clip, scene_spans_[clip], clocks_[clip].loop, kWhole, ahead});
    }
  }
  drop_repeats(first);
}

bool AnimationPlayer::poses_scene_clip(const Scene& scene, std::size_t clip, ObjectId character) const {
  if (!clocks_[clip].posing) return false;
  const auto poses_part = [&](const AnimationChannel& channel) {
    return is_index_of(channel.node, scene.size()) &&
           part_of(scene, shown_as(scene, static_cast<ObjectId>(channel.node), character), character);
  };
  const std::vector<AnimationChannel>& channels = (*clips_)[clip].channels;
  return std::any_of(channels.begin(), channels.end(), poses_part);
}

void AnimationPlayer::drop_repeats(std::size_t first) {
  std::vector<AnimationEvent> kept;
  for (std::size_t i = first; i < events_.size(); ++i) {
    const auto heard = [&](const AnimationEvent& each) { return same_moment(each, events_[i]); };
    if (std::none_of(kept.begin(), kept.end(), heard)) kept.push_back(std::move(events_[i]));
  }
  events_.resize(first);
  std::move(kept.begin(), kept.end(), std::back_inserter(events_));
}

void AnimationPlayer::queue_step_events(const std::vector<Listener>& listeners, const ClipStep& step) {
  const std::vector<ListenedMark> marks = marks_of(listeners, step.clip);
  if (marks.empty()) return;
  const double duration = duration_of(step.clip);
  std::vector<double> seconds;
  seconds.reserve(marks.size());
  for (const ListenedMark& mark : marks) seconds.push_back(static_cast<double>(mark.at) * duration);
  const ClipSpan span =
      run_ahead({step.span.from, unwrapped_end(step.span, duration), duration, step.loop}, step.ahead);
  for (const std::size_t index : marks_passed(span, seconds)) {
    const ListenedMark& mark = marks[index];
    events_.push_back({mark.listener->object, mark.listener->id, (*clips_)[step.clip].name, mark.name, mark.at});
  }
}

std::vector<AnimationPlayer::ListenedMark> AnimationPlayer::marks_of(const std::vector<Listener>& listeners,
                                                                     std::size_t clip) const {
  std::vector<ListenedMark> marks;
  for (const Listener& listener : listeners) {
    if (listener.clip == clip) marks.push_back({&listener, listener.at, {}});
    add_authored(listener, (*clips_)[clip], marks);
  }
  return marks;
}

void AnimationPlayer::add_authored(const Listener& listener, const AnimationDesc& clip,
                                   std::vector<ListenedMark>& marks) {
  if (listener.marker.empty()) return;
  for (const AnimationMarker& marker : clip.markers) {
    if (marker.name == listener.marker) marks.push_back({&listener, marker.at, marker.name});
  }
}

}  // namespace redgem
