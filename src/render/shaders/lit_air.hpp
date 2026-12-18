#pragma once

// The lit fragment shader's air (see lit_fragment.hpp): what hides a surface on the way to the eye.
// A fog that can lie low and thin out going up, and a thin haze over long distances that takes blue
// out of the light first. Both are lit as the air is: by the sky's light from all around, and by the
// sun, most looking toward it; tinted by the fog's color.

namespace redgem::shaders {

// What the lit shader's air, the sky's (sky.hpp) and the particles' (particle.hpp) share: the fog's
// and the haze's settings, how fog throws sunlight toward the eye, and how much of a layer a ray
// crosses. Needs PI and sunDirection before it.
inline constexpr const char* kAirLayers = R"GLSL(
uniform vec3 fogColor;        // the air's tint: the share of each color of the light it throws on
uniform float fogDensity;     // per meter, at fogHeight
uniform float fogHeight;      // meters: where the fog is fogDensity thick
uniform float fogFalloff;     // per meter up, the fog thins by e this many times (0: as thick everywhere)
uniform float fogSunScatter;  // how much sunlight the fog throws on toward the eye (0: none)
uniform float hazeDensity;    // per meter at height 0: the thin air of long distances (0: none)
uniform float fogStart;       // meters from the eye with no air at all: no fog, haze or atmosphere's
uniform float fogRamp;        // meters past fogStart over which the air comes in (0: all at once)

const float HAZE_FALLOFF = 1.0 / 1200.0;           // the haze thins by e every 1200 m up
const vec3 HAZE_SPECTRUM = vec3(0.55, 0.75, 1.0);  // blue is scattered most, red least
const float SUN_FORWARD = 0.75;                    // how much fog throws light on rather than around
const float AIR_EXPONENT_LIMIT = 40.0;             // far below thick fog: as good as opaque already
const float LEVEL_RAY = 0.001;                     // a ray this little thinner or thicker counts as level

const float AIR_SHORTEST_RAMP = 1e-6;  // meters: a ramp of 0 comes in at once, as one this short

// A way through the air from `from` to `to`, `near` meters from the eye at `from`: where its air
// begins (past fogStart: what lies before is skipped, however thick a low fog is there), and the
// share of the air from there on that it goes through (less than 1 only over fogRamp).
struct AirWay {
  vec3 from;
  float share;
};

#ifdef AIR_FROM_EYE  // (the lit shader without a start: every meter from the eye)
float airMeters(float meters) { return meters; }
AirWay airWay(vec3 from, vec3 to, float near) { return AirWay(from, 1.0); }
#else

// The meters of air in the first `meters` from the eye: none before fogStart, coming in evenly over
// fogRamp (the first `ramped` meters past it count half on average), then every meter of it.
float airMeters(float meters) {
  float past = max(meters - fogStart, 0.0);
  float ramp = max(fogRamp, AIR_SHORTEST_RAMP);
  float ramped = min(past, ramp);
  return ramped * ramped / (2.0 * ramp) + (past - ramped);
}

AirWay airWay(vec3 from, vec3 to, float near) {
  float meters = length(to - from);
  float skipped = clamp(fogStart - near, 0.0, meters);  // (the meters before fogStart)
  float rest = max(meters - skipped, AIR_SHORTEST_RAMP);
  float share = (airMeters(near + meters) - airMeters(near + skipped)) / rest;
  return AirWay(mix(from, to, skipped / max(meters, AIR_SHORTEST_RAMP)), share);
}
#endif

// The share of sunlight fog throws toward the eye looking along `ray` (Henyey-Greenstein): most of
// it looking into the sun.
float sunPhase(vec3 ray) {
  float toward = dot(normalize(ray), normalize(-sunDirection));
  float g2 = SUN_FORWARD * SUN_FORWARD;
  return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * SUN_FORWARD * toward, 1.5));
}

// The share of a layer's thickness at its lower end that a ray rising `rise` (falloff times the
// meters it climbs, never below 0) meets on average: 1 for a level ray, less the steeper it climbs.
float averageThickness(float rise) {
  return rise < LEVEL_RAY ? 1.0 - 0.5 * rise : (1.0 - exp(-rise)) / rise;
}

