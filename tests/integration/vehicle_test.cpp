#include <doctest/doctest.h>

#include "core/config.hpp"
#include "physics/physics_config.hpp"
#include "physics/jolt/jolt_vehicle.hpp"
#include "physics/physics_world.hpp"

using namespace redgem;

namespace {

constexpr float kDt = config::kDefaultFixedDeltaSeconds;
constexpr int kSettleSteps = 120;
constexpr int kDriveSteps = 180;
constexpr float kMinCruiseSpeed = 3.0f;
constexpr float kMinDriveDistance = 3.0f;
constexpr float kMinGroundClearance = 0.15f;
constexpr std::size_t kWheelCount = 4;
constexpr int kOneStep = 1;
constexpr float kMinTurnDegrees = 15.0f;
constexpr float kWheelRadius = 0.4f;
constexpr float kWheelWidth = 0.3f;
constexpr float kAxleX = 0.9f;
constexpr float kAxleZ = 1.3f;
constexpr float kWheelY = -0.3f;
constexpr float kChassisHeight = 1.0f;
constexpr float kGroundHalfSize = 200.0f;
constexpr float kGroundHalfThickness = 0.5f;
constexpr Vec3 kChassisHalfExtents{0.9f, 0.3f, 2.0f};
constexpr VehicleInput kFullThrottle{1.0f, 0.0f, 0.0f, 0.0f};
constexpr VehicleInput kFullThrottleLeft{1.0f, -1.0f, 0.0f, 0.0f};
constexpr VehicleInput kAllBrakes{0.0f, 0.0f, 1.0f, 1.0f};
constexpr float kRestSpeed = 0.1f;
constexpr float kStoppedSpeed = 0.5f;
constexpr float kMaxSideDrift = 1.0f;
constexpr float kWheelHeightTolerance = 0.1f;
constexpr ObjectId kGround = 0;
constexpr ObjectId kCar = 1;
constexpr ObjectId kFirstWheel = 2;
constexpr double kWeakTorque = 100.0;  // newton meters, a sixth of the default
constexpr float kMuchSlower = 0.6f;    // of the default car's speed after the same time at full throttle
constexpr double kLongTravel = 0.8;    // meters of suspension travel, against 0.3 by default
constexpr float kHigherBy = 0.1f;      // meters the longer suspension holds the chassis up, at least
constexpr double kStiffSpring = 3.0;   // bounces a second
constexpr double kIceGrip = 0.05;      // times the usual car's hold on the road: near enough ice
constexpr double kThreeGears = 3.0;
constexpr double kShortFirstGear = 3.5;
constexpr double kLongTopGear = 0.6;
constexpr double kWeakLowTorque = 0.4;  // share of the engine's most torque at low revs
// The share of the redline where the torque peaks.
constexpr double kEarlyPeak = 0.5;
constexpr double kFadingHighTorque = 0.6;
constexpr double kOneGear = 1.0;
constexpr double kShortestGear = 10.0;  // against the usual first's 2.66: the revs run out early
// The torque only arrives near the redline.
constexpr double kLatePeak = 0.95;
// Of the default car's speed after the same time at full throttle.
constexpr float kSlower = 0.8f;
constexpr double kHighRedline = 9000.0;    // revs a minute, against the usual car's 6000
constexpr double kLateShiftUp = 8000.0;    // the revs it shifts up at
constexpr double kLateShiftDown = 3000.0;  // and down at
constexpr double kDieselRedline = 3500.0;  // under the usual shift up, so on its own no gearbox
constexpr double kLowRedline = 2000.0;     // in one short gear, the revs run out early
constexpr double kLowShiftUp = 1800.0;
constexpr double kLowShiftDown = 1200.0;
constexpr double kEarlyShiftUp = 1500.0;    // shifts up almost at once, into top gear
constexpr double kEarlyShiftDown = 1100.0;  // and stays there, bogging down
constexpr float kBoggedDown = 0.85f;        // of the default car's speed after the same time

Bounds box_bounds(Vec3 half) {
  Bounds bounds;
  bounds.include(-half);
  bounds.include(half);
  return bounds;
}

std::vector<WheelDesc> four_wheels() {
  std::vector<WheelDesc> wheels;
  ObjectId id = kFirstWheel;
  for (const float z : {-kAxleZ, kAxleZ}) {
    for (const float x : {-kAxleX, kAxleX}) {
      // (No scene here: the world only carries the handles back, so any serial does.)
      const ObjectHandle wheel{id, static_cast<ObjectSerial>(id)};
      ++id;
      wheels.push_back({wheel, {x, kWheelY, z}, kWheelRadius, kWheelWidth});
    }
  }
  return wheels;
}

std::unique_ptr<PhysicsWorld> world_with_car(PropertyMap tuning = {}) {
  auto world = create_jolt_physics_world({0.0f, config::kGravityY, 0.0f});
  BodyDesc ground;
  ground.object = kGround;
  ground.config = body_config_from_props({{"collider", std::string("box")}});
  ground.world.position = {0, -kGroundHalfThickness, 0};
  ground.bounds = box_bounds({kGroundHalfSize, kGroundHalfThickness, kGroundHalfSize});
  REQUIRE_FALSE(world->add_object(ground));

  BodyDesc car;
  car.object = kCar;
  tuning["body"] = std::string("vehicle");
  car.config = body_config_from_props(tuning);
  car.world.position = {0, kChassisHeight, 0};
  car.bounds = box_bounds(kChassisHalfExtents);
  car.wheels = four_wheels();
  REQUIRE_FALSE(world->add_object(car));
  return world;
}

void run(PhysicsWorld& world, int steps) {
  for (int i = 0; i < steps; ++i) world.step(kDt);
}

float heading_degrees(const Transform& pose) {
  const Vec3 forward = pose.forward();
  return radians_to_degrees(std::atan2(-forward.x, -forward.z));
}

}  // namespace

