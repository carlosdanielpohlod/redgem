#pragma once

// Temporal anti-aliasing's full-screen passes (see temporal.hpp): the frame mixed with the ones
// before it, and the result sharpened a little. raylib's default vertex shader feeds them.

namespace redgem::shaders {

inline constexpr const char* kHistoryTexture = "historyTexture";
inline constexpr const char* kMotionTexture = "motionTexture";
inline constexpr const char* kMotionDepth = "motionDepth";
inline constexpr const char* kReprojection = "reprojection";
inline constexpr const char* kHistoryValid = "historyValid";
inline constexpr const char* kSharpness = "sharpness";
inline constexpr const char* kDepthProjection = "depthProjection";
inline constexpr const char* kCurrentJitter = "currentJitter";
inline constexpr const char* kPreviousJitter = "previousJitter";
inline constexpr const char* kInputTexel = "inputTexel";
inline constexpr const char* kUpscaling = "upscaling";

// The lit picture (texture0, linear light, its view jittered) mixed with the frames before it
// (historyTexture), read where each pixel was then: what the motion pass drew there, or for what
// it did not draw (the sky) where the camera's move takes its depth. The frames before are first
// held to the colors around the pixel now, in YCoCg (variance clipping): what is no longer there
// (an object moved away, a flash faded, the camera cut) is not smeared over the picture. Where
// particles cover the pixel (the motion pass's alpha) the frames before count for less: particles
// write no motion. Bright colors are compressed while they are mixed, so that a single bright
// pixel does not flicker on and off.
// Drawn smaller than the output (temporal upscaling, QualityCaps::scene_resolution), the lit
// picture and its motion are `inputTexel` a texel, the frames before and the result the output's
// `texelSize`. Each output pixel then rebuilds this frame from the lit texels around it, each
// weighed by how near the spot it sampled (its middle, less this frame's jitter) is to the pixel's
// middle; the nearer the nearest one, the more this frame counts. Over the jitter's phases every
// output pixel is sampled near its middle, and the frames before keep what each sample saw.
inline constexpr const char* kTemporalFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform sampler2D historyTexture;
uniform sampler2D motionTexture;   // rg: motion in texture coordinates, b: signed previous log view depth (negative: stochastic coverage), a: particles' cover
uniform sampler2D motionDepth;
uniform mat4 reprojection;         // this frame's normalized device coordinates to the last frame's clip ones
uniform vec2 texelSize;
uniform vec2 depthProjection;       // projection's z scale and translation, for linear view depth
uniform vec2 currentJitter;         // this frame's shift in texture coordinates
uniform vec2 previousJitter;
uniform float historyValid;
uniform vec2 inputTexel;            // the lit picture's and the motion's texel (texelSize but when upscaling)
uniform float upscaling;            // 1: the lit picture is drawn smaller than the output, rebuilt here
out vec4 finalColor;
const float HISTORY_WEIGHT = 0.9;            // of the frames before, where nothing changed
const float COVERED_HISTORY_WEIGHT = 0.5;    // where particles cover the pixel
const float MOVING_HISTORY_WEIGHT = 0.6;     // where the pixel moves FAST_PIXELS or more a frame
const float FAST_PIXELS = 16.0;
const float REJECT_MOTION_PIXELS = 32.0;     // faster motion uses this frame alone, per pixel
const float SPLIT_PIXELS = 2.0;              // the pixel's motion and its nearest neighbour's this far apart: an edge opening
const float SPLIT_HISTORY_WEIGHT = 0.5;      // where an edge opens (what was behind is newly seen)
const float REJECT_SPLIT_PIXELS = 4.0;       // a large foreground/background motion disagreement rejects history
// Read between texels, the frames before come out a little blurred, and the blur adds up frame
// after frame while the camera turns slowly. Once the pixel moves RESAMPLED_PIXELS a frame (and
// faster: a moving pixel is read between texels most of the time) they count for this share of
// what they would. By speed alone, not by where each read falls, so that neighbours count alike.
const float RESAMPLED_SHARE = 0.7;
const float RESAMPLED_PIXELS = 0.5;
// Standard deviations the frames before may stray from the colors around the pixel: far where it
// stands still (a thin blade, missed by some of the jittered frames, still adds up), near once it
// moves CLIP_PIXELS a frame (what moved away leaves no trail).
const float STILL_SPREAD = 1.5;
const float MOVING_SPREAD = 1.0;
const float CLIP_PIXELS = 2.0;
const float SWITCH_ON = 0.5;
const float DEPTH_RANGE = 2.0;               // a depth of 0..1 is -1..1 in normalized device coordinates
const float NDC_TO_TEXTURE = 0.5;
const float NOWHERE = 0.0001;
const float NEIGHBOURS = 9.0;                // the pixel and the eight around it
const float FARTHEST = 1.0;
const float INVALID_DEPTH = -1024.0;       // outside the finite logarithmic depth range
const float DEPTH_QUANTIZATION = 0.002;     // two half-float spacings in logarithmic view depth
const float DEPTH_PIXEL_SLACK = 0.25;       // pixels added to a texel's distance: rounding of jitter and motion
const float DEPTH_SLOPE_LIMIT = 0.01;       // per pixel: discontinuities cannot turn the slope margin into a large gap
const float SEPARATING_PIXELS = 0.5;        // surfaces moving apart this fast: history only of the matching depths
const float SKY_SHARE = 0.5;                // of the near plane's logarithmic depth: below it is the sky
const float HALF_FLOAT_MAX = 65504.0;       // the brightest color the history holds
const int DEPTH_NEIGHBOURS = 9;             // previous depths checked: the reprojected texel and the eight around it
const float MOST_COMPRESSED = 0.999;         // a compressed color this bright is about a thousand times white
const vec3 LUMA = vec3(0.25, 0.5, 0.25);     // YCoCg's rows
const vec3 ORANGE = vec3(0.5, 0.0, -0.5);
const vec3 GREEN = vec3(-0.25, 0.5, -0.25);
// Upscaling: a lit texel's weight is exp(-SAMPLE_FALLOFF * d * d) at d output pixels from the
// pixel's middle (about the Blackman-Harris window): the nearest sample makes most of it, so that
// the frames before add up sharp samples, not blurred ones. This frame counts at least LEAST_SURE
// of what it would were a sample right on the pixel's middle.
const float SAMPLE_FALLOFF = 2.29;
const float LEAST_SURE = 0.25;

vec3 toYCoCg(vec3 c) { return vec3(dot(c, LUMA), dot(c, ORANGE), dot(c, GREEN)); }
vec3 fromYCoCg(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
vec3 compress(vec3 c) { return c / (1.0 + max(c.r, max(c.g, c.b))); }
vec3 expand(vec3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), NOWHERE); }
// `uv` held inside the picture's outermost texels: nothing is read past its edges.
vec2 inside(vec2 uv) { return clamp(uv, inputTexel * 0.5, 1.0 - inputTexel * 0.5); }
vec3 colorAt(vec2 uv) { return toYCoCg(compress(texture(texture0, inside(uv)).rgb)); }


