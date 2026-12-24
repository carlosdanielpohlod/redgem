#pragma once

// The lit fragment shader's leaves lit from behind (see lit_fragment.hpp): the sun's and the point
// and spot lights' light that comes through a thin leaf toward the eye, held back by each light's
// shadow (lit_shadows.hpp) on the leaf's side facing it.

namespace redgem::shaders {

inline constexpr const char* kLitFoliage = R"GLSL(
// 0 to 1 of the light (sun, lamps and sky) a leaf lets through: the environment's, times the
// material's own share (0: not foliage, or a fence that lets none through).
uniform float foliageTranslucency;
uniform float hasTranslucencyMap;  // on: a channel of materialMask says where leaves let it through
uniform vec4 translucencyChannel;  // which (that one at 1)
uniform vec3 translucencyColor;    // the tint light through a leaf takes besides its own color

// The share of that light the leaf lets through here (noteLeaf): its map's, or all of it.
float leafThrough = 1.0;

// Notes where the leaf drawn lets light through, from its map (veins and thick parts less).
void noteLeaf() {
  if (foliageTranslucency > 0.0 && hasTranslucencyMap > SWITCH_ON) {
    leafThrough = clamp(dot(texture(materialMask, fragTexCoord), translucencyChannel), 0.0, 1.0);
  }
}

// Of the light through a leaf, the share that glows most looking into the sun: the rest spreads
// out as a soft light all over the leaf's back.
const float LEAF_GLARE_SHARE = 0.5;
const float LEAF_GLARE_POWER = 4.0;  // how tight that glow is around the sun

// Whether a light lights the side of a leaf away from the eye (`n` is the side the eye sees), and
// the leaf lets that light through.
bool litThrough(vec3 n, vec3 toLight) { return foliageTranslucency > 0.0 && dot(n, toLight) < 0.0; }

// The side of a surface a light's shadow is looked up on: a leaf lit through, on its far side (the
// one the light reaches), so one lookup serves both its sides.
vec3 litSide(vec3 n, vec3 toLight) { return litThrough(n, toLight) ? -n : n; }

// How much deeper than its top light going through a leaf goes into its pigment: what comes out
// of its far side is its color, saturated (the yellow-green glow of a leaf against the light).
const float LEAF_DEPTH = 0.35;
const vec3 LEAF_LUMA = vec3(0.2126, 0.7152, 0.0722);

// The share of the light around a leaf's far side that comes through it: less than of the sun's,
// as much of it reaches that side at a grazing angle.
const float LEAF_AROUND_SHARE = 0.6;

vec3 lightAround(vec3 n);  // (lit_sky.hpp)

// The color light coming through a leaf of color `albedo` takes: deeper, as bright, and never more
// than all of the light in any channel, tinted by the material's translucency color.
vec3 leafTint(vec3 albedo) {
  float bright = dot(albedo, LEAF_LUMA);
  vec3 deep = mix(albedo, albedo * albedo / max(bright, EPSILON), LEAF_DEPTH);
  return min(deep * bright / max(dot(deep, LEAF_LUMA), EPSILON), vec3(1.0)) * translucencyColor;
}

// The light of color `light` from `toLight` that comes through a leaf lit from behind, before its
// shadow: tinted by the leaf's own color, as light through a leaf is.
vec3 throughLeaf(vec3 n, vec3 v, vec3 toLight, vec3 light, vec3 albedo) {
  if (!litThrough(n, toLight)) return vec3(0.0);
  float glare = pow(clamp(dot(-v, toLight), 0.0, 1.0), LEAF_GLARE_POWER);
  float through = mix(dot(-n, toLight), glare, LEAF_GLARE_SHARE);
  return leafTint(albedo) * light * foliageTranslucency * leafThrough * through;
}

// The light from all around (the sky above a canopy) that comes through a leaf from its far side,
// before the creases' occlusion: why leaves seen from under a tree glow green instead of going grey.
vec3 aroundThroughLeaf(vec3 n, vec3 albedo) {
  if (foliageTranslucency <= 0.0) return vec3(0.0);
  return leafTint(albedo) * lightAround(-n) * foliageTranslucency * leafThrough * LEAF_AROUND_SHARE;
}
)GLSL";

}  // namespace redgem::shaders
