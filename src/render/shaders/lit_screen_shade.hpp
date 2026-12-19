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
uniform mat4 screenShadeView;     // world to the picture of the camera they were drawn for

// Whether `uv` lies on the picture.
bool onPicture(vec2 uv) { return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))); }

// Where the fragment was on the last frame's picture: as the motion says where it is written (with
// temporal anti-aliasing), else where its place is seen by the camera the shade was drawn for (what
// moved since is read where it is now). Read where the fragment is now instead, a turning camera
// put the shade of what it saw a frame ago on what it sees now: dark contact shadows on the open
// ground beside what cast them, slid as far as the camera turned. `behind`: the place was behind
// that camera, on no picture.
vec2 lastPictureAt(out bool behind) {
  behind = false;
  if (writesMotion > SWITCH_ON && beforeClip.w > 0.0) return beforeClip.xy / beforeClip.w * HALF + HALF;
  vec4 then = screenShadeView * vec4(fragPosition, 1.0);
  behind = then.w <= 0.0;
  return behind ? vec2(0.0) : then.xy / then.w * HALF + HALF;
}

// How much of the sun an occluded crease still gets (a micro-shadow): in a crease open to only part
// of the sky, the sun shining in at a slant is mostly blocked too, square on it is not. The
// crease's opening is taken as twice its openness squared. (Among blades of grass, this is the sun
// the blades around keep off, which the shadow map is too coarse to show.)
float sunInCrease(float open, float sunCosine) { return clamp(abs(sunCosine) + 2.0 * open * open - 1.0, 0.0, 1.0); }

// How far the surface the shade was worked out for is from the eye (its b: see
// ambient_occlusion.hpp, whose encoding these repeat), and how near a surface's own distance must
// be to it to borrow it: within a factor of 1.5 either way.
const float SHADE_LOG_NEAREST = -4.0;
const float SHADE_LOG_SPAN = 16.0;
const float SAME_SHADE_DISTANCE = 0.585;  // log2 of 1.5

const float HELD_LOG_REACH = 0.585;       // log2 of 1.5 meters: what is in hand is nearer to the eye than this

// log2 of the meters from the eye of the surface a shade was worked out for.
float shadeDistance(vec4 shade) { return SHADE_LOG_NEAREST + shade.b * SHADE_LOG_SPAN; }

// Whether the shade at a spot of the last picture (`shade`) was worked out for a surface as far
// from the eye as this fragment.
bool sameDistance(vec4 shade) {
  return abs(log2(length(viewPos - fragPosition)) - shadeDistance(shade)) < SAME_SHADE_DISTANCE;
}

// Whether the shade was worked out for something held before the eye: the view model.
bool shadeOfHeld(vec4 shade) { return shadeDistance(shade) < HELD_LOG_REACH; }

// The shade at a spot of the last picture. Where two surfaces meet there, the blend of their shades
// was worked out for neither (it left a bright line along a weapon's edge): the nearest one's alone.
vec4 shadeAt(vec2 uv) {
  vec4 blended = texture(screenShade, uv);
  if (sameDistance(blended)) return blended;
  ivec2 size = textureSize(screenShade, 0);
  return texelFetch(screenShade, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0);
}

// The shade here: read where the fragment was on the last picture. When it was off that picture (a
// turn of the camera has just brought it into view), it is borrowed from the nearest spot on that
// picture's edge, which showed the surface right beside it: most often of the same kind (grass
// beside grass). Left open instead, the strip a turn brings in at the picture's edge flashed bright
// for a frame, all along the turn. Borrowed from the spot it is at now instead, a quick turn's wide
// strip took the shade of whatever the turn had since moved inward: the dark foot of a rock
// stood on open ground beside it. Behind where the camera looked, it is borrowed from the spot it
// is at now. Either way the shade read is kept only when it was worked out for a surface as far
// from the eye, and left open otherwise: ground a step has just uncovered does not take the deep
// shade of the rock that hid it, nor the ground under a tree's crown that of its leaves and
// branches (seen at that spot of the picture before, they darkened it as a dark rectangle).
// What the view model hid is borrowed from the spot it is at now: what is held stays where it is on
// the picture, so that spot showed the world beside it. Left open, a bright outline ran along a
// weapon as the camera turned.
vec4 screenShadeRead() {
  bool behind;
  vec2 uv = lastPictureAt(behind);
  vec2 at = behind ? gl_FragCoord.xy * screenShadeTexel : clamp(uv, vec2(0.0), vec2(1.0));
  vec4 shade = shadeAt(at);
  if (!sameDistance(shade) && shadeOfHeld(shade)) shade = shadeAt(gl_FragCoord.xy * screenShadeTexel);
  return sameDistance(shade) ? shade : vec4(1.0);
}

// Far from the eye the camera's ambient occlusion misses what covers a surface from above: a
// wood's canopy is seldom on the screen near the ground under it, and lit by the whole sky that
// ground read as snow. There the sun's shadow stands in for the cover: in daylight, a surface the
// sun does not reach is taken to see only part of the sky (as under trees, or beside a wall).
const float COVER_NEAR = 15.0;     // meters from the eye: the ambient occlusion holds to here,
const float COVER_FAR = 45.0;      // and from here the sun's shadow says all
const float COVER_SKY = 0.2;       // of the sky a surface in the sun's shadow sees (a closed canopy)
const float COVER_SUN_HIGH = 0.15;  // the sun's height (its sine) from which its shadow says so fully

const float COVER_FACING = 0.2;     // how square on to the sun a face is (its cosine) before its shadow says so

// How much of the sky a surface `distance` meters off sees, as the sun's shadow (`sunlit`, with
// the sun `sunHeight` up) says.
float skyUnderCover(float distance, float sunlit, float sunHeight) {
  float far = smoothstep(COVER_NEAR, COVER_FAR, distance) * smoothstep(0.0, COVER_SUN_HIGH, sunHeight);
  return mix(1.0, mix(COVER_SKY, 1.0, sunlit), far);
}

// The sun's shadow on a face as cover: only on a face turned to the sun (`facing`, the cosine), as
// a face turned away is in its own shade, however open to the sky it is.
float castShadow(float sunlit, float facing) { return mix(1.0, sunlit, smoothstep(0.0, COVER_FACING, facing)); }

// The share of the sky the surface here sees, as the sky's views say (its a: see
// lit_sky_occlusion.hpp); all of it until screenShadeHere reads it.
float screenSky = 1.0;

// What the ambient occlusion (x) and the contact shadows (y) leave of each light here.
vec2 screenShadeHere() {
  if (screenShadeAmount <= 0.0) return vec2(1.0);
  vec4 shade = screenShadeRead();
  screenSky = shade.a;
  return vec2(mix(1.0, shade.r, screenShadeAmount), shade.g);
}
)GLSL";

}  // namespace redgem::shaders
