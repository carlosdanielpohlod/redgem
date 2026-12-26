#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/math.hpp"
#include "physics/body_config.hpp"
#include "physics/body_limit.hpp"
#include "physics/debug_geometry.hpp"
#include "physics/physics_config.hpp"
#include "physics/collision_layers.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/transform.hpp"

namespace redgem {

struct WheelDesc {
  ObjectHandle object;  // the child object that renders the wheel (kept for the vehicle's life)
  Vec3 center;          // wheel center in the chassis' (unscaled) local space
  float radius = 0.0f;
  float width = 0.0f;
};

struct BodyDesc {
  ObjectId object = kNoObject;
  BodyConfig config;
  Transform world;                 // includes scale, baked into the collider
  Bounds bounds;                   // local mesh bounds; drive the collider size
  const MeshDesc* mesh = nullptr;  // required for mesh colliders
  std::vector<WheelDesc> wheels;   // vehicles only
};

// Driver controls, each in -1..1 (brakes 0..1). Positive steering turns right.
struct VehicleInput {
  float throttle = 0.0f;
  float steering = 0.0f;
  float brake = 0.0f;
  float handbrake = 0.0f;
};

struct WheelPose {
  ObjectHandle object;
  Transform world;  // scale is not tracked
};

enum class ContactPhase { Enter, Exit };

struct ContactEvent {
  ObjectId self = kNoObject;  // for triggers: the trigger volume
  ObjectId other = kNoObject;
  ContactPhase phase = ContactPhase::Enter;
  bool trigger = false;
};

// What a ray, a cast or an overlap found: the object, a point of its surface there, the surface's
// normal (pointing out of it) and how far along the query that is.
struct RaycastHit {
  ObjectId object = kNoObject;
  Vec3 point;
  Vec3 normal;
  float distance = 0.0f;
};

// What a query looks at: bodies on the layers of `layers`, but none of the objects in `ignore`
// (and with `moving_only`, none of the static ones either: what moves, characters included).
struct QueryFilter {
  LayerMask layers = kAllLayers;
  std::vector<ObjectId> ignore;
  bool moving_only = false;
};

// The shape swept by a cast, or tested by an overlap.
enum class QueryShapeKind { Sphere, Box, Capsule };
struct QueryShape {
  QueryShapeKind kind = QueryShapeKind::Sphere;
  float radius = 0.0f;  // spheres and capsules
  float height = 0.0f;  // capsules, from end to end along their own y
  Vec3 half_extents;    // boxes
  Quat rotation = Quat::identity();
};

// Joints hold two bodies together, or one body to the world.
//   fixed     glued as they are
//   hinge     turning around an axis through the anchor (a door), between limits, maybe by a motor
//   slider    sliding along an axis (a drawer), between limits
//   point     turning every way around the anchor (a ball and socket)
//   distance  kept between `min_distance` and `max_distance` apart (a rope, or with a spring, a bungee)
enum class JointKind { Fixed, Hinge, Slider, Point, Distance };
using JointId = std::uint32_t;
inline constexpr JointId kNoJoint = 0;

struct JointDesc {
  JointKind kind = JointKind::Fixed;
  ObjectId a = kNoObject;
  ObjectId b = kNoObject;  // kNoObject: the world
  Vec3 anchor;             // world space; on `a` for a distance joint
  Vec3 anchor_b;           // distance joints: the point on `b` (or in the world), world space
  Vec3 axis = Vec3::up();  // hinges and sliders, world space
  // Hinges: radians from where it starts, low in -pi..0, high in 0..pi; sliders: meters from where
  // it starts, low <= 0 <= high. None: free.
  std::optional<std::pair<float, float>> limits;
  float motor_speed = 0.0f;   // hinges: radians per second
  float motor_torque = 0.0f;  // hinges: newton meters at most; 0: no motor
  float min_distance = 0.0f;  // distance joints
  float max_distance = 0.0f;
  float spring_frequency = 0.0f;  // distance joints: hertz; 0: a stiff rope
  float spring_damping = 0.0f;    // 0 bounces on, 1 settles at once
  // Newtons pulling it apart, or newton meters twisting it; 0: it never breaks.
  float break_force = 0.0f;
};

// How many joints a world holds, and how many have broken since it was made.
struct JointCounts {
  int there = 0;
  int broken = 0;
};

// What a character is doing: where it is, how fast it goes, and whether it stands on something.
struct CharacterState {
  Vec3 position;
  Vec3 velocity;
  bool grounded = false;
};

// How a character moves in one step: its velocity of its own (horizontal, from a script), the
// speed of a jump when it jumps then (only from the ground), and how much further it goes on top
// of that (root motion).
struct CharacterStep {
  Vec3 move;
  std::optional<float> jump;
  Vec3 displacement;
};

// Physics backend as seen by the engine. Static, kinematic and trigger poses follow the scene;
// dynamic bodies, vehicles and characters drive the scene.
class PhysicsWorld {
 public:
  virtual ~PhysicsWorld() = default;

