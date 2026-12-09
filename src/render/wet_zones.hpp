#pragma once

// Where falling water wets what is round it: the box its mesh fills in the world and how far
// round that its spray reaches (WaterDesc::wet). The lit shader darkens and glosses what lies in
// the few zones nearest the eye (shaders/lit_wet.hpp); farther ones are too far to tell.

#include <cstddef>
#include <vector>

#include "core/math.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_math {

inline constexpr std::size_t kMaxWetZones = 4;     // the lit shader's MAX_WET_ZONES
inline constexpr std::size_t kWetZoneVectors = 2;  // vec4s a zone takes in its wetZones: middle and reach, half size

struct WetZone {
  Bounds box;          // the water's, in the world
  float reach = 0.0f;  // meters round it that its spray wets
};

// The box round a mesh's falling sheets and foam pools, in its own space: what its spray rises
// from (not valid: it has none; a fall's calm basin and the river over its lip are left out).
Bounds spray_box(const MeshDesc& mesh, const std::vector<MaterialDesc>& materials);
// Whether a zone wets anything: a box and some reach round it.
bool wets(const WetZone& zone);
// Meters from `point` to the edge of what a zone wets (0 or less: in it).
float wet_distance(const WetZone& zone, Vec3 point);
// The zones that wet anything, nearest `eye` first, at most kMaxWetZones of them.
std::vector<WetZone> nearest_wet_zones(std::vector<WetZone> zones, Vec3 eye);

}  // namespace redgem::render_math
