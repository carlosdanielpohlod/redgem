#pragma once

// A full-screen pass: raylib's default vertex shader feeds it (fragTexCoord, fragColor).

#include <string>

#include "render/shaders/lit_sky_occlusion.hpp"

namespace redgem::shaders {

// Screen-space ambient occlusion from the scene's depth: how enclosed each pixel is by the
// geometry around it (r; white = open, dark = in a crease or under something), and its contact
// shadow (g): whether a ray toward the sun meets something within a short reach, as the shadow
// map is too coarse to show (grass at the foot of a rock, a boot on the ground), and how far the
// surface is from the eye (b, as the lit shader reads it: see lit_screen_shade.hpp). The view model's
// depths are squeezed in front of the world's (see renderer_view_model.cpp), seen through a field of
// view of its own: its pixels are worked out in its own space, among its own surfaces alone, over a
// reach the size of hands and a weapon (its own shadow map shows the sun's contacts).
inline constexpr const char* kAmbientOcclusionFragment = R"GLSL(
#version 330
uniform sampler2D texture0;  // scene depth
uniform vec2 targetSize;
uniform float tanHalfFov;
uniform float aspect;
uniform float nearPlane;
uniform float farPlane;
uniform vec3 toSunView;      // toward the sun, in the camera's space
uniform float viewModelDepths;      // the share of the depth the view model's are squeezed into (0: none drawn)
uniform float viewModelTanHalfFov;  // the view model's field of view
out vec4 finalColor;
const int SAMPLES = 14;
const float RADIUS = 0.7;            // meters around the surface that can occlude it
const float BIAS = 0.04;             // meters: keeps flat surfaces from occluding themselves
const float HELD_RADIUS = 0.06;      // the same for the view model: the gap between fingers and a grip
const float HELD_BIAS = 0.004;
const float GOLDEN_ANGLE = 2.39996323;
const float TWO_PI = 6.28318531;
const float INNER_REACH = 0.25;      // the first samples stay this close (fraction of the radius)
const float SKY_DEPTH = 0.99999;
const float FAR_FADE_START = 60.0;   // meters: the effect fades out with distance (it gets noisy)
const float FAR_FADE_END = 110.0;
const float HALF = 0.5;              // -1..1 becomes 0..1 when halved and moved up by a half
const float CLIP_RANGE = 2.0;        // 0..1 becomes -1..1 when doubled and moved down by one
const float LINEAR_DEPTH_SCALE = 2.0;  // of a perspective view: depth = 2 n f / (f + n - z (f - n))
const float SAMPLE_MIDDLE = 0.5;     // each sample sits in the middle of its share of the disc
const float NEARLY_VERTICAL = 0.99;  // |y| of a normal beyond which Y cannot give it a tangent
const float MIN_DEPTH_GAP = 0.0001;  // meters: keeps the range test from dividing by zero
const int CONTACT_STEPS = 12;
const float CONTACT_REACH = 0.6;      // meters a contact shadow is looked for along the ray
const float CONTACT_THICKNESS = 0.3;  // meters: what lies farther in front of the ray is not in its way
const float CONTACT_BIAS = 0.02;      // meters: keeps a surface from shadowing itself...
const float CONTACT_BIAS_PER_METER = 0.004;  // ... more with distance, as a pixel's depth spans more
const float CONTACT_FADE_START = 25.0;  // meters: farther, the shadow map shows enough
const float CONTACT_FADE_END = 40.0;
const float SHADE_LOG_NEAREST = -4.0;  // log2 of the meters b holds as 0 (lit_screen_shade.hpp)
const float SHADE_LOG_SPAN = 16.0;     // ... and from there to 1
const float RISE_TO_COVER = 0.3;      // sine of the angle over the surface's plane a cover must rise to
const vec2 NOISE_DIRECTION = vec2(12.9898, 78.233);  // the usual one-line hash: a sine too fast to follow
const float NOISE_SCALE = 43758.5453;

float linearDepth(float window) {
  float ndc = window * CLIP_RANGE - 1.0;
  return LINEAR_DEPTH_SCALE * nearPlane * farPlane / (farPlane + nearPlane - ndc * (farPlane - nearPlane));
}

// Whether a depth is the view model's.
bool heldDepth(float window) { return window < viewModelDepths; }

// Whether four depths are all of one kind: all the view model's, or all the world's and none the sky.
bool oneKind(vec4 windows) {
  bvec4 held = lessThan(windows, vec4(viewModelDepths));
  return (all(held) || !any(held)) && all(lessThan(windows, vec4(SKY_DEPTH)));
}

// The depth at `uv`, between the four texels around it: on a flat surface, its own depth there.
// (This picture is half the depth's size, so its pixels' middles fall on the depth's texels'
// borders: read at the nearest texel, rounding took either, column by column, and the surfaces
// worked out from them came out tilted in some columns, a comb of bars across a crease's shade.)
// Where the world meets the view model or the sky, the nearest texel's.
float windowAt(vec2 uv) {
  vec2 at = uv * vec2(textureSize(texture0, 0)) - HALF;
  ivec2 corner = ivec2(floor(at));
  ivec2 last = textureSize(texture0, 0) - 1;
  vec4 windows = vec4(texelFetch(texture0, clamp(corner, ivec2(0), last), 0).r,
                      texelFetch(texture0, clamp(corner + ivec2(1, 0), ivec2(0), last), 0).r,
                      texelFetch(texture0, clamp(corner + ivec2(0, 1), ivec2(0), last), 0).r,
                      texelFetch(texture0, clamp(corner + ivec2(1, 1), ivec2(0), last), 0).r);
  if (!oneKind(windows)) return texture(texture0, uv).r;
  vec2 share = fract(at);
  return mix(mix(windows.x, windows.y, share.x), mix(windows.z, windows.w, share.x), share.y);
}

// Meters from the eye at `uv`, as a pixel of the view model (`held`) or of the world sees them:
// each sees only its own surfaces, the other's as far away. The view model's own depth is read at
// the nearest texel: its occlusion reaches a few of them only, and a blend shades its flat faces.
float viewDepth(vec2 uv, bool held) {
  float window = held ? texture(texture0, uv).r : windowAt(uv);
  if (heldDepth(window) != held) return farPlane;
  return linearDepth(held ? window / viewModelDepths : window);
}

float lens(bool held) { return held ? viewModelTanHalfFov : tanHalfFov; }

vec3 viewPosition(vec2 uv, bool held) {
  float depth = viewDepth(uv, held);
  return vec3((uv * CLIP_RANGE - 1.0) * vec2(lens(held) * aspect, lens(held)) * depth, -depth);
}

// How far a surface is from the eye, as b holds it: log2 of its meters, from the nearest held.
float distanceCode(vec3 position) { return clamp((log2(length(position)) - SHADE_LOG_NEAREST) / SHADE_LOG_SPAN, 0.0, 1.0); }

float noise(vec2 p) { return fract(sin(dot(p, NOISE_DIRECTION)) * NOISE_SCALE); }

// Of the steps to the neighbours on either side, the one along the same surface: the smaller in depth.
vec3 alongSurface(vec3 position, vec2 uv, vec2 step, bool held) {
  vec3 ahead = viewPosition(uv + step, held) - position;
  vec3 behind = position - viewPosition(uv - step, held);
  return abs(ahead.z) < abs(behind.z) ? ahead : behind;
}

// The surface's normal from its steps across and down the picture (alongSurface), toward the camera;
// at an edge, that of the surface the pixel is on, not a blend of the two that meet there.
vec3 normalAlong(vec3 across, vec3 down) {
  vec3 normal = normalize(cross(across, down));
  return normal.z < 0.0 ? -normal : normal;
}

vec2 pictureAt(vec3 viewPoint, bool held) {
  return viewPoint.xy / (-viewPoint.z * vec2(lens(held) * aspect, lens(held))) * HALF + HALF;
}

bool onPicture(vec2 uv) { return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))); }