  // Returns an error message when the body cannot be created.
  virtual std::optional<std::string> add_object(const BodyDesc& desc) = 0;
  virtual void remove_object(ObjectId object) = 0;
  virtual bool has_object(ObjectId object) const = 0;
  virtual BodyType body_type(ObjectId object) const = 0;
  virtual bool is_trigger(ObjectId object) const = 0;
  // Read-only world-space tessellation of actual colliders, not render mesh bounds. Only requested
  // by an enabled editor view; a hard ceiling and per-collider quotas bound its work and output.
  virtual PhysicsDebugGeometry debug_geometry(std::size_t triangle_limit = kMaxPhysicsDebugTriangles) const = 0;

  // Kinematic bodies move there during the next step; trigger volumes are placed there.
  virtual void set_target_pose(ObjectId object, const Transform& world) = 0;
  // Instantly moves a body (e.g. a script assigned its position). Moving bodies also stop.
  virtual void teleport(ObjectId object, const Transform& world) = 0;
  // Turns a body in place, keeping its velocity (characters stay upright and ignore it).
  virtual void set_body_rotation(ObjectId object, Quat rotation) = 0;
  virtual void step(float dt) = 0;
  // Current simulated pose of dynamic bodies and characters (scale is not tracked).
  virtual std::optional<Transform> simulated_pose(ObjectId object) const = 0;
  // Contact and trigger enter/exit events produced by the last steps, in deterministic order.
  virtual std::vector<ContactEvent> drain_events() = 0;

  // The box around an object's body (a character's too), in world space as its collider is now;
  // none for an object without one.
  virtual std::optional<Bounds> body_bounds(ObjectId object) const = 0;
  // Where its body is now, and how it is turned (a character's is not): for a kinematic one, as the
  // last step left it (its object may have been moved since); none for an object without one.
  virtual std::optional<Transform> body_pose(ObjectId object) const = 0;

  // Rigid bodies.
  virtual Vec3 velocity(ObjectId object) const = 0;
  virtual void set_velocity(ObjectId object, Vec3 velocity) = 0;
  virtual void add_impulse(ObjectId object, Vec3 impulse) = 0;

