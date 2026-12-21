#pragma once

// Refraction reads a separate snapshot of opaque HDR color and depth, never the active target.
namespace redgem::shaders {
inline constexpr const char* kLitWater = R"GLSL(
#ifdef WATER
uniform sampler2D waterBackground;
uniform sampler2D waterDepth;
uniform float waterReady;
// While see-through things under the water are drawn, before it (see draw_under_water): the depth
// of its surface, in front of which they are left out.
uniform sampler2D waterFront;
uniform float belowWater;
uniform vec3 waterAbsorption;
uniform vec3 waterSurface;  // local horizontal shore width in meters, refraction strength, whitecaps
uniform vec2 waterPlanes;
uniform mat4 matView;
uniform mat4 matProjection;
const float WATER_IOR = 1.333;
const float WATER_REFRACTION_SCALE = 0.035;  // default preserves the Snell-law projection
const float WATER_F0 = 0.02037;      // air/water interface, IOR 1.333
const float WATER_WIND_SCALE = 10.0;
const float WATER_MAX_RIPPLE_SLOPE = 0.35;
const float WATER_NORMAL_VARIANCE = 0.25;
const float WATER_UNRESOLVED_ROUGHNESS_LIMIT = 0.25;
const float WATER_DEPTH_LIMIT = 100.0;  // meters: no unbounded absorption path on sky pixels
const float WATER_FOAM_ROUGHNESS = 0.8;

float waterLinearDepth(float z) {
  float ndc = z * 2.0 - 1.0;
  return 2.0 * waterPlanes.x * waterPlanes.y /
    (waterPlanes.y + waterPlanes.x - ndc * (waterPlanes.y - waterPlanes.x));
}
struct WaterNormal {
  vec3 direction;
  float variance;
};
// Flowing water's (water_flow.hpp, after this): whether it flows, its normal, and its foam.
bool waterFlows();
// Whether this pixel of a see-through thing lies behind the water's surface (beyond it from the eye).
bool underWaterFront() { return gl_FragCoord.z > texelFetch(waterFront, ivec2(gl_FragCoord.xy), 0).r; }
bool waterFieldShown();
WaterNormal waterFlowNormal();
float waterFlowFoam(float footprint);
float waterFlowShoreFoam(float distance, vec2 away, float footprint);
WaterNormal waterNormal() {
  vec2 p = fragPosition.xz;
  float wind = clamp(waterWaves.x / max(waterWaves.y, WATER_MIN_LENGTH) * WATER_WIND_SCALE, 0.0, WATER_MAX_RIPPLE_SLOPE);
  WaterWaveNormal detail = waterFilteredDetailShape(p, waterClock.x);
  WaterWaveNormal macro = waterFilteredShape(p, waterClock.x);
  vec2 slope = macro.slope + waterCurrentRipples(p).yz + detail.slope * wind;
  vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));
  return WaterNormal(gl_FrontFacing ? normal : -normal, macro.variance + detail.variance * wind * wind);
}
// Ripples finer than a pixel roughen the sun's glint more the farther off it is: slope variance for
// each meter a pixel spans. (From the pixel's footprint, which changes smoothly across the screen, not
// from the normal's own change across a 2x2 block of pixels: that is one value a block, and cut the
// glints into hard-edged little plates.) What the water mirrors keeps its own roughness.
const float WATER_FOOTPRINT_VARIANCE = 0.3;
const float WATER_FOOTPRINT_MOST_VARIANCE = 0.015;
// The sun is a disc, not a point: its glint is spread over this much more roughness, so it is a
// broad, soft path of light and never single sharp pixels.
const float WATER_SUN_SPREAD = 0.2;
float waterRoughness(WaterNormal normal) {
  float variance = min(normal.variance * WATER_NORMAL_VARIANCE, WATER_UNRESOLVED_ROUGHNESS_LIMIT);
  return clamp(sqrt(roughness * roughness + variance), MIN_ROUGHNESS, 1.0);
}
// The ground a pixel of the water spans, in meters: set by waterColor.
float waterFootprint = 0.0;
float waterSunRoughness(float rough) {
  float far = min(waterFootprint * WATER_FOOTPRINT_VARIANCE, WATER_FOOTPRINT_MOST_VARIANCE);
  return min(sqrt(rough * rough + far + WATER_SUN_SPREAD * WATER_SUN_SPREAD), 1.0);
}
// The normal the water mirrors the sky with: a steep wave seen low would mirror what is under the
// horizon, which there is more water, itself mirroring the sky above it.
vec3 waterSkyNormal(vec3 n, vec3 v) {
  vec3 mirror = reflect(-v, n);
  bool mirrorsSky = n.y < 0.0 || mirror.y >= 0.0;
  return mirrorsSky ? n : normalize(vec3(mirror.x, -mirror.y, mirror.z) + v);
}
// How rough the water is to the sky it mirrors: an open sea's drawn ripples are longer than a pond's
// (waterDetailStretch), and the finer ones it has too, not drawn, blur what it mirrors. Without it the
// edges of the clouds cut its waves into flat, hard-edged patches. The sun's glint stays as it is.
const float WATER_SEA_BLUR = 0.38;
float waterSkyRoughness(float rough) { return min(rough + WATER_SEA_BLUR * waterOpenness(), 1.0); }
// The capture of the surroundings keeps, at the level a roughness reads, far sharper clouds than the
// sky's own picture blurred for that roughness: an open sea reads one as blurred as that.
const float WATER_SEA_AROUND_LOD = 5.0;
float waterAroundLod(float blurred) { return mix(blurred * REFLECTION_MAX_LOD, WATER_SEA_AROUND_LOD, waterOpenness()); }
// A wave's slope can face away from an eye that sees it past its crest, where the light it mirrors
// would come from under the water: it is turned until it is seen edge on.
const float WATER_LEAST_FACING = 0.02;
vec3 waterSeenNormal(vec3 n, vec3 v) { return normalize(n + v * max(WATER_LEAST_FACING - dot(n, v), 0.0)); }
// The normal still water mirrors the light around it with, and shares it by with what is under it: one
// for both, or a slope turned away would neither mirror the sky nor show the water. Flowing water has
// its own ripples, and a fall's steep face does mirror what is below.
vec3 waterMirrorNormal(vec3 n, vec3 v) { return waterFlows() ? n : waterSkyNormal(waterSeenNormal(n, v), v); }
// The share of the light the water mirrors; the rest is what comes from under it.
float waterMirrorShare(vec3 n, vec3 v) { return fresnel(max(dot(waterMirrorNormal(n, v), v), 0.0), vec3(WATER_F0)).x; }
// Bounded secant iterations intersect the refracted ray with the visible depth field.
// A miss keeps the undistorted opaque sample: hidden and off-screen surfaces are unavailable.
const int WATER_REFRACTION_STEPS = 8;
// Recovery quality, only where the secant estimate is rejected (nonplanar depth boundaries): screen
// samples along the refracted ray, then halvings of each interval that brackets the bottom. Half
// the samples of a 32-step search, with one more halving, end in a bracket as narrow as its.
const int WATER_REFRACTION_SEARCH_STEPS = 16;
const int WATER_REFRACTION_REFINEMENT = 9;
const float WATER_REFRACTION_DEPTH_CURVE = 0.00001;  // hardware-depth precision floor for curvature
const float WATER_REFRACTION_THICKNESS = 0.02;  // view-space meters near the camera
const float WATER_REFRACTION_RELATIVE_THICKNESS = 0.0005;
// A short view-space ray against the opaque depth snapshot. A miss keeps the sky/probe fallback.
// A quarter of the steps of a 32-step march over as long a reach (about 18 m), its strides growing
// faster, with three more halvings of the step that crosses: it ends as sharp, at far less cost.
const int WATER_REFLECTION_STEPS = 8;
const int WATER_REFLECTION_REFINEMENT = 8;
const int WATER_FLOW_REFLECTION_STEPS = 4;  // flowing water's ripples blur what it reflects: a shorter reach
const float WATER_REFLECTION_START = 0.12;
const float WATER_REFLECTION_STRIDE = 0.5;
const float WATER_REFLECTION_GROWTH = 0.5;
// Below this share of the sharp reflection (a rough surface's), the march is skipped: the blurred
// sky and probe fallback is all that shows.
const float WATER_REFLECTION_LEAST_SHARE = 0.02;
// Flowing water's ripples break up what it reflects: it is marched only where the water reflects
// much (seen low), fading in between these shares of light reflected.
const float WATER_FLOW_REFLECTION_FAINT = 0.1;
const float WATER_FLOW_REFLECTION_SHOWN = 0.2;
const float WATER_REFLECTION_THICKNESS = 0.18;
const float WATER_REFLECTION_EDGE = 0.15;
// The screen reflection's rays follow the ripples this much (of their slope): fully, neighboring
// pixels' rays hit and miss what is on the screen at random, and the reflection breaks into hard-edged
// plates; damped, its edges follow the shapes it mirrors, still wobbling with the ripples.
const float WATER_REFLECTION_RIPPLES = 0.35;
const float WATER_REFLECTION_BIAS = 0.02;
const float WATER_FOG_REJECT = 0.01;  // recovering radiance from an opaque fog sample amplifies quantization
const float WATER_FOG_ACCEPT = 0.1;