TEST_CASE("wheels are grouped into front and rear axles by position") {
  const jolt::AxleLayout layout = jolt::layout_axles(four_wheels());
  CHECK(layout.front_wheels == std::vector<int>{0, 1});
  CHECK(layout.rear_wheels == std::vector<int>{2, 3});
  REQUIRE(layout.axles.size() == 2);
  CHECK(layout.axles[0].left == 0);
  CHECK(layout.axles[0].right == 1);
  CHECK(layout.axles[1].left == 2);
  CHECK(layout.axles[1].right == 3);
}

TEST_CASE("a vehicle's drive, torque and suspension come from its props, and wrong ones are named") {
  const VehicleTuning standard;
  CHECK(standard.drive == VehicleDrive::All);
  CHECK(standard.engine_torque == doctest::Approx(config::kVehicleEngineMaxTorque));
  const BodyConfig tuned = body_config_from_props({{"body", std::string("vehicle")},
                                                   {"drive", std::string("rear")},
                                                   {"engine_torque", kWeakTorque},
                                                   {"suspension_travel", kLongTravel},
                                                   {"suspension_frequency", kStiffSpring},
                                                   {"suspension_damping", 0.0},
                                                   {"tire_grip", kIceGrip},
                                                   {"gear_count", kThreeGears},
                                                   {"first_gear_ratio", kShortFirstGear},
                                                   {"top_gear_ratio", kLongTopGear},
                                                   {"low_rpm_torque", kWeakLowTorque},
                                                   {"torque_peak_at", kEarlyPeak},
                                                   {"high_rpm_torque", kFadingHighTorque},
                                                   {"redline_rpm", kHighRedline},
                                                   {"shift_up_rpm", kLateShiftUp},
                                                   {"shift_down_rpm", kLateShiftDown}});
  CHECK(tuned.warnings.empty());
  CHECK(tuned.vehicle.drive == VehicleDrive::Rear);
  CHECK(tuned.vehicle.engine_torque == doctest::Approx(kWeakTorque));
  CHECK(tuned.vehicle.suspension_travel == doctest::Approx(kLongTravel));
  CHECK(tuned.vehicle.suspension_frequency == doctest::Approx(kStiffSpring));
  CHECK(tuned.vehicle.suspension_damping == doctest::Approx(0.0));
  CHECK(tuned.vehicle.tire_grip == doctest::Approx(kIceGrip));
  CHECK(standard.tire_grip == doctest::Approx(config::kVehicleTireGrip));
  CHECK(tuned.vehicle.gear_count == static_cast<int>(kThreeGears));
  CHECK(tuned.vehicle.first_gear_ratio == doctest::Approx(kShortFirstGear));
  CHECK(tuned.vehicle.top_gear_ratio == doctest::Approx(kLongTopGear));
  CHECK(tuned.vehicle.low_rpm_torque == doctest::Approx(kWeakLowTorque));
  CHECK(tuned.vehicle.torque_peak_at == doctest::Approx(kEarlyPeak));
  CHECK(tuned.vehicle.high_rpm_torque == doctest::Approx(kFadingHighTorque));
  CHECK(tuned.vehicle.redline_rpm == doctest::Approx(kHighRedline));
  CHECK(tuned.vehicle.shift_up_rpm == doctest::Approx(kLateShiftUp));
  CHECK(tuned.vehicle.shift_down_rpm == doctest::Approx(kLateShiftDown));
  CHECK(standard.gear_count == config::kVehicleGearCount);
  CHECK(standard.first_gear_ratio == doctest::Approx(config::kVehicleFirstGearRatio));
  CHECK(standard.top_gear_ratio == doctest::Approx(config::kVehicleTopGearRatio));
  CHECK(standard.low_rpm_torque == doctest::Approx(config::kVehicleLowRpmTorque));
  CHECK(standard.torque_peak_at == doctest::Approx(config::kVehicleTorquePeakAt));
  CHECK(standard.high_rpm_torque == doctest::Approx(config::kVehicleHighRpmTorque));
  CHECK(standard.redline_rpm == doctest::Approx(config::kVehicleRedlineRpm));
  CHECK(standard.shift_up_rpm == doctest::Approx(config::kVehicleShiftUpRpm));
  CHECK(standard.shift_down_rpm == doctest::Approx(config::kVehicleShiftDownRpm));
  const BodyConfig wrong = body_config_from_props({{"body", std::string("vehicle")},
                                                   {"drive", std::string("sideways")},
                                                   {"engine_torque", -1.0},
                                                   {"suspension_damping", 2.0},
                                                   {"tire_grip", -1.0},
                                                   {"gear_count", 2.5},
                                                   {"first_gear_ratio", kLongTopGear},
                                                   {"top_gear_ratio", kShortFirstGear},
                                                   {"low_rpm_torque", -0.1},
                                                   {"torque_peak_at", 1.0},
                                                   {"high_rpm_torque", 2.0},
                                                   {"redline_rpm", 1000.0},
                                                   {"shift_up_rpm", 99999.0},
                                                   {"shift_down_rpm", 0.0}});
  CHECK(wrong.warnings.size() == 12);
  CHECK(wrong.vehicle.gear_count == config::kVehicleGearCount);
  CHECK(wrong.vehicle.first_gear_ratio == doctest::Approx(config::kVehicleFirstGearRatio));
  CHECK(wrong.vehicle.top_gear_ratio == doctest::Approx(config::kVehicleTopGearRatio));
  CHECK(wrong.vehicle.low_rpm_torque == doctest::Approx(config::kVehicleLowRpmTorque));
  CHECK(wrong.vehicle.torque_peak_at == doctest::Approx(config::kVehicleTorquePeakAt));
  CHECK(wrong.vehicle.high_rpm_torque == doctest::Approx(config::kVehicleHighRpmTorque));
  CHECK(wrong.vehicle.tire_grip == doctest::Approx(config::kVehicleTireGrip));
  CHECK(wrong.vehicle.drive == VehicleDrive::All);
  CHECK(wrong.vehicle.engine_torque == doctest::Approx(config::kVehicleEngineMaxTorque));
  CHECK(wrong.vehicle.suspension_damping == doctest::Approx(config::kVehicleSuspensionDamping));
  CHECK(wrong.vehicle.redline_rpm == doctest::Approx(config::kVehicleRedlineRpm));
  CHECK(wrong.vehicle.shift_up_rpm == doctest::Approx(config::kVehicleShiftUpRpm));
  CHECK(wrong.vehicle.shift_down_rpm == doctest::Approx(config::kVehicleShiftDownRpm));
  // A redline under the usual shift up, or shifting down where it shifts up, is no gearbox:
  // all three revs go back to the usual car's, with a warning.
  const BodyConfig diesel = body_config_from_props({{"body", std::string("vehicle")}, {"redline_rpm", kDieselRedline}});
  CHECK(diesel.warnings.size() == 1);
  CHECK(diesel.vehicle.redline_rpm == doctest::Approx(config::kVehicleRedlineRpm));
  CHECK(diesel.vehicle.shift_up_rpm == doctest::Approx(config::kVehicleShiftUpRpm));
  const BodyConfig hunting = body_config_from_props({{"body", std::string("vehicle")},
                                                     {"shift_up_rpm", kLateShiftDown},
                                                     {"shift_down_rpm", kLateShiftDown}});
  CHECK(hunting.warnings.size() == 1);
  CHECK(hunting.vehicle.shift_up_rpm == doctest::Approx(config::kVehicleShiftUpRpm));
  CHECK(hunting.vehicle.shift_down_rpm == doctest::Approx(config::kVehicleShiftDownRpm));
}