// How far what lies at `depth` at `uv` moved on the picture because the camera did.
vec2 cameraMotion(vec2 uv, float depth) {
  vec4 now = vec4((uv - currentJitter) / NDC_TO_TEXTURE - 1.0, depth * DEPTH_RANGE - 1.0, 1.0);
  vec4 before = reprojection * now;
  return before.w > NOWHERE ? (now.xy - before.xy / before.w) * NDC_TO_TEXTURE : vec2(0.0);
}

// What the motion pass drew (`drawn`, read at `uv`), or where nothing was drawn (the sky) the
// camera's motion.
vec2 drawnMotion(vec4 drawn, vec2 uv, float depth) {
  return drawn.b != 0.0 ? drawn.rg : cameraMotion(uv, depth);
}

// Where the nearest surface around the pixel is (xy), and its depth now (z).
vec3 nearestSurface(vec2 uv) {
  vec3 nearest = vec3(uv, FARTHEST + 1.0);
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      vec2 at = inside(uv + vec2(x, y) * inputTexel);
      float d = texture(motionDepth, at).r;
      if (d < nearest.z) nearest = vec3(at, d);
    }
  }
  return nearest;
}

// What the motion pass wrote for the pixel and for the nearest surface around it, each read once.
struct Motion {
  vec2 nearest;        // the nearest surface's motion: edges move with what is in front
  vec2 own;            // the pixel's own motion
  float nearestDepth;  // the nearest surface's previous depth (signed, see stochasticDepth)
  float center;        // the pixel's own previous depth
  float covered;       // how much of it particles cover
  float hardware;      // its depth now, 0..1
};

