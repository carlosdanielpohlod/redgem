#pragma once

// The fragment shader every surface of a scene is lit by. It is one GLSL program, kept in parts
// that share its uniforms and constants: this head (what it takes, how light meets a surface),
// the shadows of the sun, of the view model and of point and spot lights (lit_shadows.hpp), leaves lit from behind
// (lit_foliage.hpp), how deep leaves sit in their crown (lit_crown.hpp), the light from all around (lit_sky.hpp), the
// air on the way to the eye (lit_air.hpp), skin (lit_skin.hpp) and its main (lit_main.hpp). lit_fragment() puts them
// together in that order, with copies fading by distance (copy_fade.hpp) and which texels are drawn after the head.

#include <string>
#include <utility>

#include "render/crown_shade.hpp"
#include "render/shaders/atmosphere.hpp"
#include "render/shaders/clouds.hpp"
#include "render/shaders/copy_fade.hpp"
#include "render/shaders/fast_trig.hpp"
#include "render/shaders/impostor.hpp"
#include "render/shaders/lit_air.hpp"
#include "render/shaders/lit_clearcoat.hpp"
#include "render/shaders/lit_crown.hpp"
#include "render/shaders/lit_foliage.hpp"
#include "render/shaders/lit_main.hpp"
#include "render/shaders/lit_screen_shade.hpp"
#include "render/shaders/motion.hpp"
#include "render/shaders/lit_terrain.hpp"
#include "render/shaders/lit_water.hpp"
#include "render/shaders/lit_wet.hpp"
#include "render/shaders/water_waves.hpp"
#include "render/shaders/water_filter.hpp"
#include "render/shaders/water_flow.hpp"
#include "render/shaders/lit_shadows.hpp"
#include "render/shaders/lit_skin.hpp"
#include "render/shaders/lit_sky.hpp"
#include "render/shaders/lit_sky_occlusion.hpp"
#include "render/shaders/srgb_decode.hpp"

