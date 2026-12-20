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
uniform vec3 waterRopes;  // a falling sheet's ropes: how many times as many a meter across and along as
                          // usual, and how irregular they are (0 each like the next, 1 most)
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
const float WATER_FLOW_SLOW_RIPPLES = 0.5;  // of their steepness on still water,
const float WATER_FLOW_FAST_RIPPLES = 1.4;  // and on water running WATER_FLOW_FAST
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
// Irregular ropes: each moved across (wider and narrower, nearer and farther from the next), by noise
// that stays put as the water falls and changes slowly down the sheet too (so a rope meanders down the
// fall instead of running straight at its own offset), and broken off and started again at heights of
// its own, the gaps falling with the water.
const float WATER_ROPE_WANDER = 0.35;      // of the spacing: how far a rope strays across, most irregular,
const float WATER_ROPE_WANDER_SPAN = 0.4;  // ropes: how slowly that changes across (neighbors stray alike)
const float WATER_ROPE_WANDER_ROW = 7.3;   // cells: where in the noise it is read
const float WATER_ROPE_MEANDER = 0.48;     // inverse meters: how slowly it changes down the sheet, a bend
                                           // every two meters or so whatever the ropes' length
const float WATER_ROPE_BREAKS = 8.0;       // how many times as often along a rope it may break off,
const float WATER_ROPE_GAPS = 0.6;         // the share of the noise's range that is gaps, most irregular,
const float WATER_ROPE_GAP_SOFTNESS = 0.15;
const float WATER_ROPE_GAP_DEPTH = 0.9;    // and how far a rope sinks into the hollows there (the sheet
                                           // stays as whole: only its light and relief sink)
const float WATER_SHEET_DROPS = 1.0;        // how much shorter strands get where the sheet breaks up (more
                                            // and its frayed sides wave along short strands)
const float WATER_SHEET_CLEAR_SPEED = 2.0;  // m/s: a sheet this slow is clear water
const float WATER_SHEET_WHITE_SPEED = 7.0;  // and this fast all white
// Clear falling water is still thick: it hides most of what is behind it, glassy and dark with the
// water's own color. At the lip it is the river's whole depth bending over, hiding nearly all of it;
// it thins to the clear cover by this speed.
const float WATER_SHEET_CLEAR_COVER = 0.8;
const float WATER_SHEET_LIP_COVER = 0.95;
// White water is full of air, not solid: the most of what is behind it that it hides, so the rock
// and the light through it still show between its ropes.
const float WATER_SHEET_WHITE_COVER = 0.8;
const float WATER_SHEET_THIN_SPEED = 4.5;
const float WATER_SHEET_START_FEATHER = 0.5;  // meters from where it starts on the river (the
                                              // shortest way it starts before its lip)
// Where it starts is broken along its ropes, not cut straight across: a rope's crest fades in over
// this share of the start's feather, the hollows beside it over all of it (no later than the
// shortest way a sheet starts before its lip), so the crest is no flat slab.
const float WATER_SHEET_ROPE_START = 0.3;
const float WATER_SHEET_WHOLE = 0.08;      // the pattern's threshold where the sheet is solid (all of it
const float WATER_SHEET_BROKEN = 0.8;       // shows) and where it is all broken (only its ropes' crests)
const float WATER_SHEET_CLUMPING = 0.5;     // how much the clumps move that threshold where it breaks
const float WATER_SHEET_SOFTNESS = 0.1;
const float WATER_SHEET_FRAYED_SOFTNESS = 0.6;  // where it is all broken (its frayed sides): soft, not cut
const float WATER_SHEET_FEATHER = 0.5;  // how solid the mesh is before the sheet shows whole: its sides
                                        // thin out to nothing over half of it, never a cut-out edge
