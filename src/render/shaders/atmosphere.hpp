#pragma once

// The air as light crosses it (render/atmosphere.hpp has its numbers, sent as uniforms): the
// Rayleigh and Mie scattering of a planet's atmosphere, worked out once into tables the sky and the
// lit shader read. Lengths are in kilometers; the light is for a sun of illuminance 1 above the
// air, which the shaders that read the tables multiply by the scene's sun.
//
//   transmittance   what reaches a height of the light from a direction (256 x 64, made when the
//                   air changes)
//   multiple        the light scattered more than once, for a height and a sun (32 x 32, the same)
//   sky view        the sky around the eye, by direction (192 x 108, every frame)
//   aerial          the light the air adds and what it lets through between the eye and a point,
//                   by direction and distance: 32 slices of 32 x 32 side by side (every frame)
//
// Directions in the sky view and aerial tables lie as a sky picture does (sky_directions.hpp):
// longitude across, from -X turning toward +Z; the elevation down, squeezed toward the horizon,
// where the sky changes most.

#include <string>

#include "render/shaders/fast_trig.hpp"

namespace redgem::shaders {

// The names of the uniforms above, as the renderer sends them.
inline constexpr const char* kRayleighScattering = "rayleighScattering";
inline constexpr const char* kRayleighHeight = "rayleighHeight";
inline constexpr const char* kMieScattering = "mieScattering";
inline constexpr const char* kMieAbsorption = "mieAbsorption";
inline constexpr const char* kMieHeight = "mieHeight";
inline constexpr const char* kMieAnisotropy = "mieAnisotropy";
inline constexpr const char* kOzoneAbsorption = "ozoneAbsorption";
inline constexpr const char* kOzoneMiddle = "ozoneMiddle";
inline constexpr const char* kOzoneHalfWidth = "ozoneHalfWidth";
inline constexpr const char* kBottomRadius = "bottomRadius";
inline constexpr const char* kTopRadius = "topRadius";
inline constexpr const char* kGroundAlbedo = "groundAlbedo";
inline constexpr const char* kTransmittanceTable = "transmittanceTable";
inline constexpr const char* kMultipleTable = "multipleTable";
inline constexpr const char* kSkyViewTable = "skyViewTable";
inline constexpr const char* kAerialTable = "aerialTable";
inline constexpr const char* kAerialFarthest = "aerialFarthest";
inline constexpr const char* kAerialScale = "aerialScale";
inline constexpr const char* kSunAboveAir = "sunAboveAir";
inline constexpr const char* kEyeHeight = "eyeHeight";
inline constexpr const char* kToSun = "toSun";
inline constexpr const char* kCloudNoise = "cloudNoise";
inline constexpr const char* kCloudCover = "cloudCover";
inline constexpr const char* kCloudHeight = "cloudHeight";
inline constexpr const char* kCloudDrift = "cloudDrift";
inline constexpr const char* kSkyAir = "skyAir";
inline constexpr const char* kEyePosition = "eyePosition";

// Uniforms and functions every part of the air shares (after a #version line).
inline constexpr const char* kAtmosphereCommon = R"GLSL(
uniform vec3 rayleighScattering;   // per km at the ground
uniform float rayleighHeight;      // km over which it thins by e
uniform float mieScattering;
uniform float mieAbsorption;
uniform float mieHeight;
uniform float mieAnisotropy;
uniform vec3 ozoneAbsorption;
uniform float ozoneMiddle;
uniform float ozoneHalfWidth;
uniform float bottomRadius;        // km: the ground
uniform float topRadius;           // km: where the air ends
uniform vec3 groundAlbedo;
uniform sampler2D transmittanceTable;
uniform sampler2D multipleTable;

const float AIR_PI = 3.14159265;
const float AIR_TWO_PI = 6.28318531;
const float AIR_HALF_PI = 1.57079633;
const float RAYLEIGH_PHASE = 0.0596831;  // 3 / (16 pi)
const float MIE_PHASE = 0.1193662;       // 3 / (8 pi)
const float NO_HIT = -1.0;
const float THINNEST = 1e-7;             // per km: no division by air that is not there
const float AIR_HALF = 0.5;

struct Medium {
  vec3 rayleigh;    // scattering, per km
  float mie;
  vec3 extinction;  // what is taken out of the light, scattered or absorbed
};

Medium mediumAt(float height) {
  height = max(height, 0.0);
  float rayleigh = exp(-height / rayleighHeight);
  float mie = exp(-height / mieHeight);
  float ozone = max(0.0, 1.0 - abs(height - ozoneMiddle) / ozoneHalfWidth);
  Medium medium;
  medium.rayleigh = rayleighScattering * rayleigh;
  medium.mie = mieScattering * mie;
  medium.extinction = medium.rayleigh + vec3((mieScattering + mieAbsorption) * mie) + ozoneAbsorption * ozone;
  return medium;
}

// How far along `direction` from `origin` (km from the planet's middle) a sphere of `radius` is
// met first ahead, or NO_HIT.
float toSphere(vec3 origin, vec3 direction, float radius) {
  float b = dot(origin, direction);
  float fromMiddle = length(origin);
  float c = (fromMiddle - radius) * (fromMiddle + radius);  // as a difference first: the squares lose the eye's meters
  float discriminant = b * b - c;
  if (discriminant < 0.0) return NO_HIT;
  float root = sqrt(discriminant);
  if (-b - root > 0.0) return -b - root;
  return -b + root > 0.0 ? -b + root : NO_HIT;
}

// Where in the transmittance table a height and an angle fall (Bruneton's layout: the horizon
// gets the most of it).
vec2 transmittanceUv(float radius, float cosZenith) {
  float horizon = sqrt(topRadius * topRadius - bottomRadius * bottomRadius);
  float rho = sqrt(max(radius * radius - bottomRadius * bottomRadius, 0.0));
  float discriminant = radius * radius * (cosZenith * cosZenith - 1.0) + topRadius * topRadius;
  float toTop = max(0.0, -radius * cosZenith + sqrt(max(discriminant, 0.0)));
  float nearest = topRadius - radius;
  float farthest = rho + horizon;
  return vec2((toTop - nearest) / max(farthest - nearest, THINNEST), rho / horizon);
}

vec3 transmittanceToTop(float radius, float cosZenith) {
  return texture(transmittanceTable, transmittanceUv(radius, cosZenith)).rgb;
}

// What reaches `point` of the sun's light: nothing where the planet hides the sun.
vec3 sunThrough(vec3 point, vec3 toSun) {
  if (toSphere(point, toSun, bottomRadius) > 0.0) return vec3(0.0);
  float radius = length(point);
  return transmittanceToTop(radius, dot(point / radius, toSun));
}

vec3 multipleAt(float radius, float cosSun) {
  vec2 uv = vec2(cosSun * AIR_HALF + AIR_HALF, (radius - bottomRadius) / (topRadius - bottomRadius));
  return texture(multipleTable, clamp(uv, vec2(0.0), vec2(1.0))).rgb;
}

float rayleighPhase(float cosAngle) { return RAYLEIGH_PHASE * (1.0 + cosAngle * cosAngle); }

// Cornette-Shanks: Henyey-Greenstein made to fall off as aerosols do.
float miePhase(float cosAngle) {
  float g = mieAnisotropy;
  float g2 = g * g;
  float scale = MIE_PHASE * (1.0 - g2) / (2.0 + g2);
  return scale * (1.0 + cosAngle * cosAngle) / pow(max(1.0 + g2 - 2.0 * g * cosAngle, THINNEST), 1.5);
}

// The light scattered toward `origin` along a ray `along` km long (for a sun of illuminance 1),
// what the ray lets through, and the share of the light that went into it that it scattered.
// Steps grow with the distance: the air is thickest near the eye. `isotropic` above 0 is the phase
// every direction gets instead of the air's own; `multiple` weighs the light scattered more than
// once (0 while its own table is being made).
struct Scattered {
  vec3 light;
  vec3 through;
  vec3 scatteredShare;
};

Scattered scatterAlong(vec3 origin, vec3 direction, float along, vec3 toSun, int steps, float isotropic, float multiple) {
  float cosAngle = dot(direction, toSun);
  float phaseRayleigh = isotropic > 0.0 ? isotropic : rayleighPhase(cosAngle);
  float phaseMie = isotropic > 0.0 ? isotropic : miePhase(cosAngle);
  Scattered result = Scattered(vec3(0.0), vec3(1.0), vec3(0.0));
  float before = 0.0;
  for (int i = 0; i < steps; ++i) {
    float share = (float(i) + 1.0) / float(steps);
    float after = along * share * share;
    vec3 point = origin + direction * mix(before, after, AIR_HALF);
    float radius = length(point);
    Medium medium = mediumAt(radius - bottomRadius);
    vec3 scattering = medium.rayleigh + vec3(medium.mie);
    vec3 fromSun = sunThrough(point, toSun) * (medium.rayleigh * phaseRayleigh + medium.mie * phaseMie);
    vec3 source = fromSun + multiple * multipleAt(radius, dot(point / radius, toSun)) * scattering;
    vec3 stepThrough = exp(-medium.extinction * (after - before));
    vec3 taken = result.through * (vec3(1.0) - stepThrough) / max(medium.extinction, vec3(THINNEST));
    result.light += source * taken;
    result.scatteredShare += scattering * taken;
    result.through *= stepThrough;
    before = after;
  }
  return result;
}

// The light the ground sends back up where a ray meets it (a sun of illuminance 1).
vec3 groundLight(vec3 point, vec3 toSun) {
  vec3 up = normalize(point);
  return sunThrough(point * 1.0001, toSun) * max(dot(up, toSun), 0.0) * groundAlbedo / AIR_PI;
}

// A direction of the sky view and aerial tables, and back.
vec3 tableDirection(vec2 uv) {
  float longitude = (uv.x - AIR_HALF) * AIR_TWO_PI;
  float side = uv.y - AIR_HALF;
  float elevation = sign(side) * (2.0 * side) * (2.0 * side) * AIR_HALF_PI;
  float across = cos(elevation);
  return vec3(cos(longitude) * across, sin(elevation), sin(longitude) * across);
}

vec2 tableUv(vec3 direction) {
  float elevation = fastAsin(clamp(direction.y, -1.0, 1.0));
  float v = AIR_HALF + AIR_HALF * sign(elevation) * sqrt(abs(elevation) / AIR_HALF_PI);
  return vec2(AIR_HALF + fastAtan2(direction.z, direction.x) / AIR_TWO_PI, v);
}
)GLSL";