namespace redgem::shaders {

// Physically based shading (GGX / Smith / Schlick, glTF metallic-roughness) with a sun, the
// nearest point lights, light from the sky all around (a gradient, or a sky picture), emission
// (factor x map) and fog and haze. Normal maps (the frame is the mesh's own tangents where it
// has them, shape keys and all; where it has none it comes from screen-space derivatives),
// roughness/metallic maps (glTF: G and B), occlusion maps (R) and soft sun shadows. Base colors
// from glTF are linear; color textures are sRGB (shaders/srgb_decode.hpp). The output is
// linear HDR: exposure, bloom, tone mapping and gamma happen in the post-processing passes.
inline constexpr const char* kLitHead = R"GLSL(
#version 330
in vec3 fragPosition;
in vec2 fragTexCoord;                // the base color's UV set
in vec2 fragOtherTexCoord;           // the other one
in vec4 fragColor;
in vec3 fragNormal;
in vec4 fragTangent;  // the mesh's own tangent in the world (w: handedness); xyz zero: none
flat in vec3 fragTint;             // per copy of the mesh, multiplies the base color
flat in float fragGlow;            // per copy, multiplies the glow
flat in vec4 fragCopy;                 // per copy: how much is kept as it fades out (x) and in (y), how much it is lit as facing up (z), of blades (w)
flat in vec3 fragUp;                   // the copy's own up, in the world
in vec3 fragLocal;                     // where the pixel is on its mesh, before it is placed

uniform sampler2D texture0;
uniform sampler2D emissiveMap;
uniform float hasEmissiveMap;
uniform sampler2D normalMap;
uniform float hasNormalMap;
uniform float normalScale;
uniform sampler2D surfaceMap;      // glTF metallic-roughness: G = roughness, B = metallic
uniform float hasSurfaceMap;
uniform sampler2D occlusionMap;    // R = ambient occlusion
uniform float baseColorSet;        // the UV set the base color reads (0 or 1)
uniform vec4 uvSets;               // and the metallic-roughness (x), normal (y), occlusion (z) and emissive (w) maps
uniform float occlusionStrength;   // 0 when the material has no occlusion map
uniform vec4 colDiffuse;
uniform float metallic;
uniform float roughness;
uniform vec3 emissive;
uniform vec3 specularF0;           // what the dielectric part reflects head-on (render/material_specular.hpp)
uniform float specularWeight;      // how strongly it reflects at all, at grazing angles too
uniform sampler2D specularMap;     // A: times specularWeight
uniform float hasSpecularMap;
uniform sampler2D specularColorMap;  // sRGB RGB: times specularF0
uniform float hasSpecularColorMap;
// One channel of a material's own: where skin is (lit_skin.hpp), or where leaves let light
// through (lit_foliage.hpp). (A material is skin or foliage, never both.)
uniform sampler2D materialMask;
uniform float alphaCutoff;
uniform float alphaToCoverage;     // 1: cut-out edges are smoothed by the picture's samples
uniform float alphaCeiling;        // at or above: not drawn (see material_alpha.hpp)
uniform float alphaDithered;       // on: a fine pattern of the alpha leaves texels out instead of the cutoff
uniform float alphaMixed;          // on: mixed with what is behind by its alpha
uniform float depthOnly;           // on: only the depth is drawn (render_math::DepthStage::DepthOnly)
uniform vec3 viewPos;
uniform vec3 sunDirection;
uniform vec3 sunColor;
uniform int pointLightCount;
uniform vec3 pointLightPositions[MAX_POINT_LIGHTS];
uniform vec3 pointLightColors[MAX_POINT_LIGHTS];
uniform float pointLightRanges[MAX_POINT_LIGHTS];
uniform vec4 pointLightSpots[MAX_POINT_LIGHTS];  // a spot's axis times its cone's scale, and its offset (0, 0, 0, 1: a point light)

layout(location = 0) out vec4 finalColor;

const float PI = 3.14159265;
const float TWO_PI = 6.28318531;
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
// A change of UV across a pixel below this is none: a picture would need ten million texels across
// for it to step one. There the normal map shows one texel and has no frame to bend the normal in.
const float UV_STILL = 1e-7;
// Keeps a pixel's step in place from dividing by zero (a surface seen exactly edge-on).
const float STEP_FLOOR = 1e-30;
// Below this, the tangent frame, built from steps brought to unit length, has no length either.
const float FRAME_FLOOR = 1e-12;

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

const float FIRST_UV_SET = 0.0;  // TEXCOORD_0: the coat's and the specular maps read it
// The UVs of a texture slot reading UV set `set` (0 or 1).
vec2 uvOf(float set) { return abs(set - baseColorSet) < HALF ? fragTexCoord : fragOtherTexCoord; }

// (Clamped: rounding can push the cosine of two unit vectors past 1, and pow of a negative is undefined.)
vec3 fresnel(float cosTheta, vec3 f0) { return f0 + (1.0 - f0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), FRESNEL_POWER); }

// The surface's specular strength (KHR_materials_specular), set by main: its dielectric part
// reflects this share of what Fresnel says, head-on and at grazing angles alike.
float dielectricWeight = 1.0;
// The share of Fresnel's reflection a surface of that metalness keeps: all of it for a metal.
float specularShare(float metal) { return mix(dielectricWeight, 1.0, metal); }

float specularStrengthHere() {
  if (hasSpecularMap < SWITCH_ON) return specularWeight;
  return specularWeight * texture(specularMap, uvOf(FIRST_UV_SET)).a;
}

vec3 linearFromSrgb(vec3 shown);  // shaders/srgb_decode.hpp, which comes after this part