// Whether a probe of the view model's lies off the picture, where nothing is known of its depth (it
// reaches past the picture's edge, which the weapon often runs into).
bool heldOffPicture(vec2 uv, bool held) { return held && !onPicture(uv); }

// Whether a probe of the world's lies behind the view model, which hides what is there.
bool hiddenByHeld(vec2 uv, bool held) { return !held && onPicture(uv) && heldDepth(texture(texture0, uv).r); }

// Whether the depth at the probe's pixel lies just in front of it: something in the ray's way.
bool blocked(vec3 probe, float bias) {
  float gap = -viewDepth(pictureAt(probe, false), false) - probe.z;
  return gap > bias && gap < CONTACT_THICKNESS;
}

// Whether the surface the depth shows at a probe's pixel (`occluder`) lies in front of the probe.
bool inFrontOfProbe(vec3 occluder, vec3 probe, float bias) { return occluder.z >= probe.z + bias; }

// How steeply `point` rises over the plane of the surface at `position`: the sine of its angle.
float riseOver(vec3 position, vec3 normal, vec3 point) { return dot(normalize(point - position), normal); }

// Whether `occluder` covers the surface at `position`: in front of the probe, and, for the world,
// rising over the surface's plane at more than a slant. Seen at a grazing angle, the ground's
// gentle rise a step beyond the probe lies in front of it too, and a bank of a few broad faces
// came out dark on the faces the camera looked along, light on the others: a straight-edged shade
// that changed as the camera turned (the sun's crease reads it). The view model keeps every cover:
// its normals, from the nearest texel's depth, are too coarse to judge a slope by.
bool covers(vec3 position, vec3 normal, vec3 occluder, vec3 probe, float bias, bool held) {
  if (!inFrontOfProbe(occluder, probe, bias)) return false;
  return held || riseOver(position, normal, occluder) > RISE_TO_COVER;
}