const float WATER_SHEET_THIN = 0.5;         // how much a rope's thin parts let through
const float WATER_SHEET_HOLLOW = 0.55;      // how dark the hollows between ropes are,
const float WATER_SHEET_CREST_LOW = 0.3;    // all of it up to this far into a rope,
const float WATER_SHEET_CREST_HIGH = 0.7;   // none from here on: a rope's edges are sharp
const float WATER_SHEET_CLEAR_HOLLOWS = 0.35;  // how white the hollows are of the ropes: clear water shows there
const float WATER_SHEET_WRAP = 0.35;        // light wrapping round the falling water
const float WATER_SHEET_FOAM_ALBEDO = 0.6;  // how much of the light white water sends back (it is wet)
const float WATER_SHEET_GLASS_ROUGHNESS = 0.12;  // clear falling water is smooth: it mirrors the sky
// Its ropes stand out of it: lit on the side toward the sun, shaded on the other. They are this many
// meters high for the pattern's whole range, and they flatten out where a pixel cannot resolve them.
const float WATER_SHEET_ROPE_HEIGHT = 0.2;
const float WATER_SHEET_RELIEF_START = 0.1;  // strands per pixel: all of their relief up to here,
const float WATER_SHEET_RELIEF_END = 0.4;    // none from here on
// White water is thick with air: the sun's light scatters on through it. Seen against the sun, a
// sheet glows round it, most where it is thin (in the hollows, where it breaks up); some light comes
// through whenever the sun is behind it.
const float WATER_SHEET_FORWARD = 1.6;       // of the sun's light sent on toward the eye straight through
const float WATER_SHEET_DIFFUSE_THROUGH = 0.3;  // of the sun behind it that comes through it anyway
const float WATER_SHEET_THICK = 0.4;         // how much of that a rope's thick middle lets through
const float WATER_SHEET_DEEP_TINT = 0.3;     // how much the hollows take the water's own color: light
                                             // coming back from deep in it, through clear water
// Fine streaks down it, and packets of air it falls in one after another, moving with it (inverse
// meters across and along): what shows how fast it falls, and keeps it from looking like a curtain.
// Ropes spaced wider (rope_spacing) get streaks as much wider in them, not as many fine ones as before
// between them; ropes spaced closer keep the usual streaks (finer would fade out nearer the eye).
const vec2 WATER_SHEET_STREAK_FREQUENCY = vec2(14.0, 0.8);
const vec2 WATER_SHEET_PACKET_FREQUENCY = vec2(2.5, 1.4);
const float WATER_SHEET_PACKING = 0.4;      // how much lighter and darker than the mean the packets are
const float WATER_SHEET_STREAKING = 0.35;    // how much lighter and darker than the mean the streaks are
const float WATER_LAYER_CUTOFF = 0.02;      // less cover than this is a hole
const float WATER_POOL_COVER = 0.75;        // the most of the water a pool's foam hides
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