// The frame at `uv`, as the water reflects what is there (`point` in view space): the air the camera
// saw it through taken off, and the air between the water and it put on. Fog with shafts of sunlight
// has each pixel's own noise in it, so there a single pixel is read, and its own air taken off.
vec4 waterReflectedFog(vec2 uv, vec3 point) {
  vec2 pixel = floor(uv * vec2(textureSize(waterBackground, 0)));
  vec3 sampleColor = fogShafts() ? texelFetch(waterBackground, ivec2(pixel), 0).rgb : texture(waterBackground, uv).rgb;
  vec3 world = viewPos + transpose(mat3(matView)) * point;
  Air seen = airSeenAt(world, pixel + HALF);
  vec3 cameraAir = max(seen.through, vec3(WATER_FOG_REJECT));
  vec3 radiance = max(seen.glow + (sampleColor - seen.glow) / cameraAir, vec3(0.0));
  Air reflected = airBetween(fragPosition, world);
  vec3 color = radiance * reflected.through + reflected.glow * (1.0 - reflected.through);
  float least = min(seen.through.r, min(seen.through.g, seen.through.b));
  return vec4(color, smoothstep(WATER_FOG_REJECT, WATER_FOG_ACCEPT, least));
}

bool waterInsideScreen(vec2 uv) {
  return all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)));
}
bool waterFoamNeighborsInside(vec2 uv, vec2 pixel) {
  return waterInsideScreen(uv + pixel) && waterInsideScreen(uv - pixel);
}
bool waterScreenPoint(vec3 point, out vec2 uv) {
  if (point.z >= -waterPlanes.x) return false;
  vec4 clip = matProjection * vec4(point, 1.0);
  uv = clip.xy / clip.w * HALF + HALF;
  return waterInsideScreen(uv);
}
float waterRayGap(vec3 origin, vec3 ray, float distance, out vec2 uv) {
  vec3 point = origin + ray * distance;
  if (!waterScreenPoint(point, uv)) return -WATER_DEPTH_LIMIT;
  return -point.z - waterLinearDepth(texture(waterDepth, uv).r);
}
// Hardware depth is affine across a projected plane, even when its view-space slope is steep.
// Only curvature relative to the local slope triggers point sampling at an occlusion boundary.
bool waterRefractionDepthCurve(float left, float middle, float right) {
  float curvature = abs(left + right - 2.0 * middle);
  float slope = max(abs(left - middle), abs(right - middle));
  return curvature > max(WATER_REFRACTION_DEPTH_CURVE, slope * HALF);
}
float waterRefractionTexel(ivec2 pixel) {
  ivec2 size = textureSize(waterDepth, 0);
  return texelFetch(waterDepth, clamp(pixel, ivec2(0), size - 1), 0).r;
}
bool waterRefractionDiagonalCurve(ivec2 pixel, float middle) {
  float upperLeft = waterRefractionTexel(pixel + ivec2(-1, -1));
  float lowerRight = waterRefractionTexel(pixel + ivec2(1, 1));
  float upperRight = waterRefractionTexel(pixel + ivec2(1, -1));
  float lowerLeft = waterRefractionTexel(pixel + ivec2(-1, 1));
  return waterRefractionDepthCurve(upperLeft, middle, lowerRight) ||
    waterRefractionDepthCurve(upperRight, middle, lowerLeft);
}
bool waterRefractionAxisCurve(ivec2 pixel, float middle) {
  float left = waterRefractionTexel(pixel - ivec2(1, 0));
  float right = waterRefractionTexel(pixel + ivec2(1, 0));
  float above = waterRefractionTexel(pixel - ivec2(0, 1));
  float below = waterRefractionTexel(pixel + ivec2(0, 1));
  return waterRefractionDepthCurve(left, middle, right) || waterRefractionDepthCurve(above, middle, below);
}
bool waterRefractionDiscontinuous(vec2 uv) {
  ivec2 pixel = ivec2(uv * vec2(textureSize(waterDepth, 0)));
  float middle = waterRefractionTexel(pixel);
  if (waterRefractionAxisCurve(pixel, middle)) return true;
  return waterRefractionDiagonalCurve(pixel, middle);
}
vec2 waterRefractionColorUv(vec2 uv) {
  vec2 size = vec2(textureSize(waterDepth, 0));
  return (floor(uv * size) + HALF) / size;
}
bool waterRefractionSample(vec3 surface, vec3 ray, float distance, out vec2 uv, out float gap) {
  vec3 point = surface + ray * distance;
  if (!waterScreenPoint(point, uv)) return false;
  float depth = texture(waterDepth, uv).r;
  if (depth >= 1.0 - EPSILON) return false;
  gap = -point.z - waterLinearDepth(depth);
  return true;
}
bool waterRefractionDistanceOutside(float distance) {
  return distance <= 0.0 || distance > WATER_DEPTH_LIMIT;
}
bool waterAdvanceRefraction(float gap, inout float before, inout float previousGap, inout float distance) {
  float difference = gap - previousGap;
  if (abs(difference) <= EPSILON) return false;
  float next = distance - gap * (distance - before) / difference;
  before = distance;
  previousGap = gap;
  distance = next;
  return true;
}
float waterRefractionTolerance(float depth) {
  return max(WATER_REFRACTION_THICKNESS, depth * WATER_REFRACTION_RELATIVE_THICKNESS);
}
bool waterAcceptRefractionEstimate(vec2 hit, float distance, out vec3 result) {
  result = vec3(hit, distance);
  return !waterRefractionDiscontinuous(hit);
}
bool waterEstimateRefraction(vec3 surface, vec3 ray, float column, float behind, out vec3 result) {
  float before = 0.0;
  float previousGap = -column;
  float distance = column / -ray.z;
  vec2 hit;
  float gap;
  for (int i = 0; i < WATER_REFRACTION_STEPS; ++i) {
    if (waterRefractionDistanceOutside(distance)) break;
    if (!waterRefractionSample(surface, ray, distance, hit, gap)) break;
    float thickness = waterRefractionTolerance(behind);
    if (abs(gap) <= thickness) return waterAcceptRefractionEstimate(hit, distance, result);
    if (!waterAdvanceRefraction(gap, before, previousGap, distance)) break;
  }
  return false;
}
bool waterRefractionPointSample(vec3 surface, vec3 ray, float distance, out vec2 uv, out float gap) {
  vec3 point = surface + ray * distance;
  if (!waterScreenPoint(point, uv)) return false;
  float depth = waterRefractionTexel(ivec2(uv * vec2(textureSize(waterDepth, 0))));
  if (depth >= 1.0 - EPSILON) return false;
  gap = -point.z - waterLinearDepth(depth);
  return true;
}
bool waterAcceptRefractionHit(vec3 surface, vec3 ray, float distance, out vec3 hit) {
  vec2 uv;
  float gap;
  if (!waterRefractionSample(surface, ray, distance, uv, gap)) return false;
  bool edge = waterRefractionDiscontinuous(uv);
  if (edge && !waterRefractionPointSample(surface, ray, distance, uv, gap)) return false;
  float tolerance = waterRefractionTolerance(-(surface + ray * distance).z);
  if (abs(gap) > tolerance) return false;
  hit = vec3(edge ? waterRefractionColorUv(uv) : uv, distance);
  return true;
}
bool waterRefineRefraction(vec3 surface, vec3 ray, float before, float after, out vec3 hit) {
  vec2 uv;
  float gap;
  for (int i = 0; i < WATER_REFRACTION_REFINEMENT; ++i) {
    float middle = (before + after) * HALF;
    if (!waterRefractionSample(surface, ray, middle, uv, gap)) return false;
    if (gap >= 0.0) after = middle;
    else before = middle;
  }
  return waterAcceptRefractionHit(surface, ray, after, hit);
}
bool waterRefractionCrossing(float previousGap, float gap) {
  return previousGap < 0.0 && gap >= 0.0;
}
struct WaterRefractionInterval {
  float distance;
  float gap;
};
vec3 waterRefractionViewPoint(vec2 uv) {
  float depth = waterLinearDepth(texture(waterDepth, uv).r);
  vec2 projected = uv * 2.0 - 1.0 + matProjection[2].xy;
  vec2 scale = vec2(matProjection[0].x, matProjection[1].y);
  return vec3(projected * depth / scale, -depth);
}
vec3 waterRefractionBottomNormal(vec2 uv) {
  vec2 pixel = 1.0 / vec2(textureSize(waterDepth, 0));
  if (!waterFoamNeighborsInside(uv, pixel)) return vec3(0.0);
  vec2 dx = vec2(pixel.x, 0.0);
  vec2 dy = vec2(0.0, pixel.y);
  vec3 across = (waterRefractionViewPoint(uv + dx) - waterRefractionViewPoint(uv - dx)) / pixel.x;
  vec3 along = (waterRefractionViewPoint(uv + dy) - waterRefractionViewPoint(uv - dy)) / pixel.y;
  vec3 normal = cross(across, along);
  float magnitude = dot(normal, normal);
  return magnitude > EPSILON * EPSILON ? normal * inversesqrt(magnitude) : vec3(0.0);
}
// (Written so that a NaN, from a degenerate normal, also counts as no crossing.)
bool waterRayCrossesPlane(float direction) { return abs(direction) > EPSILON; }
bool waterPlaneDistanceInside(float distance) { return distance >= 0.0 && distance <= WATER_DEPTH_LIMIT; }
vec3 waterRefractionFallback(vec3 surface, vec3 ray, vec3 fallback) {
  if (waterRefractionDiscontinuous(fallback.xy)) return fallback;
  vec3 bottom = waterRefractionViewPoint(fallback.xy);
  vec3 normal = waterRefractionBottomNormal(fallback.xy);
  float direction = dot(normal, ray);
  if (!waterRayCrossesPlane(direction)) return fallback;
  // Hidden geometry has no confirmed hit: use the visible bottom's local tangent plane as a proxy.
  float distance = dot(normal, bottom - surface) / direction;
  if (!waterPlaneDistanceInside(distance)) return fallback;
  return vec3(fallback.xy, distance);
}
struct WaterRefractionScreenRay {
  vec4 origin;
  vec4 direction;
  vec2 from;
  vec2 to;
};
WaterRefractionScreenRay waterRefractionScreenRay(vec3 surface, vec3 ray) {
  vec4 origin = matProjection * vec4(surface, 1.0);
  vec4 direction = matProjection * vec4(ray, 0.0);
  vec4 end = origin + direction * WATER_DEPTH_LIMIT;
  return WaterRefractionScreenRay(origin, direction, origin.xy / origin.w, end.xy / end.w);
}
float waterRefractionScreenDistance(WaterRefractionScreenRay ray, float fraction) {
  vec2 extent = abs(ray.to - ray.from);
  int axis = extent.x > extent.y ? 0 : 1;
  float coordinate = mix(ray.from[axis], ray.to[axis], fraction);
  float denominator = coordinate * ray.direction.w - ray.direction[axis];
  if (abs(denominator) <= EPSILON) return WATER_DEPTH_LIMIT * fraction;
  return (ray.origin[axis] - coordinate * ray.origin.w) / denominator;
}
// A rejected bracket (the edge of a post or rock in front of the bottom) does not end the search:
// later intervals may still reach the bottom behind it, within the same number of samples.
vec3 waterSearchRefraction(vec3 surface, vec3 ray, float column, vec3 fallback) {
  WaterRefractionScreenRay screenRay = waterRefractionScreenRay(surface, ray);
  WaterRefractionInterval before = WaterRefractionInterval(0.0, -column);
  vec2 uv;
  float gap;
  for (int i = 1; i <= WATER_REFRACTION_SEARCH_STEPS; ++i) {
    float distance = waterRefractionScreenDistance(screenRay, float(i) / float(WATER_REFRACTION_SEARCH_STEPS));
    // Bracket the same continuous depth field used by refinement; point sampling only validates edge hits.
    if (!waterRefractionSample(surface, ray, distance, uv, gap)) break;
    vec3 hit;
    if (waterRefractionCrossing(before.gap, gap) &&
        waterRefineRefraction(surface, ray, before.distance, distance, hit)) return hit;
    before = WaterRefractionInterval(distance, gap);
  }
  return waterRefractionFallback(surface, ray, fallback);
}
// Flowing water's refraction: its ripples blur what is under it, so one projected guess is enough,
// kept unless something stands in front of the point it lands on.
bool waterFlowRefraction(vec3 surface, vec3 ray, float distance, out vec3 hit) {
  vec2 uv;
  float gap;
  if (!waterRefractionSample(surface, ray, distance, uv, gap)) return false;
  hit = vec3(uv, min(distance, WATER_DEPTH_LIMIT));
  // What it lands on must be behind the water's surface, not before it, and not far past where the
  // ray reaches (the ground far below, seen past the edge of a lip).
  return gap < distance * -ray.z && gap > -distance;
}
vec3 waterTraceRefraction(vec3 surface, vec3 ray, float column, float behind, vec3 fallback) {
  vec3 estimate;
  if (waterEstimateRefraction(surface, ray, column, behind, estimate)) return estimate;
  return waterSearchRefraction(surface, ray, column, fallback);
}
vec3 waterUv(vec2 uv, vec3 snell, float surfaceDepth) {
  vec3 surface = (matView * vec4(fragPosition, 1.0)).xyz;
  float behind = waterLinearDepth(texture(waterDepth, uv).r);
  float column = max(behind - waterLinearDepth(surfaceDepth), 0.0);
  if (column <= EPSILON) return vec3(uv, 0.0);
  vec3 fallback = vec3(uv, clamp(column / max(-snell.z, EPSILON), 0.0, WATER_DEPTH_LIMIT));
  if (waterSurface.y <= 0.0) return fallback;
  vec3 ray = normalize(mix(normalize(surface), snell, waterSurface.y / WATER_REFRACTION_SCALE));
  if (ray.z >= -EPSILON) return fallback;
  vec3 guess;
  if (waterFlows()) return waterFlowRefraction(surface, ray, column / -ray.z, guess) ? guess : fallback;
  return waterTraceRefraction(surface, ray, column, behind, fallback);
}
float waterRefineReflection(vec3 origin, vec3 ray, float before, float after) {
  vec2 uv;
  for (int refine = 0; refine < WATER_REFLECTION_REFINEMENT; ++refine) {
    float middle = (before + after) * HALF;
    if (waterRayGap(origin, ray, middle, uv) > 0.0) after = middle;
    else before = middle;
  }
  return after;
}
bool waterReflectionGapOutside(float gap) {
  return gap < 0.0 || gap > WATER_REFLECTION_THICKNESS;
}
vec4 waterReflectionHit(vec3 origin, vec3 ray, float before, float distance) {
  float after = waterRefineReflection(origin, ray, before, distance);
  vec2 uv;
  float gap = waterRayGap(origin, ray, after, uv);
  if (waterReflectionGapOutside(gap)) return vec4(0.0);
  vec2 edge = min(uv, 1.0 - uv);
  float confidence = smoothstep(0.0, WATER_REFLECTION_EDGE, min(edge.x, edge.y));
  vec4 reflected = waterReflectedFog(uv, origin + ray * after);
  return vec4(reflected.rgb, confidence * reflected.a);
}
// The water's own face here, without its ripples (facing the eye): set by waterColor.
vec3 waterFace = vec3(0.0, 1.0, 0.0);
vec4 waterScreenReflection(vec3 rippled, vec3 v) {
  vec3 n = normalize(mix(waterFace, rippled, WATER_REFLECTION_RIPPLES));
  vec3 origin = (matView * vec4(fragPosition + n * WATER_REFLECTION_BIAS, 1.0)).xyz;
  vec3 ray = normalize(mat3(matView) * reflect(-v, n));
  float before = WATER_REFLECTION_START;
  float distance = before;
  vec2 uv;
  int steps = waterFlows() ? WATER_FLOW_REFLECTION_STEPS : WATER_REFLECTION_STEPS;
  for (int i = 0; i < steps; ++i) {
    distance += WATER_REFLECTION_STRIDE + float(i) * WATER_REFLECTION_GROWTH;
    if (!waterScreenPoint(origin + ray * distance, uv)) return vec4(0.0);
    float gap = waterRayGap(origin, ray, distance, uv);
    if (gap >= 0.0) return waterReflectionHit(origin, ray, before, distance);
    before = distance;
  }
  return vec4(0.0);
}
// How much of the sky the water here sees (lit_screen_shade.hpp): far off, water the sun's shadow
// says is under trees mirrors their dark undersides more than the bright sky past them.
float waterSkyOpen(float sunlit) {
  return skyUnderCover(length(viewPos - fragPosition), sunlit, normalize(-sunDirection).y);
}
// The captured surroundings still water mirrors toward `mirror`. A blurred level's rows are many degrees
// tall: what is over the horizon is read from the rows over it, or a far sea takes the ground's color.
vec3 waterSurroundings(vec3 mirror, float lod) {
  if (reflectionStrength <= 0.0) return vec3(0.0);
  vec2 uv = panoramaUv(mirror);
  float rows = float(textureSize(reflectionMap, int(ceil(lod))).y);
  if (mirror.y >= 0.0) uv.y = max(uv.y, HALF + HALF / rows);
  return surroundingsAt(uv, lod);
}
// The sky and surroundings the water mirrors, where what is on the screen does not show instead.
vec3 waterAmbientReflection(vec3 n, vec3 v, float rough, float sunlit) {
  vec3 f0 = vec3(WATER_F0);
  vec3 facing = waterMirrorNormal(n, v);
  float blurred = waterFlows() ? rough : waterSkyRoughness(rough);
  vec3 mirror = reflect(-v, facing);
  vec3 around = waterFlows() ? surroundings(mirror, rough * REFLECTION_MAX_LOD) : waterSurroundings(mirror, waterAroundLod(blurred));
  vec3 fallback = ambientLight(facing, v, vec3(0.0), f0, blurred, 1.0, around) * ambientStrength * waterSkyOpen(sunlit);
  float reflected = waterMirrorShare(n, v);
  float shown = waterFlows() ? smoothstep(WATER_FLOW_REFLECTION_FAINT, WATER_FLOW_REFLECTION_SHOWN, reflected) : 1.0;
  float sharp = pow(1.0 - rough, SPECULAR_DIVISOR) * shown;
  if (sharp < WATER_REFLECTION_LEAST_SHARE) return fallback;
  vec4 screen = waterScreenReflection(n, v);
  return mix(fallback, screen.rgb * reflected, screen.a * sharp);
}
vec3 waterAmbientIrradiance(vec3 up) {
#ifdef SKY_PICTURE
  vec3 around = pictureIrradiance(up);
#else
  vec3 around = sky(up, ROUGH_SKY_BLUR);
#endif
  if (reflectionStrength > 0.0)
    around = mix(around, surroundings(up, REFLECTION_DIFFUSE_LOD), REFLECTION_DIFFUSE_MIX * reflectionStrength);
  return around;
}
// How much of the sun reaches the water here: looked up once a pixel (soft shadows are costly) and
// shared by its scattered light, its glint and its foam.
float waterSunlit() { return sunVisibility(fragPosition, vec3(0.0, 1.0, 0.0), normalize(-sunDirection)); }
vec3 waterIrradiance(float sunlit) {
  const vec3 up = vec3(0.0, 1.0, 0.0);
  vec3 around = waterAmbientIrradiance(up);
  vec3 sun = normalize(-sunDirection);
  vec3 light = around * ambientStrength * waterSkyOpen(sunlit) + sunColor * max(sun.y, 0.0) * sunlit;
  for (int i = 0; i < pointLightCount; ++i) {
    float distance = length(pointLightPositions[i] - fragPosition);
    float window = clamp(1.0 - distance / pointLightRanges[i], 0.0, 1.0);
    light += pointLightColors[i] * window * window / (distance * distance + LIGHT_FALLOFF_BIAS) * localReach(i, fragPosition, up);
  }
  return light;
}
vec3 waterPointReflection(vec3 n, vec3 v, vec3 f0, float rough, int index) {
  vec3 toLight = pointLightPositions[index] - fragPosition;
  float distance = length(toLight);
  float window = clamp(1.0 - distance / pointLightRanges[index], 0.0, 1.0);
  float falloff = window * window / (distance * distance + LIGHT_FALLOFF_BIAS);
  float reach = localReach(index, fragPosition, vec3(0.0, 1.0, 0.0));
  return shade(n, v, toLight / max(distance, EPSILON), pointLightColors[index] * falloff * reach * PI,
    vec3(0.0), f0, rough, 1.0);
}
vec3 waterReflection(vec3 n, vec3 v, float rough, float sunlit) {
  vec3 f0 = vec3(WATER_F0);
  vec3 reflected = waterAmbientReflection(n, v, rough, sunlit);
  vec3 sun = normalize(-sunDirection);
  reflected += shade(n, v, sun, sunColor * PI, vec3(0.0), f0, waterSunRoughness(rough), 1.0) * sunlit;
  for (int i = 0; i < pointLightCount; ++i) {
    reflected += waterPointReflection(n, v, f0, rough, i);
  }
  return reflected;
}
struct WaterTransmission {
  vec3 background;
  vec3 transmission;
  float thickness;
};
struct WaterSurfaceLight {
  vec3 transmitted;
  vec3 surface;
};
bool waterTransmittedHit(vec3 hit, float bottom) {
  return hit.z >= 0.0 && bottom < 1.0 - EPSILON;
}
// What shows through the water: bent by it, less so as it thins out to where it meets the ground
// (`edge`, waterEdge), so the picture through it joins the dry ground's there with no step.
WaterTransmission waterSampleTransmission(vec3 n, vec3 v, float edge) {
  vec2 uv = gl_FragCoord.xy / vec2(textureSize(waterBackground, 0));
  vec3 ray = refract(normalize(mat3(matView) * -v), normalize(mat3(matView) * n), 1.0 / WATER_IOR);
  vec3 hit = waterUv(uv, ray, gl_FragCoord.z);
  vec2 eased = mix(uv, hit.xy, edge);
  // (Where the eased point lands on something in front of the water, a rock's edge, it is not seen.)
  hit.xy = texture(waterDepth, eased).r > gl_FragCoord.z ? eased : uv;
  float bottom = texture(waterDepth, hit.xy).r;
  float thickness = hit.z >= 0.0 ? hit.z : WATER_DEPTH_LIMIT;
  bool transmittedHit = waterTransmittedHit(hit, bottom);
  vec3 transmission = transmittedHit ? exp(-max(waterAbsorption, vec3(0.0)) * thickness) : vec3(0.0);
  vec3 background = texture(waterBackground, hit.xy).rgb;
  return WaterTransmission(background, transmission, thickness);
}
WaterSurfaceLight waterSurfaceLight(vec3 n, vec3 v, vec3 transmission, float rough, float sunlit) {
  vec3 scattered = colDiffuse.rgb * waterIrradiance(sunlit) * (1.0 - transmission);
  float fresnelWeight = waterMirrorShare(n, v);
  vec3 transmitted = transmission * (1.0 - fresnelWeight);
  vec3 surface = scattered * (1.0 - fresnelWeight) + waterReflection(n, v, rough, sunlit);
  return WaterSurfaceLight(transmitted, surface);
}
vec3 waterFoamLight(vec3 n, vec3 v, float sunlit) {
  vec3 light = ambientLight(n, v, vec3(1.0), vec3(DIELECTRIC_F0), WATER_FOAM_ROUGHNESS, 0.0) * ambientStrength * waterSkyOpen(sunlit);
  vec3 toSun = normalize(-sunDirection);
  light += shade(n, v, toSun, sunColor * PI, vec3(1.0), vec3(DIELECTRIC_F0), WATER_FOAM_ROUGHNESS, 0.0) * sunlit;
  return light;
}
// Meters of depth over which the water fades in from where it meets the ground, so the line it
// meets it along is soft, not the ground's triangles; and, where the shore's distance is known (with
// shore foam), horizontal meters out from it, so it is soft against a steep rock face too.
const float WATER_EDGE_DEPTH = 0.1;
const float WATER_EDGE_WIDTH = 0.15;
// Meters of water along the view (in its depth) between the surface and what is behind it (seen
// low, many times its depth).
float waterColumn() {
  vec2 uv = gl_FragCoord.xy / vec2(textureSize(waterDepth, 0));
  return waterLinearDepth(texture(waterDepth, uv).r) - waterLinearDepth(gl_FragCoord.z);
}
bool waterShoreKnown(float shoreDistance) { return shoreDistance >= 0.0; }
// How much of the water shows where it meets the ground (0) and a little way out (1): the softer of
// its depth's fade and its distance from the shore's.
float waterEdge(float shoreDistance, vec3 v) {
  float deep = smoothstep(0.0, WATER_EDGE_DEPTH, waterColumn() * abs(v.y));
  if (!waterShoreKnown(shoreDistance)) return deep;
  return min(deep, smoothstep(0.0, WATER_EDGE_WIDTH, shoreDistance));
}
// Local horizontal distance to the intersection of the water and visible-bottom tangent planes.
const float WATER_FOAM_MIN_SURFACE_UP = 0.02;  // reject surfaces that cannot be represented as height fields
const float WATER_FOAM_MIN_SHORE_GRADIENT = 0.005;  // almost parallel planes do not establish a visible shore

