#pragma once

// Rock and ground wet by a waterfall's spray (render/wet_zones.hpp): darker, as water fills the
// surface's pores and takes the light scattered back out of them, and glossy, a thin film of water
// over it, less so out toward the edge of the spray's reach, the edge ragged as spray leaves it.
// Only in scenes with water (WATER): only water wets. Not metal (no pores; its color is its
// reflection) nor the view model (drawn at the eye, not where it is).

#include <string>

#include "render/wet_zones.hpp"

namespace redgem::shaders {

inline constexpr const char* kLitWet = R"GLSL(
#ifdef WATER
const float WET_DARKENING = 0.55;         // of its color, what a soaked surface keeps
const float WET_FILM_ROUGHNESS = 0.12;    // the film's: a soaked surface is no rougher than this
const float WET_EDGE_FREQUENCY = 0.9;     // inverse meters: the patches the spray's edge breaks into
const float WET_EDGE_JITTER = 0.6;        // how far the edge wanders in and out, of a zone's reach
// Each zone: its box's middle and the reach round it (meters), then its half size.
uniform vec4 wetZones[MAX_WET_ZONES * WET_ZONE_VECTORS];
uniform int wetZoneCount;

const float WET_FARTHEST = -1.0;          // how far out of every reach a point is taken to be, at most
// How far into a zone's reach a point is: 1 in its box, 0 at the reach's edge, less out of it.
float wetIn(int zone, vec3 p) {
  vec4 middle = wetZones[zone * WET_ZONE_VECTORS];
  vec3 outside = max(abs(p - middle.xyz) - wetZones[zone * WET_ZONE_VECTORS + 1].xyz, 0.0);
  return 1.0 - length(outside) / middle.w;
}
// How wet a point is (0 dry, 1 soaked): fading out to the reach's edge, which wanders in and out
// by as much as half the jitter (no line where it starts).
float wetness(vec3 p) {
  float wet = WET_FARTHEST;
  for (int zone = 0; zone < wetZoneCount; ++zone) wet = max(wet, wetIn(zone, p));
  if (wet <= -WET_EDGE_JITTER * HALF) return 0.0;
  float ragged = (waterFoamNoise(p.xz * WET_EDGE_FREQUENCY + p.y * WET_EDGE_FREQUENCY) - HALF) * WET_EDGE_JITTER;
  return smoothstep(0.0, 1.0, clamp(wet + ragged, 0.0, 1.0));
}
#endif
)GLSL";

// The part, its zones as many as the renderer sends.
inline std::string lit_wet() {
  return "#ifdef WATER\nconst int MAX_WET_ZONES = " + std::to_string(render_math::kMaxWetZones) +
         ";\nconst int WET_ZONE_VECTORS = " + std::to_string(render_math::kWetZoneVectors) + ";\n#endif\n" + kLitWet;
}

}  // namespace redgem::shaders
