#pragma once

// The compute tier's occlusion culling (see render/occlusion_culling.hpp): a pyramid of the
// farthest depth (Hi-Z), and the test of each scattered copy's sphere against it. Desktop OpenGL
// 4.3 only: the basic tier never compiles them.

namespace redgem::shaders {

inline constexpr int kOcclusionGroup = 64;  // copies a work group tests
inline constexpr int kPyramidGroup = 8;     // texels across a work group of the pyramid

// One level of the pyramid from the one before (or, at level 0, from the depth picture): each
// texel the farthest of the 2x2 under it (3 across or down where the one before is odd, so that
// no row or column is left out).
inline constexpr const char* kPyramidCompute = R"GLSL(
#version 430
layout(local_size_x = 8, local_size_y = 8) in;
layout(r32f, binding = 0) uniform writeonly image2D level;
layout(r32f, binding = 1) uniform readonly image2D before;  // the level before (past level 0)
uniform sampler2D depth;      // the depth picture (for level 0)
uniform int fromDepth;
uniform ivec2 belowSize;
uniform ivec2 levelSize;

float below(ivec2 at) { return fromDepth != 0 ? texelFetch(depth, at, 0).r : imageLoad(before, at).r; }

float farthestUnder(ivec2 at) {
  ivec2 first = at * 2;
  ivec2 last = min(first + 1 + ivec2(equal(at, levelSize - 1)) * (belowSize & 1), belowSize - 1);
  float farthest = 0.0;
  for (int y = first.y; y <= last.y; ++y)
    for (int x = first.x; x <= last.x; ++x) farthest = max(farthest, below(ivec2(x, y)));
  return farthest;
}

void main() {
  ivec2 at = ivec2(gl_GlobalInvocationID.xy);
  if (any(greaterThanEqual(at, levelSize))) return;
  imageStore(level, at, vec4(farthestUnder(at)));
}
)GLSL";

// Each copy of the culled batches, by its slot among the pass's. Phase 1 keeps the copies seen
// the frame before (list 0: drawn first, they make the depth the pyramid is built from). Phase 2
// tests every copy against the pyramid: the ones seen go to list 1 (all that are shaded), the ones
// seen now and not the frame before to list 2 (their depth is drawn after the pyramid), and
// whether each was seen is kept for the next frame.
inline constexpr const char* kCullCompute = R"GLSL(
#version 430
layout(local_size_x = 64) in;

struct Batch {
  uint first;          // its slots, from the pass's first
  uint count;
  uint commandFirst;   // its parts' draw commands in list 0 (lists 1 and 2 follow, a list apart)
  uint commandCount;   // 0: not culled
  vec4 sphere;         // around its mesh, in the mesh's own space: center, radius
};
struct Command {
  uint count;
  uint instanceCount;
  uint firstIndex;
  uint baseVertex;
  uint baseInstance;
};

layout(std430, binding = 0) readonly buffer Slots { float slots[]; };
layout(std430, binding = 1) readonly buffer Batches { Batch batches[]; };
layout(std430, binding = 2) buffer Commands { Command commands[]; };
layout(std430, binding = 3) buffer Seen { uint seen[]; };
layout(std430, binding = 4) writeonly buffer Kept { float kept[]; };

uniform sampler2D frameTexels;
uniform sampler2D pyramid;
uniform int passFirst;        // the pass's first slot in Slots
uniform int slotCount;        // the pass's slots
uniform int batchCount;
uniform int commandsPerList;
uniform int phase;            // 1 or 2
uniform mat4 viewProjection;
uniform vec2 pyramidSize;     // level 0, texels
uniform int pyramidLevels;
uniform float swayReach;      // meters a swaying copy can move (the wind's)
uniform int testOff;  // DEBUG
uniform float radiusScale;  // DEBUG

const int TEXELS_PER_ROW = 2048;
const int TEXELS_PER_INSTANCE = 9;
const int NORMAL_TEXEL = 4;
const float NEAREST_W = 0.001;   // a corner nearer than this is at or behind the eye: the copy is seen
const float MARGIN_TEXELS = 1.0; // the depth was drawn jittered: a texel around the copy is looked at too