bool waterFoamSurfaceSlope(vec3 geometric, out vec2 slope) {
  float magnitude = length(geometric);
  bool degenerate = abs(geometric.y) <= magnitude * WATER_FOAM_MIN_SURFACE_UP;
  if (degenerate) return false;
  slope = -geometric.xz / geometric.y;
  return true;
}

// The hash of a noise cell, in whole numbers (no sine, whose precision every graphics card
// and driver rounds its own way), so every card draws the same foam, ropes and pools.
const uvec2 WATER_FOAM_HASH_SCALE = uvec2(1597334673u, 3812015801u);  // large odd numbers: every bit mixed
const uint WATER_FOAM_HASH_MIX = 2246822519u;                          // (and once more, after a shift)
const uint WATER_FOAM_HASH_SHIFT = 16u;
const uint WATER_FOAM_HASH_LAST_SHIFT = 13u;
const uint WATER_FOAM_HASH_KEPT = 8u;                  // bits dropped: a float holds 24 exactly
const float WATER_FOAM_HASH_RANGE = 1.0 / 16777216.0;  // the 24 bits kept to 0..1 (never 1)
// Foam is a continuous world-space band, rather than a uniform white intersection line.
const float WATER_FOAM_PATCH_FREQUENCY = 0.7;  // inverse meters: broad shore patches
const float WATER_FOAM_GRAIN_FREQUENCY = 14.0;  // inverse meters: a few centimeters' porous coverage
const vec2 WATER_FOAM_GRAIN_OFFSET = vec2(7.3, -2.8);
// The grain is two octaves of smooth noise, the second turned off the first's cells and finer, so
// it has no grid to show as square cells; a third of it is the finer one.
const mat2 WATER_FOAM_TURN = mat2(0.8, 0.6, -0.6, 0.8);
const float WATER_FOAM_FINER = 2.03;
const float WATER_FOAM_FINE_SHARE = 0.33;
const float WATER_FOAM_MIN_REACH = 0.85;        // shares of the authored nominal horizontal width
const float WATER_FOAM_MAX_REACH = 1.15;
const float WATER_FOAM_PORE_START = 0.3;  // low-density pockets leave the underlying water visible,
const float WATER_FOAM_PORE_END = 0.7;    // the foam thinning into them softly
const float WATER_FOAM_MAX_COVERAGE = 0.72;  // foam preserves some transmission even in dense patches
const float WATER_FOAM_CONTACT_FADE = 0.2;     // horizontal meters: cap the proportional contact fade
const float WATER_FOAM_CONTACT_SHARE = 0.35;   // the band rises softly from the shore, never a white line
// Symmetric thresholds and a symmetric noise ensemble give expected coverage exactly one half.
const float WATER_FOAM_MEAN_POROSITY = 0.5;
const float WATER_FOAM_FILTER_START = 0.25;  // cells per pixel: retain detail with at least four pixels per cell
const float WATER_FOAM_FILTER_END = 1.0;     // unresolved cells converge to expected coverage, never to zero

