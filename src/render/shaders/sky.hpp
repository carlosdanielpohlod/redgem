#pragma once

#include <string>

#include "render/shaders/atmosphere.hpp"
#include "render/shaders/clouds.hpp"
#include "render/shaders/lit_air.hpp"

namespace redgem::shaders {

// The sky dome: drawn around the camera before everything else.
inline constexpr const char* kSkyVertex = R"GLSL(
#version 330
in vec3 vertexPosition;
uniform mat4 mvp;
out vec3 direction;
void main() {
  direction = vertexPosition;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

// What the dome and the sky's own picture (for its light) share: a gradient with the sun's disc in
// it, a picture of the sky (its own sun included, laid as render/sky_directions.hpp says), or the
// air's sky with its sun and clouds (after the air's parts: atmosphere.hpp, clouds.hpp).
inline constexpr const char* kSkyLooks = R"GLSL(
uniform sampler2D texture0;  // the sky's picture, when it has one
uniform float skyLight;      // 1: the sky is that picture
uniform float skyAir;        // 1: the sky is the air's
uniform vec2 skyTurn;        // cosine and sine of the turn that leads from the world into the picture
uniform float skyIntensity;
uniform vec3 skyTop;
uniform vec3 skyHorizon;
uniform vec3 groundColor;
uniform vec3 sunDirection;
uniform vec3 sunColor;
uniform float sunGlow;
uniform vec3 eyePosition;    // meters: the clouds are seen from it
out vec4 finalColor;

const float ZENITH_CURVE = 0.6;    // the same curve the lit shader uses for ambient light
const float GROUND_BLEND = 0.6;
const float GROUND_TINT = 0.25;
const float DISC_SHARPNESS = 1500.0;   // the sun's disc
const float DISC_BRIGHTNESS = 12.0;
const float HALO_SHARPNESS = 24.0;     // the glow around it
const float HALO_BRIGHTNESS = 0.9;
const float HAZE_SHARPNESS = 3.0;      // the warm side of the sky
const float HAZE_BRIGHTNESS = 0.25;
const float EPSILON = 0.0001;
const float SWITCH_ON = 0.5;
const float HALF = 0.5;
const float PI = 3.14159265;
const float TWO_PI = 6.28318531;
// The air's sun: about half a degree across, darker toward its rim, far brighter than the sky.
const float SUN_RADIUS = 0.00465;          // radians
const float SUN_SOFT_EDGE = 0.85;          // of its radius, where the rim starts to soften
const float LIMB_DARKENING = 0.6;
const float AIR_SUN_BRIGHTNESS = 40.0;     // of its illuminance, at sun_glow 1

vec3 gradient(vec3 d) {
  vec3 color = mix(skyHorizon, skyTop, pow(clamp(d.y, 0.0, 1.0), ZENITH_CURVE));
  // Below the horizon the dome keeps the horizon color, slightly tinted by the ground far down.
  color = mix(color, mix(skyHorizon, groundColor, GROUND_TINT), smoothstep(0.0, -GROUND_BLEND, d.y));
  float toSun = max(dot(d, normalize(-sunDirection)), 0.0);
  vec3 tint = sunColor / (max(sunColor.r, max(sunColor.g, sunColor.b)) + EPSILON);
  return color + tint * sunGlow * (pow(toSun, DISC_SHARPNESS) * DISC_BRIGHTNESS + pow(toSun, HALO_SHARPNESS) * HALO_BRIGHTNESS +
                                   pow(toSun, HAZE_SHARPNESS) * HAZE_BRIGHTNESS);
}

vec3 picture(vec3 d) {
  vec3 p = vec3(d.x * skyTurn.x - d.z * skyTurn.y, d.y, d.x * skyTurn.y + d.z * skyTurn.x);
  vec2 uv = vec2(HALF + atan(p.z, p.x) / TWO_PI, HALF - asin(clamp(p.y, -1.0, 1.0)) / PI);
  return texture(texture0, uv).rgb * skyIntensity;
}

vec3 eyeInAir() { return vec3(0.0, bottomRadius + max(eyePosition.y, 0.0) / 1000.0, 0.0); }

// The sun's disc as the air lets it through, darker toward its rim (none where the ground hides it).
vec3 sunDisc(vec3 d, vec3 toSun) {
  float fromMiddle = acos(clamp(dot(d, toSun), -1.0, 1.0)) / SUN_RADIUS;
  if (fromMiddle >= 1.0 || toSphere(eyeInAir(), d, bottomRadius) > 0.0) return vec3(0.0);
  float limb = 1.0 - LIMB_DARKENING * (1.0 - sqrt(max(1.0 - fromMiddle * fromMiddle, 0.0)));
  vec3 through = transmittanceToTop(length(eyeInAir()), d.y);
  return sunAboveAir * through * AIR_SUN_BRIGHTNESS * sunGlow * limb * (1.0 - smoothstep(SUN_SOFT_EDGE, 1.0, fromMiddle));
}

// The air's sky in a direction: its light, the sun's disc when asked for, and the clouds over them.
vec3 airSky(vec3 d, bool withSun) {
  vec3 toSun = normalize(-sunDirection);
  vec3 color = skyRadiance(d);
  if (withSun) color += sunDisc(d, toSun);
  vec4 clouds = cloudsSeen(d, eyePosition, toSun);
  return mix(color, clouds.rgb, clouds.a);
}
)GLSL";

// The dome seen through low fog and haze (lit_air.hpp's kAirLayers): as a surface 20 km off would
// be, lit as the lit shader lights the air (render/sky_fog.hpp). Fog as thick at every height (no
// falloff) leaves the sky alone.
inline constexpr const char* kSkyFog = R"GLSL(
uniform vec3 fogLight;           // the light the air throws toward the eye from all around (render_math::air_light)
const float SKY_FOG_REACH = 20000.0;  // meters of air between the eye and the sky
const float LOW_FOG_FROM = 0.01;      // per meter: fog thinning slower than this fades off the sky

// The optical depth of a layer `density` thick at `base`, thinning by e every 1/falloff meters up,
// along `d` from the eye out to the sky: as for a surface the reach away, so the sky just under the
// horizon meets the fog there as the sky just over it does.
float layerToSky(float density, float falloff, float base, vec3 d) {
  vec3 reach = eyePosition + d * SKY_FOG_REACH;
  AirWay way = airWay(eyePosition, reach, 0.0);
  return layerDepth(density, falloff, base, way.from, reach) * way.share;
}

// Fog that hardly thins going up fades off the sky, down to none as thick at every height (as far
// as the sky, it would hide it whole).
float lyingShare(float falloff) { return clamp(falloff / LOW_FOG_FROM, 0.0, 1.0); }

vec3 skyThroughAir(vec3 color, vec3 d) {
  float fog = layerToSky(fogDensity * lyingShare(fogFalloff), fogFalloff, fogHeight, d);
  vec3 depth = vec3(fog) + HAZE_SPECTRUM * layerToSky(hazeDensity, HAZE_FALLOFF, 0.0, d);
  vec3 fogShare = fog / max(depth, vec3(EPSILON));
  vec3 glow = fogColor * (fogLight + sunColor * fogSunScatter * sunPhase(d) * fogShare);
  vec3 through = exp(-depth);
  return color * through + glow * (1.0 - through);
}
)GLSL";

