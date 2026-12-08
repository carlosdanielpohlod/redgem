#pragma once

// Flowing water (scene/flowing_water.hpp): rivers, falling sheets and the foam pools under them.
// Their meshes say how they flow: the first UV set is meters across and along the flow, the second
// the speed and how white (a sheet's: how solid) the water is. Ripples and foam scroll with the
// flow in two phases, each fading out as it would start to stretch while the other, half a period
// behind, fades in. A river is drawn as water (lit_water.hpp); sheets and pools are layers over
// what is behind them, mixed with it, drawn after the water they fall into.
namespace redgem::shaders {
inline constexpr const char* kLitWaterFlow = R"GLSL(
uniform vec4 waterFlow;  // kind (0 still, 1 river, 2 falling sheet, 3 foam pool), ripple height and length (m)
const float WATER_KIND_RIVER = 0.5;  // kinds over this flow,
const float WATER_KIND_FALL = 1.5;   // over this are layers,
const float WATER_KIND_POOL = 2.5;   // and over this pools
const float WATER_FLOW_PERIOD = 0.9;  // seconds each phase scrolls before it has faded out
const vec2 WATER_FLOW_PHASE_SHIFT = vec2(0.37, 0.61);  // meters: the second phase's pattern is another
const float WATER_FLOW_DETAIL_LENGTH = 0.6;  // meters: the ripple length the detail waves have unscaled
const float WATER_FLOW_STRETCH = 0.5;  // how much shorter along the flow fast water's ripples are
const float WATER_FLOW_FAST = 6.0;     // m/s: from here on, all of that
const float WATER_FLOW_SLOPE_SCALE = 10.0;  // ripple steepness for each unit of height over length
const float WATER_FLOW_WHITE_RIPPLES = 1.5;  // how much steeper white water's ripples are
const float WATER_FLOW_MAX_SLOPE = 1.2;
const float WATER_FLOW_WHITE_VARIANCE = 0.3;  // white water is rough: slope variance at all white
// Foam streaks along the flow (inverse meters across and along), finer grain over them.
const vec2 WATER_FLOW_FOAM_FREQUENCY = vec2(2.2, 0.7);
const vec2 WATER_FLOW_FINE_FREQUENCY = vec2(7.0, 2.4);
const float WATER_FLOW_POOL_FREQUENCY = 1.6;  // a pool's: the same every way
const float WATER_FLOW_FINE_SHARE = 0.35;
const float WATER_FLOW_FOAM_SOFTNESS = 0.16;
// A falling sheet: long streaks down it, solid where the mesh says it is, clear where slow.
const vec2 WATER_SHEET_FREQUENCY = vec2(3.2, 0.3);
const vec2 WATER_SHEET_FINE_FREQUENCY = vec2(10.0, 0.9);
const float WATER_SHEET_CLEAR_SPEED = 2.0;  // m/s: a sheet this slow is glassy
const float WATER_SHEET_WHITE_SPEED = 7.0;  // and this fast all white
const float WATER_SHEET_GLASSY = 0.45;      // how much a glassy sheet hides what is behind it
const float WATER_LAYER_CUTOFF = 0.02;      // less cover than this is a hole
const float WATER_POOL_COVER = 0.9;         // the most of the water a pool's foam hides
const float WATER_LAYER_FEATHER = 0.45;     // how white or solid a layer is before it shows whole:
                                            // below, it fades out softly instead of in ragged specks
// Noise with no grid to it: octaves of smooth noise, each turned and moved off the others' cells.
const int WATER_FLOW_BROAD_OCTAVES = 3;
const int WATER_FLOW_GRAIN_OCTAVES = 2;
const float WATER_FLOW_LACUNARITY = 2.03;   // each octave this much finer,
const float WATER_FLOW_GAIN = 0.5;          // and this much fainter
const mat2 WATER_FLOW_TURN = mat2(0.8, 0.6, -0.6, 0.8);  // about 37 degrees between octaves
const vec2 WATER_FLOW_OCTAVE_SHIFT = vec2(17.31, 9.17);  // cells
const vec2 WATER_FLOW_ROUGH_SHIFT = vec2(5.2, 1.3);
// Ripples: the second phase's waves turned against the first's, so the two never line up into one
// grid, and a broad swell of how rough the water is from place to place, so no stretch of it
// repeats another.
const mat2 WATER_FLOW_RIPPLE_TURN = mat2(0.54, 0.84, -0.84, 0.54);  // about 57 degrees
const float WATER_FLOW_ROUGH_FREQUENCY = 0.11;  // inverse meters: places rougher or calmer
const float WATER_FLOW_ROUGH_LEAST = 0.55;
const float WATER_FLOW_ROUGH_MOST = 1.3;
const float WATER_FLOW_EDGE_JITTER = 0.12;   // how much foam's edge wanders, as a share of white
const float WATER_FLOW_EDGE_FREQUENCY = 0.9; // inverse meters

bool waterFlows() { return waterFlow.x > WATER_KIND_RIVER; }
bool waterLayer() { return waterFlow.x > WATER_KIND_FALL; }
bool waterPool() { return waterFlow.x > WATER_KIND_POOL; }
float waterFlowSpeed() { return fragOtherTexCoord.x; }
float waterFlowWhite() { return clamp(fragOtherTexCoord.y, 0.0, 1.0); }

// Which way the water runs in the flow's own meters: along it, or out from a pool's middle.
vec2 waterFlowDirection() {
  if (!waterPool()) return vec2(0.0, 1.0);
  float reach = length(fragTexCoord);
  return reach > EPSILON ? fragTexCoord / reach : vec2(0.0);
}

// The two phases' offsets (each pattern is read there) and the first one's share.
struct WaterFlowPhases {
  vec2 first;
  vec2 second;
  float weight;
};
WaterFlowPhases waterFlowPhases() {
  vec2 velocity = waterFlowDirection() * waterFlowSpeed();
  float phase = fract(time / WATER_FLOW_PERIOD);
  float other = fract(phase + HALF);
  float weight = 1.0 - abs(1.0 - 2.0 * phase);  // none as a phase starts again, all half way
  return WaterFlowPhases(velocity * phase * WATER_FLOW_PERIOD,
                         velocity * other * WATER_FLOW_PERIOD + WATER_FLOW_PHASE_SHIFT, weight);
}
// Two patterns mixed by their shares keep the contrast of one (they are independent).
float waterFlowContrast(float weight) { return inversesqrt(weight * weight + (1.0 - weight) * (1.0 - weight)); }

// The world directions of the flow's meters across and along at this pixel, from how they and the
// position change across the screen, and the surface's own normal (facing the eye).
struct WaterFlowFrame {
  vec3 across;
  vec3 along;
  vec3 normal;
};
WaterFlowFrame waterFlowFrame() {
  vec3 normal = normalize(gl_FrontFacing ? fragNormal : -fragNormal);
  vec3 dpx = dFdx(fragPosition);
  vec3 dpy = dFdy(fragPosition);
  vec2 dux = dFdx(fragTexCoord);
  vec2 duy = dFdy(fragTexCoord);
  vec3 pastY = cross(dpy, normal);
  vec3 pastX = cross(normal, dpx);
  vec3 across = pastY * dux.x + pastX * duy.x;
  vec3 along = pastY * dux.y + pastX * duy.y;
  float scale = inversesqrt(max(max(dot(across, across), dot(along, along)), EPSILON));
  return WaterFlowFrame(across * scale, along * scale, normal);
}

// How the flow's own meters are scaled for its ripples: to their length, shorter along fast water.
vec2 waterFlowScale() {
  float stretch = waterPool() ? 1.0 : 1.0 - WATER_FLOW_STRETCH * smoothstep(0.0, WATER_FLOW_FAST, waterFlowSpeed());
  return vec2(1.0, 1.0 / stretch) * (WATER_FLOW_DETAIL_LENGTH / max(waterFlow.z, WATER_MIN_LENGTH));
}
float waterFlowSteepness() {
  float steep = waterFlow.y / max(waterFlow.z, WATER_MIN_LENGTH) * WATER_FLOW_SLOPE_SCALE;
  return min(steep * (1.0 + WATER_FLOW_WHITE_RIPPLES * waterFlowWhite()), WATER_FLOW_MAX_SLOPE);
}
// Smooth noise (0 to 1) with no grid to it: `octaves` of it, each turned against the last.
float waterFlowNoise(vec2 p, int octaves) {
  float sum = 0.0;
  float weight = 1.0;
  float total = 0.0;
  for (int octave = 0; octave < octaves; ++octave) {
    sum += waterFoamNoise(p) * weight;
    total += weight;
    p = WATER_FLOW_TURN * p * WATER_FLOW_LACUNARITY + WATER_FLOW_OCTAVE_SHIFT;
    weight *= WATER_FLOW_GAIN;
  }
  return sum / total;
}
// How rough the water is here, from place to place over tens of meters.
float waterFlowRoughness() {
  float swell = waterFoamNoise(fragPosition.xz * WATER_FLOW_ROUGH_FREQUENCY + WATER_FLOW_ROUGH_SHIFT);
  return mix(WATER_FLOW_ROUGH_LEAST, WATER_FLOW_ROUGH_MOST, swell);
}
// The ripples' slope along the flow's own meters, both phases mixed: the second phase's waves turned
// before they are stretched along the flow, its slope turned back.
WaterWaveNormal waterFlowRipples(WaterFlowPhases phases) {
  vec2 scale = waterFlowScale();
  WaterWaveNormal first = waterFilteredDetailShape((fragTexCoord - phases.first) * scale, time);
  vec2 turned = WATER_FLOW_RIPPLE_TURN * (fragTexCoord - phases.second);
  WaterWaveNormal second = waterFilteredDetailShape(turned * scale, time);
  vec2 secondSlope = transpose(WATER_FLOW_RIPPLE_TURN) * (second.slope * scale);
  float w = phases.weight;
  float rough = waterFlowRoughness();
  vec2 slope = (first.slope * scale * w + secondSlope * (1.0 - w)) * waterFlowContrast(w) * rough;
  return WaterWaveNormal(slope, (first.variance * w + second.variance * (1.0 - w)) * rough * rough);
}
WaterNormal waterFlowNormal() {
  WaterFlowFrame frame = waterFlowFrame();
  WaterWaveNormal ripples = waterFlowRipples(waterFlowPhases());
  float steep = waterFlowSteepness();
  vec2 slope = ripples.slope * steep;
  vec3 normal = normalize(frame.normal - slope.x * frame.across - slope.y * frame.along);
  float white = waterFlowWhite();
  return WaterNormal(normal, ripples.variance * steep * steep + WATER_FLOW_WHITE_VARIANCE * white * white);
}

// Foam's pattern at `p` (the flow's meters): broad streaks with a finer grain, the grain giving
// way to its mean where a pixel cannot resolve it.
float waterFlowPattern(vec2 p, vec2 broad, vec2 fine, float footprint) {
  float resolved = 1.0 - smoothstep(WATER_FOAM_FILTER_START, WATER_FOAM_FILTER_END, footprint * fine.x);
  float grain = WATER_FOAM_MEAN_POROSITY;
  if (resolved > 0.0)
    grain = mix(grain, waterFlowNoise(p * fine + WATER_FOAM_GRAIN_OFFSET, WATER_FLOW_GRAIN_OCTAVES), resolved);
  return mix(waterFlowNoise(p * broad, WATER_FLOW_BROAD_OCTAVES), grain, WATER_FLOW_FINE_SHARE);
}
// How much of the water a pattern covers where it is `amount` white, both phases mixed.
float waterFlowCover(vec2 broad, vec2 fine, float footprint, float amount) {
  WaterFlowPhases phases = waterFlowPhases();
  float first = waterFlowPattern(fragTexCoord - phases.first, broad, fine, footprint);
  float second = waterFlowPattern(fragTexCoord - phases.second, broad, fine, footprint);
  float w = phases.weight;
  float pattern = HALF + (first * w + second * (1.0 - w) - HALF) * waterFlowContrast(w);
  float wander = (waterFoamNoise(fragTexCoord * WATER_FLOW_EDGE_FREQUENCY) - HALF) * WATER_FLOW_EDGE_JITTER;
  float edge = 1.0 - amount + wander;
  return smoothstep(edge - WATER_FLOW_FOAM_SOFTNESS, edge + WATER_FLOW_FOAM_SOFTNESS, pattern);
}
vec2 waterFoamFrequency() {
  return waterPool() ? vec2(WATER_FLOW_POOL_FREQUENCY) : WATER_FLOW_FOAM_FREQUENCY;
}
// A river's foam: where it is white (steep, fast, at its banks), streaked along the flow.
float waterFlowFoam(float footprint) {
  float white = waterFlowWhite();
  if (white <= 0.0) return 0.0;
  return waterFlowCover(waterFoamFrequency(), WATER_FLOW_FINE_FREQUENCY, footprint, white) * WATER_FOAM_MAX_COVERAGE;
}

// How white a falling sheet is: the faster, the more air it has taken in.
float waterSheetWhite() {
  return smoothstep(WATER_SHEET_CLEAR_SPEED, WATER_SHEET_WHITE_SPEED, waterFlowSpeed());
}
// How much of what is behind a layer it hides: a sheet's streaks (solid where its mesh says), a
// pool's foam; both feathered out where the mesh fades them (a sheet's sides and foot, a pool's rim).
float waterLayerCover(float footprint) {
  float white = waterFlowWhite();
  float feather = smoothstep(0.0, WATER_LAYER_FEATHER, white);
  if (waterPool())
    return waterFlowCover(waterFoamFrequency(), WATER_FLOW_FINE_FREQUENCY, footprint, white) * WATER_POOL_COVER * feather;
  float streaks = waterFlowCover(WATER_SHEET_FREQUENCY, WATER_SHEET_FINE_FREQUENCY, footprint, sqrt(white));
  return streaks * mix(WATER_SHEET_GLASSY, 1.0, waterSheetWhite()) * feather;
}
// A layer's own light: foam where it is white, else the glint of the sky and sun on clear water
// over its body color.
vec3 waterLayerLight(vec3 n, vec3 v, float white) {
  float rough = clamp(sqrt(roughness * roughness + WATER_FLOW_WHITE_VARIANCE), MIN_ROUGHNESS, 1.0);
  vec3 f0 = vec3(WATER_F0);
  vec3 toSun = normalize(-sunDirection);
  vec3 glint = ambientLight(n, v, vec3(0.0), f0, rough, 1.0) * ambientStrength +
    shade(n, v, toSun, sunColor * PI, vec3(0.0), f0, rough, 1.0) * sunVisibility(fragPosition, n, toSun);
  vec3 body = colDiffuse.rgb * waterIrradiance() + glint;
  return mix(body, waterFoamLight(n, v), white);
}
// A layer as it reaches the eye: through the air between, its cover as its alpha.
vec4 waterLayerPixel() {
  vec3 dx = dFdx(fragPosition);
  vec3 dy = dFdy(fragPosition);
  float footprint = max(length(dx), length(dy));
  WaterNormal normal = waterFlowNormal();
  float cover = waterLayerCover(footprint);
  if (cover < WATER_LAYER_CUTOFF) discard;
  vec3 v = normalize(viewPos - fragPosition);
  vec3 own = waterLayerLight(normal.direction, v, waterPool() ? 1.0 : waterSheetWhite());
  Air air = airTo(fragPosition);
  own = own * air.through + air.glow * (1.0 - air.through);
#ifdef ATMOSPHERE
  vec4 atmosphere = atmosphereTo(fragPosition);
  own = own * atmosphere.a + atmosphere.rgb;
#endif
  return vec4(own, cover);
}
vec4 waterPixel() { return waterLayer() ? waterLayerPixel() : vec4(waterColor(), 1.0); }
)GLSL";
}  // namespace redgem::shaders