float waterFoamHash(vec2 p) {  // (p is a cell's corner: whole numbers)
  uvec2 scaled = uvec2(ivec2(p)) * WATER_FOAM_HASH_SCALE;
  uint mixed = scaled.x ^ scaled.y;
  mixed = (mixed ^ (mixed >> WATER_FOAM_HASH_SHIFT)) * WATER_FOAM_HASH_MIX;
  return float((mixed ^ (mixed >> WATER_FOAM_HASH_LAST_SHIFT)) >> WATER_FOAM_HASH_KEPT) * WATER_FOAM_HASH_RANGE;
}

float waterFoamNoise(vec2 p) {
  vec2 cell = floor(p);
  vec2 blend = smoothstep(vec2(0.0), vec2(1.0), fract(p));
  float lower = mix(waterFoamHash(cell), waterFoamHash(cell + vec2(1.0, 0.0)), blend.x);
  float upper = mix(waterFoamHash(cell + vec2(0.0, 1.0)), waterFoamHash(cell + vec2(1.0)), blend.x);
  return mix(lower, upper, blend.y);
}

float waterFoamGrain(vec2 p) {
  float fine = waterFoamNoise(WATER_FOAM_TURN * p * WATER_FOAM_FINER + WATER_FOAM_GRAIN_OFFSET);
  return mix(waterFoamNoise(p), fine, WATER_FOAM_FINE_SHARE);
}
float waterFoamPores(vec2 p, float footprint) {
  float grain = waterFoamGrain(p);
  float coverage = smoothstep(WATER_FOAM_PORE_START, WATER_FOAM_PORE_END, grain);
  float resolved = 1.0 - smoothstep(WATER_FOAM_FILTER_START, WATER_FOAM_FILTER_END, footprint);
  return mix(WATER_FOAM_MEAN_POROSITY, coverage, resolved);
}

