// Part of the Jolt world: who touches whom. Jolt says which bodies are in contact during a step;
// what began and what ended is worked out after it, and told as events.

#include "physics/jolt/jolt_physics_world.hpp"

#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>

#include <atomic>
#include <cstdint>
#include <iterator>
#include <utility>

#include "physics/physics_config.hpp"

namespace redgem::jolt {
namespace {

std::atomic<std::uint64_t> forget_looks{0};

ObjectId object_of(const JPH::Body& body) { return static_cast<ObjectId>(body.GetUserData()); }

// The one body a query looks at.
class OnlyBody final : public JPH::BodyFilter {
 public:
  explicit OnlyBody(const JPH::BodyID& body) : body_(body) {}
  bool ShouldCollide(const JPH::BodyID& body) const override { return body == body_; }

 private:
  JPH::BodyID body_;
};

// Whether a trigger has `other` inside it: some object, and not the trigger's own.
bool holds(ObjectId trigger, ObjectId other) { return other != kNoObject && other != trigger; }

}  // namespace

// The objects inside a trigger right now.
std::set<ObjectId> World::objects_inside(ObjectId id, const Record& trigger) const {
  JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
  const JPH::RMat44 transform = matrix_of(trigger.pose.position, trigger.pose.rotation);
  // Only moving things (characters, dynamic and kinematic bodies) its layer meets fire a trigger.
  const JPH::SpecifiedBroadPhaseLayerFilter broad_filter(broad_phase_layers::kMoving);
  const MovingThatMeet layer_filter(layers_, trigger.layer);
  system_.GetNarrowPhaseQuery().CollideShape(trigger.shape, JPH::Vec3::sReplicate(kUnitScale), transform,
                                             JPH::CollideShapeSettings(), JPH::RVec3::sZero(), collector, broad_filter,
                                             layer_filter);
  std::set<ObjectId> inside;
  for (const JPH::CollideShapeResult& hit : collector.mHits) {
    const ObjectId other = owner_of(hit.mBodyID2);
    if (holds(id, other)) inside.insert(other);
  }
  return inside;
}

void World::update_triggers() {
  for (const ObjectId id : triggers_) {
    Record& record = *find(id);  // (triggers_ holds the records that are triggers, and only those)
    std::set<ObjectId> now = objects_inside(id, record);
    append_trigger_changes(id, record.overlaps, now, events_);
    record.overlaps = std::move(now);
  }
}

void World::collect_contact_events() {
  std::set<ContactPair> current;
  {
    std::lock_guard<std::mutex> lock(contacts_mutex_);
    current.swap(current_contacts_);
  }
  keep_resting_contacts(current);
  append_contact_changes(previous_contacts_, current, events_);
  previous_contacts_ = std::move(current);
}

void World::keep_resting_contacts(std::set<ContactPair>& current) const {
  for (const ContactPair& pair : previous_contacts_) {
    if (rests_on(pair)) current.insert(pair);
  }
}

bool World::still_touch(const ContactPair& pair) const {
  if (!layers_.collide(layer(pair.first), layer(pair.second))) return false;
  const JPH::BodyInterface& bodies = system_.GetBodyInterface();
  const JPH::BodyID first = body_of(pair.first);
  JPH::CollideShapeSettings settings;
  settings.mMaxSeparationDistance = config::kRestingContactGap;
  JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> collector;
  const OnlyBody body_filter(body_of(pair.second));
  system_.GetNarrowPhaseQuery().CollideShape(bodies.GetShape(first), JPH::Vec3::sReplicate(kUnitScale),
                                             bodies.GetCenterOfMassTransform(first), settings, JPH::RVec3::sZero(),
                                             collector, {}, {}, body_filter);
  return collector.HadHit();
}

std::vector<ContactEvent> World::drain_events() { return std::exchange(events_, {}); }

void World::record_contact(ObjectId a, ObjectId b) {
  if (!between_two_objects(a, b)) return;
  std::lock_guard<std::mutex> lock(contacts_mutex_);
  current_contacts_.insert(ordered(a, b));
}

void World::record_character_contact(const JPH::CharacterVirtual* character, const JPH::BodyID& body) {
  if (replaying_) return;  // (what it met then was told of then)
  const auto it = character_owners_.find(character);
  if (it != character_owners_.end()) record_contact(it->second, owner_of(body));
}

void World::forget(ObjectId object) {
  erase_pairs_with(object, previous_contacts_);
  {
    std::lock_guard<std::mutex> lock(contacts_mutex_);
    erase_pairs_with(object, current_contacts_);
  }
  // (The triggers alone, not every object: destroying each of many thousands, or the whole world
  // at once, would otherwise take time for every other one.)
  triggers_.erase(object);
  forget_looks.fetch_add(triggers_.size(), std::memory_order_relaxed);
  for (const ObjectId trigger : triggers_) find(trigger)->overlaps.erase(object);
  for (auto it = character_owners_.begin(); it != character_owners_.end();) {
    it = it->second == object ? character_owners_.erase(it) : std::next(it);
  }
}

// What Jolt tells about rigid bodies (JPH::ContactListener).
void World::OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold&, JPH::ContactSettings&) {
  record_contact(object_of(a), object_of(b));
}

void World::OnContactPersisted(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold&,
                               JPH::ContactSettings&) {
  record_contact(object_of(a), object_of(b));
}

// What Jolt tells about characters (JPH::CharacterContactListener).
void World::OnContactAdded(const JPH::CharacterVirtual* character, const JPH::BodyID& body, const JPH::SubShapeID&,
                           JPH::RVec3Arg, JPH::Vec3Arg, JPH::CharacterContactSettings&) {
  record_character_contact(character, body);
}

void World::OnContactPersisted(const JPH::CharacterVirtual* character, const JPH::BodyID& body, const JPH::SubShapeID&,
                               JPH::RVec3Arg, JPH::Vec3Arg, JPH::CharacterContactSettings&) {
  record_character_contact(character, body);
}

}  // namespace redgem::jolt

namespace redgem {

std::uint64_t physics_forget_looks() { return jolt::forget_looks.load(std::memory_order_relaxed); }

}  // namespace redgem
