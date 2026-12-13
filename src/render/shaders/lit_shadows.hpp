#pragma once

// The lit fragment shader's part that knows the sun's shadows (see lit_fragment.hpp). The shadow
// map holds one picture of the scene's depth as the sun sees it, or several (cascades: tiles of
// the map, each covering a larger stretch around the camera); a point is looked up in the first
// one it lies well inside, blended into the next one near that one's border. Shadows as soft as the sun is wide are
// compiled in only when a scene asks for them (SOFT_SHADOWS).

namespace redgem::shaders {

inline constexpr const char* kLitShadows = R"GLSL(
const int MAX_CASCADES = 4;              // render_math::kMaxShadowCascades
const float SHADOW_NORMAL_OFFSET = 0.06; // meters the lookup moves off the surface (prevents acne)
const float SHADOW_MIN_BIAS = 0.02;      // meters
const float SHADOW_SLOPE_BIAS = 0.12;    // meters more on surfaces edge-on to the sun
const int SHADOW_KERNEL = 2;             // (2k+1)^2 taps for soft edges
const int SHADOW_TAPS_ACROSS = SHADOW_KERNEL + 1 + SHADOW_KERNEL;  // the texel itself and its neighbours on both sides
const float SHADOW_FADE = 0.08;          // fraction of the map's border where shadows fade out
const float CASCADE_BLEND = 0.06;        // fraction of a cascade's tile, inside its fade, blended into the next
const float SHADOW_BASE_EXTENT = 90.0;   // meters across the whole map when it is one picture (render_math::kShadowExtent)
const int SOFT_TAPS = 16;
const int SEARCH_TAPS = 8;               // every other tap of the disc, for casters
const int SOFT_CASCADES = 2;             // the nearest cascades, whose edges are worked out by the sun's size
const float BLOCKER_REACH = 12.0;        // meters above a point casters are looked for, for soft shadows
const float MIN_SOFT_TEXELS = 1.5;       // the narrowest soft edge, in texels
const float MIN_FACING = 0.2;            // a surface more edge-on to the sun is taken as this steep
const float MAX_SLOPE = 4.0;
// A table the shader indexes in a loop: held in the card's constants on the desktop (a default
// uniform), where a constant one, once the compiler keeps the loop rolled in a large shader, is
// copied into slow memory for every pixel; OpenGL ES has no default uniforms.
#ifndef TABLE
#ifdef GL_ES
#define TABLE const
#else
#define TABLE uniform
#endif
#endif
TABLE vec2 SOFT_DISC[SOFT_TAPS] = vec2[SOFT_TAPS](
    vec2(-0.942, -0.399), vec2(0.946, -0.769), vec2(-0.094, -0.929), vec2(0.345, 0.294),
    vec2(-0.916, 0.458), vec2(-0.815, -0.879), vec2(-0.383, 0.277), vec2(0.975, 0.756),
    vec2(0.443, -0.975), vec2(0.537, -0.474), vec2(-0.265, -0.419), vec2(0.792, 0.191),
    vec2(-0.242, 0.997), vec2(-0.814, 0.914), vec2(0.200, 0.786), vec2(0.144, -0.141));

uniform sampler2D shadowMap;       // depth of the scene seen from the sun
uniform mat4 lightViewProjection[MAX_CASCADES];
uniform vec4 shadowTiles[MAX_CASCADES];    // where each cascade is in the map: its corner (xy) and size (zw)
uniform float shadowScales[MAX_CASCADES];  // how much larger a texel of each is than one of the map taken whole
uniform int shadowCascades;
uniform int firstShadowCascade;    // the first looked up: a reflection passes the ones with only the casters the camera sees
uniform float shadowStrength;      // 0 = no shadows
// Where the sun's shadow is looked up instead of at each point (xyz), when w is 1: the eye, for
// the view model, which is drawn over a wall it goes into but is not behind it.
uniform vec4 shadowAnchor;
uniform float shadowTexel;         // size of one shadow map texel in UV
uniform float shadowDepthRange;    // meters between the near and far planes of the sun's view
uniform float sunSize;             // the tangent of the sun's apparent radius (soft shadows)

vec3 shadowCoords(int cascade, vec3 position) {
  vec4 clip = lightViewProjection[cascade] * vec4(position, 1.0);
  return clip.xyz / clip.w * HALF + HALF;
}

float edgeDistance(vec3 coords) {
  vec2 border = min(coords.xy, 1.0 - coords.xy);
  return min(border.x, border.y);
}

// The first cascade a point lies well inside, from firstShadowCascade on (the last one takes
// everything else), and how much of the next one it takes instead (`toNext`): 0 well inside, up to
// 1 where it fades out.
int cascadeOf(vec3 position, out float toNext) {
  toNext = 0.0;
  for (int i = firstShadowCascade; i < shadowCascades - 1; ++i) {
    vec3 coords = shadowCoords(i, position);
    float edge = edgeDistance(coords);
    if (edge <= SHADOW_FADE || coords.z > 1.0) continue;
    toNext = 1.0 - smoothstep(SHADOW_FADE, SHADOW_FADE + CASCADE_BLEND, edge);
    return i;
  }
  return shadowCascades - 1;
}

// Percentage-closer filtering: the share of the texels around that the point is not behind.
float filteredShadow(vec2 uv, float depth) {
  float lit = 0.0;
  for (int x = -SHADOW_KERNEL; x <= SHADOW_KERNEL; ++x) {
    for (int y = -SHADOW_KERNEL; y <= SHADOW_KERNEL; ++y) {
      float nearest = texture(shadowMap, uv + vec2(x, y) * shadowTexel).r;
      lit += depth > nearest ? 0.0 : 1.0;
    }
  }
  return lit / float(SHADOW_TAPS_ACROSS * SHADOW_TAPS_ACROSS);
}

vec2 discTap(int i, vec2 turn) {
  vec2 p = SOFT_DISC[i];
  return vec2(p.x * turn.x - p.y * turn.y, p.x * turn.y + p.y * turn.x);
}

// How far a surface drops away from the sun per meter across the sun's view (held to a few).
float surfaceSlope(vec3 n, vec3 toSun) {
  float facing = clamp(dot(n, toSun), MIN_FACING, 1.0);
  return min(sqrt(1.0 - facing * facing) / facing, MAX_SLOPE);
}

vec2 inTile(vec2 uv, vec4 tile) { return clamp(uv, tile.xy + shadowTexel, tile.xy + tile.zw - shadowTexel); }

// Shadows as soft as the sun is wide: the farther a caster is above the point, the wider the
// edge. Casters are looked for first, then the edge is filtered as wide as their distance makes it.
// `slope` (how far the surface drops per meter across, seen from the sun) keeps a surface from
// shadowing itself where the filter reaches far across it.
float softShadow(vec2 uv, float depth, int cascade, float slope) {
  vec4 tile = shadowTiles[cascade];
  float metersPerUv = SHADOW_BASE_EXTENT * shadowScales[cascade];
  float angle = pixelNoise() * TWO_PI * (1.0 - shadowAnchor.w);  // anchored: one turn for every pixel
  vec2 turn = vec2(cos(angle), sin(angle));
  float search = sunSize * BLOCKER_REACH / metersPerUv;
  float searchDepth = depth - search * metersPerUv * slope / shadowDepthRange;
  float blockers = 0.0;
  float found = 0.0;
  for (int i = 0; i < SEARCH_TAPS; ++i) {
    float nearest = texture(shadowMap, inTile(uv + discTap(i * 2, turn) * search, tile)).r;
    if (nearest < searchDepth) { blockers += nearest; found += 1.0; }
  }
  if (found <= 0.0) return 1.0;
  if (found >= float(SEARCH_TAPS)) return 0.0;  // well inside the shadow: no edge to filter
  float radius = max(sunSize * (depth - blockers / found) * shadowDepthRange / metersPerUv, shadowTexel * MIN_SOFT_TEXELS);
  float filterDepth = depth - radius * metersPerUv * slope / shadowDepthRange;
  float lit = 0.0;
  for (int i = 0; i < SOFT_TAPS; ++i) {
    lit += filterDepth > texture(shadowMap, inTile(uv + discTap(i, turn) * radius, tile)).r ? 0.0 : 1.0;
  }
  return lit / float(SOFT_TAPS);
}

// How much of the sun reaches a point as one cascade sees it: 1 = fully lit, 0 = in shadow.
// Outside its picture everything is lit.
float cascadeLit(int cascade, vec3 position, vec3 n, vec3 toSun) {
  float scale = shadowScales[cascade];
  vec3 coords = shadowCoords(cascade, position + n * SHADOW_NORMAL_OFFSET * scale);
  if (coords.z > 1.0) return 1.0;
  float inside = smoothstep(0.0, SHADOW_FADE, edgeDistance(coords));
  if (inside <= 0.0) return 1.0;
  float bias = max(SHADOW_SLOPE_BIAS * (1.0 - max(dot(n, toSun), 0.0)), SHADOW_MIN_BIAS) * scale / shadowDepthRange;
  vec4 tile = shadowTiles[cascade];
  vec2 uv = tile.xy + coords.xy * tile.zw;
#ifdef SOFT_SHADOWS
  // (Far cascades' texels are wider than the softest edge they would show: filtered as usual.)
  float lit = cascade < SOFT_CASCADES && sunSize > 0.0 ? softShadow(uv, coords.z - bias, cascade, surfaceSlope(n, toSun))
                                      : filteredShadow(uv, coords.z - bias);
#else
  float lit = filteredShadow(uv, coords.z - bias);
#endif
  return mix(1.0, lit, inside);
}

// How much of the sun reaches a point: 1 = fully lit, 0 = in shadow. Outside the shadow map
// everything is lit.
float sunVisibility(vec3 position, vec3 n, vec3 toSun) {
  if (shadowStrength <= 0.0) return 1.0;
  position = mix(position, shadowAnchor.xyz, shadowAnchor.w);
  n = normalize(mix(n, toSun, shadowAnchor.w));  // anchored: every face looks the same point up
  float toNext;
  int cascade = cascadeOf(position, toNext);
  float lit = cascadeLit(cascade, position, n, toSun);
  if (toNext > 0.0) lit = mix(lit, cascadeLit(cascade + 1, position, n, toSun), toNext);
  return mix(1.0, lit, shadowStrength);
}
)GLSL";

