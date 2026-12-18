#pragma once

// The lit fragment shader's skin (see lit_fragment.hpp), for materials with `shading = "skin"`
// (MaterialDesc::skin), where their mask says (MaterialDesc::skin_mask_image). Light goes into
// skin, spreads in the flesh under it and comes back out up to a few millimeters away, red the
// farthest (MaterialDesc::scatter and scatter_color). So:
// - round a curve about as small as that spread (a nose, an ear, a finger) the light wraps past the
//   shadow edge, by channel: the diffuse light pre-integrated over the curve, worked out from how
//   sharply the surface bends here; on a flat stretch it is lit as a plain surface, with no band;
// - the normal map's fine detail is softened, red the most (light that went in on one side of a
//   pore comes out on the other);
// - the sun shines through what is thin (ears, fingers, a nostril's edge), by how far its light went
//   through the flesh, as deep as its shadow map says, dimming blue first.
// Its oily, finely wrinkled top shines with two soft highlights of its own, a tight one and a broad
// one, as weak head-on as skin's index of refraction (about 1.4) says.

namespace redgem::shaders {

inline constexpr const char* kLitSkin = R"GLSL(
uniform float skin;              // on: the material is lit as skin
uniform float skinScatter;       // how far light spreads in its flesh, times the usual
uniform vec3 skinScatterColor;   // how far each channel spreads, as a share of the farthest
uniform float hasSkinMask;       // on: the red of skinMaskMap says where the material is skin
uniform sampler2D skinMaskMap;

const float SKIN_F0 = 0.028;  // the share of light skin reflects head-on
// How far (meters) light spreads in the flesh before it comes back out, for the channel that goes
// farthest, at scatter 1.
const float SKIN_SPREAD = 0.005;
// The light wraps at most this far past the shadow edge (a cosine): to the very back of a part as
// thin as the light spreads.
const float SKIN_MOST_WRAP = 1.0;
// Of the normal map's fine detail, the share the channel that spreads farthest loses, at scatter 1.
const float SKIN_DETAIL_LOST = 0.7;
// How far (meters) the sun's light goes through flesh before it is a third (1/e) as bright, for
// the channel that goes farthest, at scatter 1.
const float SKIN_THROUGH = 0.004;
// Light coming through skin from behind it comes out from where the skin faces this far away from
// the light (a cosine), fully from the next: nearer its shadow edge, the sun sees the skin so
// slanted that its shadow map's texels cannot tell the face the light falls on from the one it
// comes out of.
const float SKIN_THROUGH_START = 0.25;
const float SKIN_THROUGH_FULL = 0.6;
// Meters: skin is taken to curve no tighter than a fingertip's round, so that where the normals jump
// (a seam, a hard edge) the light wraps no farther than round a fingertip.
const float SKIN_SMALLEST_RADIUS = 0.01;
const float SKIN_SMALLEST_STEP = 1e-6;   // meters: what a pixel spans, at least, where curves are judged
const float SKIN_SMALLEST_REACH = 1e-5;  // meters: how far light goes through flesh, at least
const float SKIN_NONE_THROUGH = 1e3;     // meters: what nothing in front of it lets through
// Meters of flesh the sun's shadow map has to find in front of a point for any light to come
// through: less, it found the point's own face (a part smaller than its texels), not flesh.
const float SKIN_LEAST_THROUGH = 0.001;
// Skin is never polished nor chalky: what its material says is kept within these.
const float SKIN_MIN_ROUGHNESS = 0.3;
const float SKIN_MAX_ROUGHNESS = 0.7;
// Its two highlights, their roughness a share of the skin's: a tight one from the oil on it, and a
// broad one from its fine wrinkles; and the tight one's share of the light they reflect.
const float SKIN_TIGHT_ROUGHNESS = 0.75;
const float SKIN_BROAD_ROUGHNESS = 1.4;
const float SKIN_TIGHT_SHARE = 0.85;

float skinShare = 0.0;              // how much of the surface here is skin
float skinCurve = 0.0;              // how sharply it bends here: one over the radius of its curve (1/m)
vec3 skinFlatNormal = vec3(0.0, 1.0, 0.0);  // its normal without the normal map's detail

bool isSkin() { return skin > SWITCH_ON; }

// Notes the skin of the surface at `here` facing `flatNormal`: how much of it is skin, and how
// sharply it bends, no sharper than flesh curves (a seam's or a hard edge's normals jump between
// pixels). (Derivatives: called from main, for skin only, where every pixel of the quad gets to it;
// the skin switch is a uniform, the same for the whole draw.)
void noteSkin(vec3 flatNormal, vec3 here) {
  float curve = length(fwidth(flatNormal)) / max(length(fwidth(here)), SKIN_SMALLEST_STEP);
  skinCurve = min(curve, 1.0 / SKIN_SMALLEST_RADIUS);
  skinFlatNormal = flatNormal;
  skinShare = hasSkinMask > SWITCH_ON ? texture(skinMaskMap, fragTexCoord).r : 1.0;
}

bool skinHere() { return isSkin() && skinShare > 0.0; }

// How far (meters) each channel's light spreads in the flesh.
vec3 skinSpread() { return SKIN_SPREAD * skinScatter * skinScatterColor; }

float skinRoughness(float rough) { return mix(rough, clamp(rough, SKIN_MIN_ROUGHNESS, SKIN_MAX_ROUGHNESS), skinShare); }

float skinMetal(float metal) { return mix(metal, 0.0, skinShare); }

vec3 skinF0(vec3 f0) { return mix(f0, vec3(SKIN_F0), skinShare); }

// The cosine of each channel's normal to `l`: red's has lost the most of the normal map's detail.
vec3 skinCosines(vec3 n, vec3 l) {
  vec3 lost = min(SKIN_DETAIL_LOST * skinScatter * skinScatterColor, vec3(1.0));
  return vec3(dot(normalize(mix(n, skinFlatNormal, lost.r)), l), dot(normalize(mix(n, skinFlatNormal, lost.g)), l),
              dot(normalize(mix(n, skinFlatNormal, lost.b)), l));
}

// The share of a light the flesh takes in at cosines `nl` to it, by channel: light that went in up
// to its spread away comes out here too, so round a curve as small as the spread it wraps past the
// shadow edge, and on a flat stretch none does.
vec3 fleshTakes(vec3 nl) {
  vec3 wrap = min(skinSpread() * skinCurve, vec3(SKIN_MOST_WRAP));
  return max((nl + wrap) / (1.0 + wrap), 0.0);
}

// One highlight of skin, of a roughness, with no light from under it.
vec3 skinShine(vec3 n, vec3 v, vec3 l, vec3 radiance, float rough) {
  return shade(n, v, l, radiance, vec3(0.0), vec3(SKIN_F0), clamp(rough, MIN_ROUGHNESS, 1.0), 0.0);
}

vec3 skinLight(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 albedo, float rough) {
  vec3 under = (1.0 - SKIN_F0) * albedo / PI * fleshTakes(skinCosines(n, l)) * radiance;
  vec3 tight = skinShine(n, v, l, radiance, rough * SKIN_TIGHT_ROUGHNESS);
  vec3 broad = skinShine(n, v, l, radiance, rough * SKIN_BROAD_ROUGHNESS);
  return under + mix(broad, tight, SKIN_TIGHT_SHARE);
}

// What a surface gives back of a light: as skin where it is, or as its material says.
vec3 lightSurface(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 albedo, vec3 f0, float rough, float metal) {
  if (!skinHere()) return shadeSurface(n, v, l, radiance, albedo, f0, rough, metal);
  vec3 asSkin = withCoat(skinLight(n, v, l, radiance, albedo, rough), v, l, radiance);
  if (skinShare >= 1.0) return asSkin;
  return mix(shadeSurface(n, v, l, radiance, albedo, f0, rough, metal), asSkin, skinShare);
}

// Whether a light reaches a point of skin facing `side` only by wrapping past its shadow edge.
bool wrapsPastEdge(vec3 side, vec3 toLight) { return skinHere() && dot(side, toLight) < 0.0; }

// The side a shadow toward a light is looked up from, for a surface whose own side is `side`: past
// skin's shadow edge, the light's, so that the light wrapping there is not shadowed by the skin
// itself (what stands between it and the light still is).
vec3 shadowSide(vec3 side, vec3 toLight) { return wrapsPastEdge(side, toLight) ? toLight : side; }

// The depth the sun first meets at `uv` of its shadow map, between its texels: a slanted face's own
// depth runs on across a texel, where the nearest texel's would be off by more than an ear is thick.
float sunDepthBetween(vec2 uv) {
  vec2 at = uv / shadowTexel - HALF;
  vec2 between = fract(at);
  vec2 corner = (floor(at) + HALF) * shadowTexel;
  float low = mix(texture(shadowMap, corner).r, texture(shadowMap, corner + vec2(shadowTexel, 0.0)).r, between.x);
  float high = mix(texture(shadowMap, corner + vec2(0.0, shadowTexel)).r, texture(shadowMap, corner + vec2(shadowTexel)).r,
                   between.x);
  return mix(low, high, between.y);
}

// How far (meters) the sun's light has gone through what it met first before it reaches `p`: 0
// where nothing is in front of it; past the shadow map, as through a wall.
float sunGoneThrough(vec3 p) {
  if (shadowStrength <= 0.0) return SKIN_NONE_THROUGH;
  float toNext;
  int cascade = cascadeOf(p, toNext);
  vec3 coords = shadowCoords(cascade, p);
  if (coords.z > 1.0 || edgeDistance(coords) <= 0.0) return SKIN_NONE_THROUGH;
  vec4 tile = shadowTiles[cascade];
  float nearest = sunDepthBetween(tile.xy + coords.xy * tile.zw);
  float through = (coords.z - nearest) * shadowDepthRange;
  return through < SKIN_LEAST_THROUGH ? SKIN_NONE_THROUGH : through;
}

// The sun's light coming through skin at `here` from behind it, as a share of the sun's light, by
// channel: blue is gone first, red last.
vec3 sunThroughSkin(vec3 here, vec3 toSun, vec3 albedo) {
  if (!skinHere()) return vec3(0.0);
  float away = smoothstep(SKIN_THROUGH_START, SKIN_THROUGH_FULL, -dot(skinFlatNormal, toSun));
  if (away <= 0.0) return vec3(0.0);
  vec3 reach = max(SKIN_THROUGH * skinScatter * skinScatterColor, vec3(SKIN_SMALLEST_REACH));
  return (1.0 - SKIN_F0) * albedo * away * skinShare * exp(-sunGoneThrough(here) / reach);
}
)GLSL";

}  // namespace redgem::shaders
