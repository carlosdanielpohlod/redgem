#pragma once

// The lit fragment shader's crown shade (render/crown_shade.hpp, which it mirrors): a leaf deep in
// its tree's crown, or under it, keeps less of the sky's light, and a little less of the sun's.
// Its place is read in the box round the mesh's leaves, in the mesh's own space; an impostor's
// from where its pictures say its surface is, so it is shaded as its mesh is. Needs fragLocal,
// the impostor's parts (impostor.hpp) and render_math::crown_shade_constants() before it.

namespace redgem::shaders {

inline constexpr const char* kFoliageOcclusion = "foliageOcclusion";
inline constexpr const char* kCrownMiddle = "crownMiddle";
inline constexpr const char* kCrownReach = "crownReach";

inline constexpr const char* kLitCrown = R"GLSL(
uniform float foliageOcclusion;  // 0: every leaf lit alike, however deep in its crown
uniform vec3 crownMiddle;        // the box round the drawn mesh's leaves, in its own space:
uniform vec3 crownReach;         // its middle, and its half size (0: no crown to shade, as a patch of grass)

// Where this pixel's surface sits in its crown's box: -1..1 from its middle each way.
vec3 crownPoint() {
  vec3 local = drawsImpostor() ? impostorCenter + impostorHere.surface * impostorShape.y : fragLocal;
  return (local - crownMiddle) / max(crownReach, vec3(CROWN_TINY));
}

// How open to the sky a leaf is: 0 at the crown's heart, 1 on its top shell.
float crownOpenness(vec3 p) {
  float height = clamp(p.y * 0.5 + 0.5, 0.0, 1.0);
  return min(length(p), 1.0) * mix(CROWN_UNDERSIDE, 1.0, height);
}

// The share of the sky's light the surface keeps (1: all of it).
float crownShade() {
  if (foliageOcclusion <= 0.0 || crownReach.y <= 0.0) return 1.0;
  vec3 p = crownPoint();
  float inCrown = clamp((p.y + 1.0 + CROWN_BELOW_FADE) / CROWN_BELOW_FADE, 0.0, 1.0);
  return mix(1.0, mix(CROWN_DARKEST, 1.0, crownOpenness(p)), foliageOcclusion * inCrown);
}

// The share of the sun's light it keeps.
float crownSunShade(float shade) { return mix(1.0, shade, CROWN_SUN_SHARE); }
)GLSL";

}  // namespace redgem::shaders