// The part that knows the shadows of point and spot lights (see local_shadows.hpp): each looked up
// in its tiles of one depth atlas, a spot's one tile down its cone, a point's six cube faces. The
// views are worked out here the same way the renderer drew them, with no matrices sent. Distances
// are compared in meters along the view, so the bias grows with a texel's size where it falls.
inline constexpr const char* kLitLocalShadows = R"GLSL(
const int MAX_LOCAL_SHADOWS = 4;        // render_math::kMaxLocalShadows
const float LOCAL_TILES_ACROSS = 4.0;   // render_math::kLocalTilesAcross
const float LOCAL_ATLAS_TEXELS = 2048.0; // render_math::kLocalShadowAtlasSize
const float LOCAL_POLE = 0.99;          // render_math::kStraightUpOrDown: a view this straight up or down takes +Z as up
const float LOCAL_NORMAL_OFFSET = 1.5;  // texels the lookup moves off the surface (prevents acne)
const float LOCAL_SLOPE_BIAS = 1.0;     // texels of depth, times one more per meter the surface drops across
const float LOCAL_MIN_BIAS = 0.01;      // meters
const int LOCAL_KERNEL = 1;             // (2k+1)^2 taps, as the sun's filter
const int LOCAL_TAPS_ACROSS = LOCAL_KERNEL + 1 + LOCAL_KERNEL;
const float DEPTH_RANGE = 2.0;          // a depth of 0..1 is -1..1 in the view's clip space