TEST_CASE("a weaker engine drives slower, and a car driven by either axle alone still drives") {
  auto standard = world_with_car();
  auto weak = world_with_car({{"engine_torque", kWeakTorque}});
  for (PhysicsWorld* world : {standard.get(), weak.get()}) {
    run(*world, kSettleSteps);
    world->set_vehicle_input(kCar, kFullThrottle);
    run(*world, kDriveSteps);
  }
  CHECK(weak->vehicle_forward_speed(kCar) < standard->vehicle_forward_speed(kCar) * kMuchSlower);
  for (const char* axle : {"front", "rear"}) {
    auto world = world_with_car({{"drive", std::string(axle)}});
    run(*world, kSettleSteps);
    world->set_vehicle_input(kCar, kFullThrottle);
    run(*world, kDriveSteps);
    CHECK_MESSAGE(world->vehicle_forward_speed(kCar) > kMinCruiseSpeed, axle);
  }
}

TEST_CASE("tires with little grip spin where the usual car's drive away") {
  auto standard = world_with_car();
  auto icy = world_with_car({{"tire_grip", kIceGrip}});
  for (PhysicsWorld* world : {standard.get(), icy.get()}) {
    run(*world, kSettleSteps);
    world->set_vehicle_input(kCar, kFullThrottle);
    run(*world, kDriveSteps);
  }
  CHECK(standard->vehicle_forward_speed(kCar) > kMinCruiseSpeed);
  CHECK(icy->vehicle_forward_speed(kCar) < standard->vehicle_forward_speed(kCar) * kMuchSlower);
}

