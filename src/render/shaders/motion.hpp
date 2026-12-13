#pragma once

// Where each pixel of the scene's surfaces was the frame before, for temporal anti-aliasing (see
// temporal.hpp): the opaque surfaces drawn again, each vertex placed twice, as now and as the last
// frame's records, bones and wind placed it (previousTexels, previousTime), and seen through the
// last frame's camera. Neither view is moved by the frame's jitter: what moved is only what moved
// in the world. The picture is drawn where the lit pass draws it, jitter and all.

#include <string>

#include "render/shaders/copy_fade.hpp"
#include "render/shaders/lit_vertex.hpp"

namespace redgem::shaders {

inline constexpr const char* kPreviousTexels = "previousTexels";
inline constexpr const char* kPreviousTime = "previousTime";
inline constexpr const char* kPreviousViewPosition = "previousViewPos";
inline constexpr const char* kViewProjection = "viewProjection";
inline constexpr const char* kCovering = "covering";
inline constexpr const char* kPreviousViewProjection = "previousViewProjection";

inline constexpr const char* kStillTexels = "stillTexels";
inline constexpr const char* kMotionDepthProjection = "depthProjection";

inline constexpr const char* kMotionVertexMain = R"GLSL(
uniform float previousTime;
uniform mat4 viewProjection;           // this frame's camera, without the jitter
uniform mat4 previousViewProjection;   // the last frame's
out vec2 fragTexCoord;
out vec4 fragColor;
flat out vec4 fragCopy;
out vec4 nowClip;
out vec4 beforeClip;
out vec2 fragBladeAcross;
out vec3 fragLocal;  // the vertex in its mesh's own space (where an impostor's pixel is on its quad)

void main() {
  int record = int(instanceSlot) * TEXELS_PER_INSTANCE;
  mat4 toWorld = matrixOf(frameTexels, record);
  vec4 look = texelOf(frameTexels, record + LOOK_TEXEL);
  fragCopy = bladesCopy(vec4(keptCopy(copyOf(record), toWorld, posed(look)), 0.0, 0.0));
  Blade blade = Blade(vertexPosition, vertexNormal, baseUv(), vec3(1.0), NOT_ACROSS);
  if (drawsBlades()) blade = bladeAt(vertexPosition, toWorld[3].xyz);
  if (drawsImpostor()) blade = impostorVertex(toWorld);
  fragTexCoord = blade.uv;
  fragBladeAcross = blade.across;
  fragColor = drawsBlades() ? bladeColor(blade) : vertexColor;
  float ground = toWorld[3].y;
  if (posed(look)) toWorld = skeletonPose(frameTexels, int(look.a));
  vec3 origin = toWorld[3].xyz;
  vec3 position = shaped(blade.position, frameTexels, shapeKeysOf(frameTexels, record), POSITION_DELTA);
  fragLocal = position;
  vec4 world = placedBy(toWorld, position, ground, frameTexels, record, time, false);
  nowClip = viewProjection * world;
  vec3 before = bladeBefore(vertexPosition, origin, position);
  beforeClip = previousViewProjection * placedBefore(toWorld, before, ground, record, previousTime);
  gl_Position = matProjection * matView * world;
}
)GLSL";

// What moved, in texture coordinates of the picture (rg), and its previous logarithmic view depth (b).
// Cut-out and fading surfaces leave out what the lit pass leaves out (alpha tested, not covered).
// Covering, a see-through surface writes how much of the pixel it covers instead, into alpha.
inline constexpr const char* kMotionHead = R"GLSL(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
flat in vec4 fragCopy;
in vec4 nowClip;
in vec4 beforeClip;
in vec2 fragBladeAcross;
in vec3 fragLocal;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform float alphaCutoff;
uniform float alphaDithered;
uniform float alphaCeiling;
uniform float waterEnabled;
uniform float covering;  // on: how much a see-through surface covers the pixel, into alpha alone
out vec4 finalColor;
)GLSL";