bool waterFoamUnsupported(float distance) {
  return waterSurface.x <= 0.0 || distance < 0.0;
}

float waterFoamCoverage(float distance, float footprint) {
  if (waterFoamUnsupported(distance)) return 0.0;
  float shorePatch = waterFoamNoise(fragPosition.xz * WATER_FOAM_PATCH_FREQUENCY);
  float pores = waterFoamPores(fragPosition.xz * WATER_FOAM_GRAIN_FREQUENCY + WATER_FOAM_GRAIN_OFFSET,
                               footprint * WATER_FOAM_GRAIN_FREQUENCY);
  float reach = waterSurface.x * mix(WATER_FOAM_MIN_REACH, WATER_FOAM_MAX_REACH, shorePatch);
  float contact = min(WATER_FOAM_CONTACT_FADE, waterSurface.x * WATER_FOAM_CONTACT_SHARE);
  float band = smoothstep(0.0, contact, distance) * (1.0 - smoothstep(0.0, reach, distance));
  return band * WATER_FOAM_MAX_COVERAGE * pores;
}

vec3 waterCompose(vec3 n, vec3 v, WaterTransmission optics, WaterSurfaceLight light, vec2 foamEdge, float sunlit) {
  float foam = foamEdge.x;
  float edge = foamEdge.y;  // (the shore foam has faded with it already: waterFoam)
  vec3 surface = light.surface * edge;
  if (foam > 0.0) surface = mix(surface, waterFoamLight(n, v, sunlit), foam);
  vec3 transmitted = mix(vec3(1.0), light.transmitted, edge);
  transmitted *= 1.0 - foam;
  Air air = airTo(fragPosition);
  // The snapshot already contains atmospheric fog. Only the new surface contribution needs it.
  vec3 own = surface * air.through + air.glow * (1.0 - transmitted) * (1.0 - air.through);
#ifdef ATMOSPHERE
  vec4 atmosphere = atmosphereTo(fragPosition);
  own = own * atmosphere.a + atmosphere.rgb * (1.0 - transmitted);
#endif
  return optics.background * transmitted + own;
}
// Meters of depth per horizontal meter from the shore: still water's shore is at least its column
// down to the bottom's plane over this far away (a bottom steeper than about 76 degrees is taken as
// this steep), so a deeper column than this many reaches has no foam.
const float WATER_FOAM_STEEPEST_SHORE = 4.0;

