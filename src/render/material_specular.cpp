#include "render/material_specular.hpp"

#include <algorithm>
#include <cmath>

namespace redgem::render_math {
namespace {

constexpr float kMirrorIor = 0.0f;  // the one index under 1 glTF allows: it reflects all head-on
constexpr float kFullWeight = 1.0f;

// The index a material's is drawn with: one under 1 (but glTF's 0) is raised to 1, none is glTF's.
float drawn_ior(float ior) {
  if (!std::isfinite(ior)) return kDefaultIor;
  if (ior == kMirrorIor) return ior;
  return std::max(ior, kVacuumIor);
}

}  // namespace

Vec3 dielectric_f0(const SpecularDesc& specular) {
  const float ior = drawn_ior(specular.ior);
  const float ratio = (ior - kVacuumIor) / (ior + kVacuumIor);
  return specular.color * (ratio * ratio);
}

float specular_weight(const SpecularDesc& specular) {
  return std::isfinite(specular.factor) ? std::clamp(specular.factor, 0.0f, kFullWeight) : kFullWeight;
}

}  // namespace redgem::render_math
