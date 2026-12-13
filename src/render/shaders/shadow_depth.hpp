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

// How much nearer the sun than its quad the impostor's surface lies, in the map's depth (the sun's
// projection keeps depth even: its third column's third element over 2 a meter).
float pictureDepthShift() {
  if (!castsFromPicture()) return 0.0;
  return IMPOSTOR_HALF * matProjection[2][2] * coverDepth() * impostorShape.y * fragImpostorEye.w;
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