  // Characters. The horizontal velocity persists until changed; gravity is applied by the engine.
  virtual void set_character_move(ObjectId object, Vec3 horizontal_velocity) = 0;
  // Moves a character this much further (horizontally) during its next step, on top of its move:
  // it slides along what it meets on the way. Offsets add up until a step goes through them.
  virtual void add_character_displacement(ObjectId object, Vec3 offset) = 0;
  // The bodies a character carries (kinematic bodies under it, such as a box in its hand): it
  // neither bumps into them, stands on them nor is pushed by them. Replaces the ones said before.
  virtual void set_carried_bodies(ObjectId character, const std::vector<ObjectId>& carried) = 0;
  // Jumps on the next step if the character is grounded then.
  virtual void character_jump(ObjectId object, float speed) = 0;
  virtual bool character_grounded(ObjectId object) const = 0;
  // Gives a character an upright capsule this tall (end to end) and this wide, with its feet where
  // they were (to crouch, and to stand up again). A capsule that would grow into something (a
  // ceiling over a crouching character) is refused. True when the shape changed: false for one
  // refused, one it already has, a measure that is not a positive number, a height under twice
  // the radius, or an object that is not a character.
  virtual bool resize_character(ObjectId object, float height, float radius) = 0;
  // What a character is doing (where it is, how fast it goes, whether it stands on something),
  // to be put back later: to replay its moves from there (prediction). None for an object that is
  // not a character.
  virtual std::optional<CharacterState> character_state(ObjectId object) const = 0;
  // Puts a character there, at that speed, and finds again what it stands on from there. False for
  // an object that is not a character.
  virtual bool set_character_state(ObjectId object, Vec3 position, Vec3 velocity) = 0;
  // Steps one character alone by `dt`, as a world step does (gravity, sliding along what it meets),
  // moving as `step` says instead of as it was told for the world's next step (which is kept for
  // that step: its move, a jump asked for, root motion). Everything else is left where it is;
  // nothing it touches is pushed, and no contact is told of: it goes over moves already made.
  // False for an object that is not a character, or a `dt` that is not more than 0.
  virtual bool simulate_character(ObjectId object, float dt, const CharacterStep& step) = 0;

  // Vehicles. Wheels are driven by the simulation and reported for rendering.
  virtual void set_vehicle_input(ObjectId object, const VehicleInput& input) = 0;
  // Signed speed along the vehicle's forward axis, in m/s.
  virtual float vehicle_forward_speed(ObjectId object) const = 0;
  virtual std::vector<WheelPose> wheel_poses(ObjectId object) const = 0;

  // Forces on rigid bodies; anything else is left alone. A force (and a torque) acts during the next
  // step only: keep adding it every fixed_update to keep pushing.
  virtual void add_force(ObjectId object, Vec3 force) = 0;
  // A force pushing at a point (world space): off the center of mass, it also turns the body.
  virtual void add_force_at(ObjectId object, Vec3 force, Vec3 point) = 0;
  virtual void add_torque(ObjectId object, Vec3 torque) = 0;
  // Radians per second around each axis.
  virtual Vec3 angular_velocity(ObjectId object) const = 0;
  virtual void set_angular_velocity(ObjectId object, Vec3 velocity) = 0;
  virtual float mass(ObjectId object) const = 0;
  // Its inertia scales with it, so the body keeps how it turns.
  virtual void set_mass(ObjectId object, float mass) = 0;
  // Turns a dynamic body kinematic, or a kinematic one dynamic; false (and nothing changes) for
  // any other body or type.
  virtual bool set_body_type(ObjectId object, BodyType type) = 0;
  // How much of the world's gravity pulls the body: 0 floats, 1 is normal.
  virtual float gravity_scale(ObjectId object) const = 0;
  virtual void set_gravity_scale(ObjectId object, float scale) = 0;
  // A sleeping body is not simulated until something touches it, or it is woken.
  virtual void set_sleeping(ObjectId object, bool sleeping) = 0;
  virtual bool sleeping(ObjectId object) const = 0;

  // Collision layers: the game's, and the one each object is on (kDefaultLayer for an object
  // without a body). A layer that is not one of the game's is ignored.
  virtual const CollisionLayers& layers() const = 0;
  virtual std::size_t layer(ObjectId object) const = 0;
  virtual void set_layer(ObjectId object, std::size_t layer) = 0;