TEST_CASE("one short gear and a late torque peak drive slower than the usual car") {
  auto standard = world_with_car();
  auto short_geared = world_with_car(
      {{"gear_count", kOneGear}, {"first_gear_ratio", kShortestGear}, {"top_gear_ratio", kShortestGear}});
  auto peaky = world_with_car({{"low_rpm_torque", 0.0}, {"torque_peak_at", kLatePeak}, {"high_rpm_torque", 0.0}});
  for (PhysicsWorld* world : {standard.get(), short_geared.get(), peaky.get()}) {
    run(*world, kSettleSteps);
    world->set_vehicle_input(kCar, kFullThrottle);
    run(*world, kDriveSteps);
  }
  CHECK(standard->vehicle_forward_speed(kCar) > kMinCruiseSpeed);
  CHECK(short_geared->vehicle_forward_speed(kCar) < standard->vehicle_forward_speed(kCar) * kSlower);
  CHECK(peaky->vehicle_forward_speed(kCar) < standard->vehicle_forward_speed(kCar) * kSlower);
}

TEST_CASE("a low redline runs out of revs, and shifting up early bogs the car down") {
  auto standard = world_with_car();
  auto short_geared = world_with_car(
      {{"gear_count", kOneGear}, {"first_gear_ratio", kShortestGear}, {"top_gear_ratio", kShortestGear}});
  auto low_redline = world_with_car({{"gear_count", kOneGear},
                                     {"first_gear_ratio", kShortestGear},
                                     {"top_gear_ratio", kShortestGear},
                                     {"redline_rpm", kLowRedline},
                                     {"shift_up_rpm", kLowShiftUp},
                                     {"shift_down_rpm", kLowShiftDown}});
  auto early_shifting = world_with_car({{"shift_up_rpm", kEarlyShiftUp}, {"shift_down_rpm", kEarlyShiftDown}});
  for (PhysicsWorld* world : {standard.get(), short_geared.get(), low_redline.get(), early_shifting.get()}) {
    run(*world, kSettleSteps);
    world->set_vehicle_input(kCar, kFullThrottle);
    run(*world, kDriveSteps);
  }
  CHECK(standard->vehicle_forward_speed(kCar) > kMinCruiseSpeed);
  CHECK(low_redline->vehicle_forward_speed(kCar) < short_geared->vehicle_forward_speed(kCar) * kMuchSlower);
  CHECK(early_shifting->vehicle_forward_speed(kCar) < standard->vehicle_forward_speed(kCar) * kBoggedDown);
}

