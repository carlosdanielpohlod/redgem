#include "scene/animation/held_rotation.hpp"

namespace redgem {
namespace {

// How far each part of a quaternion may be from what was written and still be it: a float's
// rounding, far less than the slowest turn of a clip or a script in a frame.
constexpr float kRoundingTolerance = 1e-6f;

bool untouched(Quat found, Quat written) {
  return approx_equal(found.x, written.x, kRoundingTolerance) && approx_equal(found.y, written.y, kRoundingTolerance) &&
         approx_equal(found.z, written.z, kRoundingTolerance) && approx_equal(found.w, written.w, kRoundingTolerance);
}

}  // namespace

void HeldRotation::keep(const GameObject& bone) {
  written_ = bone.local.rotation;
  parent_ = bone.parent;
  turned_ = true;
}

void HeldRotation::undo(GameObject& bone) {
  bone.local.rotation = pose_behind(bone, bone.local.rotation);
  turned_ = false;
}

Quat HeldRotation::pose_behind(const GameObject& bone, Quat found) const {
  const bool of_the_turn = turned_ && bone.parent == parent_;
  if (!of_the_turn) return found;
  if (untouched(found, written_)) return pose_;
  // (What was added to the turned bone, in its own space, goes on its pose instead.)
  return normalize(pose_ * conjugate(written_) * found);
}

bool HeldRotation::changed(const GameObject& bone) const {
  return turned_ && !untouched(bone.local.rotation, written_);
}

}  // namespace redgem