Motion motionAt(vec2 uv) {
  vec3 nearest = nearestSurface(uv);
  vec4 here = texture(motionTexture, uv);
  vec4 there = texture(motionTexture, nearest.xy);
  float hardware = texture(motionDepth, uv).r;
  return Motion(drawnMotion(there, nearest.xy, nearest.z), drawnMotion(here, uv, hardware), there.b, here.b,
                clamp(here.a, 0.0, 1.0), hardware);
}

// How far, in pixels, the pixel's own motion is from the nearest surface's: an edge that opens.
float splitOf(Motion motion) { return length((motion.own - motion.nearest) / texelSize); }

// Logarithmic view distance stays finite in half-float history even for very distant surfaces.
// Zero belongs to the sky; a negative depth identifies deliberately stochastic coverage.
bool stochasticDepth(float depth) { return depth < 0.0 && depth > INVALID_DEPTH; }

float currentDepth(Motion motion) {
  if (motion.hardware >= FARTHEST) return 0.0;
  float distance = depthProjection.y / (motion.hardware * DEPTH_RANGE - 1.0 + depthProjection.x);
  float encoded = log2(1.0 + max(distance, 0.0));
  return stochasticDepth(motion.center) ? -encoded : encoded;
}

// No surface is nearer than the near plane, whose distance the projection gives: a depth well
// below its logarithmic depth is the sky (0) whatever the near plane is.
float skyLimit() {
  float near = depthProjection.y / (depthProjection.x - 1.0);
  return SKY_SHARE * log2(1.0 + near);
}

bool invalidDepthPair(float expected, float held) { return expected <= INVALID_DEPTH || held <= INVALID_DEPTH; }
bool skyDepth(float depth) { return abs(depth) < skyLimit(); }
bool opaqueDepth(float depth) { return depth >= skyLimit(); }
bool hasSkyDepth(float expected, float held) { return skyDepth(expected) || skyDepth(held); }
bool bothSky(float expected, float held) { return skyDepth(expected) && skyDepth(held); }

// `reach`: pixels between where the depth is expected and where `held` was sampled; along a
// sloped surface the depth changes by `slope` for each.
bool sameDepth(float expected, float held, float slope, float reach) {
  if (invalidDepthPair(expected, held)) return false;
  if (hasSkyDepth(expected, held)) return bothSky(expected, held);
  expected = abs(expected);
  held = abs(held);
  float scale = max(expected, 1.0);
  float margin = DEPTH_QUANTIZATION * scale + min(slope, DEPTH_SLOPE_LIMIT * scale) * reach;
  return abs(expected - held) <= margin;
}

// Stochastic holes intentionally mix a covered surface with the background over several frames.
// Only that material's signed metadata permits the coverage mixture; opaque pixels stay strict.
bool stochasticSky(float center, float held) { return stochasticDepth(center) && skyDepth(held); }

// Where cut-outs' edges lie layer over layer (leaves), the jitter moves each across the pixel: the
// texel there may have held another layer's edge last frame, at another depth. That history is
// kept too, held to the colors around the pixel now, or one sample would stand out as a speck.
// Never an opaque surface's: what moves past the leaves leaves no trail on them.
bool edgeOverEdge(Motion motion, float held) { return stochasticDepth(motion.center) && stochasticDepth(held); }

bool depthCompatible(Motion motion, float held, float slope, float reach) {
  if (motion.center <= INVALID_DEPTH) return false;
  if (sameDepth(motion.center, held, slope, reach)) return true;
  if (opaqueDepth(motion.center)) return false;
  if (!stochasticDepth(motion.nearestDepth)) return false;
  if (stochasticSky(motion.center, held) || edgeOverEdge(motion, held)) return true;
  return stochasticDepth(held) && sameDepth(motion.nearestDepth, held, slope, reach);
}

// The previous texels around a spot whose depth belongs to the surface the pixel shows now: how
// many, the range of their colors, and whether the texel at the spot itself is one.
struct DepthMatch {
  int count;
  vec3 low;
  vec3 high;
  bool middle;
};

DepthMatch addMatch(DepthMatch match, vec4 texel, bool middle) {
  return DepthMatch(match.count + 1, min(match.low, texel.rgb), max(match.high, texel.rgb), match.middle || middle);
}

