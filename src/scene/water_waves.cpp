#include "scene/water_waves.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "core/math.hpp"

namespace redgem {
namespace {

// A point or a direction over the ground.
struct Across {
  float x = 0.0f;
  float z = 0.0f;
};

// The shaders' constants (render/shaders/water_waves.hpp); a render test holds the two together.
constexpr float kGravity = 9.81f;
constexpr float kMinLength = 0.05f;
constexpr float kEnvelopeBase = 0.825f;
constexpr float kEnvelopeVariation = 0.175f;
constexpr float kEnvelopeFrequency = 0.23f;
constexpr Across kEnvelopeDirectionA{0.6f, 0.8f};
constexpr Across kEnvelopeDirectionB{-0.8f, 0.6f};
constexpr float kPhaseBend = 0.8f;
constexpr float kBendFrequency = 0.31f;
constexpr std::size_t kComponentFields = 4;  // a wave's direction x and z, relative length, weight
constexpr std::size_t kAcross = 1;
constexpr std::size_t kLengthField = 2;
constexpr std::size_t kWeightField = 3;
constexpr std::size_t kPhaseFields = 2;  // its phase, its envelope's

struct Wave {
  Across direction;
  float length = 0.0f;  // meters
  float height = 0.0f;  // meters
  float phase = 0.0f;
  float envelope_phase = 0.0f;
};

Wave wave_of(const WaterDesc& water, std::size_t index) {
  const float* component = &kWaterComponents[index * kComponentFields];
  const float* phases = &kWaterPhases[index * kPhaseFields];
  return {{component[0], component[kAcross]},
          std::max(water.wavelength * component[kLengthField], kMinLength),
          water.wave_height * component[kWeightField],
          phases[0],
          phases[1]};
}

float along(Across p, Across direction) { return p.x * direction.x + p.z * direction.z; }

float envelope(const WaterDesc& water, Across p, float phase) {
  const float frequency = kEnvelopeFrequency / std::max(water.wavelength, kMinLength);
  const float u = along(p, kEnvelopeDirectionA) * frequency + phase;
  const float v = along(p, kEnvelopeDirectionB) * frequency - phase;
  return kEnvelopeBase + kEnvelopeVariation * std::sin(u) * std::sin(v);
}

// The phase of a wave at a point, its crests bent across the way it goes, before the clock's part.
float still_phase(const Wave& wave, Across p, float k) {
  const float bend = along(p, {-wave.direction.z, wave.direction.x}) * k * kBendFrequency;
  return along(p, wave.direction) * k + kPhaseBend * std::sin(bend) + wave.phase;
}

// The water of a deep wave moves less by e for every 1/k meters down.
WaterHeave heave_of(const WaterDesc& water, const Wave& wave, Across p, float clock, float below) {
  const float k = (kTwo * kPi) / wave.length;
  const float pace = std::sqrt(kGravity * k) * water.speed;
  const float phase = still_phase(wave, p, k) - pace * clock;
  const float height = wave.height * envelope(water, p, wave.envelope_phase) * std::exp(-k * below);
  return {height * std::sin(phase), -height * pace * std::cos(phase)};
}

}  // namespace

float water_heave_limit(const WaterDesc& water) { return water.flow == WaterFlow::Still ? water.wave_height : 0.0f; }

WaterHeave water_heave(const WaterDesc& water, float x, float z, double seconds, float below) {
  WaterHeave heave;
  if (water_heave_limit(water) <= 0.0f) return heave;
  for (std::size_t i = 0; i < static_cast<std::size_t>(kWaterWaveCount); ++i) {
    const WaterHeave wave =
        heave_of(water, wave_of(water, i), {x, z}, static_cast<float>(seconds), std::max(below, 0.0f));
    heave.height += wave.height;
    heave.rate += wave.rate;
  }
  return heave;
}

}  // namespace redgem