  // Queries. Triggers are never found; hits come nearest first (the same object once, at its
  // nearest), at most config::kMaxQueryHits of them.
  virtual std::optional<RaycastHit> raycast(Vec3 origin, Vec3 direction, float max_distance,
                                            const QueryFilter& filter) const = 0;
  std::optional<RaycastHit> raycast(Vec3 origin, Vec3 direction, float max_distance, ObjectId ignore) const {
    return raycast(origin, direction, max_distance, QueryFilter{kAllLayers, {ignore}});
  }
  virtual std::vector<RaycastHit> raycast_all(Vec3 origin, Vec3 direction, float max_distance,
                                              const QueryFilter& filter) const = 0;
  // The first thing a shape moving from `from` to `to` touches (distance along the way; a hit at
  // 0 overlaps it at the start).
  virtual std::optional<RaycastHit> shape_cast(const QueryShape& shape, Vec3 from, Vec3 to,
                                               const QueryFilter& filter) const = 0;
  // What a shape at `center` overlaps (distance from the center to each point).
  virtual std::vector<RaycastHit> overlap(const QueryShape& shape, Vec3 center, const QueryFilter& filter) const = 0;

  // The level alone: its static bodies (floors, walls, terrain), on every layer, as navigation
  // bakes them. Every surface a ray crosses, nearest first, at most config::kMaxQueryHits of them
  // (a body may be crossed more than once: each floor of a building made as one mesh; a solid
  // shape where the ray goes in). And whether a shape at `center` overlaps any of them.
  virtual std::vector<RaycastHit> static_surfaces(Vec3 origin, Vec3 direction, float max_distance) const = 0;
  // Whether a static body stands between two points (a wall muffling a sound, or a noise an NPC
  // hears): a ray each way through the static bodies above, since a one-sided surface is crossed
  // one way only. A body either point is on or in (the ground under it) is no wall.
  bool static_between(Vec3 from, Vec3 to) const;
  virtual bool overlaps_static(const QueryShape& shape, Vec3 center) const = 0;
  // The box around the static bodies, in world space, as their colliders are (not valid when there
  // are none).
  virtual Bounds static_bounds() const = 0;
  // Rebuilds the tree queries search, which adding bodies one by one leaves unbalanced: for a burst
  // of queries (a navigation bake) right after a scene's bodies were made.
  virtual void optimize_broad_phase() = 0;

  // Joints, between rigid bodies (at least one of them dynamic: one between bodies that have all
  // been made kinematic since holds nothing until one is dynamic again). A joint goes when either
  // of its objects does, and breaks (goes, and is told broken) when pulled or twisted harder than
  // its break force.
  // Ids are never given twice by a world.
  virtual std::variant<JointId, std::string> add_joint(const JointDesc& desc) = 0;
  virtual void remove_joint(JointId joint) = 0;
  virtual bool has_joint(JointId joint) const = 0;
  virtual bool joint_broken(JointId joint) const = 0;
  // Every joint the world holds, whoever made it (the scene's objects, a script), and every
  // one that broke.
  virtual JointCounts joint_counts() const = 0;
  virtual void set_joint_enabled(JointId joint, bool enabled) = 0;
  virtual bool joint_enabled(JointId joint) const = 0;
  virtual void set_joint_break_force(JointId joint, float force) = 0;
  virtual float joint_break_force(JointId joint) const = 0;
  // Hinges only: the motor (no motor at 0 torque), and how far it turned from where it started.
  virtual void set_hinge_motor(JointId joint, float speed, float max_torque) = 0;
  virtual float hinge_angle(JointId joint) const = 0;
};

// A world of at most `max_bodies` bodies (physics/body_limit.hpp; kept within its bounds), whose
// steps `threads` solve (see config::kDefaultPhysicsThreads): every count gives the same world,
// step after step; more only finish a step of a large one sooner.
std::unique_ptr<PhysicsWorld> create_jolt_physics_world(Vec3 gravity, const CollisionLayers& layers = {},
                                                        std::uint32_t max_bodies = kDefaultMaxBodies,
                                                        int threads = config::kDefaultPhysicsThreads);

// How many records of other objects forgetting objects (destroyed, or their world taken apart)
// has looked at so far, in every world of the program: for the tests of what that costs.
std::uint64_t physics_forget_looks();

}  // namespace redgem
