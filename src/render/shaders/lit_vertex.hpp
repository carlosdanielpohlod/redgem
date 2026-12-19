#pragma once

// The vertex shader of everything a scene is made of: the lit pass and the shadow map's depth pass
// (and, in motion.hpp, where each vertex was the frame before).

#include <string>

#include "render/instance_records.hpp"
#include "render/shaders/grass_blades.hpp"
#include "render/shaders/impostor.hpp"

#include "render/shaders/water_waves.hpp"

namespace redgem::shaders {

// Every mesh is drawn instanced: each copy of it in one call finds where it is in frameTexels by
// instanceSlot, the number of its record (see instance_records.hpp), four floats a texel and
// TEXELS_PER_ROW texels to a row (defined for every shader when it is compiled, see
// shader_source.hpp). A record also gives the copy's tint and where its skeleton's bones are.
// Foliage (windAmount > 0) of a copy that sways (its record says) sways: parts higher above the
// copy's own origin move more, each copy with its own phase, from where it stands. Skinned meshes
// (skinned > 0.5) are placed by their skeleton: each vertex follows up to four bones, whose
// matrices already lead to world space. A scattered copy may fade out (and in) at the ends of the
// distances it is drawn at, and be lit as if it faced up (grass), as its record says. A part with
// shape keys (morphFirst >= 0) moves each vertex, and turns its normal, by the keys its copy's
// record points at, before its skeleton poses it (see morph_shapes.hpp); its tangent (a part
// without tangents of its own is handed one of zero) turns with them, for a normal map's frame.
// An impostor's quad turns to the eye of the pass (impostor.hpp).
//
// lit_vertex() puts its parts together: what it takes, where a copy's vertex is, and its main.
inline constexpr const char* kVertexHead = R"GLSL(
#version 330
// The camera's opaque pass draws a surface's depth, then its light where that same depth was drawn
// (render_math::DepthStage): both draws must place it alike.
invariant gl_Position;
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexTangent;  // xyzw: a normal map's +U direction and its handedness; zero: none
in vec4 vertexColor;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;
in vec2 vertexTexCoord2;  // the second UV set (TEXCOORD_1), on parts whose material reads it
// Past every place raylib binds a mesh's attributes to (rlgl.h): a shader that leaves some of
// those unused (the motion pass, its normals) must not have its record number put in their place,
// where drawing the copies would take the mesh's own attribute away from the other passes.
layout(location = 9) in float instanceSlot;
uniform sampler2D frameTexels;
uniform float skinned;
uniform sampler2D morphTexels;  // every part's shape-key deltas
uniform float morphFirst;       // where this part's start in them (below 0: it has none)
uniform float morphVertices;    // how many vertices it has: each key has a delta for every one

uniform vec3 viewPos;               // the game camera's, in every pass: copies fade by their distance to it
uniform mat4 matView;
uniform mat4 matProjection;
uniform float windAmount;
uniform float time;
// Levels of detail (render/level_span.hpp): a distance where a copy hands over to another level
// comes negative, and the pass judges a copy levelScale times as far as it is there (0: as far).
// A level drawn from another level's records (levelRange.w on) is drawn over levelRange's
// distances (from, to, faded over) instead of its record's.
uniform float levelScale;
uniform vec4 levelRange;
// Copies too small to see are not drawn (render_math::too_small_to_see): one that looks smaller than
// SIZE_FADE_FROM times sizeAngle (radians, radius over distance; 0: none) fades out until it is
// left out, so a fern does not pop in as one walks toward it. meshSphere: the sphere around the
// mesh, in its own space (its middle, and its radius in w; 0: no fade).
uniform float sizeAngle;
uniform vec4 meshSphere;
// The UV set the material's base color reads (0 or 1), and so the one every pass cuts its alpha by.
uniform float baseColorSet;
// How the material moves, turns and stretches that set's coordinates (KHR_texture_transform): how
// far its matrix is from none (u_u - 1, u_v, v_u, v_v - 1, so that unsent it is none), and its offset.
uniform vec4 uvTurn;
uniform vec2 uvOffset;
const float SECOND_UV_SET = 0.5;  // a set above this is the second

vec2 transformedUv(vec2 uv) {
  return uv + vec2(dot(uvTurn.xy, uv), dot(uvTurn.zw, uv)) + uvOffset;
}

vec2 baseUv() { return transformedUv(baseColorSet > SECOND_UV_SET ? vertexTexCoord2 : vertexTexCoord); }
vec2 otherUv() { return baseColorSet > SECOND_UV_SET ? vertexTexCoord : vertexTexCoord2; }
)GLSL";