// Of the reprojected texel and its eight neighbours around `uv`, those whose previous depth
// belongs to the surface the pixel shows now. One is enough to keep the history: the frames before
// were jittered too, so at a silhouette the surface may have been sampled one texel over. None
// rejects it (a surface newly revealed, or gone); fewer than all marks a depth edge.
DepthMatch matchingDepths(vec2 uv, Motion motion, float slope) {
  vec2 size = vec2(textureSize(historyTexture, 0));
  ivec2 middle = ivec2(uv * size);
  DepthMatch match = DepthMatch(0, vec3(HALF_FLOAT_MAX), vec3(0.0), false);
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      ivec2 at = clamp(middle + ivec2(x, y), ivec2(0), ivec2(size) - 1);
      vec4 texel = texelFetch(historyTexture, at, 0);
      float reach = length(vec2(at) + 0.5 - uv * size) + DEPTH_PIXEL_SLACK;
      if (depthCompatible(motion, texel.a, slope, reach)) match = addMatch(match, texel, x == 0 && y == 0);
    }
  }
  return match;
}

// The frames before at `uv`, filtered by a Catmull-Rom spline in five reads (bilinear ones,
// weighted): sharper than a bilinear read, which blurs a little more every frame. The spline
// reaches two texels out, past the depths checked around the pixel: at a depth edge (see
// matchingDepths) its result is kept within the colors of the texels whose depth matched, so that
// what lies across the edge (an object that moved away) adds none of its color.
vec3 historyAt(vec2 uv) {
  vec2 position = uv / texelSize;
  vec2 center = floor(position - 0.5) + 0.5;
  vec2 f = position - center;
  vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
  vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
  vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
  vec2 w3 = f * f * (-0.5 + 0.5 * f);
  vec2 w12 = w1 + w2;
  vec2 at0 = (center - 1.0) * texelSize;
  vec2 at3 = (center + 2.0) * texelSize;
  vec2 at12 = (center + w2 / w12) * texelSize;
  vec3 sum = texture(historyTexture, vec2(at12.x, at0.y)).rgb * (w12.x * w0.y) +
             texture(historyTexture, vec2(at0.x, at12.y)).rgb * (w0.x * w12.y) +
             texture(historyTexture, at12).rgb * (w12.x * w12.y) +
             texture(historyTexture, vec2(at3.x, at12.y)).rgb * (w3.x * w12.y) +
             texture(historyTexture, vec2(at12.x, at3.y)).rgb * (w12.x * w3.y);
  float weight = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
  return max(sum / weight, vec3(0.0));
}

// `color` kept within the colors of the four texels a bilinear read at `uv` mixes.
vec3 withinNearest(vec2 uv, vec3 color) {
  ivec2 size = textureSize(historyTexture, 0);
  ivec2 first = ivec2(floor(uv * vec2(size) - 0.5));
  vec3 low = vec3(HALF_FLOAT_MAX);
  vec3 high = vec3(0.0);
  for (int y = 0; y <= 1; ++y) {
    for (int x = 0; x <= 1; ++x) {
      vec3 c = texelFetch(historyTexture, clamp(first + ivec2(x, y), ivec2(0), size - 1), 0).rgb;
      low = min(low, c);
      high = max(high, c);
    }
  }
  return clamp(color, low, high);
}

// Where the texel the pixel came from held another surface and the surfaces around it move apart,
// that surface is moving away (an object leaving the sky or a wall behind it): only the colors of
// the texels that held this pixel's surface are kept, or the object would linger as a ghost. Still,
// a mismatch is only the jitter at a silhouette, and the history's partial coverage is kept.
// (From SPLIT_PIXELS on, faster separations are the opening edges historyWeight lets go of.)
float revealing(DepthMatch match, float split) {
  if (match.middle) return 0.0;
  return clamp(split / SEPARATING_PIXELS, 0.0, 1.0) * (1.0 - smoothstep(SEPARATING_PIXELS, SPLIT_PIXELS, split));
}

vec3 filteredHistory(vec2 uv, DepthMatch match, float split) {
  vec3 spline = historyAt(uv);
  if (match.count == DEPTH_NEIGHBOURS) return spline;
  float separating = revealing(match, split);
  return mix(withinNearest(uv, spline), clamp(spline, match.low, match.high), separating);
}