// Where a pixel moved from (see kMotionMain's output), as the motion pass and the lit pass both
// work it out: from the vertex's place now and the last frame's (nowClip, beforeClip), with the
// last frame's depth signed for surfaces that cover a pixel only in some frames: copies drawn in a
// pattern of their pixels, a cut-out's edge (a leaf's) and grass blades, which the jitter moves
// across the pixel. Needs SWITCH_ON, alphaDithered, alphaCutoff and fragCopy before it.
inline constexpr const char* kMotionOf = R"GLSL(
const float NDC_TO_TEXTURE = 0.5;   // normalized device coordinates span 2 across, a texture 1
const float NOWHERE = 0.0001;       // a w this small was behind the last frame's camera
const float INVALID_DEPTH = -1024.0;  // the surface was behind the previous camera
const float CUT_OUT_SOLID = 1.0;  // a texel this opaque lies inside a cut-out, off its edge
// Whether `alpha`, a cut-out's texel as filtered, lies on its edge: only partly opaque.
bool cutOutEdge(float alpha) { return alphaCutoff > 0.0 && alpha < CUT_OUT_SOLID; }
const float BLADE_EDGE_PIXELS = 1.0;  // a blade's fragment this near its side covers the pixel only in some frames
const float BLADE_LEAST_RATE = 1e-6;  // of the share across a blade, the least it changes from pixel to pixel
const float BLADE_LEAST_HALF_WIDTH = 1e-12;  // meters: only a blade's very tip (or no blade) is narrower
const float BLADE_OFF_EDGE = 1e6;            // pixels from a side: until noteBladeEdge runs, no edge
// Pixels from the fragment to its blade's side, worked out by noteBladeEdge first thing in main,
// while every fragment still runs: the share of the way out to its side it stands (Blade's across,
// offset over half width: -1 or 1 all along a side, even by the tip, and the same up the blade),
// and how fast that changes from pixel to pixel (the length of its gradient, whichever way the
// blade runs on screen).
float bladeEdgePixels = BLADE_OFF_EDGE;
void noteBladeEdge() {
  float share = fragBladeAcross.x / max(fragBladeAcross.y, BLADE_LEAST_HALF_WIDTH);
  float rate = length(vec2(dFdx(share), dFdy(share)));
  bladeEdgePixels = (1.0 - abs(share)) / max(rate, BLADE_LEAST_RATE);
}
// Whether the fragment is of a grass blade (grass_blades.hpp's bladesCopy) and within
// BLADE_EDGE_PIXELS of its side: all of a blade thinner than that, and its tip. The inside of a
// blade drawn wide (close up) is an opaque surface's.
bool onBladeEdge() { return fragCopy.w > SWITCH_ON && bladeEdgePixels < BLADE_EDGE_PIXELS; }
bool stochasticCoverage(float alpha) {
  return alphaDithered > SWITCH_ON || cutOutEdge(alpha) || min(fragCopy.x, fragCopy.y) < 1.0 || onBladeEdge();
}
uniform float viewModelDepths;  // the view model's pass: the share of the depth its depths are squeezed into (0: the world's)
uniform vec2 depthProjection;   // the world's projection's z scale and translation, as the temporal pass reads depths
const float MOTION_DEPTH_RANGE = 2.0;  // a depth of 0..1 is -1..1 in clip space
// The view model's depth the last frame as the temporal pass reads a depth of the picture: its
// window depth squeezed as it is drawn (see renderer_view_model.cpp), taken through the world's
// projection. Its history then matches what this frame's depth says there.
float squeezedDepth() {
  float window = (beforeClip.z / beforeClip.w * NDC_TO_TEXTURE + NDC_TO_TEXTURE) * viewModelDepths;
  float distance = depthProjection.y / (window * MOTION_DEPTH_RANGE - 1.0 + depthProjection.x);
  return log2(1.0 + max(distance, 0.0));
}
float previousDepth(float alpha) {
  if (beforeClip.w <= NOWHERE) return INVALID_DEPTH;
  float depth = viewModelDepths > 0.0 ? squeezedDepth() : log2(1.0 + beforeClip.w);
  return stochasticCoverage(alpha) ? -depth : depth;
}
// What moved (rg), its previous depth (b) and whether it is water (a's 0: what the opaque write),
// of a surface `alpha` opaque here.
vec4 movedFrom(float alpha) {
  vec2 now = nowClip.xy / nowClip.w;
  vec2 before = beforeClip.w > NOWHERE ? beforeClip.xy / beforeClip.w : now;
  return vec4((now - before) * NDC_TO_TEXTURE, previousDepth(alpha), 0.0);
}
)GLSL";

