#pragma once

// A bone's rotation that something turns on top of its pose, frame after frame (a head aimed, a
// limb that reaches): tells the pose its clips or a script gave it from what was left there.

#include "core/math.hpp"
#include "scene/scene.hpp"

namespace redgem {

class HeldRotation {
 public:
  // Puts the bone back in its pose of this frame: what the clips or a script set, or what it had
  // before it was turned. After the scripts, what one added to the turned bone goes on that pose.
  void restore(GameObject& bone, bool after_scripts);
  // Takes the bone's rotation as it is now as the turned one.
  void keep(const GameObject& bone);
  bool turned() const { return turned_; }
  Quat pose() const { return pose_; }

 private:
  Quat pose_of(const GameObject& bone, bool after_scripts) const;

  bool turned_ = false;  // whether `written_` is what was left on the bone
  Quat written_;         // the bone's local rotation, turned
  Quat pose_;            // and before it was turned
};

}  // namespace redgem
