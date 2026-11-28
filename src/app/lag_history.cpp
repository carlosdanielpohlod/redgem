#include "app/lag_history.hpp"

#include <algorithm>

#include "core/math.hpp"

namespace redgem {
namespace {

// Seconds of history kept past the longest rewind: the others are shown a little behind the host
// (NetworkSync's delay), so what a shooter saw is that much older than when it shot.
constexpr double kShownBehindMargin = 0.5;

// How many objects up the object hangs from.
int depth_of(const Scene& scene, ObjectId id) {
  int depth = 0;
  for (ObjectId at = scene.at(id).parent; at != kNoObject; at = scene.at(at).parent) ++depth;
  return depth;
}

// Every object under `root` that has a body, at any depth.
void bodies_under(const Scene& scene, const PhysicsWorld& physics, ObjectId root, std::vector<ObjectId>& found) {
  for (const ObjectId child : scene.at(root).children) {
    if (physics.has_object(child)) found.push_back(child);
    bodies_under(scene, physics, child, found);
  }
}

// Whether the physics moves a body on its own: its motion is kept across a rewind.
bool moves_on_its_own(BodyType type) { return type == BodyType::Dynamic || type == BodyType::Vehicle; }

Transform between(const Transform& from, const Transform& to, float share) {
  Transform drawn = to;
  drawn.position = mix(from.position, to.position, share);
  drawn.rotation = mix(from.rotation, to.rotation, share);
  return drawn;
}

// `later`'s poses, each `share` of the way from `earlier`'s of the same object (when it had one).
template <typename Poses>
Poses blended(const Poses& earlier, const Poses& later, float share) {
  Poses poses = later;
  for (auto& [handle, pose] : poses) {
    const auto same = [handle = handle](const auto& other) { return other.first == handle; };
    const auto before = std::find_if(earlier.begin(), earlier.end(), same);
    if (before != earlier.end()) pose = between(before->second, pose, share);
  }
  return poses;
}

}  // namespace

void LagHistory::track(const Scene& scene, ObjectId id) {
  const ObjectHandle handle = scene.handle(id);
  if (std::find(tracked_.begin(), tracked_.end(), handle) == tracked_.end()) tracked_.push_back(handle);
}

LagHistory::Sample LagHistory::sample_of(const Scene& scene, const PhysicsWorld& physics, ObjectHandle root,
                                         double now) const {
  const ObjectId id = scene.resolve(root);
  const auto shown = shown_.find(id);
  Sample sample{root, shown != shown_.end() ? shown->second : now, {{root, scene.world_transform(id)}}};
  std::vector<ObjectId> bodies;
  bodies_under(scene, physics, id, bodies);
  for (const ObjectId body : bodies) sample.poses.emplace_back(scene.handle(body), scene.world_transform(body));
  return sample;
}

void LagHistory::record(const Scene& scene, const PhysicsWorld& physics, double now) {
  Moment moment{now, {}};
  for (const ObjectHandle handle : tracked_) {
    if (scene.resolve(handle) != kNoObject) moment.samples.push_back(sample_of(scene, physics, handle, now));
  }
  moments_.push_back(std::move(moment));
  tidy(scene);
  forget_older_than(now);
}

void LagHistory::tidy(const Scene& scene) {
  const auto gone = [&scene](ObjectHandle handle) { return scene.resolve(handle) == kNoObject; };
  tracked_.erase(std::remove_if(tracked_.begin(), tracked_.end(), gone), tracked_.end());
  shown_.clear();
}

void LagHistory::forget_older_than(double now) {
  const double oldest = now - longest_ - kShownBehindMargin;
  while (moments_.size() > 1 && moments_.front().now < oldest) moments_.pop_front();
}

void LagHistory::clear() {
  tracked_.clear();
  shown_.clear();
  moments_.clear();
  kept_.clear();
  moved_bodies_.clear();
  motions_.clear();
  rewound_ = false;
}

double LagHistory::clamped(double asked, double now) const { return std::clamp(asked, now - longest_, now); }

const LagHistory::Sample* LagHistory::sample_in(const Moment& moment, ObjectHandle root) {
  const auto it = std::find_if(moment.samples.begin(), moment.samples.end(),
                               [root](const Sample& sample) { return sample.root == root; });
  return it != moment.samples.end() ? &*it : nullptr;
}

LagHistory::Poses LagHistory::poses_between(const Sample* earlier, const Sample& later, double time) {
  if (earlier == nullptr || later.shown_at <= earlier->shown_at) return later.poses;
  const double share = (time - earlier->shown_at) / (later.shown_at - earlier->shown_at);
  return blended(earlier->poses, later.poses, static_cast<float>(share));
}

LagHistory::Poses LagHistory::poses_at(ObjectHandle root, double time) const {
  const Sample* earlier = nullptr;
  for (const Moment& moment : moments_) {
    const Sample* sample = sample_in(moment, root);
    if (sample == nullptr) continue;
    if (sample->shown_at >= time) return poses_between(earlier, *sample, time);
    earlier = sample;
  }
  return earlier != nullptr ? earlier->poses : Poses{};
}

std::vector<LagHistory::Placement> LagHistory::planned(const Scene& scene, double time) const {
  std::vector<Placement> placements;
  for (const ObjectHandle handle : tracked_) {
    if (scene.resolve(handle) == kNoObject) continue;
    for (const auto& [posed, world] : poses_at(handle, time)) {
      const ObjectId id = scene.resolve(posed);
      if (id != kNoObject) placements.push_back({depth_of(scene, id), id, world});
    }
  }
  // (A parent first: placing it moves what hangs from it, which is placed after.)
  std::stable_sort(placements.begin(), placements.end(),
                   [](const Placement& a, const Placement& b) { return a.depth < b.depth; });
  return placements;
}

bool LagHistory::rewind(Scene& scene, PhysicsWorld& physics, double time) {
  if (rewound_) return false;
  rewound_ = true;
  for (const Placement& placement : planned(scene, time)) {
    kept_.emplace_back(placement.id, scene.at(placement.id).local);
    scene.set_world_transform(placement.id, placement.world);
    if (physics.has_object(placement.id)) moved_bodies_.push_back(placement.id);
  }
  keep_motions(physics);
  for (const ObjectId body : moved_bodies_) physics.teleport(body, scene.world_transform(body));
  return true;
}

void LagHistory::keep_motions(const PhysicsWorld& physics) {
  for (const ObjectId body : moved_bodies_) {
    if (!moves_on_its_own(physics.body_type(body))) continue;
    motions_.push_back({body, physics.velocity(body), physics.angular_velocity(body), physics.sleeping(body)});
  }
}

void LagHistory::give_back_motions(const Scene& scene, PhysicsWorld& physics) const {
  for (const Motion& motion : motions_) {
    if (!scene.is_alive(motion.id) || !physics.has_object(motion.id)) continue;
    physics.set_velocity(motion.id, motion.velocity);
    physics.set_angular_velocity(motion.id, motion.angular_velocity);
    physics.set_sleeping(motion.id, motion.sleeping);
  }
}

void LagHistory::restore(Scene& scene, PhysicsWorld& physics) {
  // (Last placed first: each gets back the local it had.)
  for (auto kept = kept_.rbegin(); kept != kept_.rend(); ++kept) {
    if (scene.is_alive(kept->first)) scene.at(kept->first).local = kept->second;
  }
  for (const ObjectId body : moved_bodies_) {
    if (scene.is_alive(body)) physics.teleport(body, scene.world_transform(body));
  }
  give_back_motions(scene, physics);
  kept_.clear();
  moved_bodies_.clear();
  motions_.clear();
  rewound_ = false;
}

}  // namespace redgem