// `color` pulled toward the middle of the box from `low` to `high` until it is inside it.
vec3 clipToBox(vec3 color, vec3 low, vec3 high) {
  vec3 middle = (low + high) * 0.5;
  vec3 extent = (high - low) * 0.5 + NOWHERE;
  vec3 away = color - middle;
  vec3 units = abs(away / extent);
  float most = max(units.x, max(units.y, units.z));
  return most > 1.0 ? middle + away / most : color;
}

// The frames before at `uv`, held to the colors around the pixel now: within some standard
// deviations of their mean (see STILL_SPREAD), and, the more it moves, the less past the darkest and
// brightest of them.
vec3 heldHistory(vec2 uv, float speed, DepthMatch match, float split) {
  vec3 sum = vec3(0.0);
  vec3 squares = vec3(0.0);
  vec3 low = vec3(FARTHEST);
  vec3 high = vec3(-FARTHEST);
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      vec3 c = colorAt(fragTexCoord + vec2(x, y) * inputTexel);
      sum += c;
      squares += c * c;
      low = min(low, c);
      high = max(high, c);
    }
  }
  vec3 mean = sum / NEIGHBOURS;
  float moving = clamp(speed / CLIP_PIXELS, 0.0, 1.0);
  vec3 spread = sqrt(max(squares / NEIGHBOURS - mean * mean, 0.0)) * mix(STILL_SPREAD, MOVING_SPREAD, moving);
  vec3 history = toYCoCg(compress(filteredHistory(uv, match, split)));
  vec3 held = clipToBox(history, mean - spread, mean + spread);
  return mix(held, clipToBox(held, low, high), moving);
}

// A history that went wrong on some graphics card (not a number, or endless) is not mixed in: it
// would spread from frame to frame.
bool broken(vec3 color) { return any(isnan(color)) || any(isinf(color)); }

// How much the frames before count: less where particles cover the pixel, where it moves fast
// (the frames before are then blurrier, and fewer of them are worth anything at a low frame
// rate), and where an edge opens.
// Keep the existing still/slow weights. Repeated resampling at high velocity blurs detail even
// with correct vectors; a large local motion split can reproject newly revealed background onto
// the foreground. Neither history is worth accumulating. This needs no extra textures or pass.
float historyRetention(vec2 motion, float split) {
  float speed = length(motion / texelSize);
  float moving = 1.0 - smoothstep(FAST_PIXELS, REJECT_MOTION_PIXELS, speed);
  float opening = 1.0 - smoothstep(SPLIT_PIXELS, REJECT_SPLIT_PIXELS, split);
  return min(moving, opening);
}

float historyWeight(vec2 motion, float split, float covered) {
  float speed = clamp(length(motion / texelSize) / FAST_PIXELS, 0.0, 1.0);
  float weight = min(mix(HISTORY_WEIGHT, COVERED_HISTORY_WEIGHT, covered), mix(HISTORY_WEIGHT, MOVING_HISTORY_WEIGHT, speed));
  if (split > SPLIT_PIXELS) weight = min(weight, SPLIT_HISTORY_WEIGHT);
  return weight * historyRetention(motion, split);
}

// How much reading the frames before blurs them, by the pixel's motion: none when it stands still.
float resampling(vec2 motion) { return smoothstep(0.0, RESAMPLED_PIXELS, length(motion / texelSize)); }

bool outside(vec2 uv) { return any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))); }

// Every exit stores this frame's depth; rejected color history must not leave stale depth.
bool missingHistory(vec2 before) { return historyValid < SWITCH_ON || outside(before); }

// The history's colors are where the surface was, unjittered (they have been mixed from every
// jitter); its depths are where the previous frame's jittered view sampled the surface. The
// pixel's own previous depth is looked for where its own motion takes it (at an edge the color
// follows the nearest surface instead, which is another surface).
vec2 previousDepthAt(Motion motion) { return fragTexCoord - motion.own + previousJitter - currentJitter; }

// The frames' weight once this frame's sample lies away from the pixel's middle (`sure`: the
// nearest lit texel's weight): where the frames before count fully (HISTORY_WEIGHT) this frame's
// share shrinks with `sure`, where they count for nothing it stays whole.
float upscaledWeight(float weight, float sure) {
  float current = (1.0 - weight) * mix(max(sure, LEAST_SURE), 1.0, 1.0 - weight / HISTORY_WEIGHT);
  return 1.0 - current;
}