// The transmittance table: for each texel, the height and angle it stands for, and what the air
// lets through from there to its top.
inline constexpr const char* kTransmittanceMain = R"GLSL(
uniform vec2 targetSize;
out vec4 finalColor;
const int TRANSMITTANCE_STEPS = 40;

void main() {
  vec2 uv = gl_FragCoord.xy / targetSize;
  float horizon = sqrt(topRadius * topRadius - bottomRadius * bottomRadius);
  float rho = horizon * uv.y;
  float radius = sqrt(rho * rho + bottomRadius * bottomRadius);
  float nearest = topRadius - radius;
  float toTop = mix(nearest, rho + horizon, uv.x);
  float cosZenith = toTop <= 0.0 ? 1.0 : (horizon * horizon - rho * rho - toTop * toTop) / (2.0 * radius * toTop);
  cosZenith = clamp(cosZenith, -1.0, 1.0);
  vec3 direction = vec3(sqrt(1.0 - cosZenith * cosZenith), cosZenith, 0.0);
  vec3 origin = vec3(0.0, radius, 0.0);
  vec3 depth = vec3(0.0);
  float stepLength = toTop / float(TRANSMITTANCE_STEPS);
  for (int i = 0; i < TRANSMITTANCE_STEPS; ++i) {
    vec3 point = origin + direction * ((float(i) + AIR_HALF) * stepLength);
    depth += mediumAt(length(point) - bottomRadius).extinction * stepLength;
  }
  finalColor = vec4(exp(-depth), 1.0);
}
)GLSL";

