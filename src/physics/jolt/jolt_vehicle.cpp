#include "physics/jolt/jolt_vehicle.hpp"

#include <cmath>

#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>

#include "physics/physics_config.hpp"
#include "physics/jolt/jolt_shapes.hpp"

namespace redgem::jolt {
namespace {

constexpr float kHalf = 0.5f;
constexpr int kNeutralGear = 0;
constexpr float kClutchDisengaged = 0.0f;

bool is_front(const WheelDesc& wheel) { return wheel.center.z < 0.0f; }
bool is_left(const WheelDesc& wheel) { return wheel.center.x < 0.0f; }

AxleLayout::Axle pair_sides(const std::vector<WheelDesc>& wheels, const std::vector<int>& indices) {
  AxleLayout::Axle axle;
  for (const int index : indices) {
    int& side = is_left(wheels[index]) ? axle.left : axle.right;
    if (side == -1) side = index;
  }
  return axle;
}

// The suspension hangs from above the modeled wheel center, half its travel, so the car rests near
// its Blender pose.
void hang_suspension(const WheelDesc& wheel, const VehicleTuning& tuning, JPH::WheelSettingsWV& settings) {
  const float longest = config::kVehicleSuspensionMinLength + tuning.suspension_travel;
  const float rest = (config::kVehicleSuspensionMinLength + longest) * kHalf;
  settings.mPosition = to_jolt(wheel.center) + to_jolt(Vec3::up()) * rest;
  settings.mSuspensionMinLength = config::kVehicleSuspensionMinLength;
  settings.mSuspensionMaxLength = longest;
  settings.mSuspensionSpring.mFrequency = tuning.suspension_frequency;
  settings.mSuspensionSpring.mDamping = tuning.suspension_damping;
}

// The tires hold the road `grip` times as hard as the usual car's: both friction curves (along
// the wheel and across it) are scaled whole, so their shape, and where they peak, stay.
void hold_road(float grip, JPH::WheelSettingsWV& settings) {
  for (auto& point : settings.mLongitudinalFriction.mPoints) point.mY *= grip;
  for (auto& point : settings.mLateralFriction.mPoints) point.mY *= grip;
}

// Front wheels steer, rear wheels have the hand brake.
JPH::Ref<JPH::WheelSettings> wheel_settings(const WheelDesc& wheel, const VehicleTuning& tuning) {
  const bool front = is_front(wheel);
  JPH::Ref<JPH::WheelSettingsWV> settings = new JPH::WheelSettingsWV();
  hang_suspension(wheel, tuning, *settings);
  settings->mWheelForward = to_jolt(Vec3::forward());
  settings->mWheelUp = to_jolt(Vec3::up());
  settings->mRadius = wheel.radius;
  settings->mWidth = wheel.width;
  settings->mMaxSteerAngle = front ? JPH::DegreesToRadians(config::kVehicleMaxSteerDegrees) : 0.0f;
  settings->mMaxHandBrakeTorque = front ? 0.0f : config::kVehicleHandBrakeTorque;
  hold_road(tuning.tire_grip, *settings);
  return JPH::Ref<JPH::WheelSettings>(settings.GetPtr());
}

// The axles the engine drives, as `drive` asks; every one when the asked one has no wheels (a car
// modeled with its wheels all ahead of its middle still drives).
std::vector<AxleLayout::Axle> driven_axles(const AxleLayout& layout, VehicleDrive drive) {
  const bool front_only = drive == VehicleDrive::Front && layout.has_front;
  const bool rear_only = drive == VehicleDrive::Rear && layout.has_rear;
  if (front_only) return {layout.axles.front()};
  if (rear_only) return {layout.axles.back()};
  return layout.axles;
}

// The forward gears, first to top, each the same share smaller than the one before; reverse the
// same share bigger than first as the usual car's is. It shifts up and down at the revs it is
// told, the same in every gear.
void gear_box(const VehicleTuning& tuning, JPH::WheeledVehicleControllerSettings& controller) {
  controller.mTransmission.mShiftUpRPM = tuning.shift_up_rpm;
  controller.mTransmission.mShiftDownRPM = tuning.shift_down_rpm;
  auto& ratios = controller.mTransmission.mGearRatios;
  ratios.clear();
  const int steps = tuning.gear_count - 1;
  for (int gear = 0; gear < tuning.gear_count; ++gear) {
    const float share = steps == 0 ? 0.0f : static_cast<float>(gear) / static_cast<float>(steps);
    ratios.push_back(tuning.first_gear_ratio * std::pow(tuning.top_gear_ratio / tuning.first_gear_ratio, share));
  }
  const float reverse = tuning.first_gear_ratio * config::kVehicleReverseGearRatio / config::kVehicleFirstGearRatio;
  controller.mTransmission.mReverseGearRatios.clear();
  controller.mTransmission.mReverseGearRatios.push_back(-reverse);
}

// The engine's torque curve: the share of its most torque at low revs, peaking at the whole of
// it partway to the redline, and the share left there.
void torque_curve(const VehicleTuning& tuning, JPH::WheeledVehicleControllerSettings& controller) {
  auto& curve = controller.mEngine.mNormalizedTorque;
  curve.mPoints.clear();
  curve.AddPoint(0.0f, tuning.low_rpm_torque);
  curve.AddPoint(tuning.torque_peak_at, 1.0f);
  curve.AddPoint(1.0f, tuning.high_rpm_torque);
}

// The engine: its most torque, idling at the usual revs and no faster than the redline, with
// its torque curve.
void engine(const VehicleTuning& tuning, JPH::WheeledVehicleControllerSettings& controller) {
  controller.mEngine.mMaxTorque = tuning.engine_torque;
  controller.mEngine.mMinRPM = config::kVehicleIdleRpm;
  controller.mEngine.mMaxRPM = tuning.redline_rpm;
  torque_curve(tuning, controller);
}

// An engine whose torque is shared equally between the axles it drives.
JPH::Ref<JPH::WheeledVehicleControllerSettings> controller_settings(const std::vector<WheelDesc>& wheels,
                                                                    const VehicleTuning& tuning) {
  JPH::Ref<JPH::WheeledVehicleControllerSettings> controller = new JPH::WheeledVehicleControllerSettings();
  engine(tuning, *controller);
  gear_box(tuning, *controller);
  const std::vector<AxleLayout::Axle> driven = driven_axles(layout_axles(wheels), tuning.drive);
  const float torque_share = driven.empty() ? 0.0f : 1.0f / static_cast<float>(driven.size());
  for (const AxleLayout::Axle& axle : driven) {
    JPH::VehicleDifferentialSettings differential;
    differential.mLeftWheel = axle.left;
    differential.mRightWheel = axle.right;
    differential.mEngineTorqueRatio = torque_share;
    controller->mDifferentials.push_back(differential);
  }
  return controller;
}

}  // namespace

AxleLayout layout_axles(const std::vector<WheelDesc>& wheels) {
  AxleLayout layout;
  for (int i = 0; i < static_cast<int>(wheels.size()); ++i) {
    (is_front(wheels[i]) ? layout.front_wheels : layout.rear_wheels).push_back(i);
  }
  layout.has_front = !layout.front_wheels.empty();
  layout.has_rear = !layout.rear_wheels.empty();
  if (layout.has_front) layout.axles.push_back(pair_sides(wheels, layout.front_wheels));
  if (layout.has_rear) layout.axles.push_back(pair_sides(wheels, layout.rear_wheels));
  return layout;
}

JPH::Ref<JPH::VehicleConstraint> build_vehicle(JPH::Body& chassis, const std::vector<WheelDesc>& wheels,
                                               const VehicleTuning& tuning, JPH::ObjectLayer layer) {
  JPH::VehicleConstraintSettings settings;
  settings.mUp = to_jolt(Vec3::up());
  settings.mForward = to_jolt(Vec3::forward());
  settings.mMaxPitchRollAngle = JPH::DegreesToRadians(config::kVehicleMaxPitchRollDegrees);
  for (const WheelDesc& wheel : wheels) settings.mWheels.push_back(wheel_settings(wheel, tuning));
  settings.mController = controller_settings(wheels, tuning);

  JPH::Ref<JPH::VehicleConstraint> vehicle = new JPH::VehicleConstraint(chassis, settings);
  set_wheels_layer(*vehicle, layer);
  return vehicle;
}

void set_wheels_layer(JPH::VehicleConstraint& vehicle, JPH::ObjectLayer layer) {
  vehicle.SetVehicleCollisionTester(
      new JPH::VehicleCollisionTesterCastCylinder(layer, config::kVehicleWheelConvexRadiusFraction));
}

void stop_vehicle(JPH::VehicleConstraint& vehicle) {
  for (JPH::uint i = 0; i < static_cast<JPH::uint>(vehicle.GetWheels().size()); ++i) {
    vehicle.GetWheel(i)->SetAngularVelocity(0.0f);
  }
  auto* controller = static_cast<JPH::WheeledVehicleController*>(vehicle.GetController());
  controller->SetDriverInput(0.0f, 0.0f, 0.0f, 0.0f);
  controller->GetEngine().SetCurrentRPM(controller->GetEngine().mMinRPM);
  controller->GetTransmission().Set(kNeutralGear, kClutchDisengaged);
}

}  // namespace redgem::jolt