uniform sampler2D localShadowMap;              // the atlas: depth as each light's tiles see it
uniform int localShadowCount;                  // the first lights cast these shadows, in order
uniform vec4 localShadows[MAX_LOCAL_SHADOWS];  // first tile, spread (tangent of half the view; 0: a point light's cube), near, far

// How a spot dims off its axis (`spot`: the axis times its cone's scale, and its offset), squared
// as glTF's lights do. A point light's (0, 0, 0, 1) is 1 every way.
float spotCone(vec4 spot, vec3 fromLight) {
  float cone = clamp(dot(fromLight, spot.xyz) + spot.w, 0.0, 1.0);
  return cone * cone;
}

vec3 localUp(vec3 forward) { return abs(forward.y) > LOCAL_POLE ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0); }

// The face of a cube around a light that a direction from it falls on (+X, -X, +Y, -Y, +Z, -Z, as
// render_math::cube_face), and where that face looks.
float cubeFace(vec3 d, out vec3 forward) {
  vec3 a = abs(d);
  if (a.x >= a.y && a.x >= a.z) {
    forward = vec3(d.x > 0.0 ? 1.0 : -1.0, 0.0, 0.0);
    return d.x > 0.0 ? 0.0 : 1.0;
  }
  if (a.y >= a.z) {
    forward = vec3(0.0, d.y > 0.0 ? 1.0 : -1.0, 0.0);
    return d.y > 0.0 ? 2.0 : 3.0;
  }
  forward = vec3(0.0, 0.0, d.z > 0.0 ? 1.0 : -1.0);
  return d.z > 0.0 ? 4.0 : 5.0;
}

