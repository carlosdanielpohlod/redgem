#pragma once

// The camera's ambient occlusion and contact shadows, read by the lit shader (see
// Renderer::Impl::draw_occlusion): drawn from the last frame's depth, and read where the fragment
// was then, so that they darken only the light they stand for. The ambient occlusion darkens the
// ambient light, and the contact shadows the sun.

namespace redgem::shaders {

inline constexpr const char* kLitScreenShade = R"GLSL(
uniform sampler2D screenShade;    // r: open to the ambient light, g: open to the sun (contact shadows)
uniform float screenShadeAmount;  // how dark the ambient occlusion gets; 0: neither is read
uniform vec2 screenShadeTexel;    // the size of one of the picture's pixels, as a share of it

// Whether `uv` lies on the picture.
bool onPicture(vec2 uv) { return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))); }

// Where the fragment was on the last frame's picture: as the motion says where it is written (with
// temporal anti-aliasing), else where it is now.
vec2 lastPictureAt() {
  if (writesMotion > SWITCH_ON && beforeClip.w > 0.0) return beforeClip.xy / beforeClip.w * HALF + HALF;
  return gl_FragCoord.xy * screenShadeTexel;
}

// How much of the sun an occluded crease still gets (a micro-shadow): in a crease open to only part
// of the sky, the sun shining in at a slant is mostly blocked too, square on it is not. The
// crease's opening is taken as twice its openness squared. (Among blades of grass, this is the sun
// the blades around keep off, which the shadow map is too coarse to show.)
float sunInCrease(float open, float sunCosine) { return clamp(abs(sunCosine) + 2.0 * open * open - 1.0, 0.0, 1.0); }

// How far the surface the shade was worked out for is from the eye (its b: see
// ambient_occlusion.hpp), and how near a surface's own distance must be to it to borrow it: as a
// share, a half (what the shade's own texels blur across an edge stays within it).
const float SHADE_LOG_NEAREST = -4.0;
const float SHADE_LOG_SPAN = 16.0;
const float SAME_SHADE_DISTANCE = 0.585;  // log2 of 1.5

// Whether the shade at a spot of the last picture (`shade`) was worked out for a surface as far
// from the eye as this fragment.
bool sameDistance(vec4 shade) {
  float there = SHADE_LOG_NEAREST + shade.b * SHADE_LOG_SPAN;
  return abs(log2(length(viewPos - fragPosition)) - there) < SAME_SHADE_DISTANCE;
}

// The shade here: read where the fragment was on the last picture. When it was off that picture (a
// turn of the camera has just brought it into view), it is borrowed from the spot it is at now,
// which showed what the turn has since moved inward: most often the surface right beside it, of
// the same kind (grass beside grass). Left open instead, the strip a turn brings in at the
// picture's edge flashed bright for a frame, all along the turn. But a quick turn brings in a wide
// strip, where that spot showed something else (looking down from a tree's crown, its leaves and
// branches): borrowed, their deep shade darkened the ground as a dark rectangle. So it is borrowed
// only from a surface as far from the eye, and left open otherwise.
vec4 screenShadeRead() {
  vec2 uv = lastPictureAt();
  if (onPicture(uv)) return texture(screenShade, uv);
  vec4 borrowed = texture(screenShade, gl_FragCoord.xy * screenShadeTexel);
  return sameDistance(borrowed) ? borrowed : vec4(1.0);
}

// What the ambient occlusion (x) and the contact shadows (y) leave of each light here.
vec2 screenShadeHere() {
  if (screenShadeAmount <= 0.0) return vec2(1.0);
  vec2 shade = screenShadeRead().rg;
  return vec2(mix(1.0, shade.r, screenShadeAmount), shade.g);
}
)GLSL";

}  // namespace redgem::shaders
