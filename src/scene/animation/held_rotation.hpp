#pragma once

// A bone's rotation that something turns on top of its pose, frame after frame (a head aimed, a
// limb that reaches): tells the pose its clips or a script gave it from what was left there.

#include "core/math.hpp"
#include "scene/scene.hpp"

namespace redgem {

class HeldRotation {
 public:
  // Takes the bone's rotation as it is now as its pose, before it is turned.
  void take_pose(const GameObject& bone) { pose_ = bone.local.rotation; }
  // And now as the turned one.
  void keep(const GameObject& bone);
  // Puts the bone back in its pose (nothing when it was not turned since the last time). What a
  // script added to the turned bone (a nod, a recoil) goes on that pose. One hung from another
  // object meanwhile stays as it is found: its rotation is of another space.
  void undo(GameObject& bone);
  // The pose behind `found`, a rotation of the turned bone.
  Quat pose_behind(const GameObject& bone, Quat found) const;
  // The bone's rotation of now was set as a pose of its own (a checkpoint's): nothing to undo.
  void forget() { turned_ = false; }
  // Whether the bone is not as it was left.
  bool changed(const GameObject& bone) const;
  bool turned() const { return turned_; }
  Quat pose() const { return pose_; }

 private:
  bool turned_ = false;          // whether `written_` is what was left on the bone
  ObjectId parent_ = kNoObject;  // what the bone hung from then
  Quat written_;                 // the bone's local rotation, turned
  Quat pose_;                    // and before it was turned
};

}  // namespace redgem