// Meters along a view from the depth its tile holds (`near`, `far`: its clip planes).
float localDistance(float depth, float near, float far) {
  float z = depth * DEPTH_RANGE - 1.0;
  return DEPTH_RANGE * near * far / (far + near - z * (far - near));
}

// Percentage-closer filtering within one tile (`corner`: its corner in the atlas).
float localFiltered(vec2 uv, vec2 corner, float along, float near, float far) {
  float texel = 1.0 / LOCAL_ATLAS_TEXELS;
  vec2 low = corner + texel;
  vec2 high = corner + 1.0 / LOCAL_TILES_ACROSS - texel;
  float lit = 0.0;
  for (int x = -LOCAL_KERNEL; x <= LOCAL_KERNEL; ++x) {
    for (int y = -LOCAL_KERNEL; y <= LOCAL_KERNEL; ++y) {
      float depth = texture(localShadowMap, clamp(uv + vec2(x, y) * texel, low, high)).r;
      lit += along > localDistance(depth, near, far) ? 0.0 : 1.0;
    }
  }
  return lit / float(LOCAL_TAPS_ACROSS * LOCAL_TAPS_ACROSS);
}

// How much of the light of shadow `slot` reaches a point: 1 = all of it, 0 = in its shadow.
// `axis`: a spot's axis (any length). Outside a spot's view, everything is lit.
float localVisibility(int slot, vec3 position, vec3 n, vec3 lightPosition, vec3 axis) {
  vec4 view = localShadows[slot];
  bool cube = view.y <= 0.0;
  float spread = cube ? 1.0 : view.y;
  float texelMeters = DEPTH_RANGE * max(length(position - lightPosition), view.z) * spread * LOCAL_TILES_ACROSS / LOCAL_ATLAS_TEXELS;
  vec3 d = position + n * texelMeters * LOCAL_NORMAL_OFFSET - lightPosition;
  // (A cube's face is chosen after the offset: the point looked up may have crossed to the next.)
  vec3 forward = cube ? vec3(0.0, 0.0, 1.0) : normalize(axis);
  float tile = view.x;
  if (cube) tile += cubeFace(d, forward);
  float along = dot(d, forward);
  if (along <= view.z) return 1.0;
  vec3 side = normalize(cross(forward, localUp(forward)));
  vec2 seen = vec2(dot(d, side), dot(d, cross(side, forward))) / (along * spread);
  if (max(abs(seen.x), abs(seen.y)) > 1.0) return 1.0;
  vec2 corner = vec2(mod(tile, LOCAL_TILES_ACROSS), floor(tile / LOCAL_TILES_ACROSS)) / LOCAL_TILES_ACROSS;
  vec2 uv = corner + (seen * HALF + HALF) / LOCAL_TILES_ACROSS;
  // More on surfaces edge-on to the light, where a texel spans more depth (as the sun's).
  float bias = max(texelMeters * LOCAL_SLOPE_BIAS * (1.0 + surfaceSlope(n, normalize(-d))), LOCAL_MIN_BIAS);
  return localFiltered(uv, corner, along - bias, view.z, view.w);
}

// The share of point or spot light `i` its cone sends toward `position` (all of it for a point light).
float localCone(int i, vec3 position) {
  vec3 fromLight = position - pointLightPositions[i];
  return spotCone(pointLightSpots[i], fromLight / max(length(fromLight), EPSILON));
}

// The share of light `i` its shadow lets reach `position` (all of it for a light with no shadow).
// Anchored (shadowAnchor, the view model), it is looked up at the eye, facing the light, as the
// sun's is: a lamp behind a wall the weapon is pushed through leaves it in that wall's shadow.
float localShadow(int i, vec3 position, vec3 n) {
  if (i >= localShadowCount) return 1.0;
  vec3 lightPosition = pointLightPositions[i];
  vec3 at = mix(position, shadowAnchor.xyz, shadowAnchor.w);
  vec3 toLight = lightPosition - at;
  vec3 facing = normalize(mix(n, toLight / max(length(toLight), EPSILON), shadowAnchor.w));
  return localVisibility(i, at, facing, lightPosition, pointLightSpots[i].xyz);
}

