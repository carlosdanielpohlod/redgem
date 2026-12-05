// Which casters stand still for the kept far shadow cascades: when one settles, and where a held one
// that moves, goes or settles draws the cascades again.
#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

#include "render/still_casters.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr std::uint64_t kFirstFrame = 1;
constexpr int kMesh = 3;
constexpr int kOtherMesh = 4;
constexpr float kRadius = 0.5f;
constexpr Vec3 kHere{1.0f, 0.0f, 2.0f};
constexpr Vec3 kThere{5.0f, 0.0f, 2.0f};
constexpr ObjectHandle kOwner{7, 70};
constexpr ObjectHandle kNextOwner{7, 71};  // a new object in the same slot
constexpr std::uint64_t kTwice = 2;        // twice over: long past settling, or two frames on

CasterLook look_at(Vec3 position, ObjectHandle owner = kOwner, int mesh = kMesh) {
  redgem::Transform world;
  world.position = position;
  return {owner, world, mesh, {position, kRadius}, false};
}

// Notes the same look every frame from `from` to `to` (inclusive); returns whether it moved on the last.
bool note_still(CasterState& state, const CasterLook& look, std::uint64_t from, std::uint64_t to,
                std::vector<BoundingSphere>& changes) {
  bool moving = true;
  for (std::uint64_t frame = from; frame <= to; ++frame) moving = note_caster(state, look, frame, changes);
  return moving;
}

// A caster noted standing still from the first frame until it has just settled.
CasterState settled_caster(std::vector<BoundingSphere>& changes) {
  CasterState state;
  note_still(state, look_at(kHere), kFirstFrame, kFirstFrame + kSettleFrames, changes);
  changes.clear();
  return state;
}

}  // namespace

TEST_CASE("a caster moves until it has stood still for the settling frames, and its settling is a change") {
  CasterState state;
  std::vector<BoundingSphere> changes;
  CHECK(note_still(state, look_at(kHere), kFirstFrame, kFirstFrame + kSettleFrames - 1, changes));
  CHECK(changes.empty());  // a new caster is in no kept cascade yet
  CHECK_FALSE(settled(state, kFirstFrame + kSettleFrames - 1));
  CHECK_FALSE(note_caster(state, look_at(kHere), kFirstFrame + kSettleFrames, changes));
  REQUIRE(changes.size() == 1);
  CHECK(changes[0].center.x == doctest::Approx(kHere.x));
  // Settled, it stays held without another change.
  changes.clear();
  CHECK_FALSE(note_caster(state, look_at(kHere), kFirstFrame + kSettleFrames + 1, changes));
  CHECK(changes.empty());
}

TEST_CASE("a held caster that moves, turns into another mesh or another object is a change where it was held") {
  for (const CasterLook& changed : {look_at(kThere), look_at(kHere, kOwner, kOtherMesh), look_at(kHere, kNextOwner)}) {
    std::vector<BoundingSphere> changes;
    CasterState state = settled_caster(changes);
    CHECK(note_caster(state, changed, kFirstFrame + kSettleFrames + 1, changes));
    REQUIRE(changes.size() == 1);
    CHECK(changes[0].center.x == doctest::Approx(kHere.x));
  }
}

TEST_CASE("a caster that keeps moving never settles, and its moves change nothing held") {
  CasterState state;
  std::vector<BoundingSphere> changes;
  for (std::uint64_t frame = kFirstFrame; frame <= kFirstFrame + kSettleFrames * kTwice; ++frame) {
    const Vec3 at{static_cast<float>(frame), 0.0f, 0.0f};
    CHECK(note_caster(state, look_at(at), frame, changes));
  }
  CHECK(changes.empty());
}

TEST_CASE("a caster posed by bones or shape keys moves every frame, standing where it stands") {
  CasterState state;
  std::vector<BoundingSphere> changes;
  CasterLook posed = look_at(kHere);
  posed.animated = true;
  CHECK(note_still(state, posed, kFirstFrame, kFirstFrame + kSettleFrames * kTwice, changes));
  CHECK(changes.empty());
}

TEST_CASE("a held caster that goes, hides or stops casting is a change; one not yet held is none") {
  std::vector<BoundingSphere> changes;
  CasterState held = settled_caster(changes);
  note_no_caster(held, kFirstFrame + kSettleFrames + 1, changes);
  REQUIRE(changes.size() == 1);
  CHECK(changes[0].center.x == doctest::Approx(kHere.x));
  CHECK(held.still_since == 0);
  changes.clear();
  CasterState fresh;
  note_caster(fresh, look_at(kHere), kFirstFrame, changes);
  note_no_caster(fresh, kFirstFrame + 1, changes);
  note_no_caster(fresh, kFirstFrame + kTwice, changes);  // (and a slot that stays empty)
  CHECK(changes.empty());
}