inline constexpr const char* kMotionSwitchOn = "const float SWITCH_ON = 0.5;  // switches arrive as floats\n";

inline constexpr const char* kMotionMain = R"GLSL(
bool leftOut(float alpha) {
  if (alpha >= alphaCeiling) return true;
  return alphaDithered > SWITCH_ON ? alpha <= keptNoise(fragCopy) : alpha < alphaCutoff;
}
void main() {
  noteBladeEdge();
  bool faded = fadedAway(fragCopy);  // (left out once its texels are read: see copy_fade.hpp)
  float alpha = colDiffuse.a * baseTexel(fragTexCoord).a * fragColor.a;
  if (waterEnabled > SWITCH_ON) alpha = 1.0;
  if (faded || leftOut(alpha)) discard;
  if (covering > SWITCH_ON) {
    finalColor = vec4(0.0, 0.0, 0.0, alpha);
    return;
  }
  vec4 moved = movedFrom(alpha);
  finalColor = vec4(moved.rgb, waterEnabled > SWITCH_ON ? 1.0 : 0.0);
}
)GLSL";

inline constexpr const char* kWritesMotion = "writesMotion";

// The lit pass's own motion (see Renderer::Impl::draw_surfaces): while writesMotion is on, its
// opaque surfaces write where each pixel moved from into a second color, as the motion pass would.
inline constexpr const char* kLitMotionFragment = R"GLSL(
in vec4 nowClip;
in vec4 beforeClip;
in vec2 fragBladeAcross;  // a blade's across (grass_blades.hpp's Blade)
uniform float writesMotion;
layout(location = 1) out vec4 motionColor;
)GLSL";

inline constexpr const char* kMotionSamples = "motionSamples";
inline constexpr const char* kDepthSamples = "depthSamples";
inline constexpr const char* kSampleCount = "sampleCount";

// The lit pass's motion and depth, drawn with several samples a pixel, taken into the motion
// target one sample a pixel: the nearest, so that a pixel's motion and depth are of one surface
// (an average of two surfaces' motions or depths would be neither's), and of the one in front
// where a cut-out edge covers only some of its samples. Drawn as one triangle over the whole
// target.
inline constexpr const char* kMotionResolveVertex = R"GLSL(
#version 330
const vec2 CORNERS[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));  // a triangle holding -1..1
void main() { gl_Position = vec4(CORNERS[gl_VertexID], 0.0, 1.0); }
)GLSL";

inline constexpr const char* kMotionResolveFragment = R"GLSL(
#version 330
uniform sampler2DMS motionSamples;
uniform sampler2DMS depthSamples;
uniform int sampleCount;
out vec4 finalColor;
void main() {
  ivec2 at = ivec2(gl_FragCoord.xy);
  int nearest = 0;
  float depth = texelFetch(depthSamples, at, 0).r;
  for (int i = 1; i < sampleCount; ++i) {
    float d = texelFetch(depthSamples, at, i).r;
    if (d < depth) { depth = d; nearest = i; }
  }
  finalColor = texelFetch(motionSamples, at, nearest);
  gl_FragDepth = depth;
}
)GLSL";

// The motion pass's fragment shader, whole: its fading copies as the lit pass's (copy_fade.hpp).
inline std::string motion_fragment() {
  return std::string(kMotionHead) + kCopyFade + kMotionSwitchOn + kMotionOf + kSrgbDecode + kImpostorCommon +
         kImpostorPictures + kImpostorFragment + kMotionMain;
}

// The motion pass's vertex shader, whole: the lit pass's placement, done twice.
inline std::string motion_vertex() {
  return std::string(kVertexHead) + kWaterWaves + shape_key_limits() + blade_limits() + kGrassBlades + kImpostorCommon +
         kImpostorVertex + kVertexPlacement + kBladeMotion + kMotionVertexMain;
}

}  // namespace redgem::shaders
