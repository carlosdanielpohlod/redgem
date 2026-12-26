#pragma once

// The physics layer's numbers: the world, the bodies in it, characters and vehicles.

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace redgem::config {

// --- Colliders without a mesh (e.g. Blender empties) -------------------------------
inline constexpr float kDefaultColliderHalfExtent = 0.5f;

// --- World and bodies -----------------------------------------------------------
inline constexpr float kGravityY = -20.0f;
inline constexpr float kDefaultBodyMass = 1.0f;
inline constexpr std::uint32_t kNumBodyMutexes = 0;  // 0 = Jolt picks a default
// A step's scratch memory for a world of kDefaultMaxBodies (physics/body_limit.hpp): it grows with them.
inline constexpr std::size_t kPhysicsTempAllocatorBytes = 10u * 1024u * 1024u;
inline constexpr std::uint32_t kMaxPhysicsJobs = 1024;
inline constexpr int kPhysicsCollisionSteps = 1;

// --- Threads --------------------------------------------------------------------
// The threads that solve a step. One solves it on the thread that steps, as RedGem always did;
// more run Jolt's thread pool (the stepping thread one of them), and a game's world then steps on
// a thread of its own while the frame before it is drawn (see app/engine.hpp).
inline constexpr int kDefaultPhysicsThreads = 1;
inline constexpr int kMinPhysicsThreads = 1;
inline constexpr int kMaxPhysicsThreads = 32;
// The thread that steps a world, which solves its share of the step besides Jolt's pool.
inline constexpr int kSteppingThreads = 1;
// The barriers Jolt's thread pool keeps (one for each step running at once: a world runs one).
inline constexpr std::uint32_t kMaxPhysicsBarriers = 8;

// What a setting asks for, within what a world can be given: the fewest for anything below it.
constexpr int bounded_physics_threads(int requested) {
  return std::clamp(requested, kMinPhysicsThreads, kMaxPhysicsThreads);
}

// Whether a world given that many threads solves its steps on more than the one that steps it.
constexpr bool solves_in_parallel(int threads) { return threads > kSteppingThreads; }

// --- Colliders ------------------------------------------------------------------
// Smallest half extent accepted for a collider (degenerate meshes such as planes).
inline constexpr float kMinColliderHalfExtent = 0.01f;
// Convex radius is clamped to this fraction of the smallest half extent.
inline constexpr float kConvexRadiusFraction = 0.5f;

// How far apart two resting bodies may be and still touch (Jolt keeps a sliver between them).
inline constexpr float kRestingContactGap = 0.05f;

// --- Queries (rays, casts and overlaps) --------------------------------------------
// Most hits a query reports (the nearest ones): a query is not meant to list a crowd.
inline constexpr std::size_t kMaxQueryHits = 64;

// --- Character controller -------------------------------------------------------
inline constexpr float kCharacterMaxSlopeDegrees = 50.0f;
inline constexpr float kCharacterMass = 70.0f;
inline constexpr float kCharacterMaxStrength = 100.0f;
inline constexpr float kCharacterPadding = 0.02f;
inline constexpr float kCharacterPenetrationRecoverySpeed = 1.0f;
inline constexpr float kCharacterPredictiveContactDistance = 0.1f;
inline constexpr float kCharacterStickToFloorDistance = 0.5f;
inline constexpr float kCharacterStairStepHeight = 0.4f;
// Shortest cylinder section allowed in a capsule built from flat or very round meshes.
inline constexpr float kCharacterMinCylinderHalfHeight = 0.05f;
// How deep a character's grown shape may sink into what is around it (standing up under a ceiling
// is refused past that), in units of the penetration Jolt lets resting bodies keep.
inline constexpr float kCharacterResizePenetrationSlopFactor = 1.5f;
// Meters by which two sizes of a character's collider may differ and still be the same size.
inline constexpr float kCharacterSizeTolerance = 0.0001f;

// --- Vehicles -------------------------------------------------------------------
inline constexpr float kVehicleDefaultMass = 1200.0f;
inline constexpr float kVehicleMaxSteerDegrees = 30.0f;
inline constexpr float kVehicleMaxPitchRollDegrees = 60.0f;
inline constexpr float kVehicleSuspensionMinLength = 0.05f;
inline constexpr float kVehicleSuspensionMaxLength = 0.35f;
inline constexpr float kVehicleHandBrakeTorque = 4000.0f;
inline constexpr float kVehicleEngineMaxTorque = 600.0f;  // newton meters, unless `engine_torque` says
// The suspension's spring (unless `suspension_frequency` and `suspension_damping` say): how many
// times a second it bounces, and how much of a bounce it damps (0 none, 1 just enough to stop it).
inline constexpr float kVehicleSuspensionFrequency = 1.5f;
inline constexpr float kVehicleSuspensionDamping = 0.5f;
// The least and the most a vehicle's tuning props take (physics/body_config.hpp, and the tools'
// checks): its torque, travel and bounces must be more than none.
inline constexpr float kLeastVehicleTuning = 0.001f;
inline constexpr float kMostEngineTorque = 100000.0f;     // newton meters: far past any real car's
inline constexpr float kMostSuspensionTravel = 2.0f;      // meters
inline constexpr float kMostSuspensionFrequency = 20.0f;  // bounces a second: stiffer is a solid axle
inline constexpr float kMostSuspensionDamping = 1.0f;
inline constexpr float kVehicleTireGrip = 1.0f;  // the usual car's, unless `tire_grip` says
inline constexpr float kMostTireGrip = 4.0f;     // times the usual: past any real tire
// The gears (unless `gear_count`, `first_gear_ratio` and `top_gear_ratio` say): five, from 2.66
// down to 0.74, the ones between spaced evenly, each the same share smaller than the one before.
// Reverse is the same share bigger than first as the usual car's (2.90 against 2.66), so it
// follows `first_gear_ratio`.
inline constexpr int kVehicleGearCount = 5;
inline constexpr int kMostGearCount = 10;  // forward gears: more is a truck's splitter box
inline constexpr float kVehicleFirstGearRatio = 2.66f;
inline constexpr float kVehicleTopGearRatio = 0.74f;
inline constexpr float kVehicleReverseGearRatio = 2.90f;
inline constexpr float kLeastGearRatio = 0.1f;  // taller than any real top gear
inline constexpr float kMostGearRatio = 10.0f;  // shorter than any real first gear
// The engine's torque curve (unless `low_rpm_torque`, `torque_peak_at` and `high_rpm_torque`
// say): the share of `engine_torque` it makes at low revs and at the redline, peaking at the
// whole of it `torque_peak_at` of the way to the redline.
inline constexpr float kVehicleLowRpmTorque = 0.8f;
inline constexpr float kVehicleTorquePeakAt = 0.66f;
inline constexpr float kVehicleHighRpmTorque = 0.8f;
inline constexpr float kMostTorqueShare = 1.0f;  // a share of `engine_torque`: the peak itself
inline constexpr float kLeastTorquePeakAt = 0.01f;
inline constexpr float kMostTorquePeakAt = 0.99f;
// The engine's revs, in revs a minute (unless `redline_rpm`, `shift_up_rpm` and
// `shift_down_rpm` say): the redline it cannot pass, and the revs it shifts up and down at, the
// same in every gear. It idles at 1000, which no prop sets, so the least redline keeps clear of
// that and a shift down stays above it, or it would never come.
inline constexpr float kVehicleIdleRpm = 1000.0f;
inline constexpr float kVehicleRedlineRpm = 6000.0f;
inline constexpr float kVehicleShiftUpRpm = 4000.0f;
inline constexpr float kVehicleShiftDownRpm = 2000.0f;
inline constexpr float kLeastRedlineRpm = 1500.0f;
inline constexpr float kLeastShiftRpm = 1100.0f;
inline constexpr float kMostEngineRpm = 30000.0f;  // past a racing engine's redline
// Lowers the chassis center of mass by this fraction of its half height (keeps cars upright).
inline constexpr float kVehicleCenterOfMassDrop = 0.6f;
inline constexpr float kVehicleWheelConvexRadiusFraction = 0.1f;

}  // namespace redgem::config