// Where a copy's vertex is, read from a texture of records and bones (this frame's, or in
// motion.hpp the last frame's as well) at a time (the wind's). (The shape-key numbers it uses come
// before it: see shape_key_limits.)
inline constexpr const char* kVertexPlacement = R"GLSL(
const float WIND_SPEED = 1.3;
const float WIND_FREQUENCY = 0.35;      // phase change per meter, so neighbours are out of step
const float WIND_GUST_SPEED = 2.9;
const float WIND_GUST = 0.4;
const float WIND_HEIGHT_FULL = 6.0;     // meters above the copy's origin where the sway is strongest
const float WIND_REACH = 0.12;          // meters of sway at full height and wind 1
const float WIND_LIFT = 0.3;            // vertical share of the motion
const float SWITCH_ON = 0.5;            // switches arrive as floats: on when above this
const int TEXELS_PER_MATRIX = 4;        // a column each
const int TEXELS_PER_INSTANCE = 9;      // a record: where it is, how its normals turn, its look, how it fades
const int NORMAL_TEXEL = 4;
const int LOOK_TEXEL = 7;
const int COPY_TEXEL = 8;               // drawn from (x) and to (y) meters, faded over (z), lit as facing up (w)
const vec3 UP = vec3(0.0, 1.0, 0.0);

vec4 texelOf(sampler2D texels, int index) {
  return texelFetch(texels, ivec2(index % TEXELS_PER_ROW, index / TEXELS_PER_ROW), 0);
}

mat4 matrixOf(sampler2D texels, int first) {
  return mat4(texelOf(texels, first), texelOf(texels, first + 1), texelOf(texels, first + 2), texelOf(texels, first + 3));
}

mat4 bone(sampler2D texels, int firstBone, float joint) {
  return matrixOf(texels, firstBone + int(joint) * TEXELS_PER_MATRIX);
}

mat4 skeletonPose(sampler2D texels, int firstBone) {
  return bone(texels, firstBone, vertexBoneIds.x) * vertexBoneWeights.x +
         bone(texels, firstBone, vertexBoneIds.y) * vertexBoneWeights.y +
         bone(texels, firstBone, vertexBoneIds.z) * vertexBoneWeights.z +
         bone(texels, firstBone, vertexBoneIds.w) * vertexBoneWeights.w;
}

// The texel where the (key, weight) pairs of the shape keys a copy shows start, in `texels`; below
// 0 when it shows none or the part has none.
float shapeKeysOf(sampler2D texels, int record) {
  return morphFirst < 0.0 ? NO_SHAPE_KEYS : texelOf(texels, record + MORPH_TEXEL).w;
}

// Where shape key `key`'s delta of this vertex's position is (its normal's and tangent's follow).
int deltaOf(float key) {
  return int(morphFirst) + (int(key) * int(morphVertices) + gl_VertexID) * TEXELS_PER_MORPH_VERTEX;
}

// `base` moved by the shape keys whose pairs start at texel `first` of `texels`: their position
// deltas, their normal deltas or their tangent deltas (`part` says which), each times its weight.
// The pairs come heaviest first and the unused ones weigh nothing, so the first of those ends them.
vec3 shaped(vec3 base, sampler2D texels, float first, int part) {
  if (first < 0.0) return base;
  for (int i = 0; i < MORPH_TEXELS; ++i) {
    vec4 pairs = texelOf(texels, int(first) + i);
    if (pairs.y == 0.0) break;
    base += pairs.y * texelOf(morphTexels, deltaOf(pairs.x) + part).xyz;
    if (pairs.w == 0.0) break;
    base += pairs.w * texelOf(morphTexels, deltaOf(pairs.z) + part).xyz;
  }
  return base;
}