// The water column straight below `surface` (view space): down to the bottom's tangent plane
// (through `bottom`, facing `normal`), not to `bottom` itself, which a grazing view sees far out.
// A bottom plane too close to vertical gives no column.
float waterFoamColumn(vec3 surface, vec3 bottom, vec3 normal) {
  float facing = dot(normal, mat3(matView)[1]);
  return abs(facing) > WATER_FOAM_MIN_SURFACE_UP ? dot(normal, surface - bottom) / facing : 0.0;
}

bool waterFoamOutOfReach(vec3 surface, vec3 bottom, vec3 normal) {
  return waterFoamColumn(surface, bottom, normal) > waterSurface.x * WATER_FOAM_MAX_REACH * WATER_FOAM_STEEPEST_SHORE;
}

bool waterFoamBottomKnown(vec2 uv) { return texture(waterDepth, uv).r < 1.0 - EPSILON; }

// Flowing water's foam keeps at least as far from the shore as the water it is on is deep, down
// to the bottom it shows (no white down a steep rock face), so deeper water skips the estimate.
const float WATER_FLOW_STEEPEST_SHORE = 1.0;
float waterFlowShoreFarthest();  // (water_flow.hpp)
// How deep the visible bottom at `bottom` (view space) is under the water's surface at `surface`.
float waterFoamDepth(vec3 surface, vec3 bottom) { return dot(surface - bottom, mat3(matView)[1]); }
bool waterFlowFoamOutOfReach(vec3 surface, vec3 bottom) {
  return waterFoamDepth(surface, bottom) / WATER_FLOW_STEEPEST_SHORE > waterFlowShoreFarthest();
}
// The least the shore can be away, however near the bottom's plane puts it.
float waterFoamLeastDistance(vec3 surface, vec3 bottom, vec3 normal) {
  if (waterFlows()) return waterFoamDepth(surface, bottom) / WATER_FLOW_STEEPEST_SHORE;
  return waterFoamColumn(surface, bottom, normal) / WATER_FOAM_STEEPEST_SHORE;
}