// The multiple scattering table (Hillaire 2020): the light once scattered around a point, in every
// direction alike, and the share of it scattered again, summed as a series that never ends.
inline constexpr const char* kMultipleMain = R"GLSL(
uniform vec2 targetSize;
out vec4 finalColor;
const int SPHERE_SIDE = 8;        // directions: a grid of 8 x 8 over the sphere
const int MULTIPLE_STEPS = 20;
const float ISOTROPIC = 0.0795775;  // 1 / (4 pi): every direction alike
const float NOT_YET = 0.0;          // the light scattered more than once is what this table makes

void main() {
  vec2 uv = gl_FragCoord.xy / targetSize;
  float cosSun = uv.x * 2.0 - 1.0;
  vec3 toSun = vec3(sqrt(max(1.0 - cosSun * cosSun, 0.0)), cosSun, 0.0);
  vec3 origin = vec3(0.0, mix(bottomRadius, topRadius, uv.y) + 1e-3, 0.0);
  vec3 once = vec3(0.0);
  vec3 share = vec3(0.0);
  float count = float(SPHERE_SIDE * SPHERE_SIDE);
  for (int i = 0; i < SPHERE_SIDE; ++i) {
    for (int j = 0; j < SPHERE_SIDE; ++j) {
      float cosTheta = 1.0 - 2.0 * (float(i) + AIR_HALF) / float(SPHERE_SIDE);
      float phi = AIR_TWO_PI * (float(j) + AIR_HALF) / float(SPHERE_SIDE);
      float across = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
      vec3 direction = vec3(across * cos(phi), cosTheta, across * sin(phi));
      float ground = toSphere(origin, direction, bottomRadius);
      float along = ground > 0.0 ? ground : max(toSphere(origin, direction, topRadius), 0.0);
      Scattered light = scatterAlong(origin, direction, along, toSun, MULTIPLE_STEPS, ISOTROPIC, NOT_YET);
      if (ground > 0.0) light.light += light.through * groundLight(origin + direction * ground, toSun);
      once += light.light / count;
      share += light.scatteredShare / count;  // of what goes in, what is scattered again
    }
  }
  finalColor = vec4(once / max(vec3(1.0) - share, vec3(THINNEST)), 1.0);
}
)GLSL";