// 1 where the sun reaches the surface at `position` past what is right around it, 0 where it does
// not: a short march toward the sun through the world's depth.
float sunOpen(vec3 position, vec3 normal, float jitter) {
  if (dot(normal, toSunView) <= 0.0) return 1.0;  // turned away: the sun's own light leaves it dark
  float bias = CONTACT_BIAS + CONTACT_BIAS_PER_METER * -position.z;
  vec3 start = position + normal * bias;
  float step = CONTACT_REACH / float(CONTACT_STEPS);
  for (int i = 0; i < CONTACT_STEPS; ++i) {
    vec3 probe = start + toSunView * step * (float(i) + jitter);
    if (probe.z > -nearPlane || !onPicture(pictureAt(probe, false))) return 1.0;
    if (blocked(probe, bias)) return 0.0;
  }
  return 1.0;
}
)GLSL";

// The occlusion pass's main (after kAmbientOcclusionFragment and kSkyOcclusionCommon): also the
// share of the sky each pixel sees (a), from the sky's views, in the world.
inline constexpr const char* kAmbientOcclusionMain = R"GLSL(
uniform mat4 viewToWorld;  // the camera's space to the world's

// The share of the sky the world's surface at `position` (the camera's space) facing `normal` sees;
// the view model's, that of where the eye is.
float skyOpenHere(vec3 position, vec3 normal, bool held) {
  if (held) return skyOpenness((viewToWorld * vec4(vec3(0.0), 1.0)).xyz, vec3(0.0, 1.0, 0.0));
  return skyOpenness((viewToWorld * vec4(position, 1.0)).xyz, normalize(mat3(viewToWorld) * normal));
}