// The bottom's tangent plane is fitted across a span of the water's surface either side (a share
// of the foam's width), not across one pixel: each of the ground's and rocks' triangles has a plane
// of its own, and one pixel's made the shore distance, and the foam, jump from one to the next.
const float WATER_SHORE_SPAN = 1.5;
const float WATER_SHORE_LEAST_PIXELS = 1.0;
const float WATER_SHORE_MOST_PIXELS = 96.0;
const float WATER_SHORE_MOST_SHARE = 0.25;  // of the picture: a small one's span still fits on it
// Of the two sides of the span, the one whose depth changes less is used (past the other may be an
// edge, something in front of the bottom or behind it), blended over these shares of the change.
const float WATER_SHORE_SIDE_LOW = 0.35;
const float WATER_SHORE_SIDE_HIGH = 0.65;
// Where both sides jump the other way from the middle, each by more than this share of the bottom's
// distance, the pixel is between edges (a thin branch, a rock's corner under the water) and its
// plane is unknown. (Down a plane, however steep, both sides change the same way.)
const float WATER_SHORE_EDGE = 0.25;

// Whether both sides of the span jump away from the middle: it sits on an edge, no plane round it.
bool waterShoreBetweenEdges(vec3 middle, vec3 ahead, vec3 behind) {
  bool opposite = ahead.z * behind.z < 0.0;
  return opposite && min(abs(ahead.z), abs(behind.z)) > -middle.z * WATER_SHORE_EDGE;
}
// The bottom's way across the span along `step` (screen), from the side that changes less in
// depth (none between edges). The span is moved in from the picture's edges, so both sides are on it.
vec3 waterShoreSide(vec3 middle, vec2 uv, vec2 step) {
  vec2 inset = abs(step) + HALF / vec2(textureSize(waterDepth, 0));
  vec2 centre = clamp(uv, inset, 1.0 - inset);
  vec3 ahead = waterRefractionViewPoint(centre + step) - middle;
  vec3 behind = middle - waterRefractionViewPoint(centre - step);
  if (waterShoreBetweenEdges(middle, ahead, behind)) return vec3(0.0);
  float change = abs(ahead.z) / max(abs(ahead.z) + abs(behind.z), EPSILON);
  return mix(ahead, behind, smoothstep(WATER_SHORE_SIDE_LOW, WATER_SHORE_SIDE_HIGH, change));
}
// The bottom's normal (view space) across the span round the pixel at `uv` (`footprint` meters
// wide); none where it is unknown.
vec3 waterShoreNormal(vec3 middle, vec2 uv, float footprint) {
  float span = waterSurface.x * WATER_SHORE_SPAN / max(footprint, EPSILON);
  vec2 texel = clamp(span, WATER_SHORE_LEAST_PIXELS, WATER_SHORE_MOST_PIXELS) / vec2(textureSize(waterDepth, 0));
  texel = min(texel, vec2(WATER_SHORE_MOST_SHARE));
  vec3 normal = cross(waterShoreSide(middle, uv, vec2(texel.x, 0.0)), waterShoreSide(middle, uv, vec2(0.0, texel.y)));
  float magnitude = dot(normal, normal);
  return magnitude > EPSILON * EPSILON ? normal * inversesqrt(magnitude) : vec3(0.0);
}

// The horizontal distance to the shore, and (`away`) the level way from it out into the water: the
// way the water deepens. A nearly level bottom puts the shore far off, never nowhere.
float waterFoamPlaneDistance(vec3 surface, vec3 bottom, vec3 normal, vec2 slope, out vec2 away) {
  vec3 worldNormal = transpose(mat3(matView)) * normal;
  vec2 gradient = worldNormal.xz + worldNormal.y * slope;
  float magnitude = max(length(gradient), WATER_FOAM_MIN_SHORE_GRADIENT);
  away = gradient / magnitude;
  return abs(dot(normal, surface - bottom)) / magnitude;
}

bool waterFoamPlaneUnknown(vec3 normal) { return dot(normal, normal) <= 0.0; }

float waterFoamShoreDistance(vec3 geometric, float footprint, out vec2 away) {
  away = vec2(0.0);
  vec2 slope;
  if (waterSurface.x <= 0.0 || !waterFoamSurfaceSlope(geometric, slope)) return -1.0;
  vec2 uv = gl_FragCoord.xy / vec2(textureSize(waterBackground, 0));
  if (!waterFoamBottomKnown(uv)) return -1.0;
  vec3 surface = (matView * vec4(fragPosition, 1.0)).xyz;
  vec3 bottom = waterRefractionViewPoint(uv);
  if (waterFlows() && waterFlowFoamOutOfReach(surface, bottom)) return -1.0;  // (the costly part skipped)
  vec3 normal = waterShoreNormal(bottom, uv, footprint);
  if (waterFoamPlaneUnknown(normal)) return -1.0;
  return max(waterFoamPlaneDistance(surface, bottom, normal, slope, away), waterFoamLeastDistance(surface, bottom, normal));
}