// A river's field (scene/river_field.hpp): its water's velocity, foam and churn over its meters.
uniform sampler2D waterField;
uniform vec4 waterFieldFrame;  // its first texel's corner (across, along) and 1 over its size (0: none)
const float WATER_FIELD_VELOCITY_SPAN = 40.0;  // m/s from 0 to 1 of its velocities (renderer_water.cpp)
bool waterFieldShown() { return waterFieldFrame.z > 0.0; }
// The field at `at` (the river's meters): velocity across and along, foam, churn. (Its one level is
// read with no derivatives, so even where pixels round it are discarded.)
vec4 waterFieldAt(vec2 at) {
  vec4 texel = textureLod(waterField, (at - waterFieldFrame.xy) * waterFieldFrame.zw, 0.0);
  return vec4((texel.xy - HALF) * WATER_FIELD_VELOCITY_SPAN, texel.zw);
}
// The field here, none where there is none: read again wherever it is needed (one read is cheap; a
// value kept from the normal to the foam would hold registers through all of the lighting between).
vec4 waterFieldHere() { return waterFieldShown() ? waterFieldAt(fragTexCoord) : vec4(0.0); }
// Running water stands lower where it runs faster (Bernoulli): it piles up before a rock, where it
// slows, and dips beside it, where it speeds past. Its height here (meters, under the still level).
const float WATER_HEAVE_MOST_SLOPE = 0.35;  // its slope at most (steeper is a hydraulic jump: churn)
const float WATER_HEAVE_LEAST_AREA = 1.0e-12;  // square meters a pixel covers of the river, at the least
float waterFieldHeight() {
  vec2 velocity = waterFieldHere().xy;
  return -dot(velocity, velocity) / (2.0 * WATER_GRAVITY);
}
// How much it rises a meter across and along the river here (none with no field): its change
// across the screen turned into the river's meters (no more reads of the field).
vec2 waterFieldSlope() {
  if (!waterFieldShown()) return vec2(0.0);
  float height = waterFieldHeight();
  vec2 screen = vec2(dFdx(height), dFdy(height));
  vec2 dux = dFdx(fragTexCoord);
  vec2 duy = dFdy(fragTexCoord);
  float area = dux.x * duy.y - duy.x * dux.y;
  if (abs(area) < WATER_HEAVE_LEAST_AREA) return vec2(0.0);  // (seen edge on)
  vec2 slope = vec2(screen.x * duy.y - screen.y * dux.y, screen.y * dux.x - screen.x * duy.x) / area;
  float steep = length(slope);
  return steep > WATER_HEAVE_MOST_SLOPE ? slope * (WATER_HEAVE_MOST_SLOPE / steep) : slope;
}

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
// How fast and which way the water runs here (m/s across and along): its field's, or evenly along.
vec2 waterFlowVelocity() {
  if (waterFieldShown() && !waterRadial()) return waterFieldHere().xy;
  return waterFlowDirection() * waterFlowSpeed();
}
float waterFlowPace() { return length(waterFlowVelocity()); }
WaterFlowPhases waterFlowPhases() {
  vec2 velocity = waterFlowVelocity();
  float phase = fract(waterClock.x / WATER_FLOW_PERIOD);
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
  float stretch = waterRadial() ? 1.0 : 1.0 - WATER_FLOW_STRETCH * smoothstep(0.0, WATER_FLOW_FAST, waterFlowPace());
  return vec2(1.0, 1.0 / stretch) * (WATER_FLOW_DETAIL_LENGTH / max(waterFlow.z, WATER_MIN_LENGTH));
}
// How white the water is for its ripples: its mesh's, or where its field says it churns.
float waterFlowRough() { return max(waterFlowWhite(), waterFieldHere().w); }
// Its ripples are as steep as their height and length say, WATER_FLOW_SLOW_RIPPLES of that on still
// water up to WATER_FLOW_FAST_RIPPLES on fast, and steeper still where it is white or churning.
float waterFlowSteepness() {
  float steep = waterFlow.y / max(waterFlow.z, WATER_MIN_LENGTH) * WATER_FLOW_SLOPE_SCALE;
  float pace = mix(WATER_FLOW_SLOW_RIPPLES, WATER_FLOW_FAST_RIPPLES, smoothstep(0.0, WATER_FLOW_FAST, waterFlowPace()));
  return min(steep * pace * (1.0 + WATER_FLOW_WHITE_RIPPLES * waterFlowRough()), WATER_FLOW_MAX_SLOPE);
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
  WaterWaveNormal first = waterFilteredDetailHalf((fragTexCoord - phases.first) * scale, waterClock.x, 0);
  vec2 turned = WATER_FLOW_RIPPLE_TURN * (fragTexCoord - phases.second);
  WaterWaveNormal second = waterFilteredDetailHalf(turned * scale, waterClock.x, 1);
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
  vec2 slope = ripples.slope * steep + waterFieldSlope();
  vec3 normal = normalize(frame.normal - slope.x * frame.across - slope.y * frame.along);
  float white = waterFlowRough();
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
// A pattern scrolling with the flow at `at` (the flow's meters), both phases mixed (0 to 1, a half on
// average).
float waterFlowMixed(vec2 at, vec2 broad, vec2 fine, float footprint, int octaves) {
  WaterFlowPhases phases = waterFlowPhases();
  float first = waterFlowPattern(at - phases.first, broad, fine, footprint, octaves);
  float second = waterFlowPattern(at - phases.second, broad, fine, footprint, octaves);
  float w = phases.weight;
  return HALF + (first * w + second * (1.0 - w) - HALF) * waterFlowContrast(w);
}
float waterFlowMixed(vec2 broad, vec2 fine, float footprint, int octaves) {
  return waterFlowMixed(fragTexCoord, broad, fine, footprint, octaves);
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
// Foam on a river with a field: as much as the field carries here, carried with the flow and laid
// as foam lies on running water: a lace of thin threads drawn out along the flow (where its noise
// crosses its middle), only their finest where there is little foam, widening into sheets with
// holes where there is much, a fine grain of bubbles through all of it.
const vec2 WATER_LACE_FREQUENCY = vec2(3.0, 0.75);  // inverse meters across and along: the lace's cells
const float WATER_LACE_LEAST = 0.02;     // less foam than this shows none
// A thread is where the noise is within this much of its middle, all foam (the noise is seldom
// farther from it than this: the threads have widened into a sheet).
const float WATER_LACE_WIDEST = 0.25;
const float WATER_LACE_SOFTNESS = 0.03;  // how soft a thread's edges are (of the noise), at the least:
const float WATER_LACE_BLUR = 0.6;       // softer by this much of a cell a pixel spans (the noise changes
                                         // about that much a cell), so a thread thinner than a pixel
                                         // fades out evenly instead of breaking into specks
const float WATER_LACE_FINE_WIDTH = 0.6;  // the finer octave's threads, this much thinner
const float WATER_LACE_GRAIN_SHARE = 0.3;  // how much the bubbles' pores thin it
// How much of the lace at `p` (in cells) is thread, where its threads are `width` wide (of the
// noise): two octaves of them, each turned off the last; `amount` where a pixel cannot resolve them
// (`footprint`: the finer octave's cells a pixel spans).
float waterLaceThreads(vec2 p, float width, float amount, float footprint) {
  float resolved = 1.0 - smoothstep(WATER_FOAM_FILTER_START, WATER_FOAM_FILTER_END, footprint);
  if (resolved <= 0.0) return amount;
  float broad = abs(waterFoamNoise(p) - HALF);
  float fine = abs(waterFoamNoise(WATER_FLOW_TURN * p * WATER_FLOW_LACUNARITY + WATER_FLOW_OCTAVE_SHIFT) - HALF);
  float fineWidth = width * WATER_LACE_FINE_WIDTH;
  float soft = max(WATER_LACE_SOFTNESS, footprint / WATER_FLOW_LACUNARITY * WATER_LACE_BLUR);
  float fineSoft = max(WATER_LACE_SOFTNESS, footprint * WATER_LACE_BLUR);
  float threads = max(1.0 - smoothstep(width - soft, width + soft, broad),
                      1.0 - smoothstep(fineWidth - fineSoft, fineWidth + fineSoft, fine));
  return mix(amount, threads, resolved);
}
// The lace where the field carries `amount` of foam, carried with the flow (both phases mixed).
float waterLace(float amount, float footprint) {
  WaterFlowPhases phases = waterFlowPhases();
  float reach = footprint * WATER_LACE_FREQUENCY.x * WATER_FLOW_LACUNARITY;
  float width = amount * WATER_LACE_WIDEST;
  float first = waterLaceThreads((fragTexCoord - phases.first) * WATER_LACE_FREQUENCY, width, amount, reach);
  float second = waterLaceThreads((fragTexCoord - phases.second) * WATER_LACE_FREQUENCY, width, amount, reach);
  return mix(second, first, phases.weight);
}
float waterFieldFoam(float footprint) {
  float amount = waterFieldHere().z;
  if (amount < WATER_LACE_LEAST) return 0.0;
  float lace = waterLace(amount, footprint);
  float pores = waterFoamPores(fragTexCoord * WATER_FOAM_GRAIN_FREQUENCY + WATER_FOAM_GRAIN_OFFSET,
                               footprint * WATER_FOAM_GRAIN_FREQUENCY);
  return lace * mix(1.0, pores, WATER_LACE_GRAIN_SHARE) * WATER_FOAM_MAX_COVERAGE;
}
// A river's foam: as much as its field carries, or where it is white (steep, fast, at its banks).
float waterFlowFoam(float footprint) {
  if (waterFieldShown() && !waterRadial()) return waterFieldFoam(footprint);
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
// A falling sheet at this pixel: how much of what is behind it hides, how white it is, how far into
// a rope (1) or a hollow between ropes (0) it is, how steeply its ropes rise across it (meters up for
// each meter across), and how much lighter or darker its white water is than on average (over 1).
struct WaterSheet {
  float cover;
  float white;
  float rope;
  float slope;
  float texture;
};
// Where a broken sheet holds together in clumps, flowing down with it (both phases, so it never jumps).
float waterSheetClumps() {
  WaterFlowPhases phases = waterFlowPhases();
  float first = waterFlowNoise((fragTexCoord - phases.first) * WATER_SHEET_CLUMP_FREQUENCY, WATER_SHEET_OCTAVES - 1);
  float second = waterFlowNoise((fragTexCoord - phases.second) * WATER_SHEET_CLUMP_FREQUENCY, WATER_SHEET_OCTAVES - 1);
  float w = phases.weight;
  return HALF + (first * w + second * (1.0 - w) - HALF) * waterFlowContrast(w);
}
// Where the point `at` of a sheet (its meters) falls on its ropes' pattern of `ropes` (a meter):
// moved across as much as they are irregular.
vec2 waterRopeAt(vec2 at, vec2 ropes) {
  if (waterRopes.z <= 0.0) return at;
  vec2 cell = vec2(at.x * ropes.x * WATER_ROPE_WANDER_SPAN, at.y * WATER_ROPE_MEANDER + WATER_ROPE_WANDER_ROW);
  float wander = (waterFoamNoise(cell) - HALF) / HALF;
  return vec2(at.x + waterRopes.z * wander * WATER_ROPE_WANDER / ropes.x, at.y);
}
// How much of an irregular rope is left at `at` (1 all of it): gaps where it has broken off, at heights
// of its own, falling with the water (both phases, so they never jump).
float waterRopeLeft(vec2 at, vec2 ropes) {
  if (waterRopes.z <= 0.0) return 1.0;
  WaterFlowPhases phases = waterFlowPhases();
  vec2 frequency = vec2(ropes.x, ropes.y * WATER_ROPE_BREAKS);
  float here = mix(waterFoamNoise((at - phases.second) * frequency), waterFoamNoise((at - phases.first) * frequency),
                   phases.weight);
  float gaps = waterRopes.z * WATER_ROPE_GAPS;
  return smoothstep(gaps - WATER_ROPE_GAP_SOFTNESS, gaps + WATER_ROPE_GAP_SOFTNESS, here);
}
// How steeply the ropes rise across the sheet here: how `rope` changes a meter across, from how it and
// the sheet's meters change from this pixel to the next (no second look at the pattern a little way
// over: every surface is drawn with the lit shader, and keeping the layers small keeps it fast), as
// high as the ropes are, flattening out where they are too fine to resolve.
float waterSheetSlope(float rope, vec2 fine, float footprint) {
  vec2 change = vec2(dFdx(rope), dFdy(rope));  // (derivatives: before any pixel returns)
  vec2 across = vec2(dFdx(fragTexCoord.x), dFdy(fragTexCoord.x));
  vec2 along = vec2(dFdx(fragTexCoord.y), dFdy(fragTexCoord.y));
  float relief = 1.0 - smoothstep(WATER_SHEET_RELIEF_START, WATER_SHEET_RELIEF_END, footprint * fine.x);
  float turn = across.x * along.y - across.y * along.x;  // (meters a pixel, squared: never 0 on a face seen)
  if (relief <= 0.0 || abs(turn) < WATER_FLOW_DEGENERATE) return 0.0;
  return (change.x * along.y - change.y * along.x) / turn * WATER_SHEET_ROPE_HEIGHT * relief;
}
// A pattern of `frequency` moving down the sheet with it (0 to 1), its mean where a pixel cannot
// resolve it.
float waterSheetMoving(vec2 frequency, float footprint) {
  float resolved = 1.0 - smoothstep(WATER_FOAM_FILTER_START, WATER_FOAM_FILTER_END, footprint * frequency.x);
  if (resolved <= 0.0) return HALF;
  WaterFlowPhases phases = waterFlowPhases();
  float first = waterFoamNoise((fragTexCoord - phases.first) * frequency);
  float second = waterFoamNoise((fragTexCoord - phases.second) * frequency + WATER_FLOW_PHASE_SHIFT);
  float w = phases.weight;
  return HALF + (first * w + second * (1.0 - w) - HALF) * waterFlowContrast(w) * resolved;
}
// How much lighter (over 1) or darker white water is here than on average: its fine streaks, and the
// packets of air it falls in, one after another.
float waterSheetTexture(float footprint) {
  float streaks = waterSheetMoving(WATER_SHEET_STREAK_FREQUENCY * vec2(min(waterRopes.x, 1.0), 1.0), footprint) - HALF;
  float packets = smoothstep(0.0, 1.0, waterSheetMoving(WATER_SHEET_PACKET_FREQUENCY, footprint)) - HALF;
  return 1.0 + (streaks * WATER_SHEET_STREAKING + packets * WATER_SHEET_PACKING) / HALF;  // (each half a range)
}
WaterSheet waterSheet(float footprint) {
  float broken = 1.0 - waterFlowWhite();  // the mesh: 0 where the sheet is whole
  vec2 ropes = WATER_SHEET_FREQUENCY * waterRopes.xy;
  vec2 fine = WATER_SHEET_FINE_FREQUENCY * waterRopes.xy * vec2(1.0, 1.0 + WATER_SHEET_DROPS * broken);
  float reach = footprint * max(1.0, fine.y / fine.x);  // (short ropes' strands may be finer along than across)
  vec2 at = waterRopeAt(fragTexCoord, ropes);
  float pattern = waterFlowMixed(at, ropes, fine, reach, WATER_SHEET_OCTAVES);
  float rope = pattern * mix(1.0 - WATER_ROPE_GAP_DEPTH, 1.0, waterRopeLeft(at, ropes));
  float slope = waterSheetSlope(rope, fine, reach);
  float clumps = broken > 0.0 ? waterSheetClumps() : HALF;
  float threshold = mix(WATER_SHEET_WHOLE, WATER_SHEET_BROKEN, broken) + (HALF - clumps) * WATER_SHEET_CLUMPING * broken;
  float softness = mix(WATER_SHEET_SOFTNESS, WATER_SHEET_FRAYED_SOFTNESS, broken);
  float whole = smoothstep(threshold - softness, threshold + softness, pattern);
  float white = waterSheetWhite() * mix(WATER_SHEET_CLEAR_HOLLOWS, 1.0, rope);
  float thickness = mix(1.0 - WATER_SHEET_THIN, 1.0, rope);
  float feather = smoothstep(0.0, WATER_SHEET_FEATHER, 1.0 - broken);  // to nothing at the mesh's edges
  float starting = WATER_SHEET_START_FEATHER * mix(1.0, WATER_SHEET_ROPE_START, rope);  // (ropes first)
  float start = smoothstep(0.0, starting, fragTexCoord.y);                             // melting into the river
  float thinned = smoothstep(WATER_SHEET_CLEAR_SPEED, WATER_SHEET_THIN_SPEED, waterFlowSpeed());
  float clear = mix(WATER_SHEET_LIP_COVER, WATER_SHEET_CLEAR_COVER, thinned);
  float cover = whole * thickness * feather * start * mix(clear, WATER_SHEET_WHITE_COVER, white);
  return WaterSheet(cover, white, rope, slope, waterSheetTexture(footprint));
}
// A pool churns where the sheet plunges in: boils of white water well up and roll over, the darker
// water between them showing. Two layers of them drift different ways and change shape as they pass
// over each other; their heights light the foam on their sides.
const float WATER_POOL_BOIL_FREQUENCY = 0.8;  // inverse meters: the boils
const float WATER_POOL_BOIL_FINER = 2.1;      // the second layer's, this much finer
const vec2 WATER_POOL_BOIL_DRIFT = vec2(0.45, -0.3);  // m/s each layer drifts (the second turned round)
const vec2 WATER_POOL_BOIL_SHIFT = vec2(3.7, 8.3);    // cells: the second layer is another
const float WATER_POOL_BROAD_SHARE = 0.6;     // of a boil's height, the broader layer's
const float WATER_POOL_BOIL_LOW = 0.2;        // the layers' sum where the seams are lowest,
const float WATER_POOL_BOIL_TOP = 0.8;        // and where a boil is at its top
const float WATER_POOL_SEAMS = 0.75;          // how much the seams between boils thin the foam
const float WATER_POOL_BOIL_HEIGHT = 0.35;    // meters a boil wells up over the seams
const float WATER_POOL_BOIL_STEP = 0.1;       // meters: how far apart its slope is taken
const float WATER_POOL_BOIL_START = 0.15;     // boils per pixel: all of their relief up to here,
const float WATER_POOL_BOIL_END = 0.5;        // none from here on
// How high the boils stand at `p` (level world meters), 0 to 1.
float waterPoolBoil(vec2 p) {
  float broad = waterFoamNoise(p * WATER_POOL_BOIL_FREQUENCY + waterClock.x * WATER_POOL_BOIL_DRIFT);
  vec2 turned = WATER_FLOW_TURN * p * WATER_POOL_BOIL_FREQUENCY * WATER_POOL_BOIL_FINER;
  float fine = waterFoamNoise(turned - waterClock.x * WATER_POOL_BOIL_DRIFT.yx + WATER_POOL_BOIL_SHIFT);
  return smoothstep(WATER_POOL_BOIL_LOW, WATER_POOL_BOIL_TOP, mix(fine, broad, WATER_POOL_BROAD_SHARE));
}
// The pool's face (`level`, facing the eye) tilted by its boils where they stand `boil` high (level
// where a pixel cannot resolve them).
vec3 waterPoolNormal(vec3 level, float boil, float footprint) {
  float relief = 1.0 - smoothstep(WATER_POOL_BOIL_START, WATER_POOL_BOIL_END, footprint * WATER_POOL_BOIL_FREQUENCY);
  if (relief <= 0.0) return level;
  float east = waterPoolBoil(fragPosition.xz + vec2(WATER_POOL_BOIL_STEP, 0.0));
  float south = waterPoolBoil(fragPosition.xz + vec2(0.0, WATER_POOL_BOIL_STEP));
  vec2 slope = vec2(east - boil, south - boil) / WATER_POOL_BOIL_STEP * WATER_POOL_BOIL_HEIGHT * relief;
  return normalize(level - vec3(slope.x, 0.0, slope.y));
}
// How much of what is behind a pool's foam hides, feathered out to its rim and thinned in the seams
// between its boils (less so out at its rim, where it is thin already).
float waterPoolCover(float footprint, float boil) {
  float white = waterFlowWhite();
  float feather = smoothstep(0.0, WATER_LAYER_FEATHER, white);
  float seams = mix(1.0 - WATER_POOL_SEAMS * feather, 1.0, boil);
  return waterFlowCover(waterFoamFrequency(), WATER_FLOW_FINE_FREQUENCY, footprint, white) * WATER_POOL_COVER * feather * seams;
}
// The light a sheet gets: how much of the sun reaches it, and the light from all around its face,
// as much as the rock it falls down and the gorge round it let through (their ambient occlusion).
struct WaterSheetShade {
  vec3 toSun;
  float sunlit;
  float open;
  vec3 around;
};
// How much of the sun one cascade lets reach a layer here (1 lit), its shadow's edges filtered as a
// far cascade's are.
float waterLayerCascadeLit(int cascade, vec3 n, vec3 toSun) {
  float scale = shadowScales[cascade];
  vec3 coords = shadowCoords(cascade, fragPosition + n * SHADOW_NORMAL_OFFSET * scale);
  if (coords.z > 1.0) return 1.0;
  float bias = max(SHADOW_SLOPE_BIAS * (1.0 - max(dot(n, toSun), 0.0)), SHADOW_MIN_BIAS) * scale / shadowDepthRange;
  vec4 tile = shadowTiles[cascade];
  float lit = filteredShadow(tile.xy + coords.xy * tile.zw, coords.z - bias);
  return mix(1.0, lit, smoothstep(0.0, SHADOW_FADE, edgeDistance(coords)));
}
// How much of the sun reaches a layer here. Never the soft shadows' search for their casters: a
// second one in the lit shader, which draws every surface, tips the card into running the layers
// several times slower, and spray and foam blur a shadow's edge anyway.
float waterLayerSunlit(vec3 n, vec3 toSun) {
  if (shadowStrength <= 0.0) return 1.0;
  float toNext;
  int cascade = cascadeOf(fragPosition, toNext);
  float lit = waterLayerCascadeLit(cascade, n, toSun);
  if (toNext > 0.0) lit = mix(lit, waterLayerCascadeLit(cascade + 1, n, toSun), toNext);
  return mix(1.0, lit, shadowStrength);
}
WaterSheetShade waterSheetShade(vec3 n) {
  vec3 toSun = normalize(-sunDirection);
  float open = screenShadeHere().x;
  return WaterSheetShade(toSun, waterLayerSunlit(n, toSun), open,
                         waterAmbientIrradiance(n) * ambientStrength * open);
}
// How much of the sun's light comes on through white water from behind it, seen `against` the sun
// this much (the cosine between the way to the eye and the sun's light): some whenever the sun is
// behind it, a glow round the sun, most where it is thin. (By the view alone, not the face's normal:
// every surface is drawn with this shader, and keeping what the layers hold on to small keeps the
// card from running all of them several times slower.)
float waterSheetThrough(float against, float rope) {
  float squared = against * against;
  float forward = squared * squared * squared;  // (a lobe of the sixth power round the sun)
  return mix(1.0, WATER_SHEET_THICK, rope) * (against * WATER_SHEET_DIFFUSE_THROUGH + forward * WATER_SHEET_FORWARD);
}
// Foam's light, `lit` as much as its shade lets (in a hollow, less): the sun wrapping round falling
// water and missing what faces away from it, and coming on through it from behind (`through`, of the
// sun's light).
vec3 waterSheetFoamLight(vec3 n, WaterSheetShade light, float lit, float through) {
  float facing = clamp((dot(n, light.toSun) + WATER_SHEET_WRAP) / (1.0 + WATER_SHEET_WRAP), 0.0, 1.0);
  vec3 sent = (light.around + sunColor * facing * light.sunlit) * WATER_SHEET_FOAM_ALBEDO * lit;
  return sent + sunColor * light.sunlit * through;
}
// White water's color: the hollows, light coming back from deep in it, take the water's own hue.
vec3 waterSheetTint(float rope) {
  vec3 hue = colDiffuse.rgb / max(max(colDiffuse.r, max(colDiffuse.g, colDiffuse.b)), EPSILON);
  return mix(vec3(1.0), hue, WATER_SHEET_DEEP_TINT * (1.0 - rope));
}
// Clear water's own light: the glint of the sky and sun on its smooth face over its body color.
vec3 waterClearLight(vec3 n, vec3 v, WaterSheetShade light) {
  vec3 f0 = vec3(WATER_F0);
  vec3 glint = ambientLight(n, v, vec3(0.0), f0, WATER_SHEET_GLASS_ROUGHNESS, 1.0) * ambientStrength * light.open +
    shade(n, v, light.toSun, sunColor * PI, vec3(0.0), f0, WATER_SHEET_GLASS_ROUGHNESS, 1.0) * light.sunlit;
  return colDiffuse.rgb * (light.around + sunColor * max(light.toSun.y, 0.0) * light.sunlit) + glint;
}
// White water's own light: lit round its ropes, the hollows between them in their shade and deeper in
// its color, the sun coming through it, its fine streaks lighter and darker.
vec3 waterSheetWhiteLight(vec3 n, vec3 v, WaterSheetShade light, WaterSheet sheet) {
  float crest = smoothstep(WATER_SHEET_CREST_LOW, WATER_SHEET_CREST_HIGH, sheet.rope);
  float through = waterSheetThrough(max(-dot(v, light.toSun), 0.0), sheet.rope);
  vec3 own = waterSheetFoamLight(n, light, mix(1.0 - WATER_SHEET_HOLLOW, 1.0, crest), through);
  return own * waterSheetTint(sheet.rope) * sheet.texture;
}
// A sheet's own light: clear water and white water as much as it is of each.
vec3 waterSheetLight(vec3 n, vec3 v, WaterSheetShade light, WaterSheet sheet) {
  vec3 own = vec3(0.0);
  if (sheet.white < 1.0) own = waterClearLight(n, v, light) * (1.0 - sheet.white);
  if (sheet.white > 0.0) own += waterSheetWhiteLight(n, v, light, sheet) * sheet.white;
  return own;
}
// A layer's face: a sheet's, its ropes standing out of it; a pool's, its boils.
vec3 waterLayerNormal(WaterFlowFrame frame, WaterSheet sheet, float footprint) {
  if (waterPool()) return waterPoolNormal(frame.normal, sheet.rope, footprint);
  return normalize(frame.normal - frame.across * sheet.slope);
}
// The sheet, or a pool's foam, at this pixel. A pool's foam is white all over, its boils as its
// ropes: lit as a sheet's white water is (one way of lighting for both keeps the lit shader small).
WaterSheet waterLayerHere(float footprint) {
  if (!waterPool()) return waterSheet(footprint);
  float boil = waterPoolBoil(fragPosition.xz);
  return WaterSheet(waterPoolCover(footprint, boil), 1.0, boil, 0.0, 1.0);
}
// A layer as it reaches the eye: through the air between, its cover as its alpha. Its cover is
// worked out first: what it does not cover costs no light. A pool's foam is lit on its boils (it is
// rough: ripples would not show), the seams between them in their shade; a sheet (white water and
// clear) on its ropes, the hollows between them in their shade.
vec4 waterLayerPixel() {
  vec3 dx = dFdx(fragPosition);
  vec3 dy = dFdy(fragPosition);
  float footprint = max(length(dx), length(dy));
  WaterFlowFrame frame = waterFlowFrame();  // derivatives before the discard: they need the whole quad
  WaterSheetShade light = waterSheetShade(frame.normal);
  WaterSheet sheet = waterLayerHere(footprint);
  if (sheet.cover < WATER_LAYER_CUTOFF) discard;
  vec3 v = normalize(viewPos - fragPosition);
  vec3 own = waterSheetLight(waterLayerNormal(frame, sheet, footprint), v, light, sheet);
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
