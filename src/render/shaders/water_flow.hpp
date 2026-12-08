#pragma once

// Flowing water (scene/flowing_water.hpp): rivers, falling sheets and the foam pools under them.
// Their meshes say how they flow: the first UV set is meters across and along the flow, the second
// the speed and how white (a sheet's: how solid) the water is. Ripples and foam scroll with the
// flow in two phases, each fading out as it would start to stretch while the other, half a period
// behind, fades in. A river is drawn as water (lit_water.hpp); sheets and pools are layers over
// what is behind them, mixed with it, drawn after the water they fall into.
namespace redgem::shaders {
inline constexpr const char* kLitWaterFlow = R"GLSL(
uniform vec4 waterFlow;  // kind (0 still, 1 river, 2 basin, 3 falling sheet, 4 foam pool), ripple height and
                          // length (m), and how soon a falling sheet takes in air (1 as usual)
const float WATER_KIND_RIVER = 0.5;  // kinds over this flow,
const float WATER_KIND_BASIN = 1.5;  // over this out from a middle (a basin, and a pool),
const float WATER_KIND_FALL = 2.5;   // over this are layers,
const float WATER_KIND_POOL = 3.5;   // and over this pools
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
// A falling sheet: ropes of water down it (inverse meters across and along), finer strands in them,
// clear green water where it leaves the lip slowly, white with air where it falls fast; whole where
// its mesh says it is solid, and broken into clumps and drops where it says it is not (its sides,
// its foot), the rock behind showing through the gaps.
const vec2 WATER_SHEET_FREQUENCY = vec2(2.4, 0.16);
const vec2 WATER_SHEET_FINE_FREQUENCY = vec2(8.0, 0.55);
const vec2 WATER_SHEET_CLUMP_FREQUENCY = vec2(3.0, 1.1);
const float WATER_SHEET_DROPS = 3.0;        // how much shorter strands get where the sheet breaks up
const float WATER_SHEET_CLEAR_SPEED = 2.0;  // m/s: a sheet this slow is clear water
const float WATER_SHEET_WHITE_SPEED = 7.0;  // and this fast all white
// Clear falling water is still thick: it hides most of what is behind it, glassy and dark with the
// water's own color. At the lip it is the river's whole depth bending over, hiding nearly all of it;
// it thins to the clear cover by this speed.
const float WATER_SHEET_CLEAR_COVER = 0.8;
const float WATER_SHEET_LIP_COVER = 0.95;
const float WATER_SHEET_THIN_SPEED = 4.5;
const float WATER_SHEET_START_FEATHER = 0.5;  // meters from where it starts on the river (the
                                              // shortest way it starts before its lip)
const float WATER_SHEET_WHOLE = 0.08;      // the pattern's threshold where the sheet is solid (all of it
const float WATER_SHEET_BROKEN = 0.8;       // shows) and where it is all broken (only its ropes' crests)
const float WATER_SHEET_CLUMPING = 0.5;     // how much the clumps move that threshold where it breaks
const float WATER_SHEET_SOFTNESS = 0.1;
const float WATER_SHEET_FEATHER = 0.15;  // how solid the mesh is before the sheet shows whole
const float WATER_SHEET_THIN = 0.2;         // how much a rope's thin parts let through
const float WATER_SHEET_HOLLOW = 0.55;      // how dark the hollows between ropes are
const float WATER_SHEET_CLEAR_HOLLOWS = 0.35;  // how white the hollows are of the ropes: clear water shows there
const float WATER_SHEET_WRAP = 0.35;        // light wrapping round the falling water
const float WATER_SHEET_FOAM_ALBEDO = 0.6;  // how much of the light white water sends back (it is wet)
const float WATER_SHEET_GLASS_ROUGHNESS = 0.12;  // clear falling water is smooth: it mirrors the sky
const float WATER_LAYER_CUTOFF = 0.02;      // less cover than this is a hole
const float WATER_POOL_COVER = 0.9;         // the most of the water a pool's foam hides
const float WATER_LAYER_FEATHER = 0.45;     // how white or solid a layer is before it shows whole:
                                            // below, it fades out softly instead of in ragged specks
// Noise with no grid to it: octaves of smooth noise, each turned and moved off the others' cells.
const int WATER_FLOW_COVER_OCTAVES = 2;  // foam's broad streaks (its grain one fewer)
const int WATER_SHEET_OCTAVES = 2;   // a sheet's ropes (its strands and clumps one fewer): it is
                                     // often close and large on screen, so it is kept cheap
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
// Whether the water flows out from a middle (a basin's, a pool's), rather than along its mesh.
bool waterRadial() { return waterPool() || (waterFlow.x > WATER_KIND_BASIN && waterFlow.x < WATER_KIND_FALL); }
float waterFlowSpeed() { return fragOtherTexCoord.x; }
float waterFlowWhite() { return clamp(fragOtherTexCoord.y, 0.0, 1.0); }

// Which way the water runs in the flow's own meters: along it, or out from a pool's middle.
vec2 waterFlowDirection() {
  if (!waterRadial()) return vec2(0.0, 1.0);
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
  float stretch = waterRadial() ? 1.0 : 1.0 - WATER_FLOW_STRETCH * smoothstep(0.0, WATER_FLOW_FAST, waterFlowSpeed());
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
  WaterWaveNormal first = waterFilteredDetailHalf((fragTexCoord - phases.first) * scale, time, 0);
  vec2 turned = WATER_FLOW_RIPPLE_TURN * (fragTexCoord - phases.second);
  WaterWaveNormal second = waterFilteredDetailHalf(turned * scale, time, 1);
  vec2 secondSlope = transpose(WATER_FLOW_RIPPLE_TURN) * (second.slope * scale);
  float w = phases.weight;
  float rough = waterFlowRoughness();
  vec2 slope = (first.slope * scale * w + secondSlope * (1.0 - w)) * waterFlowContrast(w) * rough;
  return WaterWaveNormal(slope, (first.variance * w + second.variance * (1.0 - w)) * rough * rough);
}
// The ripples' normal in `frame` (worked out before any pixel of its quad may be discarded).
WaterNormal waterFlowNormal(WaterFlowFrame frame) {
  WaterWaveNormal ripples = waterFlowRipples(waterFlowPhases());
  float steep = waterFlowSteepness();
  vec2 slope = ripples.slope * steep;
  vec3 normal = normalize(frame.normal - slope.x * frame.across - slope.y * frame.along);
  float white = waterFlowWhite();
  return WaterNormal(normal, ripples.variance * steep * steep + WATER_FLOW_WHITE_VARIANCE * white * white);
}
WaterNormal waterFlowNormal() { return waterFlowNormal(waterFlowFrame()); }

// Foam's pattern at `p` (the flow's meters): broad streaks with a finer grain, the grain giving
// way to its mean where a pixel cannot resolve it.
float waterFlowPattern(vec2 p, vec2 broad, vec2 fine, float footprint, int octaves) {
  float resolved = 1.0 - smoothstep(WATER_FOAM_FILTER_START, WATER_FOAM_FILTER_END, footprint * fine.x);
  float grain = WATER_FOAM_MEAN_POROSITY;
  if (resolved > 0.0)
    grain = mix(grain, waterFlowNoise(p * fine + WATER_FOAM_GRAIN_OFFSET, octaves - 1), resolved);
  return mix(waterFlowNoise(p * broad, octaves), grain, WATER_FLOW_FINE_SHARE);
}
// A pattern scrolling with the flow, both phases mixed (0 to 1, a half on average).
float waterFlowMixed(vec2 broad, vec2 fine, float footprint, int octaves) {
  WaterFlowPhases phases = waterFlowPhases();
  float first = waterFlowPattern(fragTexCoord - phases.first, broad, fine, footprint, octaves);
  float second = waterFlowPattern(fragTexCoord - phases.second, broad, fine, footprint, octaves);
  float w = phases.weight;
  return HALF + (first * w + second * (1.0 - w) - HALF) * waterFlowContrast(w);
}
// How much of the water a pattern covers where it is `amount` white.
float waterFlowCover(vec2 broad, vec2 fine, float footprint, float amount) {
  float pattern = waterFlowMixed(broad, fine, footprint, WATER_FLOW_COVER_OCTAVES);
  float wander = (waterFoamNoise(fragTexCoord * WATER_FLOW_EDGE_FREQUENCY) - HALF) * WATER_FLOW_EDGE_JITTER;
  float edge = 1.0 - amount + wander;
  return smoothstep(edge - WATER_FLOW_FOAM_SOFTNESS, edge + WATER_FLOW_FOAM_SOFTNESS, pattern);
}
vec2 waterFoamFrequency() {
  return waterRadial() ? vec2(WATER_FLOW_POOL_FREQUENCY) : WATER_FLOW_FOAM_FREQUENCY;
}
// A river's foam: where it is white (steep, fast, at its banks), streaked along the flow.
float waterFlowFoam(float footprint) {
  float white = waterFlowWhite();
  if (white <= 0.0) return 0.0;
  return waterFlowCover(waterFoamFrequency(), WATER_FLOW_FINE_FREQUENCY, footprint, white) * WATER_FOAM_MAX_COVERAGE;
}

// Foam where flowing water meets rocks and banks: broken into patches that drift with the flow,
// not one line along the shore; shorter where the water runs into a rock, trailing on behind one
// (downstream of it) in its eddy, turning round as it goes.
const float WATER_SHORE_FRONT = 1.0;  // of the foam's width: where the water runs into the shore,
const float WATER_SHORE_WAKE = 2.5;   // and where it has passed it
const float WATER_SHORE_PATCH_FREQUENCY = 2.5;  // inverse meters: the patches it breaks into
const float WATER_SHORE_SWIRL = 4.0;   // radians an eddy turns its foam round for each meter behind the shore,
const float WATER_SHORE_EDDY = 0.25;   // on a circle this many meters across
const float WATER_SHORE_RAGGED = 1.2;  // how far its outer edge wanders in and out, of its reach
const float WATER_SHORE_CLING = 0.1;  // how much thicker it is against the shore than out in the water
const float WATER_SHORE_SOFTNESS = 0.2;
const float WATER_SHORE_SPARSE = 0.6;  // how much of the patches' range is not foam: it breaks up
const float WATER_FLOW_DEGENERATE = 1e-12;  // square meters a pixel: the flow's meters do not change here
const float WATER_FLOW_LEAST_LEVEL = 0.1;   // world meters a flow meter runs level, less: seen edge-on, no way
// The level way the water runs here, in the world: the flow's own direction carried from its
// meters to the world's by how both change across the screen, level (so a river's skirt, sloping
// down into its bank, runs the same way as the surface beside it, not its own triangles' way).
vec2 waterFlowWay() {
  mat2 toFlow = mat2(dFdx(fragTexCoord), dFdy(fragTexCoord));
  mat2 toLevel = mat2(dFdx(fragPosition).xz, dFdy(fragPosition).xz);
  if (abs(determinant(toFlow)) <= WATER_FLOW_DEGENERATE) return vec2(0.0);
  vec2 way = toLevel * inverse(toFlow) * waterFlowDirection();
  float level = length(way);  // (about one: the flow's meters are the world's)
  return level > WATER_FLOW_LEAST_LEVEL ? way / level : vec2(0.0);
}
// The foam's patches round the shore, drifting with the flow (both phases mixed), each carried
// `turn` radians round a small circle (in an eddy).
float waterShorePatches(float turn) {
  WaterFlowPhases phases = waterFlowPhases();
  vec2 swirl = fragTexCoord + vec2(cos(turn), sin(turn)) * WATER_SHORE_EDDY;
  float first = waterFoamNoise((swirl - phases.first) * WATER_SHORE_PATCH_FREQUENCY);
  float second = waterFoamNoise((swirl - phases.second) * WATER_SHORE_PATCH_FREQUENCY);
  float w = phases.weight;
  return HALF + (first * w + second * (1.0 - w) - HALF) * waterFlowContrast(w);
}
float waterFlowShoreFarthest() { return waterSurface.x * WATER_SHORE_WAKE * (1.0 + WATER_SHORE_RAGGED * HALF); }
float waterFlowShoreFoam(float distance, vec2 away, float footprint) {
  vec2 way = waterFlowWay();  // (derivatives: before any pixel returns)
  if (waterFoamUnsupported(distance) || distance > waterFlowShoreFarthest()) return 0.0;
  float wake = smoothstep(-1.0, 1.0, dot(away, way));  // 1 straight downstream of the shore
  float reach = waterSurface.x * mix(WATER_SHORE_FRONT, WATER_SHORE_WAKE, wake);
  if (distance > reach * (1.0 + WATER_SHORE_RAGGED * HALF)) return 0.0;
  float patches = waterShorePatches(distance * WATER_SHORE_SWIRL * wake);
  float outward = distance / reach + (HALF - patches) * WATER_SHORE_RAGGED;
  float cling = (1.0 - clamp(outward, 0.0, 1.0)) * WATER_SHORE_CLING;
  float cover = smoothstep(WATER_SHORE_SPARSE - WATER_SHORE_SOFTNESS, WATER_SHORE_SPARSE + WATER_SHORE_SOFTNESS, patches + cling);
  float pores = waterFoamPores(fragTexCoord * WATER_FOAM_GRAIN_FREQUENCY + WATER_FOAM_GRAIN_OFFSET,
                               footprint * WATER_FOAM_GRAIN_FREQUENCY);  // porous, not a flat white sheet
  float contact = min(WATER_FOAM_CONTACT_FADE, waterSurface.x * WATER_FOAM_CONTACT_SHARE);
  return smoothstep(0.0, contact, distance) * (1.0 - smoothstep(0.0, 1.0, outward)) * cover * pores * WATER_FOAM_MAX_COVERAGE;
}

// How much air a falling sheet has taken in: none where it leaves the lip slowly, all when fast, and
// sooner the more readily it takes it in (its aeration).
float waterSheetWhite() {
  return smoothstep(WATER_SHEET_CLEAR_SPEED, WATER_SHEET_WHITE_SPEED, waterFlowSpeed() * waterFlow.w);
}
// A falling sheet at this pixel: how much of what is behind it hides, how white it is, and how
// far into a rope (1) or a hollow between ropes (0) it is.
struct WaterSheet {
  float cover;
  float white;
  float rope;
};
// Where a broken sheet holds together in clumps, flowing down with it (both phases, so it never jumps).
float waterSheetClumps() {
  WaterFlowPhases phases = waterFlowPhases();
  float first = waterFlowNoise((fragTexCoord - phases.first) * WATER_SHEET_CLUMP_FREQUENCY, WATER_SHEET_OCTAVES - 1);
  float second = waterFlowNoise((fragTexCoord - phases.second) * WATER_SHEET_CLUMP_FREQUENCY, WATER_SHEET_OCTAVES - 1);
  float w = phases.weight;
  return HALF + (first * w + second * (1.0 - w) - HALF) * waterFlowContrast(w);
}
WaterSheet waterSheet(float footprint) {
  float broken = 1.0 - waterFlowWhite();  // the mesh: 0 where the sheet is whole
  vec2 fine = WATER_SHEET_FINE_FREQUENCY * vec2(1.0, 1.0 + WATER_SHEET_DROPS * broken);
  float rope = waterFlowMixed(WATER_SHEET_FREQUENCY, fine, footprint, WATER_SHEET_OCTAVES);
  float clumps = broken > 0.0 ? waterSheetClumps() : HALF;
  float threshold = mix(WATER_SHEET_WHOLE, WATER_SHEET_BROKEN, broken) + (HALF - clumps) * WATER_SHEET_CLUMPING * broken;
  float whole = smoothstep(threshold - WATER_SHEET_SOFTNESS, threshold + WATER_SHEET_SOFTNESS, rope);
  float white = waterSheetWhite() * mix(WATER_SHEET_CLEAR_HOLLOWS, 1.0, rope);
  float thickness = mix(1.0 - WATER_SHEET_THIN, 1.0, rope);
  float feather = smoothstep(0.0, WATER_SHEET_FEATHER, 1.0 - broken);  // to nothing at the mesh's edges
  float start = smoothstep(0.0, WATER_SHEET_START_FEATHER, fragTexCoord.y);  // melting into the river
  float thinned = smoothstep(WATER_SHEET_CLEAR_SPEED, WATER_SHEET_THIN_SPEED, waterFlowSpeed());
  float clear = mix(WATER_SHEET_LIP_COVER, WATER_SHEET_CLEAR_COVER, thinned);
  return WaterSheet(whole * thickness * feather * start * mix(clear, 1.0, white), white, rope);
}
// How much of what is behind a pool's foam hides, feathered out to its rim.
float waterPoolCover(float footprint) {
  float white = waterFlowWhite();
  float feather = smoothstep(0.0, WATER_LAYER_FEATHER, white);
  return waterFlowCover(waterFoamFrequency(), WATER_FLOW_FINE_FREQUENCY, footprint, white) * WATER_POOL_COVER * feather;
}
// The light a sheet gets: how much of the sun reaches it, and the light from all around its face,
// as much as the rock it falls down and the gorge round it let through (their ambient occlusion).
struct WaterSheetShade {
  vec3 toSun;
  float sunlit;
  float open;
  vec3 around;
};
WaterSheetShade waterSheetShade(vec3 n) {
  vec3 toSun = normalize(-sunDirection);
  float open = screenShadeHere().x;
  return WaterSheetShade(toSun, sunVisibility(fragPosition, n, toSun), open,
                         waterAmbientIrradiance(n) * ambientStrength * open);
}
// Foam's light, the sun wrapping round falling water and missing what faces away from it.
vec3 waterSheetFoamLight(vec3 n, WaterSheetShade light) {
  float facing = clamp((dot(n, light.toSun) + WATER_SHEET_WRAP) / (1.0 + WATER_SHEET_WRAP), 0.0, 1.0);
  return (light.around + sunColor * facing * light.sunlit) * WATER_SHEET_FOAM_ALBEDO;
}
// Clear water's own light: the glint of the sky and sun on its smooth face over its body color.
vec3 waterClearLight(vec3 n, vec3 v, WaterSheetShade light) {
  vec3 f0 = vec3(WATER_F0);
  vec3 glint = ambientLight(n, v, vec3(0.0), f0, WATER_SHEET_GLASS_ROUGHNESS, 1.0) * ambientStrength * light.open +
    shade(n, v, light.toSun, sunColor * PI, vec3(0.0), f0, WATER_SHEET_GLASS_ROUGHNESS, 1.0) * light.sunlit;
  return colDiffuse.rgb * (light.around + sunColor * max(light.toSun.y, 0.0) * light.sunlit) + glint;
}
// A sheet's own light: clear water and white water as much as it is of each.
vec3 waterSheetLight(vec3 n, vec3 v, WaterSheet sheet) {
  WaterSheetShade light = waterSheetShade(n);
  vec3 own = vec3(0.0);
  if (sheet.white < 1.0) own = waterClearLight(n, v, light) * (1.0 - sheet.white);
  if (sheet.white > 0.0)
    own += waterSheetFoamLight(n, light) * mix(1.0 - WATER_SHEET_HOLLOW, 1.0, sheet.rope) * sheet.white;
  return own;
}
// A layer as it reaches the eye: through the air between, its cover as its alpha. Its cover is
// worked out first: what it does not cover costs no light. A pool's foam is lit through its own
// face (it is rough: ripples would not show); a sheet (white water and clear) through its own face,
// its ropes lit and the hollows between them in their shade.
vec4 waterLayerPixel() {
  vec3 dx = dFdx(fragPosition);
  vec3 dy = dFdy(fragPosition);
  float footprint = max(length(dx), length(dy));
  WaterFlowFrame frame = waterFlowFrame();  // derivatives before the discard: they need the whole quad
  WaterSheet sheet = waterPool() ? WaterSheet(waterPoolCover(footprint), 1.0, 1.0) : waterSheet(footprint);
  if (sheet.cover < WATER_LAYER_CUTOFF) discard;
  vec3 v = normalize(viewPos - fragPosition);
  vec3 own;
  if (waterPool())
    own = waterFoamLight(frame.normal, v, waterSunlit());  // foam is rough: its ripples do not show
  else
    own = waterSheetLight(frame.normal, v, sheet);
  Air air = airTo(fragPosition);
  own = own * air.through + air.glow * (1.0 - air.through);
#ifdef ATMOSPHERE
  vec4 atmosphere = atmosphereTo(fragPosition);
  own = own * atmosphere.a + atmosphere.rgb;
#endif
  return vec4(own, sheet.cover);
}
vec4 waterPixel() { return waterLayer() ? waterLayerPixel() : vec4(waterColor(), 1.0); }
)GLSL";
}  // namespace redgem::shaders
