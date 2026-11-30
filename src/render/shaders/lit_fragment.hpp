#pragma once

// The fragment shader every surface of a scene is lit by. It is one GLSL program, kept in parts
// that share its uniforms and constants: this head (what it takes, how light meets a surface),
// the shadows of the sun and of point and spot lights (lit_shadows.hpp), leaves lit from behind
// (lit_foliage.hpp), the light from all around (lit_sky.hpp), the air on the way to the eye
// (lit_air.hpp) and its main (lit_main.hpp). lit_fragment() puts them together in that order,
// with copies fading by distance (copy_fade.hpp) and which texels are drawn after the head.

#include <string>
#include <utility>

#include "render/shaders/atmosphere.hpp"
#include "render/shaders/clouds.hpp"
#include "render/shaders/copy_fade.hpp"
#include "render/shaders/lit_air.hpp"
#include "render/shaders/lit_clearcoat.hpp"
#include "render/shaders/lit_foliage.hpp"
#include "render/shaders/lit_main.hpp"
#include "render/shaders/lit_terrain.hpp"
#include "render/shaders/lit_water.hpp"
#include "render/shaders/water_waves.hpp"
#include "render/shaders/water_filter.hpp"
#include "render/shaders/lit_shadows.hpp"
#include "render/shaders/lit_sky.hpp"

namespace redgem::shaders {

// Physically based shading (GGX / Smith / Schlick, glTF metallic-roughness) with a sun, the
// nearest point lights, light from the sky all around (a gradient, or a sky picture), emission
// (factor x map) and fog and haze. Normal maps (no tangents needed: the frame comes from
// screen-space derivatives), roughness/metallic maps (glTF: G and B), occlusion maps (R) and soft
// sun shadows. Base colors from glTF are linear; textures are sRGB. The output is linear HDR:
// exposure, bloom, tone mapping and gamma happen in the post-processing passes.
inline constexpr const char* kLitHead = R"GLSL(
#version 330
in vec3 fragPosition;
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;
flat in vec3 fragTint;             // per copy of the mesh, multiplies the base color
flat in vec4 fragCopy;                 // per copy: how much is kept as it fades out (x) and in (y), how much it is lit as facing up (z)
flat in vec3 fragUp;                   // the copy's own up, in the world

uniform sampler2D texture0;
uniform sampler2D emissiveMap;
uniform float hasEmissiveMap;
uniform sampler2D normalMap;
uniform float hasNormalMap;
uniform float normalScale;
uniform sampler2D detailMap;       // a material's detail picture (DetailDesc), tiled
uniform float hasDetailMap;
uniform vec3 detailLayer;          // how often it repeats, how strongly it bends, how much rougher its slopes
uniform sampler2D surfaceMap;      // glTF metallic-roughness: G = roughness, B = metallic
uniform float hasSurfaceMap;
uniform sampler2D occlusionMap;    // R = ambient occlusion
uniform float occlusionStrength;   // 0 when the material has no occlusion map
uniform vec4 colDiffuse;
uniform float metallic;
uniform float roughness;
uniform vec3 emissive;
uniform float alphaCutoff;
uniform float alphaToCoverage;     // 1: cut-out edges are smoothed by the picture's samples
uniform float alphaCeiling;        // at or above: not drawn (see material_alpha.hpp)
uniform float alphaDithered;       // on: a fine pattern of the alpha leaves texels out instead of the cutoff
uniform float alphaMixed;          // on: mixed with what is behind by its alpha
uniform vec3 viewPos;
uniform vec3 sunDirection;
uniform vec3 sunColor;
uniform int pointLightCount;
uniform vec3 pointLightPositions[MAX_POINT_LIGHTS];
uniform vec3 pointLightColors[MAX_POINT_LIGHTS];
uniform float pointLightRanges[MAX_POINT_LIGHTS];
uniform vec4 pointLightSpots[MAX_POINT_LIGHTS];  // a spot's axis times its cone's scale, and its offset (0, 0, 0, 1: a point light)

out vec4 finalColor;

const float PI = 3.14159265;
const float TWO_PI = 6.28318531;
const float GAMMA = 2.2;
const float MIN_ROUGHNESS = 0.045;
const float DIELECTRIC_F0 = 0.04;
const float EPSILON = 0.0001;
const float SMITH_K_DIVISOR = 8.0;       // Schlick-GGX k for direct lighting: (r + 1)^2 / 8
const float FRESNEL_POWER = 5.0;
const float LIGHT_FALLOFF_BIAS = 1.0;    // meters added to the distance so lights do not blow up up close
const float SWITCH_ON = 0.5;             // switches arrive as floats: on when above this
const float HALF = 0.5;                  // -1..1 becomes 0..1 when halved and moved up by a half
const float NORMAL_MAP_RANGE = 2.0;      // a normal map stores -1..1 as 0..1
const float SPECULAR_DIVISOR = 4.0;      // Cook-Torrance: D G F / (4 nv nl)
// Below the smallest GGX denominator MIN_ROUGHNESS allows (about 4e-6, at the lobe's peak): it
// changes no lobe callers can ask for and keeps a zero roughness from dividing zero by zero.
const float GGX_DENOMINATOR_FLOOR = 1e-7;
// How a material's surface takes light (MaterialDesc::surface): plain, skin or cloth.
const int SKIN_SURFACE = 1;
const int CLOTH_SURFACE = 2;
const vec3 SKIN_WRAP = vec3(0.5, 0.2, 0.12);  // red scatters farthest under skin: its shade's edge warms
const float CLOTH_WRAP = 0.3;
const float CLOTH_SHEEN = 0.6;      // how bright the fibres' sheen is, of the cloth's own color
const float CLOTH_SHARPEST = 0.07;  // the narrowest sheen (keeps its power finite)
uniform int surfaceKind;

float distributionGGX(float nh, float a) {
  float a2 = a * a;
  float projected = nh * a;
  // An additive floor would remove narrow-lobe energy: the floor only stops a zero denominator.
  float d = max(projected * projected + max(1.0 - nh * nh, 0.0), GGX_DENOMINATOR_FLOOR);
  return a2 / (PI * d * d);
}

float geometrySmith(float nv, float nl, float rough) {
  float k = (rough + 1.0) * (rough + 1.0) / SMITH_K_DIVISOR;
  return (nv / (nv * (1.0 - k) + k)) * (nl / (nl * (1.0 - k) + k));
}

// (Clamped: rounding can push the cosine of two unit vectors past 1, and pow of a negative is undefined.)
vec3 fresnel(float cosTheta, vec3 f0) { return f0 + (1.0 - f0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), FRESNEL_POWER); }

