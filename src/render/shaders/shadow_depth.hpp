#pragma once

#include <string>

#include "render/shaders/copy_fade.hpp"
#include "render/shaders/impostor.hpp"

namespace redgem::shaders {

// Depth-only pass for the shadow map: same vertices as the lit pass (wind included), cut-out
// materials leave holes, and copies fading by distance leave the same share of their shadow out.
// An impostor casts the shadow of the pictures taken nearest the sun's direction, their cut-out
// read (impostor.hpp's kImpostorCoverage), each pixel from the depth its picture shows: a crown's
// side toward the sun shades its far side, not a flat card through its middle that cut the crown
// in a lit half and a dark one. A shader that writes its pixels' depth leaves its draws without
// early depth testing, so the impostors cast with a program of their own (CasterDepth::FromPictures)
// and every other caster keeps it.
inline constexpr const char* kDepthHead = R"GLSL(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
flat in vec4 fragCopy;
in vec3 fragLocal;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform float alphaCutoff;
uniform mat4 matProjection;
)GLSL";

// Which of the shadow map's two programs: the one most casters draw with, writing the depth their
// triangles have, or the impostors', each pixel's from the depth its picture shows.
enum class CasterDepth { AsDrawn, FromPictures };

inline constexpr const char* kDepthCut = R"GLSL(
// Whether a pixel casts no shadow: its copy faded that far, or its material cut out there.
bool leftOut() {
  float cover = coverageTexel(fragTexCoord);  // (read before a faded pixel goes: see copy_fade.hpp)
  return fadedAway(fragCopy) || colDiffuse.a * cover * fragColor.a < alphaCutoff;
}
)GLSL";

inline constexpr const char* kDepthMain = R"GLSL(
void main() {
  if (leftOut()) discard;
}
)GLSL";

inline constexpr const char* kPictureDepthMain = R"GLSL(
// Whether an impostor's pixel is cast from the depth its picture shows: into the sun's map (the
// lamps' look at it in perspective, from its quad). The vertex stage says which: no eye's place for the sun.
bool castsFromPicture() { return drawsImpostor() && fragImpostorView.w <= IMPOSTOR_ON; }

// The depth (in radii toward the sun from the crown's middle) a pixel casts from. Its picture shows
// the crown's surface toward the sun, but the leaves that block the sun lie through the crown
// behind it: cast from the surface alone, a leaf just inside the crown's sunlit side was shaded by
// all of the crown. So each pixel casts from a depth its own noise picks, as deep as a ray from the
// sun has gone before it meets that share of the cover the picture shows: leaves spread evenly
// through the crown, from its surface to as far past the middle, the share of a ray they have
// stopped grows as 1 - (1 - cover)^(depth / chord), most of it in the crown's first leaves.
const vec2 DEPTH_NOISE_SHIFT = vec2(47.0, 17.0);  // pixels: away from the noise that picks its cover
const float MOST_CAST_COVER = 0.99;               // (all of it would stop a ray at once)
const float LEAST_CAST_COVER = 1e-3;              // (less, the logarithms below are rounding alone)
float depthNoise() { return fract(NOISE_WEIGHTS.z * fract(dot(gl_FragCoord.xy + DEPTH_NOISE_SHIFT, NOISE_WEIGHTS.xy))); }
float castDepth() {
  float front = coverDepth();
  float cover = clamp(coverShare, LEAST_CAST_COVER, MOST_CAST_COVER);
  float through = clamp(log(1.0 - depthNoise() * cover) / log(1.0 - cover), 0.0, 1.0);  // 0 at the surface, 1 past the middle
  return mix(front, -abs(front), through);
}

// How much nearer the sun than its quad the impostor's surface lies, in the map's depth (the sun's
// projection keeps depth even: its third column's third element over 2 a meter).
float pictureDepthShift() {
  if (!castsFromPicture()) return 0.0;
  return IMPOSTOR_HALF * matProjection[2][2] * castDepth() * impostorShape.y * fragImpostorEye.w;
}

void main() {
  if (leftOut()) discard;
  gl_FragDepth = gl_FragCoord.z + pictureDepthShift();
}
)GLSL";

// The whole fragment shader of the shadow map, for one of its programs.
inline std::string depth_fragment(CasterDepth depth = CasterDepth::AsDrawn) {
  const char* main = depth == CasterDepth::FromPictures ? kPictureDepthMain : kDepthMain;
  return std::string(kDepthHead) + kCopyFade + kImpostorCommon + kImpostorPictures + kImpostorCoverage + kDepthCut +
         main;
}

}  // namespace redgem::shaders
