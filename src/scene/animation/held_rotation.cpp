#include "scene/animation/held_rotation.hpp"

namespace redgem {
namespace {

constexpr float kRotationTolerance = 1e-5f;  // a local rotation this close to what was written is it

}  // namespace

void HeldRotation::restore(GameObject& bone, bool after_scripts) {
  pose_ = pose_of(bone, after_scripts);
  bone.local.rotation = pose_;
}

void HeldRotation::keep(const GameObject& bone) {
  written_ = bone.local.rotation;
  turned_ = true;
}

Quat HeldRotation::pose_of(const GameObject& bone, bool after_scripts) const {
  if (!turned_) return bone.local.rotation;
  if (approx_equal(bone.local.rotation, written_, kRotationTolerance)) return pose_;
  // (What the scripts added to the turned bone, in its own space, goes on its pose instead.)
  const Quat added = conjugate(written_) * bone.local.rotation;
  return after_scripts ? normalize(pose_ * added) : bone.local.rotation;
}

}  // namespace redgem