// This frame at the pixel, rebuilt from the lit texels around the spot it lies on (rgb), and how
// near the nearest of them sampled the pixel's middle (a: its weight, 1 right on it).
vec4 rebuilt(vec2 uv) {
  vec2 spot = (uv + currentJitter) / inputTexel;
  vec2 first = floor(spot);
  vec3 sum = vec3(0.0);
  float total = 0.0;
  float sure = 0.0;
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      vec2 texel = first + vec2(x, y);
      vec2 away = (texel + 0.5 - spot) * inputTexel / texelSize;
      float w = exp(-SAMPLE_FALLOFF * dot(away, away));
      sum += compress(texture(texture0, inside((texel + 0.5) * inputTexel)).rgb) * w;
      total += w;
      sure = max(sure, w);
    }
  }
  return vec4(expand(min(sum / total, vec3(MOST_COMPRESSED))), sure);
}

// How fast the pixel's previous depth changes across output pixels: from the lit texels next to it
// when upscaling (neighbouring output pixels often read the same one), from the pixels next to it
// otherwise.
float depthSlope(vec2 uv, float center) {
  if (upscaling < SWITCH_ON) return abs(dFdx(abs(center))) + abs(dFdy(abs(center)));
  float across = abs(texture(motionTexture, inside(uv + vec2(inputTexel.x, 0.0))).b);
  float down = abs(texture(motionTexture, inside(uv + vec2(0.0, inputTexel.y))).b);
  return (abs(across - abs(center)) + abs(down - abs(center))) * texelSize.x / inputTexel.x;
}

vec3 resolveColor(vec4 now, Motion motion, float slope) {
  vec3 current = now.rgb;
  vec2 before = fragTexCoord - motion.nearest;
  if (missingHistory(before)) return current;
  DepthMatch match = matchingDepths(previousDepthAt(motion), motion, slope);
  if (match.count == 0) return current;
  float split = splitOf(motion);
  float weight = historyWeight(motion.nearest, split, motion.covered) * mix(1.0, RESAMPLED_SHARE, resampling(motion.nearest));
  if (weight <= 0.0) return current;
  if (upscaling >= SWITCH_ON) weight = upscaledWeight(weight, now.a);
  vec3 held = heldHistory(before, length(motion.nearest / texelSize), match, split);
  vec3 mixed = broken(held) ? toYCoCg(compress(current)) : mix(toYCoCg(compress(current)), held, weight);
  return expand(clamp(fromYCoCg(mixed), 0.0, MOST_COMPRESSED));
}

void main() {
  Motion motion = motionAt(fragTexCoord);
  float slope = depthSlope(fragTexCoord, motion.center);
  vec4 now = upscaling >= SWITCH_ON ? rebuilt(fragTexCoord) : vec4(texture(texture0, fragTexCoord).rgb, 1.0);
  finalColor = vec4(resolveColor(now, motion, slope), currentDepth(motion));
}
)GLSL";

// After the frames are mixed, the tone mapped picture sharpened a little: each pixel pushed away
// from the average of the four next to it, by `sharpness`, no farther than the colors around it.
inline constexpr const char* kSharpenFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform vec2 texelSize;
uniform float sharpness;
out vec4 finalColor;
const float AVERAGE_OF_FOUR = 0.25;
void main() {
  vec3 center = texture(texture0, fragTexCoord).rgb;
  vec3 left = texture(texture0, fragTexCoord - vec2(texelSize.x, 0.0)).rgb;
  vec3 right = texture(texture0, fragTexCoord + vec2(texelSize.x, 0.0)).rgb;
  vec3 down = texture(texture0, fragTexCoord - vec2(0.0, texelSize.y)).rgb;
  vec3 up = texture(texture0, fragTexCoord + vec2(0.0, texelSize.y)).rgb;
  vec3 low = min(center, min(min(left, right), min(down, up)));
  vec3 high = max(center, max(max(left, right), max(down, up)));
  vec3 sharpened = center + (center - (left + right + down + up) * AVERAGE_OF_FOUR) * sharpness;
  finalColor = vec4(clamp(sharpened, low, high), 1.0);
}
)GLSL";

}  // namespace redgem::shaders
