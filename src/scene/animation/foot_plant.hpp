#pragma once

// Feet that find the ground: on a ramp, on stairs or on a rock, each foot of a character goes as
// far up or down from its clips' pose as the ground under it is from where the character stands,
// leans to the slope, and the hips sink so that the lower foot gets there.

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "core/math.hpp"
#include "scene/animation/limb_reach.hpp"
#include "scene/scene.hpp"

namespace redgem {

inline constexpr float kPlantStep = 0.45f;  // meters, unless a game tells another

struct PlantOptions {
  float step = kPlantStep;                   // meters up or down from where the character stands a foot finds ground
  float tilt = 0.0f;                         // radians a foot leans to the slope at most
  std::optional<float> sole;                 // the height of the soles over the character's origin, when told
  std::uint32_t layers = ~std::uint32_t{0};  // the collision layers that are ground, a bit each
};

// A place on the ground, and the way its surface faces.
struct GroundSpot {
  Vec3 point;
  Vec3 normal = Vec3::up();
  ObjectHandle object = kNoHandle;  // what it is a place on, which may move; none for still ground
};

// What a character stands on this frame.
struct Footing {
  bool driven = false;    // its bones are the physics' (a ragdoll): left alone at once
  bool standing = false;  // not in the air
  Vec3 base;              // where it is drawn, at the height of its soles
  Vec3 shift;             // from where the scene has it to where it is drawn
  // The ground within `reach` meters straight down from a point, if there is any.
  std::function<std::optional<GroundSpot>(Vec3 from, float reach)> ground_under;
  // Where an object of the ground is drawn, if it is still there.
  std::function<std::optional<Transform>(ObjectHandle object)> where_is;
};

class FootPlants {
 public:
  static constexpr float kEaseSeconds = 0.25f;  // from the clips' pose to the ground, or back

  using FootingOf = std::function<Footing(ObjectId character, ObjectId hips, const PlantOptions&)>;

  // The character's feet find the ground from now on. Each has two bones over it, which hang from
  // the same hips (see hips_of).
  void plant(const Scene& scene, ObjectId character, const std::vector<ObjectId>& feet, const PlantOptions& options);
  // They go back to the clips' pose, easing out.
  void lift(const Scene& scene, ObjectId character);
  // Whether they find the ground, or are on their way back.
  bool planted(const Scene& scene, ObjectId character) const;

  // Puts the bones back in their pose.
  void undo(Scene& scene);
  // Looks for the ground under each foot, the bones in their pose, and eases toward it, `dt`
  // seconds on.
  void find_ground(const Scene& scene, float dt, const FootingOf& footing_of);
  // Places the hips and the feet, from their pose, over the ground last found.
  void apply(Scene& scene);

  // The pose behind `found`, a local transform of a bone this may have moved.
  Transform pose_behind(const Scene& scene, ObjectId bone, Transform found) const;
  // What a bone is now was set as its pose: nothing of this is on it.
  void forget(const Scene& scene, ObjectId bone);
  // The same of every bone `driven` by something else that is not as this left it.
  void forget_driven(const Scene& scene, const std::function<bool(ObjectId)>& driven);
  void clear();

 private:
  struct Foot {
    ObjectHandle bone = kNoHandle;
    float offset = 0.0f;       // meters up from its pose, eased
    Vec3 normal = Vec3::up();  // of the ground under it, eased
  };

  // The hips' local position, as HeldRotation is for a rotation.
  struct HeldPosition {
    bool moved = false;
    ObjectId parent = kNoObject;
    Vec3 written;
    Vec3 pose;

    Vec3 pose_behind(const GameObject& bone, Vec3 found) const;
    bool changed(const GameObject& bone) const;
  };

  // How the feet and the hips go after the ground in a frame.
  struct Follow {
    float rise = 0.0f;   // meters the body was lifted at once, where they stay behind
    float share = 0.0f;  // of the way left to the ground they go
  };

  // The place of the ground a character stood on, to tell where that place went since.
  struct Contact {
    GroundSpot spot;
    Vec3 local;  // the place in the object's own space (its scale left out)
  };

  struct Plant {
    ObjectHandle character = kNoHandle;
    ObjectHandle hips = kNoHandle;
    std::vector<Foot> feet;
    PlantOptions options;
    bool held = true;
    float weight = 0.0f;             // of the ground (1) against the clips' pose (0)
    float drop = 0.0f;               // meters the hips go down, eased (below 0 just after a step down)
    std::optional<Vec3> base;        // where the character stood last
    std::optional<Contact> contact;  // and on what
    HeldPosition hips_position;
  };

  Plant* with_hips(ObjectHandle hips);
  const Plant* under(const Scene& scene, ObjectId object) const;
  static bool carries(const Scene& scene, ObjectId object, const Plant& plant);
  static float lifted_at_once(const Plant& plant, const Footing& footing);
  static std::optional<Vec3> carried(const Contact& contact, const Footing& footing);
  static std::optional<Contact> contact_at(const std::optional<GroundSpot>& spot, const Footing& footing);
  static bool over(const Scene& scene, const Plant& plant);
  static bool whole(const Scene& scene, const Plant& plant);
  static std::vector<Foot> feet_of(const Scene& scene, const Plant& plant, const std::vector<ObjectId>& feet);
  static void ease_weight(Plant& plant, const Footing& footing, float dt);
  static void find_under(const Scene& scene, Plant& plant, const Footing& footing, float dt);
  static void ease_hips(Plant& plant, float down, const Follow& follow);
  static void ease_foot(Foot& foot, const std::optional<GroundSpot>& spot, float base, const Follow& follow);
  void place(Scene& scene, Plant& plant);
  static ReachGoal goal_of(const Scene& scene, const Plant& plant, const Foot& foot);
  static void move_hips(Scene& scene, Plant& plant);
  void release(const Scene& scene, const Plant& plant);
  Plant* find(const Scene& scene, ObjectId character);

  std::vector<Plant> plants_;
  LimbReaches legs_;  // bend the knees
};

// What both legs of a character hang from: the bone over the two over `foot`, or kNoObject.
ObjectId hips_of(const Scene& scene, ObjectId foot);

}  // namespace redgem
