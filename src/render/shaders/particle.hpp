#pragma once

#include <string>

#include "render/local_shadows.hpp"
#include "render/shaders/atmosphere.hpp"
#include "render/shaders/copy_fade.hpp"
#include "render/shaders/lit_air.hpp"
#include "render/shaders/lit_shadows.hpp"
#include "render/shaders/srgb_decode.hpp"

namespace redgem::shaders {

// Particles: squares that face the camera, each corner given in the world (see particle_layout).
// One that takes the light (lit) is lit at its corners by the sun, the sky and the point lights
// (those that cast shadows, as much as their shadows let through, looked up where each pixel is),
// as a puff that is lit on about half of it whichever way the light comes from, sending the direct
// light back as a matte surface does (its color over pi, as the lit shader's diffuse): no brighter
// than the ground beside it under the same sun, so a white one does not blow out. One that scatters
// (droplets: mist, spray) sends more of the sun's light on forward, glowing seen against the sun,
// as much in all as one that does not;
// the others shine with their own color, `boost` times brighter when they glow (so they bloom).
inline constexpr const char* kParticleBoost = "boost";
inline constexpr const char* kParticleTextured = "textured";
inline constexpr const char* kParticleLook = "particleLook";
inline constexpr const char* kSceneDepth = "sceneDepth";
inline constexpr const char* kParticleAdditive = "additive";
inline constexpr const char* kParticleAir = "particleAir";
inline constexpr const char* kParticleVertexHead = R"GLSL(
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
in vec3 particleLook;  // x: meters it fades over where it meets what is behind it; y: on when lit;
                       // z: how much of the sun's light it sends on forward (0 every way alike)
uniform mat4 mvp;
uniform float boost;
uniform vec3 sunColor;
uniform vec3 sunDirection;
uniform float ambientStrength;
uniform vec3 skyTop;
uniform vec3 skyHorizon;
uniform vec3 groundColor;
uniform int pointLightCount;
uniform vec3 pointLightPositions[MAX_POINT_LIGHTS];
uniform vec3 pointLightColors[MAX_POINT_LIGHTS];
uniform float pointLightRanges[MAX_POINT_LIGHTS];
uniform vec4 pointLightSpots[MAX_POINT_LIGHTS];  // a spot's axis times its cone's scale, and its offset
uniform int localShadowCount;                    // the first lights cast shadows (local_shadows.hpp)
out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragLocalLight;
out vec3 fragSun;
out vec3 fragPosition;
out float fragSoft;
out float fragScatter;  // how much of the sun's light it sends on forward
out vec3 fragThrough;  // what the air between it and the eye lets through of its light
out vec3 fragAirGlow;  // and the light that air throws toward the eye of its own
out vec3 fragShadowedLights[PARTICLE_LOCAL_SHADOWS];  // the light of each that casts a shadow, before it
const float SWITCH_ON = 0.5;           // switches arrive as floats: on when above this
const float LIT_SHARE = 0.5;           // of a direct light, what a puff takes in on average
const float PI = 3.14159265;
const float DIRECT_SHARE = LIT_SHARE / PI;  // and sends back toward the eye, as a matte surface does
const float SKY_ABOVE = 0.5;           // of the sky around it: from above, around and below
const float SKY_AROUND = 0.3;
const float SKY_BELOW = 0.2;
const float LIGHT_FALLOFF_BIAS = 1.0;  // as the lit shader's: meters added so lights do not blow up up close
const float NEAREST_LIGHT = 0.0001;    // meters: a puff right at a light still has a direction from it

// What point or spot light `i` sends a puff at `position`.
vec3 pointLightOn(int i, vec3 position) {
  vec3 away = position - pointLightPositions[i];
  float distance = length(away);
  float window = clamp(1.0 - distance / pointLightRanges[i], 0.0, 1.0);
  // A spot lights a puff within its cone only (a point light: everywhere).
  float cone = clamp(dot(away / max(distance, NEAREST_LIGHT), pointLightSpots[i].xyz) + pointLightSpots[i].w, 0.0, 1.0);
  return pointLightColors[i] * (window * window / (distance * distance + LIGHT_FALLOFF_BIAS)) * cone * cone * DIRECT_SHARE;
}

// The sky's light and the lights' that cast no shadow; those that do go to fragShadowedLights.
vec3 lightAround(vec3 position) {
  vec3 sky = skyTop * SKY_ABOVE + skyHorizon * SKY_AROUND + groundColor * SKY_BELOW;
  vec3 light = sky * ambientStrength;
  for (int i = 0; i < pointLightCount; ++i) {
    vec3 sent = pointLightOn(i, position);
    if (i < localShadowCount) fragShadowedLights[i] = sent; else light += sent;
  }
  return light;
}

void shadowedLightsOff() {
  for (int i = 0; i < PARTICLE_LOCAL_SHADOWS; ++i) fragShadowedLights[i] = vec3(0.0);
}
)GLSL";

