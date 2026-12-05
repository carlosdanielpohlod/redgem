#pragma once

// The lit fragment shader's skin (see lit_fragment.hpp), for materials with `shading = "skin"`
// (MaterialDesc::skin). Light goes into skin, spreads in the flesh under it and comes back out,
// red going farthest: so the light wraps past the shadow edge, reddened, and a shadow's edge turns
// red before it goes dark. Its oily, finely wrinkled top shines with two soft highlights of its own,
// a tight one and a broad one, as weak head-on as skin's index of refraction (about 1.4) says.

namespace redgem::shaders {

inline constexpr const char* kLitSkin = R"GLSL(
uniform float skin;  // on: the material is lit as skin

const float SKIN_F0 = 0.028;  // the share of light skin reflects head-on
// How far past the shadow edge light wraps, by channel: red comes back out of the flesh farthest.
const vec3 SKIN_WRAP = vec3(0.25, 0.1, 0.06);
// A shadow's share of light on skin is raised to these, by channel: its edge fades red last.
const vec3 SKIN_SHADOW_REDDEN = vec3(0.45, 0.8, 1.0);
// Skin is never polished nor chalky: what its material says is kept within these.
const float SKIN_MIN_ROUGHNESS = 0.3;
const float SKIN_MAX_ROUGHNESS = 0.7;
// Its two highlights, their roughness a share of the skin's: a tight one from the oil on it, and a
// broad one from its fine wrinkles; and the tight one's share of the light they reflect.
const float SKIN_TIGHT_ROUGHNESS = 0.75;
const float SKIN_BROAD_ROUGHNESS = 1.4;
const float SKIN_TIGHT_SHARE = 0.85;

bool isSkin() { return skin > SWITCH_ON; }

float skinRoughness(float rough) { return isSkin() ? clamp(rough, SKIN_MIN_ROUGHNESS, SKIN_MAX_ROUGHNESS) : rough; }

float skinMetal(float metal) { return isSkin() ? 0.0 : metal; }

vec3 skinF0(vec3 f0) { return isSkin() ? vec3(SKIN_F0) : f0; }

// The share of a light skin takes in at a cosine `nl` to it, by channel: all of it head-on, as a
// plain surface, and past the shadow edge (a negative `nl`) some, as far as its wrap.
vec3 wrapped(float nl) { return max((nl + SKIN_WRAP) / (1.0 + SKIN_WRAP), 0.0); }

// One highlight of skin, of a roughness, with no light from under it.
vec3 skinShine(vec3 n, vec3 v, vec3 l, vec3 radiance, float rough) {
  return shade(n, v, l, radiance, vec3(0.0), vec3(SKIN_F0), clamp(rough, MIN_ROUGHNESS, 1.0), 0.0);
}

vec3 skinLight(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 albedo, float rough) {
  vec3 under = (1.0 - SKIN_F0) * albedo / PI * wrapped(dot(n, l)) * radiance;
  vec3 tight = skinShine(n, v, l, radiance, rough * SKIN_TIGHT_ROUGHNESS);
  vec3 broad = skinShine(n, v, l, radiance, rough * SKIN_BROAD_ROUGHNESS);
  return under + mix(broad, tight, SKIN_TIGHT_SHARE);
}

// What a surface gives back of a light: as skin, or as its material says.
vec3 lightSurface(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 albedo, vec3 f0, float rough, float metal) {
  if (isSkin()) return withCoat(skinLight(n, v, l, radiance, albedo, rough), v, l, radiance);
  return shadeSurface(n, v, l, radiance, albedo, f0, rough, metal);
}

// The share of a light a shadow (or a crease) lets reach a surface, by channel: on skin, reddened.
vec3 throughShadow(float lit) { return isSkin() ? pow(vec3(lit), SKIN_SHADOW_REDDEN) : vec3(lit); }

// Whether a light reaches a point of skin facing `side` only by wrapping past its shadow edge.
bool wrapsPastEdge(vec3 side, vec3 toLight) { return isSkin() && dot(side, toLight) < 0.0; }

// The side a shadow toward a light is looked up from, for a surface whose own side is `side`: past
// skin's shadow edge, the light's, so that the light wrapping there is not shadowed by the skin
// itself (what stands between it and the light still is).
vec3 shadowSide(vec3 side, vec3 toLight) { return wrapsPastEdge(side, toLight) ? toLight : side; }

// The light from all around a surface, with a crease's `occlusion` on it: on skin, reddened on what
// comes back out of the flesh, not on what its top reflects.
vec3 ambientOf(vec3 n, vec3 v, vec3 albedo, vec3 f0, float rough, float metal, float occlusion) {
  vec3 all = ambientSurface(n, v, albedo, f0, rough, metal);
  if (!isSkin()) return all * occlusion;
  vec3 reflected = ambientSurface(n, v, vec3(0.0), f0, rough, metal);
  return reflected * occlusion + (all - reflected) * throughShadow(occlusion);
}
)GLSL";

}  // namespace redgem::shaders