// The sky around the eye, by direction: the light scattered toward it, and the lit ground where a
// direction meets it.
inline constexpr const char* kSkyViewMain = R"GLSL(
uniform vec2 targetSize;
uniform float eyeHeight;  // km above the ground
uniform vec3 toSun;
out vec4 finalColor;
const int SKY_STEPS = 40;
const float ANISOTROPIC = 0.0;  // the air's own phase
const float ALL_OF_IT = 1.0;    // with the light scattered more than once

void main() {
  vec3 direction = tableDirection(gl_FragCoord.xy / targetSize);
  vec3 origin = vec3(0.0, bottomRadius + eyeHeight, 0.0);
  float ground = toSphere(origin, direction, bottomRadius);
  float along = ground > 0.0 ? ground : max(toSphere(origin, direction, topRadius), 0.0);
  Scattered seen = scatterAlong(origin, direction, along, toSun, SKY_STEPS, ANISOTROPIC, ALL_OF_IT);
  if (ground > 0.0) seen.light += seen.through * groundLight(origin + direction * ground, toSun);
  finalColor = vec4(seen.light, 1.0);
}
)GLSL";

// The aerial table: for each slice of distance, by direction, the light the air between the eye
// and a point that far adds (red, green, blue) and the share of the point's light it lets through
// (alpha, the mean of the three colors').
inline constexpr const char* kAerialMain = R"GLSL(
uniform vec2 targetSize;
uniform float eyeHeight;
uniform vec3 toSun;
uniform float aerialFarthest;  // km: the last slice's distance
out vec4 finalColor;
const float AERIAL_SIDE = 32.0;    // texels across a slice (render_math::kAerialSide)
const float AERIAL_SLICES = 32.0;  // render_math::kAerialSlices
const int AERIAL_STEPS = 16;
const float ANISOTROPIC = 0.0;
const float ALL_OF_IT = 1.0;
const float THIRD = 0.333333;

