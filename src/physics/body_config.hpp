#pragma once

#include <string>
#include <vector>

#include "physics/buoyancy.hpp"
#include "physics/collision_layers.hpp"
#include "physics/physics_config.hpp"
#include "scene/scene_desc.hpp"
#include "scene/property.hpp"

namespace redgem {

enum class BodyType { None, Static, Dynamic, Kinematic, Character, Vehicle };
enum class ColliderShape { Box, Sphere, Capsule, Mesh };

enum class VehicleDrive { All, Front, Rear };

// How a vehicle drives (its props `drive`, `engine_torque`, `suspension_travel`,
// `suspension_frequency`, `suspension_damping`, `tire_grip`, the `gear_*` ones, the torque
// curve's and the engine revs'): the front wheels always steer, the rear ones always take the
// hand brake.
struct VehicleTuning {
  VehicleDrive drive = VehicleDrive::All;
  float engine_torque = config::kVehicleEngineMaxTorque;  // newton meters, shared by the driven axles
  float suspension_travel = config::kVehicleSuspensionMaxLength - config::kVehicleSuspensionMinLength;  // meters
  float suspension_frequency = config::kVehicleSuspensionFrequency;  // bounces a second
  float suspension_damping = config::kVehicleSuspensionDamping;      // 0 none to 1 just enough
  float tire_grip = config::kVehicleTireGrip;                        // times the usual car's hold on the road: 0 is ice
  int gear_count = config::kVehicleGearCount;                        // forward gears, first to top
  float first_gear_ratio = config::kVehicleFirstGearRatio;           // engine turns per gearbox turn in first
  float top_gear_ratio = config::kVehicleTopGearRatio;               // and in top gear, the ones between evenly spaced
  float low_rpm_torque = config::kVehicleLowRpmTorque;               // share of `engine_torque` at low revs
  float torque_peak_at = config::kVehicleTorquePeakAt;               // share of the redline where the peak sits
  float high_rpm_torque = config::kVehicleHighRpmTorque;             // share of `engine_torque` at the redline
  float redline_rpm = config::kVehicleRedlineRpm;                    // revs a minute its engine cannot pass
  float shift_up_rpm = config::kVehicleShiftUpRpm;                   // revs it shifts up at, in every gear
  float shift_down_rpm = config::kVehicleShiftDownRpm;               // and the revs it shifts down at
};

// What a Blender object asks for through its custom properties.
struct BodyConfig {
  BodyType type = BodyType::None;
  ColliderShape collider = ColliderShape::Box;
  bool trigger = false;
  float mass = 0.0f;
  // Kilograms per cubic meter, as a whole: what water does to it (physics/buoyancy.hpp). Less
  // than water's 1000 floats, more sinks.
  float density = kDefaultBodyDensity;
  // A collision layer's name (physics/collision_layers.hpp); one the game lacks means the default
  // layer (bodies::create warns of it).
  std::string layer = kDefaultLayerName;
  VehicleTuning vehicle;  // vehicles only
  std::vector<std::string> warnings;

  bool wants_physics() const { return type != BodyType::None || trigger; }
};

// Rules:
//  - `trigger = true` creates a trigger volume (the body type is ignored, with a warning if set).
//  - `collider` without `body` means a static body.
//  - `body` without `collider` uses a box, or a capsule for characters.
//  - mesh colliders are only allowed on static bodies.
//  - vehicles always use a box chassis; their wheels are child objects with `wheel = true`.
BodyConfig body_config_from_props(const PropertyMap& props);

// Whether forces move a body of that type: dynamic bodies, and vehicles (whose chassis is one).
bool is_dynamic(BodyType type);

// What the `body` property calls a type (scene/props.hpp has the words).
const char* body_type_name(BodyType type);

// The box an object without a mesh (an empty) collides as and is drawn as: a small cube around it.
Bounds default_collider_bounds();

}  // namespace redgem