// Whether a copy whose record says `look` is placed by its skeleton. (A copy whose skeleton could
// not be posed has no first bone: it stays as modeled.)
bool posed(vec4 look) { return skinned > SWITCH_ON && look.a >= 0.0; }

// `world` swayed by `wind` at `clock` seconds, more the higher above `ground` (the copy's origin).
vec4 swayed(vec4 world, float ground, float wind, float clock) {
  float phase = clock * WIND_SPEED + (world.x + world.z) * WIND_FREQUENCY;
  float sway = sin(phase) + WIND_GUST * sin(clock * WIND_GUST_SPEED + world.x);
  float reach = wind * WIND_REACH * clamp((world.y - ground) / WIND_HEIGHT_FULL, 0.0, 1.0);
  world.x += sway * reach;
  world.z += cos(phase) * reach;
  world.y += sway * reach * WIND_LIFT;
  return world;
}

// The vertex (at `position`, shaped by its shape keys) placed by `toWorld` (its record's matrix,
// or its skeleton's pose), swayed as the record says.
vec4 placedBy(mat4 toWorld, vec3 position, float ground, sampler2D texels, int record, float clock, bool previous) {
  vec4 world = toWorld * vec4(position, 1.0);
  float wind = windAmount * texelOf(texels, record + NORMAL_TEXEL).w;  // (the record's own, not its skeleton's)
  if (wind > 0.0) world = swayed(world, ground, wind, clock);
  if (waterEnabled > SWITCH_ON) world.y += waterDeformation(world.xz, clock, previous).x;
  return world;
}

// Where the vertex of the copy whose record starts at texel `record` of `texels` is in the world.
vec4 placed(sampler2D texels, int record, float clock, bool previous) {
  vec4 look = texelOf(texels, record + LOOK_TEXEL);
  mat4 toWorld = matrixOf(texels, record);
  float ground = toWorld[3].y;
  vec3 position = shaped(meshVertex(toWorld[3].xyz), texels, shapeKeysOf(texels, record), POSITION_DELTA);
  if (posed(look)) toWorld = skeletonPose(texels, int(look.a));
  return placedBy(toWorld, position, ground, texels, record, clock, previous);
}

uniform sampler2D previousTexels;  // the last frame's records, bones and shape keys
uniform float stillTexels;         // the records before this texel are where they were the frame before

// Whether the copy whose record starts at `record` stays where it was from frame to frame (a
// scattered copy: their records are written once).
bool stillRecord(int record) { return float(record) < stillTexels; }

// Where the vertex (at `position`, placed by `toWorld` over `ground`) of the copy whose record
// starts at `record` was the frame before, at `clock`: a still copy's where it is now, swayed as it
// was then; any other's as the last frame's records say.
vec4 placedBefore(mat4 toWorld, vec3 position, float ground, int record, float clock) {
  if (stillRecord(record)) return placedBy(toWorld, position, ground, frameTexels, record, clock, true);
  return placed(previousTexels, record, clock, true);
}

// How far a copy `distance` meters away is judged at an end its record says as `said`: a switch
// between levels (negative) as the pass's level scale has it.
float judgedAt(float said, float distance) { return said < 0.0 ? distance * (levelScale > 0.0 ? levelScale : 1.0) : distance; }

// How much of a copy `distance` meters away is kept as it fades out at the far end of its
// distances, and in at the near one (only when it has a near one).
vec2 keptOf(vec4 copy, float distance) {
  if (copy.z <= 0.0) return vec2(1.0);
  float from = abs(copy.x);
  float fadingIn = from > 0.0 ? clamp((judgedAt(copy.x, distance) - from) / copy.z, 0.0, 1.0) : 1.0;
  return vec2(clamp((abs(copy.y) - judgedAt(copy.y, distance)) / copy.z, 0.0, 1.0), fadingIn);
}