vec4 texelOf(int index) { return texelFetch(frameTexels, ivec2(index % TEXELS_PER_ROW, index / TEXELS_PER_ROW), 0); }

int batchOf(uint slot) {
  int low = 0;
  int high = batchCount - 1;
  while (low < high) {
    int middle = (low + high + 1) / 2;
    if (batches[middle].first <= slot) low = middle; else high = middle - 1;
  }
  return low;
}

// Where in its list, and how far on, the copy goes: each part of its mesh counts it.
void keep(Batch batch, int list, float record) {
  uint first = batch.commandFirst + uint(list * commandsPerList);
  uint at = atomicAdd(commands[first].instanceCount, 1u);
  for (uint part = 1u; part < batch.commandCount; ++part) atomicAdd(commands[first + part].instanceCount, 1u);
  kept[uint(list * slotCount) + batch.first + at] = record;
}

// Whether the sphere at `center` (world) with `radius` is hidden behind the pyramid's depth.
bool hidden(vec3 center, float radius) {
  vec3 low = vec3(1.0);
  vec3 high = vec3(-1.0);
  for (int corner = 0; corner < 8; ++corner) {
    vec3 offset = vec3((corner & 1) != 0 ? radius : -radius, (corner & 2) != 0 ? radius : -radius,
                       (corner & 4) != 0 ? radius : -radius);
    vec4 clip = viewProjection * vec4(center + offset, 1.0);
    if (clip.w < NEAREST_W) return false;
    vec3 ndc = clip.xyz / clip.w;
    low = min(low, ndc);
    high = max(high, ndc);
  }
  if (any(lessThan(high.xy, vec2(-1.0))) || any(greaterThan(low.xy, vec2(1.0)))) return true;  // off the picture
  if (testOff == 2) return false;  // DEBUG
  vec2 from = clamp((low.xy * 0.5 + 0.5) * pyramidSize - MARGIN_TEXELS, vec2(0.0), pyramidSize - 1.0);
  vec2 to = clamp((high.xy * 0.5 + 0.5) * pyramidSize + MARGIN_TEXELS, vec2(0.0), pyramidSize - 1.0);
  float span = max(to.x - from.x, to.y - from.y);
  int level = clamp(int(ceil(log2(max(span, 1.0)))), 0, pyramidLevels - 1);
  ivec2 size = textureSize(pyramid, level);
  ivec2 first = ivec2(from) >> level;
  ivec2 last = min(ivec2(to) >> level, size - 1);
  float farthest = 0.0;
  for (int y = first.y; y <= last.y; ++y)
    for (int x = first.x; x <= last.x; ++x) farthest = max(farthest, texelFetch(pyramid, ivec2(x, y), level).r);
  return low.z * 0.5 + 0.5 > farthest;
}

void main() {
  int index = int(gl_GlobalInvocationID.x);
  if (index >= slotCount) return;
  Batch batch = batches[batchOf(uint(index))];
  if (batch.commandCount == 0u) return;
  float slot = slots[passFirst + index];
  int record = int(slot);
  bool before = seen[record] != 0u;
  if (phase == 1) {
    if (before) keep(batch, 0, slot);
    return;
  }
  int texel = record * TEXELS_PER_INSTANCE;
  mat4 toWorld = mat4(texelOf(texel), texelOf(texel + 1), texelOf(texel + 2), texelOf(texel + 3));
  float scale = max(length(toWorld[0].xyz), max(length(toWorld[1].xyz), length(toWorld[2].xyz)));
  float sway = texelOf(texel + NORMAL_TEXEL).w * swayReach;
  vec3 center = (toWorld * vec4(batch.sphere.xyz, 1.0)).xyz;
  bool now = testOff == 1 || !hidden(center, (batch.sphere.w * scale + sway) * radiusScale);
  seen[record] = now ? 1u : 0u;
  if (!now) return;
  keep(batch, 1, slot);
  if (!before) keep(batch, 2, slot);
}
)GLSL";

}  // namespace redgem::shaders
