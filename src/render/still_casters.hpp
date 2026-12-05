#pragma once

// Which casters stand still, for the far shadow cascades kept from frame to frame
// (shadow_cascades.hpp): an object that has not changed for kSettleFrames is held in them, and
// one that moves, or has not stood still that long yet, is drawn over them every frame. A held
// caster that moves or goes, and one that settles, draws the kept cascades it is in again. No
// window and no graphics card needed, so it can be tested.

#include <cstdint>
#include <vector>

#include "render/visibility.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/transform.hpp"

namespace redgem::render_math {

// Frames a caster stands still before the kept cascades hold it: one that moves now and then (a
// door, a car at a light) is not drawn into them again each time.
inline constexpr std::uint64_t kSettleFrames = 30;

// One object as a frame's shadows see it.
struct CasterLook {
  ObjectHandle owner;
  Transform world;
  int mesh = kNoIndex;
  BoundingSphere sphere;
  bool animated = false;  // posed by bones or shape keys: it may change every frame without moving
};

// What the frames before knew of one object's caster.
struct CasterState {
  ObjectHandle owner;
  Transform world;
  int mesh = kNoIndex;
  BoundingSphere sphere;
  std::uint64_t still_since = 0;  // the frame it last changed on (0: no caster)
};

// Whether a caster has stood still long enough by `frame` to be held.
bool settled(const CasterState& state, std::uint64_t frame);

// Notes an object that casts a shadow on `frame` (frames count from 1), and returns whether it
// moves: drawn over the kept cascades instead of held in them. Where it was held and changed, or
// where it settles, goes into `changes`.
bool note_caster(CasterState& state, const CasterLook& look, std::uint64_t frame, std::vector<BoundingSphere>& changes);

// Notes that a slot casts no shadow on `frame` (gone, hidden, or casting none): where it was held,
// if it was, goes into `changes`.
void note_no_caster(CasterState& state, std::uint64_t frame, std::vector<BoundingSphere>& changes);

}  // namespace redgem::render_math