inline constexpr const char* kSkyMain = R"GLSL(
in vec3 direction;
const bool WITH_SUN = true;

vec3 domeColor(vec3 d) {
  if (skyAir > SWITCH_ON) return airSky(d, WITH_SUN);
  return skyLight > SWITCH_ON ? picture(d) : gradient(d);
}

void main() {
  vec3 d = normalize(direction);
  finalColor = vec4(skyThroughAir(domeColor(d), d), 1.0);
}
)GLSL";

// The air's sky as a picture laid as render/sky_directions.hpp says (the zenith along its top
// row), without the sun's disc: what its light is worked out from (render/sky_light.hpp). A
// full-screen pass.
inline constexpr const char* kSkyPictureMain = R"GLSL(
uniform vec2 targetSize;
const bool WITHOUT_SUN = false;

void main() {
  vec2 spot = vec2(gl_FragCoord.x / targetSize.x, 1.0 - gl_FragCoord.y / targetSize.y);
  float longitude = (spot.x - HALF) * TWO_PI;
  float latitude = (HALF - spot.y) * PI;
  vec3 d = vec3(cos(longitude) * cos(latitude), sin(latitude), sin(longitude) * cos(latitude));
  finalColor = vec4(airSky(d, WITHOUT_SUN), 1.0);
}
)GLSL";

// The dome's fragment shader, and the pass that draws the air's sky as a picture.
inline std::string sky_fragment(const char* main) {
  return std::string("#version 330\n") + kAtmosphereCommon + kAtmosphereReading + kCloudLayer + kSkyLooks + main;
}
inline std::string sky_fragment() { return sky_fragment((std::string(kAirLayers) + kSkyFog + kSkyMain).c_str()); }
inline std::string sky_picture_fragment() { return sky_fragment(kSkyPictureMain); }

}  // namespace redgem::shaders
