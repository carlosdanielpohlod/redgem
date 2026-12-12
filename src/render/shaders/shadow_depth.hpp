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
// in a lit half and a dark one. (So every caster writes its depth itself: the pass discards cut-out
// pixels already, which keeps the card from testing depth early anyway.)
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

inline constexpr const char* kDepthMain = R"GLSL(
const float SUN_PROJECTION = 0.5;  // a projection whose last element is above this keeps sizes (the sun's)

// Whether an impostor's pixel is cast from the depth its picture shows: into the sun's map (the
// lamps' look at it in perspective, from its quad).
bool castsFromPicture() { return drawsImpostor() && matProjection[3][3] > SUN_PROJECTION; }

// How much nearer the sun than its quad the impostor's surface lies, in the map's depth (the sun's
// projection keeps depth even: its third column's third element over 2 a meter).
float pictureDepthShift() {
  if (!castsFromPicture()) return 0.0;
  return IMPOSTOR_HALF * matProjection[2][2] * coverDepth * impostorShape.y * fragImpostorEye.w;
}

void main() {
  if (fadedAway(fragCopy)) discard;
  if (colDiffuse.a * coverageTexel(fragTexCoord) * fragColor.a < alphaCutoff) discard;
  gl_FragDepth = gl_FragCoord.z + pictureDepthShift();
}
)GLSL";

// The whole fragment shader of the shadow map.
inline std::string depth_fragment() {
  return std::string(kDepthHead) + kCopyFade + kImpostorCommon + kImpostorPictures + kImpostorCoverage + kDepthMain;
}

}  // namespace redgem::shaders
