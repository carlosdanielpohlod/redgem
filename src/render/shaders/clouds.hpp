#pragma once

// A layer of clouds over the world (Environment::clouds, cloud_height), shaped by the cloud noise
// (render/cloud_noise.hpp): the sky draws it lit by the sun through the air, with the sky's own
// light from above, and the lit shader darkens the ground under it. It needs the air's common part
// and its reading part before it (shaders/atmosphere.hpp). Lengths here are the world's meters.

namespace redgem::shaders {

inline constexpr const char* kCloudLayer = R"GLSL(
uniform sampler2D cloudNoise;
uniform float cloudCover;    // 0: a clear sky, 1: overcast
uniform float cloudHeight;   // meters: the layer's underside
uniform vec2 cloudDrift;     // meters the wind has moved the clouds by

const float CLOUD_THICKNESS = 700.0;   // meters from the underside to the tops
const float CLOUD_TILE = 16000.0;      // meters one picture of the broad shapes covers
const float BILLOW_TILE = 2600.0;      // ... and of the billows
const float CLOUD_EDGE = 0.18;         // of the shapes' noise: how soft a cloud's edge is
const float CLOUD_EROSION = 0.65;      // how much the billows wear thin parts away
const float CLOUD_EXTINCTION = 0.012;  // per meter of the densest cloud
const float CLOUD_ALBEDO = 0.9;
const float CLOUD_AMBIENT = 1.6;       // the sky's light on the clouds (and the ground's), against the sky overhead
const float CLOUD_SHADOW_DEPTH = 2.5;  // how dark the densest cloud's shadow is (optical depth)
const float CLOUD_SHADOW_SPREAD = 500.0;  // meters of cloud each shadow point is read over: soft-edged
const float SUNWARD_SPREAD = 250.0;      // ... and each step toward the sun inside a cloud
const float NOISE_TEXELS = 256.0;        // texels across the cloud noise (render/cloud_noise.hpp)
const float CLOUD_FADE_KM = 45.0;      // far clouds fade into the sky's haze over this
const float LOW_SUN = 0.08;            // the sun's height (sine) under which its light is grazing
const float FORWARD = 0.6;             // the clouds' forward and backward phases, mixed
const float BACKWARD = -0.25;
const float FORWARD_SHARE = 0.7;
// Light scattered many times inside a cloud, as octaves of ever weaker and less dimmed light: what
// keeps a thick cloud's underside grey instead of black.
const int OCTAVES = 3;
const float OCTAVE_SHARE = 0.5;        // each octave's share of the one before ...
const float OCTAVE_THINNING = 0.25;    // ... and how much less the cloud dims it
const float OCTAVE_TOTAL = 1.75;       // the octaves' shares summed: a cloud of none lets all through
const int SUNWARD_STEPS = 4;
const float GRAZING_VIEW = 0.03;       // below this a view along the layer counts as level

// The noise's mip level for a footprint of `spread` meters over a picture covering `tile` meters.
float cloudLod(float spread, float tile) { return max(log2(spread * NOISE_TEXELS / tile), 0.0); }

// How full of cloud the layer is over a point of the ground (meters), read over `spread` meters
// (a pixel's footprint, so far clouds do not shimmer): 0 to 1.
float cloudDensity(vec2 ground, float spread) {
  vec2 at = ground + cloudDrift;
  float shape = textureLod(cloudNoise, at / CLOUD_TILE, cloudLod(spread, CLOUD_TILE)).r;
  float billow = textureLod(cloudNoise, at / BILLOW_TILE, cloudLod(spread, BILLOW_TILE)).g;
  float threshold = mix(1.0 - CLOUD_EDGE, 0.0, cloudCover);
  float density = smoothstep(threshold, threshold + CLOUD_EDGE, shape);
  return clamp(density - (1.0 - billow) * CLOUD_EROSION * (1.0 - density), 0.0, 1.0);
}

// The share of the sun's light the clouds let through to `point`, the sun toward `toSun`.
float cloudShadow(vec3 point, vec3 toSun) {
  if (cloudCover <= 0.0 || toSun.y <= 0.0) return 1.0;
  float up = cloudHeight + CLOUD_THICKNESS * AIR_HALF - point.y;  // (toSun.y > 0: a ray to the layer)
  if (up <= 0.0) return 1.0;
  float density = cloudDensity(point.xz + toSun.xz * (up / toSun.y), CLOUD_SHADOW_SPREAD);
  return mix(1.0, exp(-density * CLOUD_SHADOW_DEPTH), smoothstep(0.0, LOW_SUN, toSun.y));  // gone at sunset
}

float henyeyGreenstein(float cosAngle, float g) {
  float g2 = g * g;
  return (1.0 - g2) / pow(max(1.0 + g2 - 2.0 * g * cosAngle, THINNEST), 1.5);
}

// How much of the sun's light reaches a point of the layer through the cloud toward the sun.
float sunwardThrough(vec2 ground, vec3 toSun, float density) {
  vec2 stride = toSun.xz / max(toSun.y, LOW_SUN) * (CLOUD_THICKNESS / float(SUNWARD_STEPS));
  float depth = density * AIR_HALF;
  for (int i = 1; i <= SUNWARD_STEPS; ++i) depth += cloudDensity(ground + stride * float(i), SUNWARD_SPREAD);
  depth *= CLOUD_EXTINCTION * CLOUD_THICKNESS / float(SUNWARD_STEPS) / max(toSun.y, LOW_SUN);
  float light = 0.0;
  float share = 1.0;
  for (int octave = 0; octave < OCTAVES; ++octave) {
    light += share * exp(-depth);
    share *= OCTAVE_SHARE;
    depth *= OCTAVE_THINNING;
  }
  return light / OCTAVE_TOTAL;
}

// The clouds seen along `direction` from `eye` (meters): their radiance (rgb) and how much of the
// sky behind them they hide (a).
vec4 cloudsSeen(vec3 direction, vec3 eye, vec3 toSun) {
  float pixelAngle = length(fwidth(direction));  // before any branch: radians a pixel spans
  if (cloudCover <= 0.0 || direction.y <= 0.0) return vec4(0.0);
  vec3 origin = vec3(0.0, bottomRadius + max(eye.y, 0.0) / 1000.0, 0.0);
  float layerKm = toSphere(origin, direction, bottomRadius + (cloudHeight + CLOUD_THICKNESS * AIR_HALF) / 1000.0);
  if (layerKm <= 0.0) return vec4(0.0);
  vec2 ground = eye.xz + direction.xz * (layerKm * 1000.0);
  float density = cloudDensity(ground, layerKm * 1000.0 * pixelAngle / max(direction.y, GRAZING_VIEW));
  if (density <= 0.0) return vec4(0.0);
  // (Density squared: a cloud's thin rim is wispy, not a hard edge.)
  float across = CLOUD_THICKNESS * density * density / max(direction.y, GRAZING_VIEW);
  float hidden = 1.0 - exp(-CLOUD_EXTINCTION * across);
  float cosAngle = dot(direction, toSun);
  float phase = mix(henyeyGreenstein(cosAngle, BACKWARD), henyeyGreenstein(cosAngle, FORWARD), FORWARD_SHARE);
  vec3 cloudPoint = origin + direction * layerKm;
  vec3 sunlight = sunAboveAir * sunThrough(cloudPoint, toSun) * sunwardThrough(ground, toSun, density);
  vec3 skylight = skyRadiance(vec3(0.0, 1.0, 0.0)) * CLOUD_AMBIENT * (1.0 - AIR_HALF * density);
  vec3 lit = (sunlight * phase / AIR_PI + skylight) * CLOUD_ALBEDO;
  return vec4(lit, hidden * exp(-layerKm / CLOUD_FADE_KM));
}
)GLSL";

}  // namespace redgem::shaders
