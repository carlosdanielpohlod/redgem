#include "render/wet_zones.hpp"

#include <algorithm>
#include <cmath>

#include "scene/flowing_water.hpp"

namespace redgem::render_math {
namespace {

constexpr std::size_t kAxes = 3;  // floats a position takes

// How far `value` is outside [low, high] (0 inside).
float outside(float value, float low, float high) { return std::max({low - value, value - high, 0.0f}); }

// Meters from `point` to the box (0 in it).
float box_distance(const Bounds& box, Vec3 point) {
  const Vec3 out{outside(point.x, box.min.x, box.max.x), outside(point.y, box.min.y, box.max.y),
                 outside(point.z, box.min.z, box.max.z)};
  return length(out);
}

// Whether a part is drawn as falling water or the foam it lands in.
bool sprays(const PrimitiveDesc& part, const std::vector<MaterialDesc>& materials) {
  if (part.material < 0 || static_cast<std::size_t>(part.material) >= materials.size()) return false;
  const WaterDesc& water = materials[static_cast<std::size_t>(part.material)].water;
  return water.enabled && water_layer(water.flow);
}

}  // namespace

Bounds spray_box(const MeshDesc& mesh, const std::vector<MaterialDesc>& materials) {
  Bounds box;
  for (const PrimitiveDesc& part : mesh.primitives) {
    if (!sprays(part, materials)) continue;
    for (std::size_t at = 0; at + kAxes <= part.positions.size(); at += kAxes)
      box.include(vec3_from(&part.positions[at]));
  }
  return box;
}

bool wets(const WetZone& zone) { return zone.box.valid && zone.reach > 0.0f; }

float wet_distance(const WetZone& zone, Vec3 point) { return box_distance(zone.box, point) - zone.reach; }

std::vector<WetZone> nearest_wet_zones(std::vector<WetZone> zones, Vec3 eye) {
  zones.erase(std::remove_if(zones.begin(), zones.end(), [](const WetZone& zone) { return !wets(zone); }),
              zones.end());
  std::sort(zones.begin(), zones.end(), [eye](const WetZone& a, const WetZone& b) {
    return wet_distance(a, eye) < wet_distance(b, eye);
  });
  if (zones.size() > kMaxWetZones) zones.resize(kMaxWetZones);
  return zones;
}

}  // namespace redgem::render_math