// What the dielectric part reflects head-on, its color map in (no channel past all of it).
vec3 dielectricF0Here() {
  if (hasSpecularColorMap < SWITCH_ON) return min(specularF0, vec3(1.0));
  return min(specularF0 * linearFromSrgb(texture(specularColorMap, uvOf(FIRST_UV_SET)).rgb), vec3(1.0));
}

vec3 shade(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 albedo, vec3 f0, float rough, float metal) {
  vec3 h = normalize(v + l + vec3(EPSILON));  // never the zero vector (light exactly behind the eye)
  float nl = max(dot(n, l), 0.0);
  float nv = max(dot(n, v), EPSILON);
  vec3 f = specularShare(metal) * fresnel(max(dot(h, v), 0.0), f0);
  float a = rough * rough;
  vec3 specular = distributionGGX(max(dot(n, h), 0.0), a) * geometrySmith(nv, nl, rough) * f / (SPECULAR_DIVISOR * nv * nl + EPSILON);
  vec3 diffuse = (1.0 - f) * (1.0 - metal) * albedo / PI;
  return (diffuse + specular) * radiance * nl;
}

// Bends the surface normal by a tangent-space normal map's `detail` in the mesh's own tangent
// frame where it has one (its tangent squared against the normal as the shape keys and the pose
// left them, its bitangent the normal crossed with it, turned by the handedness glTF gives), and
// otherwise in a frame built from the screen-space derivatives of position and UV. Each derivative
// is first brought to unit length: as they are, the frame's squared length is often under 1e-12,
// too small for a floor to tell from none. The frame is glTF's: X along +U, Y up the picture,
// which is along -V (V grows down it).
vec3 bentNormal(vec3 n, vec3 position, vec2 uv, vec3 detail) {
  vec2 duv1 = dFdx(uv);
  vec2 duv2 = dFdy(uv);
  vec3 dp1 = dFdx(position);  // (every derivative before the first return: they need the whole quad)
  vec3 dp2 = dFdy(position);
  vec3 own = fragTangent.xyz - n * dot(n, fragTangent.xyz);
  float ownFrame = dot(own, own);
  if (ownFrame > FRAME_FLOOR) {
    vec3 tangent = own * inversesqrt(ownFrame);
    vec3 bitangent = cross(n, tangent) * fragTangent.w;
    return normalize(mat3(tangent, bitangent, n) * detail);
  }
  float uvStep = max(length(duv1), length(duv2));
  if (uvStep < UV_STILL) return n;
  float placeStep = max(max(length(dp1), length(dp2)), STEP_FLOOR);
  duv1 /= uvStep;
  duv2 /= uvStep;
  vec3 dp2perp = cross(dp2 / placeStep, n);
  vec3 dp1perp = cross(n, dp1 / placeStep);
  vec3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
  vec3 bitangent = -(dp2perp * duv1.y + dp1perp * duv2.y);
  float frame = max(dot(tangent, tangent), dot(bitangent, bitangent));
  if (frame < FRAME_FLOOR) return n;
  float scale = inversesqrt(frame);
  return normalize(mat3(tangent * scale, bitangent * scale, n) * detail);
}

vec3 mapDetail(sampler2D normalTexture, vec2 uv, float strength) {
  vec3 detail = texture(normalTexture, uv).xyz * NORMAL_MAP_RANGE - 1.0;
  return vec3(detail.xy * strength, detail.z);
}

#ifdef CLEARCOAT
vec3 mappedNormal(vec3 n, vec3 position, vec2 uv, sampler2D normalTexture, float strength) {
  return bentNormal(n, position, uv, mapDetail(normalTexture, uv, strength));
}
#endif

vec3 mappedNormal(vec3 n, vec3 position, vec2 uv) {
  return bentNormal(n, position, uv, mapDetail(normalMap, uv, normalScale));
}

)GLSL";