// An open sea's crests breaking white (`whitecaps`, 0 to 1). The waves' heights are shares of the
// highest they reach (their weights add up to 1, see scene/water_waves.hpp), most of the sea within
// about a quarter of it: a crest whitens from WATER_CAP_CALMEST of that up with whitecaps near 0,
// from WATER_CAP_ROUGHEST with 1, softly over WATER_CAP_SOFT. Patches a share of the wavelength
// across raise and lower that line, so each crest breaks in places of its own, and the crests running
// through them make the caps come and go; pores a little over a meter across fray them. Waves lower
// than WATER_CAP_LOW_WAVES (meters) break none, and they break fully from WATER_CAP_HIGH_WAVES: a
// pond's ripples stay clear.
const float WATER_CAP_CALMEST = 0.65;
const float WATER_CAP_ROUGHEST = 0.22;
const float WATER_CAP_SOFT = 0.15;
const float WATER_CAP_PATCH_SHARE = 0.35;   // of the dominant wavelength
const float WATER_CAP_PATCH_SWAY = 0.3;     // of the highest crest: how far a spot moves the line
const float WATER_CAP_GRAIN_FREQUENCY = 0.7;  // inverse meters
const vec2 WATER_CAP_GRAIN_OFFSET = vec2(-3.1, 5.7);
const float WATER_CAP_MAX_COVERAGE = 0.85;
const float WATER_CAP_LOW_WAVES = 0.05;
const float WATER_CAP_HIGH_WAVES = 0.25;
// Where a pixel spans more of a crest's rise than this (in shares of the highest), the caps are not
// resolved and become what they cover on average, so a far sea is a little paler, never sparkling.
// The rise is what the pixel's footprint spans at the waves' typical slope: the root mean square of
// their slopes, in shares of the highest for each dominant wavelength (2 pi times each weight over its
// relative length, see scene/water_waves.hpp). How it changed between pixels alone is near nothing at
// each crest's top, where the caps are, and far off neighbours land on like heights by chance; the
// steepest slope instead (four times this) would flatten caps still many pixels across.
const float WATER_CAP_SLOPE = 3.2;
const float WATER_CAP_RESOLVED = 0.15;
const float WATER_CAP_UNRESOLVED = 0.6;
// What they cover on average at whitecaps 0, 0.2, 0.4 ... 1, gone between in a straight line: worked
// out over many places of the waves and the patches, with the pores' mean. (Neither the spread of the
// waves' heights nor the patches, a share of the wavelength, change with it, so one table holds for
// every sea. The water render tests check it against the caps themselves.)
const int WATER_CAP_MEAN_STEPS = 5;
const float WATER_CAP_MEANS[WATER_CAP_MEAN_STEPS + 1] =
  float[WATER_CAP_MEAN_STEPS + 1](0.00074, 0.00275, 0.00806, 0.01823, 0.03559, 0.06244);
// The crest's share of the highest under this pixel and how much of its rise the pixel spans: set
// by waterColor with the derivatives, before anything is traced (see waterCrestOf).
float waterCrest = 0.0;
float waterCrestSpan = 0.0;
bool waterCapsOff() { return waterSurface.z <= 0.0 || waterWaves.x <= 0.0 || waterFlows(); }
float waterCrestOf(vec2 p) { return waterCapsOff() ? 0.0 : waterShape(p, waterClock.x).x / waterWaves.x; }
float waterCapLine(vec2 p) {
  float spot = waterFoamNoise(p / max(waterWaves.y * WATER_CAP_PATCH_SHARE, WATER_MIN_LENGTH));
  float line = mix(WATER_CAP_CALMEST, WATER_CAP_ROUGHEST, waterSurface.z);
  return line + (spot - HALF) * WATER_CAP_PATCH_SWAY;
}
float waterCapMean() {
  float at = clamp(waterSurface.z, 0.0, 1.0) * float(WATER_CAP_MEAN_STEPS);
  int below = min(int(at), WATER_CAP_MEAN_STEPS - 1);
  return mix(WATER_CAP_MEANS[below], WATER_CAP_MEANS[below + 1], at - float(below));
}
float waterCaps(float footprint) {
  if (waterCapsOff()) return 0.0;
  vec2 p = fragPosition.xz;
  float line = waterCapLine(p);
  float pores = waterFoamPores(p * WATER_CAP_GRAIN_FREQUENCY + WATER_CAP_GRAIN_OFFSET, footprint * WATER_CAP_GRAIN_FREQUENCY);
  float cap = smoothstep(line, line + WATER_CAP_SOFT, waterCrest) * pores * WATER_CAP_MAX_COVERAGE;
  float resolved = 1.0 - smoothstep(WATER_CAP_RESOLVED, WATER_CAP_UNRESOLVED, waterCrestSpan);
  return mix(waterCapMean(), cap, resolved) * smoothstep(WATER_CAP_LOW_WAVES, WATER_CAP_HIGH_WAVES, waterWaves.x);
}

// How much of the water foam covers: the shore's and an open sea's whitecaps, faded in with the water
// itself from where it meets the ground (`edge`, waterEdge: the shore distance is the smoothed
// bottom's, so it is not nothing where the water's mesh meets the real ground), and flowing water's
// own white water.
float waterFoam(float shoreDistance, vec2 away, float footprint, float edge) {
  if (!waterFlows()) return max(waterFoamCoverage(shoreDistance, footprint) * edge, waterCaps(footprint) * edge);
  // (A river with a field has its foam round rock and banks in it already.)
  float shore = waterFieldShown() ? 0.0 : waterFlowShoreFoam(shoreDistance, away, footprint) * edge;
  return max(shore, waterFlowFoam(footprint));
}

// The face of the water's mesh, from how its position changes across the screen, facing the eye
// (level where a pixel sees none of it).
vec3 waterFaceOf(vec3 across, vec3 v) {
  float magnitude = dot(across, across);
  if (magnitude <= EPSILON * EPSILON) return vec3(0.0, 1.0, 0.0);
  vec3 face = across * inversesqrt(magnitude);
  return dot(face, v) < 0.0 ? -face : face;
}
vec3 waterColor() {
  // Evaluate derivatives for all water pixels before depth-dependent guards or traces diverge.
  vec3 geometryDx = dFdx(fragPosition);
  vec3 geometryDy = dFdy(fragPosition);
  float foamFootprint = max(length(geometryDx.xz), length(geometryDy.xz));
  waterCrest = waterCrestOf(fragPosition.xz);
  waterCrestSpan = max(fwidth(waterCrest), foamFootprint / max(waterWaves.y, WATER_MIN_LENGTH) * WATER_CAP_SLOPE);
  WaterNormal normal = waterFlows() ? waterFlowNormal() : waterNormal();
  float rough = waterRoughness(normal);
  waterFootprint = foamFootprint;
  vec2 away;
  float shoreDistance = waterFoamShoreDistance(cross(geometryDx, geometryDy), foamFootprint, away);
  vec3 n = normal.direction;
  vec3 v = normalize(viewPos - fragPosition);
  waterFace = waterFaceOf(cross(geometryDx, geometryDy), v);
  float edge = waterEdge(shoreDistance, v);
  WaterTransmission optics = waterSampleTransmission(n, v, edge);
  float sunlit = waterSunlit();
  WaterSurfaceLight light = waterSurfaceLight(n, v, optics.transmission, rough, sunlit);
  vec2 foamEdge = vec2(waterFoam(shoreDistance, away, foamFootprint, edge), edge);
  return waterCompose(n, v, optics, light, foamEdge, sunlit);
}
#endif
)GLSL";
}  // namespace redgem::shaders