// Light wrapped past where a surface turns from it, `wrap` of the way round: as light scattered
// under skin or through cloth's fibres lights it a little past the line of shade. 0: plain.
vec3 wrapped(float facing, vec3 wrap) { return clamp((vec3(facing) + wrap) / (1.0 + wrap), 0.0, 1.0); }

// Cloth's sheen (Estevez and Kulla's distribution, Neubelt's visibility): fibres catch the light at
// grazing angles, as velvet and a glove's knit do, instead of a glossy highlight.
float sheen(float nh, float nv, float nl, float rough) {
  float a = max(rough * rough, CLOTH_SHARPEST);
  float sinSquared = max(1.0 - nh * nh, 0.0);
  float d = (2.0 + 1.0 / a) * pow(sinSquared, HALF / a) / TWO_PI;
  return d / (SPECULAR_DIVISOR * (nl + nv - nl * nv) + EPSILON);
}

vec3 diffuseShare(float facing) {
  if (surfaceKind == SKIN_SURFACE) return wrapped(facing, SKIN_WRAP);
  if (surfaceKind == CLOTH_SURFACE) return wrapped(facing, vec3(CLOTH_WRAP));
  return vec3(max(facing, 0.0));
}

vec3 shade(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 albedo, vec3 f0, float rough, float metal) {
  vec3 h = normalize(v + l + vec3(EPSILON));  // never the zero vector (light exactly behind the eye)
  float facing = dot(n, l);
  float nl = max(facing, 0.0);
  float nv = max(dot(n, v), EPSILON);
  vec3 f = fresnel(max(dot(h, v), 0.0), f0);
  float a = rough * rough;
  vec3 specular = distributionGGX(max(dot(n, h), 0.0), a) * geometrySmith(nv, nl, rough) * f / (SPECULAR_DIVISOR * nv * nl + EPSILON);
  if (surfaceKind == CLOTH_SURFACE) specular = sqrt(albedo) * CLOTH_SHEEN * sheen(max(dot(n, h), 0.0), nv, nl, rough);
  vec3 diffuse = (1.0 - f) * (1.0 - metal) * albedo / PI;
  return (diffuse * diffuseShare(facing) + specular * nl) * radiance;
}