// The air between a particle and the eye, worked out at its corners: the low fog and haze, lit as
// the sky's dome lights them (sky.hpp), then the atmosphere's haze when it is on (atmosphere.hpp).
inline constexpr const char* kParticleVertexAir = R"GLSL(
uniform vec3 viewPos;
uniform vec3 fogLight;      // the light the air throws toward the eye from all around (render_math::air_light)
uniform float particleAir;  // on when the atmosphere's air is
const float AIR_SHORTEST = 0.0001;  // meters: a corner at the eye still has a way to it

void airToEye(vec3 point) {
  vec3 ray = point - viewPos;
  float meters = length(ray);
  vec3 way = meters > AIR_SHORTEST ? ray : -sunDirection;  // (a corner at the eye: no way to it)
  AirWay air = airWay(viewPos, point, 0.0);
  float fog = layerDepth(fogDensity, fogFalloff, fogHeight, air.from, point) * air.share;
  vec3 depth = vec3(fog) + HAZE_SPECTRUM * layerDepth(hazeDensity, HAZE_FALLOFF, 0.0, air.from, point) * air.share;
  vec3 fogShare = fog / max(depth, vec3(AIR_SHORTEST));
  vec3 sunlit = sunColor * fogSunScatter * sunPhase(way) * fogShare;
  fragThrough = exp(-depth);
  fragAirGlow = fogColor * (fogLight + sunlit) * (1.0 - fragThrough);
  if (particleAir <= SWITCH_ON) return;
  vec4 atmosphere = aerialAt(ray / max(meters, AIR_SHORTEST), airMeters(meters));
  fragThrough *= atmosphere.a;
  fragAirGlow = fragAirGlow * atmosphere.a + atmosphere.rgb;
}
)GLSL";

inline constexpr const char* kParticleVertexMain = R"GLSL(
void main() {
  airToEye(vertexPosition);
  fragTexCoord = vertexTexCoord;
  fragColor = vertexColor;
  shadowedLightsOff();
  fragLocalLight = particleLook.y > SWITCH_ON ? lightAround(vertexPosition) : vec3(boost);
  fragSun = particleLook.y > SWITCH_ON ? sunColor * DIRECT_SHARE : vec3(0.0);
  fragScatter = particleLook.z;
  fragPosition = vertexPosition;
  fragSoft = particleLook.x;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

// A particle's picture, or a soft round dot without one. A soft one fades where it nears what is
// behind it (the depth of the scene's surfaces, copied before particles are drawn).
inline constexpr const char* kParticleFragmentHead = R"GLSL(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragLocalLight;
in vec3 fragSun;
in vec3 fragPosition;
uniform vec3 sunDirection;
in float fragSoft;
in float fragScatter;
uniform vec3 viewPos;
in vec3 fragThrough;
in vec3 fragAirGlow;
uniform float additive;      // 1 when it adds its light to what is behind it (glowing ones)
uniform sampler2D texture0;  // the particle's picture, when it has one
uniform float textured;      // 1 with a picture, 0 for the soft dot
uniform sampler2D sceneDepth;
// While the particles under the water are drawn, before it (see draw_particles_under_water): the
// depth of its surface, in front of which they are left out.
uniform sampler2D waterFront;
uniform float belowWater;
uniform float nearPlane;
uniform float farPlane;
out vec4 finalColor;
const float HALF = 0.5;
const float EPSILON = 0.0001;
const float TWO_PI = 6.28318531;
const float SOFT_FROM = 0.55;  // share of the radius where the dot starts fading out
const vec2 CENTER = vec2(0.5);
const float RADIUS = 0.5;      // of the square, in texture coordinates
const float SWITCH_ON = 0.5;   // switches arrive as floats: on when above this
const float SCENE_DEPTH_RANGE = 2.0; // a depth of 0..1 is -1..1 between the near and far planes

// Meters from the camera of what lies at `depth` in the depth buffer.
float distanceAt(float depth) {
  float z = depth * SCENE_DEPTH_RANGE - 1.0;
  return SCENE_DEPTH_RANGE * nearPlane * farPlane / (farPlane + nearPlane - z * (farPlane - nearPlane));
}

// Whether this pixel of the particle lies behind the water's surface (beyond it from the eye).
bool underWaterFront() { return gl_FragCoord.z > texelFetch(waterFront, ivec2(gl_FragCoord.xy), 0).r; }

// 1 well in front of what is behind it, down to 0 where it meets it.
float softness() {
  if (fragSoft <= 0.0) return 1.0;
  float behind = distanceAt(texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r);
  return clamp((behind - distanceAt(gl_FragCoord.z)) / fragSoft, 0.0, 1.0);
}

 )GLSL";

// The lights whose shadows a particle takes, and the light each sends it before them.
inline constexpr const char* kParticleFragmentLamps = R"GLSL(
in vec3 fragShadowedLights[PARTICLE_LOCAL_SHADOWS];
uniform vec3 pointLightPositions[MAX_POINT_LIGHTS];  // (the local shadows look their lights up)
uniform vec4 pointLightSpots[MAX_POINT_LIGHTS];
)GLSL";