void main() {
  vec2 uv = gl_FragCoord.xy / targetSize;
  float window = texture(texture0, uv).r;
  if (window >= SKY_DEPTH) {
    finalColor = vec4(1.0);  // the sky: open to both
    return;
  }
  bool held = heldDepth(window);
  float radius = held ? HELD_RADIUS : RADIUS;
  vec3 position = viewPosition(uv, held);
  vec2 texel = 1.0 / targetSize;
  vec3 across = alongSurface(position, uv, vec2(texel.x, 0.0), held);
  vec3 down = alongSurface(position, uv, vec2(0.0, texel.y), held);
  vec3 normal = normalAlong(across, down);
  float bias = held ? HELD_BIAS : BIAS;
  vec3 tangent = normalize(abs(normal.y) < NEARLY_VERTICAL ? cross(normal, vec3(0.0, 1.0, 0.0)) : cross(normal, vec3(1.0, 0.0, 0.0)));
  vec3 bitangent = cross(normal, tangent);
  float spin = noise(gl_FragCoord.xy) * TWO_PI;
  float occluded = 0.0;
  // The samples that say something: one behind the view model does not (taken as open, the world
  // had a bright outline round a weapon).
  float judged = float(SAMPLES);
  for (int i = 0; i < SAMPLES; ++i) {
    float fraction = (float(i) + SAMPLE_MIDDLE) / float(SAMPLES);
    float ring = sqrt(fraction);
    float angle = spin + float(i) * GOLDEN_ANGLE;
    vec3 hemisphere = vec3(cos(angle) * ring, sin(angle) * ring, sqrt(1.0 - fraction));
    vec3 probe = position + (tangent * hemisphere.x + bitangent * hemisphere.y + normal * hemisphere.z) *
                                radius * mix(INNER_REACH, 1.0, fraction);
    if (probe.z > -nearPlane) continue;  // behind the camera: nothing to compare with
    vec2 probeUv = pictureAt(probe, held);
    if (heldOffPicture(probeUv, held)) continue;
    if (hiddenByHeld(probeUv, held)) {
      judged -= 1.0;
      continue;
    }
    vec3 occluder = viewPosition(probeUv, held);
    float inRange = smoothstep(0.0, 1.0, radius / max(abs(position.z - occluder.z), MIN_DEPTH_GAP));
    occluded += (covers(position, normal, occluder, probe, bias, held) ? 1.0 : 0.0) * inRange;
  }
  float open = 1.0 - occluded / max(judged, 1.0);
  open = mix(open, 1.0, smoothstep(FAR_FADE_START, FAR_FADE_END, -position.z));
  float sun = held ? 1.0 : mix(sunOpen(position, normal, noise(gl_FragCoord.yx)), 1.0, smoothstep(CONTACT_FADE_START, CONTACT_FADE_END, -position.z));
  finalColor = vec4(open, sun, distanceCode(position), skyOpenHere(position, normal, held));
}
)GLSL";

// One direction of the occlusion's blur (r, g and a; b, the distance, is kept), which keeps to one surface: a texel
// across a jump in depth (an edge) counts for nothing, so that what is behind an edge is not darkened by what is in
// front of it.
inline constexpr const char* kOcclusionBlurFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;      // the occlusion
uniform sampler2D depthTexture;  // the scene's depth
uniform vec2 blurStep;           // one texel along the blur direction
uniform float nearPlane;
uniform float farPlane;
uniform float viewModelDepths;   // the share of the depth the view model's are squeezed into (0: none drawn)
out vec4 finalColor;
const int TAPS = 4;                  // texels on each side
const float TWO_SIGMA_SQUARED = 8.0; // a Gaussian two texels wide
const float SAME_SURFACE = 0.05;     // share of the depth two texels of one surface may differ by
const float CLIP_RANGE = 2.0;
const float LINEAR_DEPTH_SCALE = 2.0;

// Meters from the eye, the view model's taken through its own squeeze.
float viewDepth(vec2 uv) {
  float window = texture(depthTexture, uv).r;
  if (window < viewModelDepths) window /= viewModelDepths;
  float ndc = window * CLIP_RANGE - 1.0;
  return LINEAR_DEPTH_SCALE * nearPlane * farPlane / (farPlane + nearPlane - ndc * (farPlane - nearPlane));
}

void main() {
  float here = viewDepth(fragTexCoord);
  vec4 own = texture(texture0, fragTexCoord);
  vec3 sum = own.rga;
  float total = 1.0;
  for (int i = -TAPS; i <= TAPS; ++i) {
    if (i == 0) continue;
    vec2 at = fragTexCoord + blurStep * float(i);
    float weight = exp(-float(i * i) / TWO_SIGMA_SQUARED);
    weight *= step(abs(viewDepth(at) - here), here * SAME_SURFACE);
    sum += texture(texture0, at).rga * weight;
    total += weight;
  }
  sum /= total;
  finalColor = vec4(sum.xy, own.b, sum.z);
}
)GLSL";

// The occlusion pass whole: its parts, with the sky's views between them.
inline std::string ambient_occlusion_fragment() {
  return std::string(kAmbientOcclusionFragment) + kSkyOcclusionCommon + kAmbientOcclusionMain;
}

}  // namespace redgem::shaders