// How much of a layer of fog the ray between two points goes through (its optical depth): a layer
// `density` thick at `base`, thinning by e every 1/falloff meters up. Taken from the ray's lower end,
// so that nothing overflows however high or low the ends are.
float layerDepth(float density, float falloff, float base, vec3 from, vec3 to) {
  if (density <= 0.0) return 0.0;
  float distance = length(to - from);
  if (falloff <= 0.0) return density * distance;
  float low = min(from.y, to.y);
  float atLow = density * exp(min(-falloff * (low - base), AIR_EXPONENT_LIMIT));
  return atLow * distance * averageThickness(falloff * abs(to.y - from.y));
}
)GLSL";

inline constexpr const char* kLitAir = R"GLSL(
// What the air between two points lets through of the far one's light, and the light it has of its
// own, seen from the near one.
struct Air {
  vec3 through;
  vec3 glow;
};

const vec3 AIR_UP = vec3(0.0, 1.0, 0.0);
const vec3 AIR_EAST = vec3(1.0, 0.0, 0.0);
const vec3 AIR_NORTH = vec3(0.0, 0.0, 1.0);
const float AIR_SIDES = 6.0;
// A grain of fog takes the sun as a white surface does on average over all its sides: a quarter.
const float AIR_SUN_AROUND = 0.25;
// Fog in a shadow: the steps the fog of a ray's first FOG_SHAFT_REACH meters from the eye is
// looked up at in the sun's shadow map (each at a point that changes from pixel to pixel and frame
// to frame, so the steps smooth into one another); past them, it is all lit (the shadow map reaches
// no farther, about). The last FOG_SHAFT_GAP meters before the surface are taken as lit: there the
// shadow map cannot tell the fog from the surface under it.
const int FOG_SHAFT_STEPS = 8;
const float FOG_SHAFT_REACH = 150.0;
const float FOG_SHAFT_GAP = 1.0;
const float FOG_SHAFT_BIAS = 0.05;   // meters a point of fog may be behind what the sun meets and still be lit
const float FOG_SHAFT_LEAST = 1e-4;  // of the light behind it, fog that hides less is not looked through

// The sky's light from every side, averaged: overhead, the horizon all around, and the ground.
vec3 skyAllAround() {
  vec3 level = skyAround(AIR_EAST) + skyAround(-AIR_EAST) + skyAround(AIR_NORTH) + skyAround(-AIR_NORTH);
  return (skyAround(AIR_UP) + skyAround(-AIR_UP) + level) / AIR_SIDES;
}

// The light the air throws toward the eye from all around it: the sky's and the ground's, and the
// sun's (`sunSeen` of it, color by color: the share not shadowed), as bright as a white surface they light.
vec3 airAround(vec3 sunSeen) { return skyAllAround() * ambientStrength + sunColor * AIR_SUN_AROUND * sunSeen; }

// Whether the sun reaches the point `p` of the air, by one texel of its shadow map: 1 outside it.
float sunReaches(vec3 p) {
  float toNext;
  int cascade = cascadeOf(p, toNext);
  vec3 coords = shadowCoords(cascade, p);
  if (coords.z > 1.0 || edgeDistance(coords) <= 0.0) return 1.0;
  vec4 tile = shadowTiles[cascade];
  float nearest = texture(shadowMap, tile.xy + coords.xy * tile.zw).r;
  return coords.z <= nearest + FOG_SHAFT_BIAS / shadowDepthRange ? 1.0 : 0.0;
}

// Whether the fog's sunlight is looked up in the sun's shadows: fog, the sun's shadows on, and not
// for the view model (anchored to the eye).
bool fogShafts() { return fogDensity > 0.0 && shadowStrength > 0.0 && shadowAnchor.w < HALF; }

// The fog's optical depth between the points `a` and `b` meters from the eye along `ray` (a unit
// vector from the eye), as much of it as has come in there (fogStart, fogRamp).
float fogBetween(vec3 ray, float a, float b) {
  float share = (airMeters(b) - airMeters(a)) / max(b - a, AIR_SHORTEST_RAMP);
  return layerDepth(fogDensity, fogFalloff, fogHeight, viewPos + ray * a, viewPos + ray * b) * share;
}

