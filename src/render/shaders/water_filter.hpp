#pragma once

// Fragment-only filtering: the geometric wave shape and its motion stay unchanged.
namespace redgem::shaders {
inline constexpr const char* kWaterFilter = R"GLSL(
const float WATER_NORMAL_FILTER_START = 0.5;  // unwrapped phase radians per pixel
const float WATER_NORMAL_FILTER_END = 2.0;
const float WATER_SLOPE_MEAN_SQUARE = 0.5;
struct WaterWaveNormal {
  vec2 slope;
  float variance;
};
// A wave's slope (the displacement's own gradient, see waterWaveGradient) where the pixel resolves
// its phase; what it cannot resolve becomes slope variance.
WaterWaveNormal waterFilteredWave(vec2 p, float clock, vec4 component, vec2 phases) {
  WaterWaveTerms wave = waterWaveTerms(p, clock, component, phases);
  float resolved = 1.0 - smoothstep(WATER_NORMAL_FILTER_START, WATER_NORMAL_FILTER_END, fwidth(wave.phase));
  vec3 envelope = wave.envelope;
  float energy = WATER_SLOPE_MEAN_SQUARE * wave.height * wave.height *
    (envelope.x * envelope.x * dot(wave.carrier, wave.carrier) + dot(envelope.yz, envelope.yz));
  return WaterWaveNormal(waterWaveGradient(wave) * resolved, energy * (1.0 - resolved * resolved));
}
WaterWaveNormal waterAddNormals(WaterWaveNormal a, WaterWaveNormal b) {
  return WaterWaveNormal(a.slope + b.slope, a.variance + b.variance);
}
// Finite log-band micro-height model. Equal L2 weights preserve the previous 0.30 slope energy.
const float WATER_DETAIL_CLOCK = 0.4;
const int WATER_DETAIL_COUNT = 12;
// (A table: see shader_tables.hpp.)
REDGEM_TABLE(WATER_DETAIL_COMPONENTS)
REDGEM_TABLE(WATER_DETAIL_PHASES)
WaterWaveNormal waterFilteredDetailWave(vec2 p, float clock, vec4 component, float offset) {
  float k = WATER_TAU / component.z;
  vec3 shape = waterPhase(p, component.xy, k);
  float phase = shape.x + offset - sqrt(WATER_GRAVITY * k) * clock * waterWaves.z * WATER_DETAIL_CLOCK;
  float resolved = 1.0 - smoothstep(WATER_NORMAL_FILTER_START, WATER_NORMAL_FILTER_END, fwidth(phase));
  vec2 gradient = shape.yz / k;
  vec2 slope = gradient * (cos(phase) * component.w * resolved);
  float energy = WATER_SLOPE_MEAN_SQUARE * component.w * component.w * dot(gradient, gradient);
  return WaterWaveNormal(slope, energy * (1.0 - resolved * resolved));
}
// How many times longer the ripples are than in the table, as steep: 1 on a pond or a lake, more where
// the traveling waves are so long that nothing would lie between the shortest of them and the
// longest ripple (an open sea would be smooth swells with one regular grain on them).
const float WATER_DETAIL_SHARE = 0.24;  // times longer, for each meter of the dominant wavelength
float waterDetailStretch() {
  return max(waterWaves.y * WATER_DETAIL_SHARE, 1.0);
}
// How far the longer ripples carry the shorter ones that ride on them, in the shorter one's lengths for
// each unit of slope: straight waves that cross unmoved weave a regular grid, which a wide sunlit sea
// shows. None on a pond, whose ripples are a few centimeters long.
const float WATER_DETAIL_DRAG = 1.1;
// How much of an open sea a water is: 0 a pond, toward 1 the longer its waves are.
float waterOpenness() { return 1.0 - 1.0 / waterDetailStretch(); }
// An open sea's ripples come in groups, as a real one's do: each strong here and weak a few crests on,
// in places of its own, its crests wandering. Even trains of them weave a regular grid over the sea.
const float WATER_GROUP_DEPTH = 1.5;
const float WATER_GROUP_MEAN_SQUARE = 0.25;  // of the product of two sines
const vec2 WATER_GROUP_FREQUENCY = vec2(0.17, 0.113);  // along and across the ripple, of its own
const float WATER_GROUP_WANDER = 1.3;  // radians
const float WATER_WANDER_FREQUENCY = 0.19;
struct WaterGroup {
  float strength;  // times the ripple's height
  float shift;     // radians its phase is moved
};
WaterGroup waterGroup(vec2 p, vec4 component, float offset) {
  float k = WATER_TAU / component.z;
  vec2 at = vec2(dot(p, component.xy), dot(p, vec2(-component.y, component.x))) * k;
  vec2 group = sin(at * WATER_GROUP_FREQUENCY + vec2(offset, offset * 2.0));
  float depth = WATER_GROUP_DEPTH * waterOpenness();
  float strength = (1.0 + depth * group.x * group.y) / sqrt(1.0 + depth * depth * WATER_GROUP_MEAN_SQUARE);
  float wander = sin(at.y * WATER_WANDER_FREQUENCY + offset * 3.0 + group.x);
  return WaterGroup(strength, WATER_GROUP_WANDER * waterOpenness() * wander);
}
WaterWaveNormal waterFilteredDetailShape(vec2 p, float clock) {
  float longer = waterDetailStretch();
  WaterWaveNormal detail = WaterWaveNormal(vec2(0.0), 0.0);
  float drag = WATER_DETAIL_DRAG * (1.0 - 1.0 / longer);
  for (int index = 0; index < WATER_DETAIL_COUNT; ++index) {
    vec4 component = WATER_DETAIL_COMPONENTS[index];
    component.z *= longer;
    vec2 carried = p + detail.slope * (drag * component.z);
    WaterGroup group = waterGroup(p, component, WATER_DETAIL_PHASES[index]);
    component.w *= group.strength;
    detail = waterAddNormals(detail, waterFilteredDetailWave(carried, clock, component, WATER_DETAIL_PHASES[index] + group.shift));
  }
  return detail;
}
// Every other one of the eight longest detail waves from `first` (0 or 1): half of them, their
// slopes scaled to keep the slope energy of those eight. Two such halves, of two flow phases mixed,
// make up the ripples of flowing water, whose four shortest waves its streaks and foam hide.
const int WATER_FLOW_DETAIL_COUNT = 8;
const float WATER_DETAIL_HALF_SLOPE = 1.41421356;  // sqrt(2)
WaterWaveNormal waterFilteredDetailHalf(vec2 p, float clock, int first) {
  WaterWaveNormal detail = WaterWaveNormal(vec2(0.0), 0.0);
  for (int index = first; index < WATER_FLOW_DETAIL_COUNT; index += 2)
    detail = waterAddNormals(detail, waterFilteredDetailWave(p, clock, WATER_DETAIL_COMPONENTS[index], WATER_DETAIL_PHASES[index]));
  return WaterWaveNormal(detail.slope * WATER_DETAIL_HALF_SLOPE, detail.variance * 2.0);
}
WaterWaveNormal waterFilteredShape(vec2 p, float clock) {
  WaterWaveNormal result = WaterWaveNormal(vec2(0.0), 0.0);
  for (int i = 0; i < WATER_WAVE_COUNT; ++i)
    result = waterAddNormals(result, waterFilteredWave(p, clock, WATER_COMPONENTS[i], WATER_PHASES[i]));
  return result;
}
)GLSL";
}  // namespace redgem::shaders