// What of a surface's texels the lit shader draws (after copy_fade.hpp).
inline constexpr const char* kLitAlpha = R"GLSL(
// How much smaller than its texels the picture is drawn: 0 at a texel a pixel, 1 from two. By the
// footprint's shorter side, the one a sharper, anisotropic read follows. Worked out first thing in
// main, while every fragment still runs (its neighbours' UVs are needed).
float shrunk = 0.0;
void noteShrinking(vec2 uv) {
  vec2 size = vec2(textureSize(texture0, 0));
  vec2 across = dFdx(uv) * size;
  vec2 down = dFdy(uv) * size;
  shrunk = clamp(log2(sqrt(min(dot(across, across), dot(down, down)))), 0.0, 1.0);
}

// How opaque a cut-out pixel is when the picture's samples smooth its edge. Where the picture is
// drawn larger than its texels, its alpha is a gentle slope across pixels: the edge is sharpened to
// about a pixel wide at the cutoff. Where it is drawn smaller, read from its smaller copies, its
// alpha is already about how much of the pixel the cut-out covers, and is kept so: sharpened there,
// a blade thinner than a pixel, its alpha under the cutoff, would be cut away wherever it falls
// between two pixels, and break into dots. (A scene's cut-out pictures always have their smaller
// copies, their colors averaged by alpha: see srgb_mipmaps.hpp.)
float coverage(float alpha) {
  float sharpened = (alpha - alphaCutoff) / max(fwidth(alpha), EPSILON) + HALF;
  return max(sharpened, alpha * shrunk);
}

// Whether a texel is left out (see material_alpha.hpp): too opaque for the see-through pass, under
// the cutoff, or, dithered, under the pixel's noise.
bool leftOut(float alpha) {
  if (alpha >= alphaCeiling) return true;
  return alphaDithered > SWITCH_ON ? alpha <= keptNoise(fragCopy) : alpha < alphaCutoff;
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
  bool air_start = false;     // the air starts away from the eye (fog_start, fog_ramp)

  bool operator==(const LitFeatures& other) const {
    return sky_picture == other.sky_picture && soft_shadows == other.soft_shadows && clearcoat == other.clearcoat &&
           water == other.water && terrain == other.terrain && atmosphere == other.atmosphere &&
           air_start == other.air_start;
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
// (Off: the air from the eye, its start's math left out of a shader with little room to spare.)
inline constexpr const char* kAirFromEyeSwitch = "#define AIR_FROM_EYE\n";

// The #defines that switch the features asked for on.
inline std::string lit_switches(const LitFeatures& features) {
  const std::pair<bool, const char*> asked[] = {
      {features.sky_picture, kSkyPictureSwitch}, {features.soft_shadows, kSoftShadowsSwitch},
      {features.clearcoat, kClearcoatSwitch},    {features.water, kWaterSwitch},
      {features.terrain, kTerrainSwitch},        {features.atmosphere, kAtmosphereSwitch},
      {!features.air_start, kAirFromEyeSwitch}};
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
  std::string source = std::string(kLitHead) + kSrgbDecode + kCopyFade + kLitAlpha + kLitMotionFragment +
                       kLitScreenShade + kMotionOf + kLitShadows + kLitLocalShadows + kLitViewModelShadow +
                       kLitFoliage + fast_trig() + kLitSkyOcclusion + kLitSky;
  if (features.atmosphere) source += std::string(kAtmosphereCommon) + kAtmosphereReading + kCloudLayer;
  source += std::string(kAirLayers) + kLitAir + kLitClearcoat + kLitSkin;
  if (features.water) source += std::string(kWaterWaves) + kWaterFilter + kLitWater + kLitWaterFlow + lit_wet();
  source += lit_terrain() + kImpostorCommon + kImpostorPictures + kImpostorFragment + kImpostorLit;
  source += render_math::crown_shade_constants() + kLitCrown + kLitMain;
  const std::size_t version = source.find(kVersionLine);
  return source.insert(version + std::string(kVersionLine).size(), switches);
}

}  // namespace redgem::shaders