const float SIZE_FADE_FROM = 2.0;  // times sizeAngle: drawn whole down to this
const float SIZE_FADE_TO = 1.05;   // and gone a little before the engine leaves it out

// How much of a copy placed by `toWorld` is kept as it shrinks out of sight: judged by its sphere,
// as the engine judges it. (A posed copy's skeleton sizes it: it does not fade by its size.)
float keptBySize(mat4 toWorld, bool posedCopy) {
  if (posedCopy || sizeAngle <= 0.0 || meshSphere.w <= 0.0) return 1.0;
  float scale = max(length(toWorld[0].xyz), max(length(toWorld[1].xyz), length(toWorld[2].xyz)));
  float radius = meshSphere.w * scale;
  float distance = length((toWorld * vec4(meshSphere.xyz, 1.0)).xyz - viewPos);
  float looks = radius / (max(distance, radius) * sizeAngle);
  return clamp((looks - SIZE_FADE_TO) / (SIZE_FADE_FROM - SIZE_FADE_TO), 0.0, 1.0);
}

// How much of a copy is kept: its record's (or its level's) fade at its distance, and its size's.
vec2 keptCopy(vec4 copy, mat4 toWorld, bool posedCopy) {
  vec2 kept = keptOf(copy, length(toWorld[3].xyz - viewPos));
  return vec2(kept.x * keptBySize(toWorld, posedCopy), kept.y);
}

// How the copy whose record starts at `record` fades: its record's distances, or the level's it is drawn as.
vec4 copyOf(int record) {
  vec4 own = texelOf(frameTexels, record + COPY_TEXEL);
  return levelRange.w > SWITCH_ON ? vec4(levelRange.xyz, own.w) : own;
}
)GLSL";

// The lit pass's own motion (see Renderer::Impl::draw_surfaces): while writesMotion is on, its
// opaque surfaces write where each pixel moved from into a second color, as the motion pass would
// (motion.hpp).
inline constexpr const char* kLitMotionVertex = R"GLSL(
uniform float previousTime;
uniform mat4 viewProjection;           // this frame's camera, without the jitter
uniform mat4 previousViewProjection;   // the last frame's
uniform float writesMotion;
out vec4 nowClip;
out vec4 beforeClip;
out vec2 fragBladeAcross;  // a blade's across (grass_blades.hpp's Blade)

// Where the vertex (at `world` now, of the copy whose record starts at `record`; at `position`,
// placed by `toWorld` over `ground`) is seen now and was the frame before, when the pass writes motion.
void noteMotion(vec4 world, int record, mat4 toWorld, vec3 position, float ground) {
  nowClip = viewProjection * world;
  beforeClip = nowClip;
  if (writesMotion <= SWITCH_ON) return;
  vec3 before = bladeBefore(vertexPosition, toWorld[3].xyz, position);
  beforeClip = previousViewProjection * placedBefore(toWorld, before, ground, record, previousTime);
}
)GLSL";

inline constexpr const char* kLitVertexMain = R"GLSL(
out vec3 fragPosition;
out vec2 fragTexCoord;                   // the base color's UV set
out vec2 fragOtherTexCoord;              // the other one
out vec4 fragColor;
out vec3 fragNormal;
out vec4 fragTangent;  // in the world, its w the handedness; xyz zero: the part has no tangents
flat out vec3 fragTint;
flat out float fragGlow;                 // times the material's glow, per copy
flat out vec4 fragCopy;                  // kept as it fades out (x) and in (y), lit as facing up (z), of blades (w)
flat out vec3 fragUp;
out vec3 fragLocal;                      // the vertex in its mesh's own space (terrains' weights are laid over it)