// Of the light the fog on the way to a point `meters` from the eye along `ray` throws toward the
// eye (as much as it hides of what lies behind: `hidden`), the share the sun lights, step by step
// from `first` meters on: each step's fog counts as much as it hides of what is behind it, less
// what the fog before it hides. `jitter` (0..1): where in its step each look is.
float fogSunSeen(vec3 ray, float first, float meters, float hidden, float jitter) {
  float last = min(meters - FOG_SHAFT_GAP, FOG_SHAFT_REACH);
  float span = (last - first) / float(FOG_SHAFT_STEPS);
  float depth = 0.0;
  float seen = 0.0;
  for (int i = 0; i < FOG_SHAFT_STEPS; ++i) {
    float a = first + span * float(i);
    float stepDepth = fogBetween(ray, a, a + span);
    seen += exp(-depth) * (1.0 - exp(-stepDepth)) * sunReaches(viewPos + ray * (a + span * jitter));
    depth += stepDepth;
  }
  return clamp((seen + max(exp(-depth) - (1.0 - hidden), 0.0)) / hidden, 0.0, 1.0);
}

// Whether the fog on the way to a point `meters` from the eye, hiding `hidden` of it and starting
// `first` meters from the eye, is looked through for its shadows: some of it within reach.
bool fogMarched(float hidden, float first, float meters) {
  return fogShafts() && hidden >= FOG_SHAFT_LEAST && first < min(meters - FOG_SHAFT_GAP, FOG_SHAFT_REACH);
}

// The share of the fog's sunlight on the way from the eye to `to` that its shadows let through, its
// air starting at `from` and the fog there `fog` deep (see airAlong); as strong as the scene's
// shadows are.
float fogSunShare(vec3 from, vec3 to, float fog, float jitter) {
  float hidden = 1.0 - exp(-fog);
  float meters = length(to - viewPos);
  float first = length(from - viewPos);
  if (!fogMarched(hidden, first, meters)) return 1.0;
  vec3 ray = (to - viewPos) / meters;
  return mix(1.0, fogSunSeen(ray, first, meters, hidden, jitter), shadowStrength);
}

// The air between two points, the near one `near` meters from the eye (see airWay); `jitter`: the
// noise the fog's shadows are looked up with (only for a way from the eye), or ALL_SUNLIT.
const float ALL_SUNLIT = -1.0;
Air airAlong(vec3 from, vec3 to, float near, float jitter) {
  AirWay way = airWay(from, to, near);
  float fog = layerDepth(fogDensity, fogFalloff, fogHeight, way.from, to) * way.share;
  vec3 haze = HAZE_SPECTRUM * layerDepth(hazeDensity, HAZE_FALLOFF, 0.0, way.from, to) * way.share;
  vec3 depth = vec3(fog) + haze;
  // Only the fog is lit by the sun toward the eye: its share of the air, color by color.
  vec3 fogShare = fog / max(depth, vec3(EPSILON));
  // The shadows are looked up for the fog alone: the haze, reaching far past them, keeps its sunlight.
  float sunSeen = jitter < 0.0 ? 1.0 : fogSunShare(way.from, to, fog, jitter);
  vec3 sunlit = sunColor * fogSunScatter * sunPhase(to - from) * fogShare * sunSeen;  // on top of airAround's
  return Air(exp(-depth), fogColor * (airAround(mix(vec3(1.0), vec3(sunSeen), fogShare)) + sunlit));
}

Air airBetween(vec3 from, vec3 to) {
  return airAlong(from, to, length(from - viewPos), ALL_SUNLIT);
}

// The air from the eye to `point`, as the pixel whose middle is `pixel` shows it.
Air airSeenAt(vec3 point, vec2 pixel) { return airAlong(viewPos, point, 0.0, noiseAt(pixel)); }
Air airTo(vec3 point) { return airSeenAt(point, gl_FragCoord.xy); }

#ifdef ATMOSPHERE
// The air of the atmosphere (atmosphere.hpp) between the eye and a point: what it lets through of
// the point's light, and its own.
vec4 atmosphereTo(vec3 point) {
  vec3 ray = point - viewPos;
  float meters = length(ray);
  return aerialAt(ray / max(meters, EPSILON), airMeters(meters));
}
#endif

// A surface's color as the eye sees it through the air: the fog near it, then the atmosphere.
vec3 throughAir(vec3 color, vec3 point) {
  Air air = airTo(point);
  color = color * air.through + air.glow * (1.0 - air.through);
#ifdef ATMOSPHERE
  vec4 atmosphere = atmosphereTo(point);
  color = color * atmosphere.a + atmosphere.rgb;
#endif
  return color;
}
)GLSL";

}  // namespace redgem::shaders