// How much of point or spot light `i` reaches a point facing `n`: its cone, then its shadow (the
// first lights cast the shadows, in order).
float localReach(int i, vec3 position, vec3 n) {
  float cone = localCone(i, position);
  return cone <= 0.0 ? cone : cone * localShadow(i, position, n);
}
)GLSL";

// The part that knows the view model's own sun shadow (render/view_model_shadow.hpp): the view model
// alone, seen from the sun in a small, sharp picture around the eye, looked up where each of its
// points is. It is what the weapon and the hands cast on each other and on themselves; what the
// world casts on them is the sun's shadow map, looked up at the eye (shadowAnchor).
inline constexpr const char* kLitViewModelShadow = R"GLSL(
const float HELD_NORMAL_OFFSET = 1.5;  // texels the lookup moves off the surface (prevents acne)
const float HELD_MIN_BIAS = 1.0;       // texels of depth...
const float HELD_SLOPE_BIAS = 2.0;     // ... and this many more on surfaces edge-on to the sun
const int HELD_KERNEL = 1;             // (2k+1)^2 taps, each filtered between its texels
const int HELD_TAPS_ACROSS = HELD_KERNEL + 1 + HELD_KERNEL;

uniform sampler2D viewModelShadowMap;  // the view model's depth as the sun sees it
uniform mat4 viewModelLight;           // the world into the sun's view of it
uniform float viewModelShadowOn;       // on: the view model is being drawn and casts its own shadow
uniform float viewModelShadowTexel;    // meters one of its texels covers
uniform float viewModelDepthRange;     // meters between its near and far planes

bool castsHeldShadow() { return viewModelShadowOn > SWITCH_ON && shadowStrength > 0.0; }

// Whether a point is behind what the view model's texel at `texel` (kept on its picture) holds: 1
// lit, 0 shadowed.
float heldTexelLit(vec2 texel, float depth) {
  ivec2 at = clamp(ivec2(texel), ivec2(0), textureSize(viewModelShadowMap, 0) - 1);
  return depth > texelFetch(viewModelShadowMap, at, 0).r ? 0.0 : 1.0;
}

// The share of the four texels around `uv` the point is not behind, weighed by how near each is:
// edges as smooth as the texels are small, with no steps.
float heldBilinear(vec2 uv, float depth) {
  vec2 texel = uv * vec2(textureSize(viewModelShadowMap, 0)) - HALF;
  vec2 corner = floor(texel);
  vec2 share = texel - corner;
  float low = mix(heldTexelLit(corner, depth), heldTexelLit(corner + vec2(1.0, 0.0), depth), share.x);
  float high = mix(heldTexelLit(corner + vec2(0.0, 1.0), depth), heldTexelLit(corner + vec2(1.0), depth), share.x);
  return mix(low, high, share.y);
}

// How much of the sun the view model leaves a point of it facing `n`: 1 = all of it.
float heldShadow(vec3 position, vec3 n, vec3 toSun) {
  if (!castsHeldShadow()) return 1.0;
  vec4 clip = viewModelLight * vec4(position + n * viewModelShadowTexel * HELD_NORMAL_OFFSET, 1.0);
  vec3 coords = clip.xyz / clip.w * HALF + HALF;
  if (!onPicture(coords.xy) || coords.z > 1.0) return 1.0;
  float facing = max(dot(n, toSun), 0.0);
  float bias = viewModelShadowTexel * (HELD_MIN_BIAS + HELD_SLOPE_BIAS * (1.0 - facing)) / viewModelDepthRange;
  float step = 1.0 / float(textureSize(viewModelShadowMap, 0).x);
  float lit = 0.0;
  for (int x = -HELD_KERNEL; x <= HELD_KERNEL; ++x) {
    for (int y = -HELD_KERNEL; y <= HELD_KERNEL; ++y) lit += heldBilinear(coords.xy + vec2(x, y) * step, coords.z - bias);
  }
  return mix(1.0, lit / float(HELD_TAPS_ACROSS * HELD_TAPS_ACROSS), shadowStrength);
}
)GLSL";

}  // namespace redgem::shaders
