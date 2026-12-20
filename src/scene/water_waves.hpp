#pragma once

// The waves of a still water surface (a pond, a sea) as the simulation sees them: the same sum of
// traveling waves the shaders displace its mesh by (render/shaders/water_waves.hpp), at any point
// and moment. Its local ripples, which the bodies themselves make, are not in it.

#include "scene/scene_desc.hpp"

namespace redgem {

// Direction XZ, relative wavelength, amplitude weight; positive weights sum to one.
inline constexpr int kWaterWaveCount = 7;  // the shaders' WATER_WAVE_COUNT
inline constexpr float kWaterComponents[] = {
    0.96651104f, 0.25662504f, 1.000f,      0.300f,      0.91446668f, 0.40466120f, 0.790f,
    0.230f,      0.84924920f, 0.52799222f, 0.610f,      0.170f,      0.76750205f, 0.64104649f,
    0.430f,      0.120f,      0.67081635f, 0.74162351f, 0.310f,      0.085f,      0.56107397f,
    0.82776567f, 0.227f,      0.055f,      0.47147527f, 0.88187928f, 0.163f,      0.040f};
inline constexpr float kWaterPhases[] = {0.35f, 1.20f, 1.90f, 3.40f, 4.10f, 5.10f, 5.35f,
                                         0.45f, 2.75f, 2.60f, 0.95f, 4.30f, 4.85f, 5.90f};

// What the waves do to the surface over a point.
struct WaterHeave {
  float height = 0.0f;  // meters over the calm surface (negative under it)
  float rate = 0.0f;    // meters per second the water there rises
};

// How far the waves of a water move its surface, at most: 0 for one that flows, which has only ripples.
float water_heave_limit(const WaterDesc& water);
// The waves over the world column at (x, z), `seconds` into the waves' clock. `below` is how deep
// under the calm surface the water asked about is: the deeper, the less it moves.
WaterHeave water_heave(const WaterDesc& water, float x, float z, double seconds, float below = 0.0f);

}  // namespace redgem