// How far the normal map's texels disagree where it is seen: its smaller copies average their
// texels' normals, shorter as they disagree (Toksvig). 0 up close, where the sharpest copy shows.
float normalSpread = 0.0;
void noteSpread(vec2 uv, vec3 averaged, float strength) {
  vec3 sharpest = textureLod(normalMap, uv, 0.0).xyz * NORMAL_MAP_RANGE - 1.0;
  float shrink = clamp(length(averaged) / max(length(sharpest), EPSILON), EPSILON, 1.0);
  normalSpread = (1.0 - shrink) / shrink * min(strength * strength, 1.0);
}

// A roughness widened by the normals' spread: tiny bumps too fine to show still scatter the light.
float spreadRough(float rough) { return min(pow(pow(rough, 4.0) + normalSpread, 0.25), 1.0); }

// Bends the surface normal by a tangent-space normal map, building the tangent frame from the
// screen-space derivatives of position and UV.
#ifdef CLEARCOAT
vec3 mappedNormal(vec3 n, vec3 position, vec2 uv, sampler2D normalTexture, float strength) {
  vec3 detail = texture(normalTexture, uv).xyz * NORMAL_MAP_RANGE - 1.0;
  detail.xy *= strength;
  vec3 dp1 = dFdx(position);
  vec3 dp2 = dFdy(position);
  vec2 duv1 = dFdx(uv);
  vec2 duv2 = dFdy(uv);
  vec3 dp2perp = cross(dp2, n);
  vec3 dp1perp = cross(n, dp1);
  vec3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
  vec3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
  float scale = inversesqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), EPSILON));
  return normalize(mat3(tangent * scale, bitangent * scale, n) * detail);
}

vec3 mappedNormal(vec3 n, vec3 position, vec2 uv) {
  noteSpread(uv, texture(normalMap, uv).xyz * NORMAL_MAP_RANGE - 1.0, normalScale);
  return mappedNormal(n, position, uv, normalMap, normalScale);
}

#else
vec3 mappedNormal(vec3 n, vec3 position, vec2 uv) {
  vec3 detail = texture(normalMap, uv).xyz * NORMAL_MAP_RANGE - 1.0;
  noteSpread(uv, detail, normalScale);
  detail.xy *= normalScale;
  vec3 dp1 = dFdx(position);
  vec3 dp2 = dFdy(position);
  vec2 duv1 = dFdx(uv);
  vec2 duv2 = dFdy(uv);
  vec3 dp2perp = cross(dp2, n);
  vec3 dp1perp = cross(n, dp1);
  vec3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
  vec3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
  float scale = inversesqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), EPSILON));
  return normalize(mat3(tangent * scale, bitangent * scale, n) * detail);
}

#endif

// The material's detail picture bends the normal further, tiled detailLayer.x times across the
// texture (the frame is the texture's, from its unscaled coordinates). Says how steep the detail
// is there (0: flat), for its roughness.
float addDetail(inout vec3 n, vec3 position, vec2 uv) {
  vec3 detail = texture(detailMap, uv * detailLayer.x).xyz * NORMAL_MAP_RANGE - 1.0;
  detail.xy *= detailLayer.y;
  vec3 dp1 = dFdx(position);
  vec3 dp2 = dFdy(position);
  vec2 duv1 = dFdx(uv);
  vec2 duv2 = dFdy(uv);
  vec3 dp2perp = cross(dp2, n);
  vec3 dp1perp = cross(n, dp1);
  vec3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
  vec3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
  float scale = inversesqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), EPSILON));
  n = normalize(mat3(tangent * scale, bitangent * scale, n) * detail);
  return min(length(detail.xy), 1.0);
}

)GLSL";

