#pragma once

// Inverse kinematics of a limb: a hand on a rail or on the second grip of a rifle, a foot on a
// step. The two bones over the hand (or foot) turn so that it lies on a point, on top of the pose
// its clips gave it, easing in as it starts and out as it is let go.

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "core/math.hpp"
#include "scene/animation/held_rotation.hpp"
#include "scene/scene.hpp"

namespace redgem {

// A limb's three joints in the world: shoulder, elbow and hand, or hip, knee and foot.
struct LimbJoints {
  Vec3 root;
  Vec3 middle;
  Vec3 end;
};

// Where the joints lie once the end is on `target`, or as near as the two bones (whose lengths
// stay) let it. The limb bends toward `pole` (a point in the world) when there is one, and
// otherwise the way it is bent already.
LimbJoints reached_joints(const LimbJoints& limb, Vec3 target, const std::optional<Vec3>& pole);

// What a limb reaches for.
struct ReachGoal {
  ObjectHandle object = kNoHandle;  // followed as it moves, when there is one
  Vec3 point;                       // and otherwise a point in the world
  std::optional<Vec3> pole;
  Vec3 ahead;                    // the side a limb its pose holds straight bends to, if it has one
  std::optional<Quat> rotation;  // the end bone's, in the world; its pose's when there is none
  float weight = 1.0f;           // how much of the way from its pose (0) to the goal (1)
  bool eased = true;             // whether it goes there and back little by little, or at once
};

class LimbReaches {
 public:
  static constexpr float kEaseSeconds = 0.25f;  // to reach all the way from the pose, or back

  // The end bone, with the two over it, reaches for `goal`. Both must be there (see limb_root).
  void reach(const Scene& scene, ObjectId end, const ReachGoal& goal);
  // Lets the limb go back to its pose, easing out.
  void release(const Scene& scene, ObjectId end);
  // Whether the limb reaches for something, or is on its way back.
  bool reaching(const Scene& scene, ObjectId end) const;
  // Puts every limb back in its pose: before the clips pose it anew, and before it is placed again.
  // The last placed goes first, as limbs may share bones.
  void undo(Scene& scene);
  // The pose behind `found`, a rotation of a bone this may have turned.
  Quat pose_behind(const Scene& scene, ObjectId bone, Quat found) const;
  // A bone's rotation of now was set as its pose: nothing of this is on it.
  void forget(const Scene& scene, ObjectId bone);
  // The same of every bone that is not as this left it, of those `driven` by something else (the
  // physics, which says where they are).
  void forget_driven(const Scene& scene, const std::function<bool(ObjectId)>& driven);
  // The rotations of every bone of its limbs.
  std::vector<std::pair<ObjectId, Quat>> rotations(const Scene& scene) const;
  // Places every limb from its pose, `dt` seconds on (0: nothing eases), in the order they first
  // reached: one that holds what another carries starts after it.
  void apply(Scene& scene, float dt);
  // Whether an object is a bone of a limb that reaches, or hangs from one.
  bool carries(const Scene& scene, ObjectId object) const;
  // A new scene: nothing reaches.
  void clear() { reaches_.clear(); }

 private:
  static constexpr std::size_t kBones = 3;
  using Bones = std::array<ObjectId, kBones>;      // root, middle, end
  using Chain = std::array<ObjectHandle, kBones>;  // the same, for as long as they live

  struct Reach {
    Chain chain;
    ReachGoal goal;
    float weight = 0.0f;  // eases toward the goal's, or 0 once released
    bool held = true;
    std::array<HeldRotation, kBones> rotations;

    bool let_go() const { return !held && weight <= 0.0f; }  // all the way back in its pose
  };

  // The limb that ends in a bone as it hangs now; kNoHandle for bones there are not.
  static Chain chain_of(const Scene& scene, ObjectId end);
  // Whether the limb's bones are all there, hanging from each other as when it first reached.
  static bool whole(const Scene& scene, const Chain& chain);
  // The limb's bones, whose rotations of now are their pose.
  static Bones take_poses(const Scene& scene, Reach& reach);
  // Places one limb; false once it is eased all the way out, or not whole any more.
  static bool place(Scene& scene, Reach& reach, float dt);
  static void follow_object(const Scene& scene, Reach& reach, ObjectId root);
  static void bend(Scene& scene, const Bones& bones, const Reach& reach);
  static void ease(Reach& reach, float dt);
  Reach* find(const Chain& chain);

  std::vector<Reach> reaches_;
};

// The bone two over `end` (the shoulder of a hand), or kNoObject.
ObjectId limb_root(const Scene& scene, ObjectId end);

}  // namespace redgem
