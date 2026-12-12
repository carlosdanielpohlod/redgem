#include "render/crown_shade.hpp"

#include <algorithm>
#include <cstddef>
#include <locale>
#include <sstream>

#include "render/material_alpha.hpp"

namespace redgem::render_math {

namespace {

constexpr std::size_t kAxes = 3;
constexpr float kNoStrength = 0.0f;

bool leafy(const PrimitiveDesc& part, const std::vector<MaterialDesc>& materials) {
  return is_index_of(part.material, materials.size()) &&
         could_be_foliage(materials[static_cast<std::size_t>(part.material)]);
}

float mix(float a, float b, float t) { return a + (b - a) * t; }

float axis_point(float at, float middle, float half) { return (at - middle) / std::max(half, kCrownTiny); }

// 0 at the crown's underside, 1 at its top.
float crown_height(Vec3 point) { return std::clamp(point.y * kHalf + kHalf, 0.0f, 1.0f); }

// 1 in the crown, fading to 0 just under it (see kCrownBelowFade).
float in_crown(Vec3 point) { return std::clamp((point.y + 1.0f + kCrownBelowFade) / kCrownBelowFade, 0.0f, 1.0f); }

// (Written with a point whatever the machine's locale: GLSL takes no comma.)
std::string glsl_constant(const char* name, float value) {
  std::ostringstream line;
  line.imbue(std::locale::classic());
  line << std::showpoint << "const float " << name << " = " << value << ";\n";
  return line.str();
}

}  // namespace

Bounds crown_box(const MeshDesc& mesh, const std::vector<MaterialDesc>& materials) {
  Bounds box;
  for (const PrimitiveDesc& part : mesh.primitives) {
    if (!leafy(part, materials)) continue;
    for (std::size_t at = 0; at + kAxes <= part.positions.size(); at += kAxes)
      box.include(vec3_from(&part.positions[at]));
  }
  return box.valid ? box : mesh.bounds;
}

float crown_strength_of(const MaterialDesc& material, float foliage_occlusion) {
  return material.foliage.value_or(false) ? foliage_occlusion : kNoStrength;
}

bool shaded_crown(const Bounds& crown) {
  const Vec3 half = crown.half_extents();
  return crown.valid && half.y >= std::max(half.x, half.z) * kCrownLeastHeight;
}

Vec3 crown_reach(const Bounds& crown) {
  if (!shaded_crown(crown)) return Vec3::zero();
  const Vec3 half = crown.half_extents();
  const float least = std::max(std::max(half.x, half.y), half.z) * kCrownLeastShare;
  return {std::max(half.x, least), std::max(half.y, least), std::max(half.z, least)};
}

Vec3 crown_point(const Bounds& crown, Vec3 point) {
  const Vec3 middle = crown.center();
  const Vec3 half = crown_reach(crown);
  return {axis_point(point.x, middle.x, half.x), axis_point(point.y, middle.y, half.y),
          axis_point(point.z, middle.z, half.z)};
}

float crown_openness(Vec3 point) {
  const float shell = std::min(length(point), 1.0f);
  return shell * mix(kCrownUnderside, 1.0f, crown_height(point));
}

float crown_shade(Vec3 point, float strength) {
  const float kept = mix(kCrownDarkest, 1.0f, crown_openness(point));
  return mix(1.0f, kept, strength * in_crown(point));
}

std::string crown_shade_constants() {
  return glsl_constant("CROWN_DARKEST", kCrownDarkest) + glsl_constant("CROWN_UNDERSIDE", kCrownUnderside) +
         glsl_constant("CROWN_SUN_SHARE", kCrownSunShare) + glsl_constant("CROWN_BELOW_FADE", kCrownBelowFade) +
         glsl_constant("CROWN_TINY", kCrownTiny);
}

}  // namespace redgem::render_math