void main() {
  float slice = floor(gl_FragCoord.x / AERIAL_SIDE);
  vec2 uv = vec2((gl_FragCoord.x - slice * AERIAL_SIDE) / AERIAL_SIDE, gl_FragCoord.y / targetSize.y);
  vec3 direction = tableDirection(uv);
  vec3 origin = vec3(0.0, bottomRadius + eyeHeight, 0.0);
  float share = (slice + 1.0) / AERIAL_SLICES;
  float along = aerialFarthest * share * share;
  float ground = toSphere(origin, direction, bottomRadius);
  if (ground > 0.0) along = min(along, ground);
  Scattered seen = scatterAlong(origin, direction, along, toSun, AERIAL_STEPS, ANISOTROPIC, ALL_OF_IT);
  finalColor = vec4(seen.light, dot(seen.through, vec3(THIRD)));
}
)GLSL";

// What reads the sky view and aerial tables: the sky dome, the sky's picture for its light, and the
// lit shader (after the common part).
inline constexpr const char* kAtmosphereReading = R"GLSL(
uniform sampler2D skyViewTable;
uniform sampler2D aerialTable;
uniform float aerialFarthest;  // km: the aerial table's last slice
uniform float aerialScale;     // km of air per meter of the world (1/1000, times aerial_perspective)
uniform vec3 sunAboveAir;      // the sun's illuminance before the air (the tables are for 1)
const float AERIAL_SIDE_TEXELS = 32.0;
const float AERIAL_SLICE_COUNT = 32.0;

vec3 skyRadiance(vec3 direction) { return texture(skyViewTable, tableUv(direction)).rgb * sunAboveAir; }

vec4 aerialSlice(float slice, vec2 uv) {
  float x = clamp(uv.x * AERIAL_SIDE_TEXELS, AIR_HALF, AERIAL_SIDE_TEXELS - AIR_HALF);
  return texture(aerialTable, vec2((slice * AERIAL_SIDE_TEXELS + x) / (AERIAL_SIDE_TEXELS * AERIAL_SLICE_COUNT), uv.y));
}

// The air between the eye and a point `meters` away along `direction`: the light it adds (rgb, for
// the scene's sun) and the share of the point's light it lets through (a).
vec4 aerialAt(vec3 direction, float meters) {
  float slice = sqrt(meters * aerialScale / aerialFarthest) * AERIAL_SLICE_COUNT - 1.0;
  slice = clamp(slice, -1.0, AERIAL_SLICE_COUNT - 1.0);
  vec2 uv = tableUv(direction);
  float lower = floor(slice);
  vec4 near = lower < 0.0 ? vec4(0.0, 0.0, 0.0, 1.0) : aerialSlice(lower, uv);
  vec4 far = aerialSlice(min(lower + 1.0, AERIAL_SLICE_COUNT - 1.0), uv);
  vec4 air = mix(near, far, slice - lower);
  return vec4(air.rgb * sunAboveAir, air.a);
}
)GLSL";

// One of the table passes above, whole: its version line, the common part and its main.
inline std::string atmosphere_pass(const char* main) {
  return std::string("#version 330\n") + fast_trig() + kAtmosphereCommon + main;
}

}  // namespace redgem::shaders
