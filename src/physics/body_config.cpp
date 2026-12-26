#include "physics/body_config.hpp"

#include <cmath>
#include <optional>
#include <sstream>

#include "physics/physics_config.hpp"
#include "scene/props.hpp"

namespace redgem {
namespace {

constexpr const char* kNoBody = "none";  // said in messages only
constexpr const char* kUnknownBody = "unknown";

// What the `body` property calls each type. An object without the property has none; "none"
// itself cannot be asked for.
struct BodyTypeName {
  BodyType type;
  const char* name;
};
constexpr BodyTypeName kBodyTypeNames[] = {
    {BodyType::None, kNoBody},
    {BodyType::Static, props::kBodyStatic},
    {BodyType::Dynamic, props::kBodyDynamic},
    {BodyType::Kinematic, props::kBodyKinematic},
    {BodyType::Character, props::kBodyCharacter},
    {BodyType::Vehicle, props::kBodyVehicle},
};

struct ColliderName {
  ColliderShape shape;
  const char* name;
};
constexpr ColliderName kColliderNames[] = {
    {ColliderShape::Box, props::kColliderBox},
    {ColliderShape::Sphere, props::kColliderSphere},
    {ColliderShape::Capsule, props::kColliderCapsule},
    {ColliderShape::Mesh, props::kColliderMesh},
};

// ("none" is what an object without the property has: it cannot be asked for.)
bool asked_for_by(const BodyTypeName& known, const std::string& name) {
  return known.type != BodyType::None && name == known.name;
}

std::optional<BodyType> parse_body_type(const std::string& name) {
  for (const BodyTypeName& known : kBodyTypeNames) {
    if (asked_for_by(known, name)) return known.type;
  }
  return std::nullopt;
}

std::optional<ColliderShape> parse_collider(const std::string& name) {
  for (const ColliderName& known : kColliderNames) {
    if (name == known.name) return known.shape;
  }
  return std::nullopt;
}

void read_body_type(const PropertyMap& props, BodyConfig& config) {
  const std::optional<std::string> body = get_string(props, props::kBody);
  if (!body) return;
  const std::optional<BodyType> parsed = parse_body_type(*body);
  if (!parsed) config.warnings.push_back("unknown body type '" + *body + "'");
  config.type = parsed.value_or(config.type);
}

// A character with no collider asked for gets its capsule here.
void read_collider(const PropertyMap& props, BodyConfig& config) {
  const std::optional<std::string> collider = get_string(props, props::kCollider);
  if (!collider) {
    if (config.type == BodyType::Character) config.collider = ColliderShape::Capsule;
    return;
  }
  const std::optional<ColliderShape> parsed = parse_collider(*collider);
  if (!parsed) {
    config.warnings.push_back("unknown collider '" + *collider + "'");
    return;
  }
  config.collider = *parsed;
  if (!config.wants_physics()) config.type = BodyType::Static;
}

// A body that can change place: anything but a static one (or none at all).
bool moves(BodyType type) { return type != BodyType::None && type != BodyType::Static; }

// A trigger is a volume, not a body: whatever body type was asked for is dropped.
void apply_trigger(BodyConfig& config) {
  if (!config.trigger) return;
  if (moves(config.type)) {
    config.warnings.push_back(std::string("trigger ignores body type '") + body_type_name(config.type) + "'");
  }
  config.type = BodyType::None;
}

void use_collider(BodyConfig& config, ColliderShape collider, const char* reason) {
  config.warnings.push_back(reason);
  config.collider = collider;
}

bool is_moving_mesh(const BodyConfig& config) { return config.collider == ColliderShape::Mesh && moves(config.type); }

// Whether a body of `type` was given another collider than the only one it works with.
bool has_wrong_collider(const BodyConfig& config, BodyType type, ColliderShape only) {
  return config.type == type && config.collider != only;
}

// Some body types only work with some colliders.
void settle_collider(BodyConfig& config) {
  if (is_moving_mesh(config)) {
    use_collider(config, ColliderShape::Box, "mesh collider is only supported on static bodies, using box");
  }
  if (has_wrong_collider(config, BodyType::Character, ColliderShape::Capsule)) {
    use_collider(config, ColliderShape::Capsule, "characters always use a capsule collider");
  }
  if (has_wrong_collider(config, BodyType::Vehicle, ColliderShape::Box)) {
    use_collider(config, ColliderShape::Box, "vehicles always use a box chassis");
  }
}

void read_mass(const PropertyMap& props, BodyConfig& config) {
  const float default_mass = config.type == BodyType::Vehicle ? config::kVehicleDefaultMass : config::kDefaultBodyMass;
  const std::optional<double> mass = get_number(props, props::kMass);
  config.mass = mass ? static_cast<float>(*mass) : default_mass;
  if (config.mass <= 0.0f) {
    config.warnings.push_back("mass must be positive, using " + std::to_string(default_mass));
    config.mass = default_mass;
  }
}

bool usable_density(float density) { return std::isfinite(density) && density > 0.0f; }

void read_density(const PropertyMap& props, BodyConfig& config) {
  const std::optional<double> density = get_number(props, props::kDensity);
  if (!density) return;
  config.density = static_cast<float>(*density);
  if (usable_density(config.density)) return;
  std::ostringstream warning;  // (the default as it is written: 500, not 500.000000)
  warning << "density must be positive, using " << kDefaultBodyDensity;
  config.warnings.push_back(warning.str());
  config.density = kDefaultBodyDensity;
}

void read_layer(const PropertyMap& props, BodyConfig& config) {
  const std::optional<std::string> layer = get_string(props, props::kLayer);
  if (layer) config.layer = *layer;
}

struct DriveName {
  VehicleDrive drive;
  const char* name;
};
constexpr DriveName kDriveNames[] = {
    {VehicleDrive::All, props::kDriveAll},
    {VehicleDrive::Front, props::kDriveFront},
    {VehicleDrive::Rear, props::kDriveRear},
};

void read_drive(const PropertyMap& props, BodyConfig& config) {
  const std::optional<std::string> drive = get_string(props, props::kDrive);
  if (!drive) return;
  for (const DriveName& known : kDriveNames) {
    if (*drive == known.name) {
      config.vehicle.drive = known.drive;
      return;
    }
  }
  config.warnings.push_back("unknown drive '" + *drive + "' (all, front or rear), using all");
}

// A vehicle's number prop, kept when it is from `least` to `most`, else left at its default with a
// warning.
struct TuningRange {
  const char* name;
  float least;
  float most;
};

bool within(double value, const TuningRange& range) {
  return std::isfinite(value) && value >= range.least && value <= range.most;
}

void read_tuning(const PropertyMap& props, const TuningRange& range, float& value, BodyConfig& config) {
  const std::optional<double> asked = get_number(props, range.name);
  if (!asked) return;
  if (within(*asked, range)) {
    value = static_cast<float>(*asked);
    return;
  }
  std::ostringstream warning;
  warning << range.name << " must be from " << range.least << " to " << range.most << ", using " << value;
  config.warnings.push_back(warning.str());
}

using config::kLeastVehicleTuning;
constexpr TuningRange kTorqueRange{props::kEngineTorque, kLeastVehicleTuning, config::kMostEngineTorque};
constexpr TuningRange kTravelRange{props::kSuspensionTravel, kLeastVehicleTuning, config::kMostSuspensionTravel};
constexpr TuningRange kFrequencyRange{props::kSuspensionFrequency, kLeastVehicleTuning,
                                      config::kMostSuspensionFrequency};
constexpr TuningRange kDampingRange{props::kSuspensionDamping, 0.0f, config::kMostSuspensionDamping};
constexpr TuningRange kGripRange{props::kTireGrip, 0.0f, config::kMostTireGrip};
constexpr TuningRange kFirstGearRange{props::kFirstGearRatio, config::kLeastGearRatio, config::kMostGearRatio};
constexpr TuningRange kTopGearRange{props::kTopGearRatio, config::kLeastGearRatio, config::kMostGearRatio};
constexpr TuningRange kLowTorqueRange{props::kLowRpmTorque, 0.0f, config::kMostTorqueShare};
constexpr TuningRange kPeakAtRange{props::kTorquePeakAt, config::kLeastTorquePeakAt, config::kMostTorquePeakAt};
constexpr TuningRange kHighTorqueRange{props::kHighRpmTorque, 0.0f, config::kMostTorqueShare};
constexpr TuningRange kRedlineRange{props::kRedlineRpm, config::kLeastRedlineRpm, config::kMostEngineRpm};
constexpr TuningRange kShiftUpRange{props::kShiftUpRpm, config::kLeastShiftRpm, config::kMostEngineRpm};
constexpr TuningRange kShiftDownRange{props::kShiftDownRpm, config::kLeastShiftRpm, config::kMostEngineRpm};

// How many forward gears: a whole number, or the usual car's with a warning.
void read_gear_count(const PropertyMap& props, BodyConfig& config) {
  const std::optional<double> asked = get_number(props, props::kGearCount);
  if (!asked) return;
  if (std::isfinite(*asked) && std::floor(*asked) == *asked && *asked >= 1.0 && *asked <= config::kMostGearCount) {
    config.vehicle.gear_count = static_cast<int>(*asked);
    return;
  }
  std::ostringstream warning;
  warning << props::kGearCount << " must be a whole number from 1 to " << config::kMostGearCount << ", using "
          << config.vehicle.gear_count;
  config.warnings.push_back(warning.str());
}

// First gear is the shortest (the biggest ratio): a pair the other way round is no gearbox, so
// both go back to the usual car's, with a warning.
void settle_gear_ratios(BodyConfig& config) {
  VehicleTuning& tuning = config.vehicle;
  if (tuning.first_gear_ratio >= tuning.top_gear_ratio) return;
  std::ostringstream warning;
  warning << props::kFirstGearRatio << " must be at least " << props::kTopGearRatio << ", using "
          << config::kVehicleFirstGearRatio << " and " << config::kVehicleTopGearRatio;
  config.warnings.push_back(warning.str());
  tuning.first_gear_ratio = config::kVehicleFirstGearRatio;
  tuning.top_gear_ratio = config::kVehicleTopGearRatio;
}

void read_gears(const PropertyMap& props, BodyConfig& config) {
  read_gear_count(props, config);
  read_tuning(props, kFirstGearRange, config.vehicle.first_gear_ratio, config);
  read_tuning(props, kTopGearRange, config.vehicle.top_gear_ratio, config);
  settle_gear_ratios(config);
}

void read_torque_curve(const PropertyMap& props, BodyConfig& config) {
  read_tuning(props, kLowTorqueRange, config.vehicle.low_rpm_torque, config);
  read_tuning(props, kPeakAtRange, config.vehicle.torque_peak_at, config);
  read_tuning(props, kHighTorqueRange, config.vehicle.high_rpm_torque, config);
}

// It shifts down under where it shifts up, and up at the redline at the latest: revs any other
// way round would leave it hunting between gears or never shifting up, so all three go back to
// the usual car's, with a warning.
void settle_revs(BodyConfig& config) {
  VehicleTuning& tuning = config.vehicle;
  if (tuning.shift_down_rpm < tuning.shift_up_rpm && tuning.shift_up_rpm <= tuning.redline_rpm) return;
  std::ostringstream warning;
  warning << props::kShiftDownRpm << " must be under " << props::kShiftUpRpm << ", and " << props::kShiftUpRpm
          << " at most " << props::kRedlineRpm << ", using " << config::kVehicleShiftDownRpm << ", "
          << config::kVehicleShiftUpRpm << " and " << config::kVehicleRedlineRpm;
  config.warnings.push_back(warning.str());
  tuning.redline_rpm = config::kVehicleRedlineRpm;
  tuning.shift_up_rpm = config::kVehicleShiftUpRpm;
  tuning.shift_down_rpm = config::kVehicleShiftDownRpm;
}

void read_revs(const PropertyMap& props, BodyConfig& config) {
  read_tuning(props, kRedlineRange, config.vehicle.redline_rpm, config);
  read_tuning(props, kShiftUpRange, config.vehicle.shift_up_rpm, config);
  read_tuning(props, kShiftDownRange, config.vehicle.shift_down_rpm, config);
  settle_revs(config);
}

void read_vehicle(const PropertyMap& props, BodyConfig& config) {
  if (config.type != BodyType::Vehicle) return;
  VehicleTuning& tuning = config.vehicle;
  read_drive(props, config);
  read_tuning(props, kTorqueRange, tuning.engine_torque, config);
  read_tuning(props, kTravelRange, tuning.suspension_travel, config);
  read_tuning(props, kFrequencyRange, tuning.suspension_frequency, config);
  read_tuning(props, kDampingRange, tuning.suspension_damping, config);
  read_tuning(props, kGripRange, tuning.tire_grip, config);
  read_gears(props, config);
  read_torque_curve(props, config);
  read_revs(props, config);
}

}  // namespace

bool is_dynamic(BodyType type) { return type == BodyType::Dynamic || type == BodyType::Vehicle; }

const char* body_type_name(BodyType type) {
  for (const BodyTypeName& known : kBodyTypeNames) {
    if (known.type == type) return known.name;
  }
  return kUnknownBody;
}

Bounds default_collider_bounds() {
  const Vec3 half = Vec3::one() * config::kDefaultColliderHalfExtent;
  Bounds bounds;
  bounds.include(-half);
  bounds.include(half);
  return bounds;
}

BodyConfig body_config_from_props(const PropertyMap& props) {
  BodyConfig config;
  config.trigger = get_bool(props, props::kTrigger).value_or(false);
  read_body_type(props, config);
  read_collider(props, config);
  apply_trigger(config);
  settle_collider(config);
  read_mass(props, config);
  read_density(props, config);
  read_layer(props, config);
  read_vehicle(props, config);
  return config;
}

}  // namespace redgem
