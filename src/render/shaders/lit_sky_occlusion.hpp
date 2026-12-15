#pragma once

// How much of the sky a surface sees (see render/sky_occlusion.hpp): the scene's depth seen from
// directions spread over the sky, each in a tile of one atlas around the camera. The camera's
// ambient occlusion pass looks each of its pixels up in every view (kSkyOcclusionCommon), and
// keeps the share of the sky it sees, weighed as its normal faces each direction, in the alpha of
// its picture; the lit pass reads it there with the rest of that picture (lit_screen_shade.hpp),
// and keeps that share of the sky's light, and what bounces between the surface and what covers
// the rest (kLitSkyOcclusion). One lookup a pixel, at half the picture's size, instead of sixteen
// for every surface drawn.

namespace redgem::shaders {

// The ambient occlusion pass's part: the views, and the share of the sky a point sees.
inline constexpr const char* kSkyOcclusionCommon = R"GLSL(
const int SKY_VIEWS = 16;               // render_math::kSkyViews
const float SKY_TILES_ACROSS = 4.0;     // render_math::kSkyTilesAcross
const int SKY_ROWS = 3;                 // render_math::kSkyRows (an orthographic view's last row is 0 0 0 1)
const float SKY_EDGE_FADE = 0.8;        // render_math::kSkyEdgeFade: a view's say fades out from this share of its half width to its edge
const float SKY_WEIGHT_FLOOR = 0.05;    // every direction counts a little: a face looking down takes their mean

uniform sampler2DShadow skyOcclusionMap;          // the atlas: each view's depth, compared as it is read
uniform vec4 skyViews[SKY_VIEWS * SKY_ROWS];      // world to each view's clip space, row by row
uniform float skyOcclusionOn;                     // 0 until the views are drawn
uniform vec2 skyOcclusionBias;                    // meters off the surface, and depth (0..1) toward the view

// Where view `view` looks from: its depth runs from the sky down.
vec3 skyViewDirection(int view) { return -normalize(skyViews[view * SKY_ROWS + 2].xyz); }

vec2 skyTileCorner(int view) {
  float at = float(view);
  return vec2(mod(at, SKY_TILES_ACROSS), floor(at / SKY_TILES_ACROSS)) / SKY_TILES_ACROSS;
}

// How open view `view`'s direction is from `p` (1: nothing covers it); past the view's edges (its
// sides, or its depth), where it says nothing, open.
float skyViewOpen(int view, vec3 p) {
  vec4 at = vec4(p, 1.0);
  int row = view * SKY_ROWS;
  vec3 q = vec3(dot(skyViews[row], at), dot(skyViews[row + 1], at), dot(skyViews[row + 2], at));
  float say = 1.0 - smoothstep(SKY_EDGE_FADE, 1.0, max(max(abs(q.x), abs(q.y)), abs(q.z)));
  vec2 uv = skyTileCorner(view) + (q.xy * HALF + HALF) / SKY_TILES_ACROSS;
  float open = texture(skyOcclusionMap, vec3(uv, q.z * HALF + HALF - skyOcclusionBias.y));
  return mix(1.0, open, say);
}

// The share of the sky's light the surface at `p` (world space) facing `n` takes: each direction
// weighed as the surface faces it.
float skyOpenness(vec3 p, vec3 n) {
  if (skyOcclusionOn < HALF) return 1.0;
  vec3 from = p + n * skyOcclusionBias.x;
  vec2 sums = vec2(0.0);  // open, and weight
  for (int view = 0; view < SKY_VIEWS; ++view) {
    float weight = max(dot(n, skyViewDirection(view)), 0.0) + SKY_WEIGHT_FLOOR;
    sums += vec2(skyViewOpen(view, from) * weight, weight);
  }
  return sums.x / sums.y;
}
)GLSL";

// The lit pass's part: what it does with the share its pixel's sky occlusion says.
inline constexpr const char* kLitSkyOcclusion = R"GLSL(
// How far from the camera (meters, across the ground) the views say all, and from where nothing
// (render_math::kSkySayNear and kSkySayFar).
const float SKY_SAY_NEAR = 40.0;
const float SKY_SAY_FAR = 56.0;
const float SKY_MOST_BOUNCED = 0.9;  // no surface sends all it takes back: the bounces add up to a bound
const float SKY_LEAST_OPEN = 0.05;   // SKY_WEIGHT_FLOOR: no surface sees less of the sky than this

uniform float skyOcclusionOn;  // the views are drawn, and the ambient occlusion reads them

float skyOpen = 1.0;      // the share of the sky's light a surface here takes
float skyViewsSay = 0.0;  // how much the views say of this place (0: past them all)

// Notes how much of the sky the surface at `here` sees: what its ambient occlusion read
// (screenSky), as far as the views say, as dark as the ambient occlusion gets.
void noteSkyOpenness(vec3 here) {
  if (skyOcclusionOn < SWITCH_ON || screenShadeAmount <= 0.0) return;  // (none read: see-through, reflections)
  skyViewsSay = 1.0 - smoothstep(SKY_SAY_NEAR, SKY_SAY_FAR, length((here - viewPos).xz));
  skyOpen = mix(1.0, screenSky, skyViewsSay * screenShadeAmount);
}

// The share of the light from around a matte surface of `albedo` takes: what comes from as much of
// the sky as it sees, and that light bounced back and forth between it and what covers the rest
// (as bright as itself, a surface of the same color).
// What a shade standing in for the sky's cover (the sun's shadow far off, a crown's leaves) darkens
// past what the views found: where they say, only as far as it is darker than they.
float beyondSky(float shade) {
  return mix(shade, min(shade / max(skyOpen, SKY_LEAST_OPEN), 1.0), skyViewsSay);
}

vec3 skyBounced(vec3 albedo) { return vec3(skyOpen) / (1.0 - min(albedo, vec3(SKY_MOST_BOUNCED)) * (1.0 - skyOpen)); }
)GLSL";

}  // namespace redgem::shaders
