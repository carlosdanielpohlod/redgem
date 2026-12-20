#pragma once

// The lit fragment shader's part that knows the light from all around (see lit_fragment.hpp): the
// sky, as a gradient or as a picture (its light worked out when it was loaded: render/sky_light.hpp),
// mixed with the surroundings the engine keeps capturing around the camera. A picture's light is
// compiled in only when there is one (SKY_PICTURE): scenes without one do not pay for it.

namespace redgem::shaders {

inline constexpr const char* kLitSky = R"GLSL(
const float HORIZON_BLEND = 0.25;        // softness of the ground/sky seam in the ambient
const float ZENITH_CURVE = 0.6;          // how quickly the horizon color turns into the zenith color
const float ROUGH_SKY_BLUR = 0.7;
const float ROUGH_SPECULAR_DAMPING = 0.5;
const float REFLECTION_MAX_LOD = 6.0;    // blurriest level used, for fully rough surfaces
const float REFLECTION_DIFFUSE_LOD = 8.0;
const float REFLECTION_DIFFUSE_MIX = 0.5; // how much the surroundings (not just the sky) color the ambient light
const float MAX_REFLECTION = 12.0;       // the sun's disc must not turn glossy surfaces into mirrors of it
const int SKY_HARMONICS = 9;             // render_math::kSkyHarmonics
const float SKY_ROUGHEST_LEVEL = 5.0;    // render_math::kSkyRoughestLevel
// The real spherical harmonics' constants (render/sky_harmonics.cpp).
const float BAND0 = 0.282095;
const float BAND1 = 0.488603;
const float BAND2_CROSS = 1.092548;
const float BAND2_ZONAL = 0.315392;
const float BAND2_SQUARE = 0.546274;
const float THREE = 3.0;

uniform float ambientStrength;
uniform vec3 skyTop;
uniform vec3 skyHorizon;
uniform vec3 groundColor;
uniform sampler2D reflectionMap;   // the surroundings as a panorama (longitude x latitude), HDR, with mips
uniform float reflectionStrength;  // 0 until the panorama has been captured
uniform vec3 skyIrradiance[SKY_HARMONICS];
uniform samplerCube skyReflections; // the picture blurred for each roughness, a mip level each
uniform sampler2D skyReflectance;   // how much of that a surface reflects (split sum)
uniform vec2 skyTurn;               // cosine and sine of the turn that leads from the world into the picture
uniform float skyIntensity;

// Where a direction falls on the panorama. Must match the capture (kPanoramaFragment).
vec2 panoramaUv(vec3 d) {
  return vec2(fastAtan2(d.x, -d.z) / TWO_PI + HALF, fastAsin(clamp(d.y, -1.0, 1.0)) / PI + HALF);
}

vec3 surroundingsAt(vec2 uv, float lod) { return min(textureLod(reflectionMap, uv, lod).rgb, vec3(MAX_REFLECTION)); }
vec3 surroundings(vec3 direction, float lod) { return surroundingsAt(panoramaUv(direction), lod); }

// The sky as surfaces see it: ground color below the horizon, horizon color turning into the
// zenith color above. `blur` widens the seam for rough surfaces.
vec3 sky(vec3 direction, float blur) {
  float above = smoothstep(-HORIZON_BLEND - blur, HORIZON_BLEND + blur, direction.y);
  vec3 upper = mix(skyHorizon, skyTop, pow(clamp(direction.y, 0.0, 1.0), ZENITH_CURVE));
  return mix(groundColor, upper, above);
}

vec3 intoPicture(vec3 d) { return vec3(d.x * skyTurn.x - d.z * skyTurn.y, d.y, d.x * skyTurn.y + d.z * skyTurn.x); }

// What a matte surface facing `n` receives from the picture (render_math::irradiance_toward). Each
// term is written out, every index fixed: a table of the terms summed in a loop is one the compiler
// may keep in slow memory once the shader grows (each of its dozens of calls a copy, filled for every
// pixel), which made a lit shader with all its features and a fog start 4 times slower.
vec3 pictureIrradiance(vec3 n) {
  vec3 d = intoPicture(n);
  vec3 band1 = skyIrradiance[1] * d.y + skyIrradiance[2] * d.z + skyIrradiance[3] * d.x;
  vec3 crosses = skyIrradiance[4] * (d.x * d.y) + skyIrradiance[5] * (d.y * d.z) + skyIrradiance[7] * (d.x * d.z);
  vec3 zonal = skyIrradiance[6] * (BAND2_ZONAL * (THREE * d.z * d.z - 1.0));
  vec3 square = skyIrradiance[8] * (BAND2_SQUARE * (d.x * d.x - d.y * d.y));
  vec3 total = skyIrradiance[0] * BAND0 + band1 * BAND1 + crosses * BAND2_CROSS + zonal + square;
  return max(total, vec3(0.0)) * skyIntensity;
}

vec3 pictureReflection(vec3 mirror, float rough) {
  return textureLod(skyReflections, intoPicture(mirror), rough * SKY_ROUGHEST_LEVEL).rgb * skyIntensity;
}

// The sky's light a matte surface facing `n` takes (as bright as the sky it sees, on average).
vec3 skyAround(vec3 n) {
#ifdef SKY_PICTURE
  return pictureIrradiance(n);
#else
  return sky(n, ROUGH_SKY_BLUR);
#endif
}

// The light from all around (the sky, and what the reflections saw) a matte surface facing `n` takes:
// `skyShare` of the sky's, `aroundShare` of the surroundings' (lit_sky_occlusion.hpp).
vec3 lightAround(vec3 n, vec3 skyShare, float aroundShare) {
  vec3 fromAround = skyAround(n) * skyShare;
  if (reflectionStrength <= 0.0) return fromAround;
  vec3 captured = surroundings(n, REFLECTION_DIFFUSE_LOD) * aroundShare;
  return mix(fromAround, captured, REFLECTION_DIFFUSE_MIX * reflectionStrength);
}

vec3 lightAround(vec3 n) { return lightAround(n, vec3(skyOpen), skyOpen); }

// What a surface reflects of the light around it, besides the sun and the lamps: `around` is what it
// mirrors of the captured surroundings (only read once they have been: reflectionStrength).
vec3 ambientLight(vec3 n, vec3 v, vec3 albedo, vec3 f0, float rough, float metal, vec3 around) {
  float share = specularShare(metal);
  vec3 f = share * fresnel(max(dot(n, v), 0.0), f0);
  vec3 mirror = reflect(-v, n);
  // (The capture is drawn without the sky's views: what covers the sky dims what it shows too.)
  vec3 fromAround = lightAround(n, skyBounced(albedo), skyOpen);
#ifdef SKY_PICTURE
  vec3 reflected = pictureReflection(mirror, rough);
#else
  vec3 reflected = sky(mirror, rough * ROUGH_SKY_BLUR);
#endif
  if (reflectionStrength > 0.0) {
    reflected = mix(reflected, around, reflectionStrength);
  }
  reflected *= skyOpen;
  vec3 diffuseAmbient = (1.0 - f) * (1.0 - metal) * albedo * fromAround;
  // With a picture, the share reflected is the split sum's table; without, an estimate of it.
#ifdef SKY_PICTURE
  vec2 table = texture(skyReflectance, vec2(max(dot(n, v), 0.0), rough)).rg;
  return diffuseAmbient + reflected * share * (f0 * table.x + table.y);
#else
  return diffuseAmbient + f * reflected * (1.0 - rough * ROUGH_SPECULAR_DAMPING);
#endif
}
vec3 ambientLight(vec3 n, vec3 v, vec3 albedo, vec3 f0, float rough, float metal) {
  vec3 around = reflectionStrength > 0.0 ? surroundings(reflect(-v, n), rough * REFLECTION_MAX_LOD) : vec3(0.0);
  return ambientLight(n, v, albedo, f0, rough, metal, around);
}
)GLSL";

}  // namespace redgem::shaders