void main() {
  int record = int(instanceSlot) * TEXELS_PER_INSTANCE;
  vec4 look = texelOf(frameTexels, record + LOOK_TEXEL);
  mat4 toWorld = matrixOf(frameTexels, record);
  vec4 lastNormalColumn = texelOf(frameTexels, record + NORMAL_TEXEL + 2);  // (its fourth float: the glow)
  mat3 normalToWorld = mat3(texelOf(frameTexels, record + NORMAL_TEXEL).xyz, texelOf(frameTexels, record + NORMAL_TEXEL + 1).xyz,
                            lastNormalColumn.xyz);
  fragGlow = lastNormalColumn.w;
  vec4 copy = copyOf(record);
  fragCopy = bladesCopy(vec4(keptCopy(copy, toWorld, posed(look)), copy.w, 0.0));
  fragUp = copy.w > 0.0 ? normalize(mat3(toWorld) * UP) : UP;  // (only grass asks for it)
  float ground = toWorld[3].y;
  Blade blade = Blade(vertexPosition, vertexNormal, baseUv(), vec3(1.0), NOT_ACROSS);
  if (drawsBlades()) blade = bladeAt(vertexPosition, toWorld[3].xyz);
  if (drawsImpostor()) blade = impostorVertex(toWorld);
  if (posed(look)) {
    toWorld = skeletonPose(frameTexels, int(look.a));  // (worked out once, for the position and the normals)
    normalToWorld = mat3(toWorld);  // good enough for normals: they are normalized, and rigs are not sheared
  }
  float shapes = shapeKeysOf(frameTexels, record);
  vec3 position = shaped(blade.position, frameTexels, shapes, POSITION_DELTA);
  vec4 world = placedBy(toWorld, position, ground, frameTexels, record, time, false);
  fragPosition = world.xyz;
  fragLocal = position;
  fragTexCoord = blade.uv;
  fragOtherTexCoord = drawsBlades() ? blade.uv : otherUv();
  fragColor = drawsBlades() ? bladeColor(blade) : vertexColor;
  fragNormal = normalize(normalToWorld * shaped(blade.normal, frameTexels, shapes, NORMAL_DELTA));
  // The tangent a normal map is read in: the part's own, turned by its shape keys and placed as
  // its normal is. Blades and impostors have none of their own. A copy mirrored by its placing
  // (a negative determinant) reads its picture the other way round, so its handedness turns.
  vec3 tangent = (drawsBlades() || drawsImpostor()) ? vec3(0.0) : vertexTangent.xyz;
  if (dot(tangent, tangent) > 0.0) tangent = shaped(tangent, frameTexels, shapes, TANGENT_DELTA);
  float handedness = determinant(normalToWorld) < 0.0 ? -vertexTangent.w : vertexTangent.w;
  fragTangent = vec4(normalToWorld * tangent, handedness);
  fragTint = look.rgb;
  fragBladeAcross = blade.across;
  noteMotion(world, record, toWorld, position, ground);
  gl_Position = matProjection * matView * world;
}
)GLSL";

// The shape-key numbers the vertex shaders and the engine agree on (morph_shapes.hpp and
// instance_records.hpp), as GLSL constants.
inline std::string shape_key_limits() {
  const auto constant = [](const char* type, const char* name, const std::string& value) {
    return std::string("const ") + type + " " + name + " = " + value + ";\n";
  };
  return constant("int", "MORPH_TEXEL", std::to_string(render_math::kMorphTexel)) +
         constant("int", "MORPH_TEXELS", std::to_string(render_math::kMorphTexels)) +
         constant("int", "TEXELS_PER_MORPH_VERTEX", std::to_string(render_math::kTexelsPerMorphVertex)) +
         constant("int", "POSITION_DELTA", std::to_string(render_math::kPositionDeltaTexel)) +
         constant("int", "NORMAL_DELTA", std::to_string(render_math::kNormalDeltaTexel)) +
         constant("int", "TANGENT_DELTA", std::to_string(render_math::kTangentDeltaTexel)) +
         constant("float", "NO_SHAPE_KEYS", std::to_string(render_math::kNoMorphs));
}

// The lit (and depth) pass's vertex shader, whole.
inline std::string lit_vertex() {
  return std::string(kVertexHead) + kWaterWaves + shape_key_limits() + blade_limits() + kGrassBlades + kImpostorCommon +
         kImpostorVertex + kVertexPlacement + kBladeMotion + kLitMotionVertex + kLitVertexMain;
}

}  // namespace redgem::shaders