TEST_CASE("a longer suspension holds the car higher") {
  auto standard = world_with_car();
  auto raised = world_with_car({{"suspension_travel", kLongTravel}});
  run(*standard, kSettleSteps);
  run(*raised, kSettleSteps);
  const float lifted = raised->simulated_pose(kCar)->position.y - standard->simulated_pose(kCar)->position.y;
  CHECK(lifted > kHigherBy);
}

TEST_CASE("vehicles default to a car-like mass") {
  CHECK(body_config_from_props({{"body", std::string("vehicle")}}).mass ==
        doctest::Approx(config::kVehicleDefaultMass));
}

TEST_CASE("a car settles on its wheels and drives forward") {
  auto world = world_with_car();
  run(*world, kSettleSteps);
  const Transform rest = *world->simulated_pose(kCar);
  CHECK(std::fabs(world->vehicle_forward_speed(kCar)) < kRestSpeed);
  CHECK(rest.position.y > kChassisHalfExtents.y + kMinGroundClearance);  // on its wheels, not its belly
  CHECK(world->wheel_poses(kCar).size() == kWheelCount);

  world->set_vehicle_input(kCar, kFullThrottle);
  run(*world, kDriveSteps);
  CHECK(world->vehicle_forward_speed(kCar) > kMinCruiseSpeed);
  const Transform moved = *world->simulated_pose(kCar);
  CHECK(moved.position.z < rest.position.z - kMinDriveDistance);  // forward is -Z
  CHECK(std::fabs(moved.position.x) < kMaxSideDrift);

  const std::vector<WheelPose> wheels = world->wheel_poses(kCar);
  CHECK(wheels.front().object.id == kFirstWheel);
  CHECK(std::fabs(wheels.front().world.position.y - kWheelRadius) < kWheelHeightTolerance);
}

TEST_CASE("steering turns the car and the brake stops it") {
  auto world = world_with_car();
  run(*world, kSettleSteps);
  world->set_vehicle_input(kCar, kFullThrottleLeft);
  run(*world, kDriveSteps);
  CHECK(heading_degrees(*world->simulated_pose(kCar)) > kMinTurnDegrees);

  world->set_vehicle_input(kCar, kAllBrakes);
  run(*world, kDriveSteps);
  CHECK(std::fabs(world->vehicle_forward_speed(kCar)) < kStoppedSpeed);
}

TEST_CASE("removing a vehicle removes its constraint") {
  auto world = world_with_car();
  run(*world, kOneStep);
  world->remove_object(kCar);
  CHECK_FALSE(world->has_object(kCar));
  CHECK(world->wheel_poses(kCar).empty());
  run(*world, kOneStep);
}