inline constexpr const char* kParticleFragmentMain = R"GLSL(
// The light of the point and spot lights that cast shadows, as much as each one's lets through
// (looked up facing the light, as the sun's is).
vec3 lampsThroughShadows() {
  vec3 light = vec3(0.0);
  for (int i = 0; i < localShadowCount; ++i) {
    if (dot(fragShadowedLights[i], fragShadowedLights[i]) <= 0.0) continue;  // (it sends none here: no lookup)
    vec3 toLight = pointLightPositions[i] - fragPosition;
    vec3 facing = toLight / max(length(toLight), EPSILON);
    light += fragShadowedLights[i] * localShadow(i, fragPosition, facing);
  }
  return light;
}

const float NEAREST_EYE = 0.0001;  // meters: a pixel at the eye still has a way to it
// How much more (or less) of the sun's light a puff that scatters `forward` sends the eye than one
// that sends it every way alike: the Henyey-Greenstein phase over the even one's.
const float PHASE_POWER = 1.5;  // of the Henyey-Greenstein phase's denominator
// At most this much more, seen straight into the sun: the many faint puffs of a mist over each
// other there would otherwise add up to a white glow, blooming over all round it.
const float MOST_FORWARD_GAIN = 2.5;
float sunScatter(vec3 position, float forward) {
  if (forward <= 0.0) return 1.0;
  vec3 toEye = viewPos - position;
  float cosine = dot(normalize(sunDirection), toEye / max(length(toEye), NEAREST_EYE));
  float g2 = forward * forward;
  return min((1.0 - g2) / pow(1.0 + g2 - 2.0 * forward * cosine, PHASE_POWER), MOST_FORWARD_GAIN);
}

// The sun's and the shadowed lamps' light is occluded; the ambient and the other lamps' is not.
vec3 shadowedLight() {
  vec3 light = fragLocalLight + lampsThroughShadows();
  if (dot(fragSun, fragSun) <= 0.0) return light;
  vec3 toSun = normalize(-sunDirection);
  float visible = sunVisibility(fragPosition, toSun, toSun);
  return light + fragSun * visible * sunScatter(fragPosition, fragScatter);
}

// Its color as the eye sees it through the air. One that adds its light keeps only what gets
// through: the air's own light is already in what is behind it.
vec3 throughAir(vec3 color) {
  return color * fragThrough + (additive > SWITCH_ON ? vec3(0.0) : fragAirGlow);
}

void main() {
  if (belowWater > SWITCH_ON && !underWaterFront()) discard;
  vec4 shape;
  if (textured > SWITCH_ON) {
    shape = texture(texture0, fragTexCoord);
  } else {
    float fromCenter = length(fragTexCoord - CENTER) / RADIUS;
    shape = vec4(1.0, 1.0, 1.0, 1.0 - smoothstep(SOFT_FROM, 1.0, fromCenter));
  }
  vec3 color = throughAir(linearFromSrgb(shape.rgb * fragColor.rgb) * shadowedLight());
  finalColor = vec4(color, fragColor.a * shape.a * softness());
}
)GLSL";

// The most lights whose shadows a particle takes: render_math::kMaxLocalShadows.
inline std::string particle_local_shadow_limit() {
  return "const int PARTICLE_LOCAL_SHADOWS = " + std::to_string(render_math::kMaxLocalShadows) + ";\n";
}

inline std::string particle_vertex() {
  return std::string("#version 330\n") + particle_local_shadow_limit() + kAtmosphereCommon + kAtmosphereReading +
         kParticleVertexHead + kAirLayers + kParticleVertexAir + kParticleVertexMain;
}

inline std::string particle_fragment() {
  return std::string(kParticleFragmentHead) + particle_local_shadow_limit() + kParticleFragmentLamps +
         "\n#define SOFT_SHADOWS\n" + kSrgbDecode + kCopyFade + kLitShadows + kLitLocalShadows + kParticleFragmentMain;
}

// The sun sees a sprite facing it. Alpha is cut out rather than accumulated as volume density.
inline constexpr const char* kParticleShadowVertex = R"GLSL(
#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
uniform mat4 mvp;
out vec2 fragTexCoord;
out float fragAlpha;
void main() {
  fragTexCoord = vertexTexCoord;
  fragAlpha = vertexColor.a;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

inline constexpr const char* kParticleShadowFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
in float fragAlpha;
uniform sampler2D texture0;
uniform float textured;
const float ALPHA_CUTOFF = 0.5;  // only the opaque half of a sprite writes sun depth
const float SWITCH_ON = 0.5;
const float SOFT_FROM = 0.55;    // same circular profile as the color pass
const vec2 CENTER = vec2(0.5);
const float RADIUS = 0.5;
void main() {
  float alpha = textured > SWITCH_ON ? texture(texture0, fragTexCoord).a
      : 1.0 - smoothstep(SOFT_FROM, 1.0, length(fragTexCoord - CENTER) / RADIUS);
  if (fragAlpha * alpha < ALPHA_CUTOFF) discard;
}
)GLSL";

}  // namespace redgem::shaders