// What of a surface's texels the lit shader draws (after copy_fade.hpp).
inline constexpr const char* kLitAlpha = R"GLSL(
// How opaque a cut-out pixel is when the picture's samples smooth its edge: the edge sharpened to
// about a pixel wide.
float coverage(float alpha) { return (alpha - alphaCutoff) / max(fwidth(alpha), EPSILON) + HALF; }

// Whether a texel is left out (see material_alpha.hpp): too opaque for the see-through pass, under
// the cutoff, or, dithered, under the pixel's noise.
bool leftOut(float alpha) {
  if (alpha >= alphaCeiling) return true;
  return alphaDithered > SWITCH_ON ? alpha <= pixelNoise() : alpha < alphaCutoff;
}
)GLSL";

// What the lit shader is compiled with besides what every scene needs.
struct LitFeatures {
  bool sky_picture = false;   // the sky is a picture that lights the scene
  bool soft_shadows = false;  // shadow edges as wide as the sun makes them
  bool clearcoat = false;     // only scenes with a coating need the layered BRDF
  bool water = false;         // refraction and procedural waves only when a scene needs them
  bool terrain = false;       // ground layers only when a scene has a terrain with them
  bool atmosphere = false;    // the air's haze on far things and its clouds' shadows

  bool operator==(const LitFeatures& other) const {
    return sky_picture == other.sky_picture && soft_shadows == other.soft_shadows && clearcoat == other.clearcoat &&
           water == other.water && terrain == other.terrain && atmosphere == other.atmosphere;
  }
  bool operator!=(const LitFeatures& other) const { return !(*this == other); }
};

inline constexpr const char* kVersionLine = "#version 330\n";
inline constexpr const char* kSkyPictureSwitch = "#define SKY_PICTURE\n";
inline constexpr const char* kWaterSwitch = "#define WATER\n";
inline constexpr const char* kClearcoatSwitch = "#define CLEARCOAT\n";
inline constexpr const char* kSoftShadowsSwitch = "#define SOFT_SHADOWS\n";
inline constexpr const char* kTerrainSwitch = "#define TERRAIN\n";
inline constexpr const char* kAtmosphereSwitch = "#define ATMOSPHERE\n";

// The #defines that switch the features asked for on.
inline std::string lit_switches(const LitFeatures& features) {
  const std::pair<bool, const char*> asked[] = {
      {features.sky_picture, kSkyPictureSwitch}, {features.soft_shadows, kSoftShadowsSwitch},
      {features.clearcoat, kClearcoatSwitch},    {features.water, kWaterSwitch},
      {features.terrain, kTerrainSwitch},        {features.atmosphere, kAtmosphereSwitch}};
  std::string switches;
  for (const auto& [on, line] : asked) {
    if (on) switches += line;
  }
  return switches;
}

// The whole fragment shader, its parts in order, with the features asked for switched on right
// after its version line.
inline std::string lit_fragment(const LitFeatures& features = {}) {
  const std::string switches = lit_switches(features);
  std::string source =
      std::string(kLitHead) + kCopyFade + kLitAlpha + kLitShadows + kLitLocalShadows + kLitFoliage + kLitSky;
  if (features.atmosphere) source += std::string(kAtmosphereCommon) + kAtmosphereReading + kCloudLayer;
  source += std::string(kLitAir) + kLitClearcoat;
  if (features.water) source += std::string(kWaterWaves) + kWaterFilter + kLitWater;
  source += lit_terrain() + kLitMain;
  const std::size_t version = source.find(kVersionLine);
  return source.insert(version + std::string(kVersionLine).size(), switches);
}

}  // namespace redgem::shaders
