#pragma once

// Far copies drawn as impostors (render/impostor_atlas.hpp, whose numbers these keep): a quad
// turned to the eye of the pass (the camera, a light, or the sun for its shadow map), showing the
// three pictures of the atlas taken nearest to the direction the copy is seen from, blended by
// how near each is. Each picture's depth moves the point it is read at to where the eye's ray
// meets the surface it shows (one step of parallax), so the pictures line up as the eye moves
// round instead of swimming. The lit pass lights it by the pictures' normals, at the surface they
// show. Also the shaders that take the pictures (the bake).

#include <string>

#include "render/shaders/srgb_decode.hpp"

namespace redgem::shaders {

inline constexpr const char* kImpostorShape = "impostorShape";
inline constexpr const char* kImpostorCenter = "impostorCenter";
inline constexpr const char* kImpostorSurface = "impostorSurface";

// What every shader of an impostor shares: which part is one, and the grid's directions.
inline constexpr const char* kImpostorCommon = R"GLSL(
// Pictures along each side of the grid (0: the part is no impostor), the sphere's radius (in the
// mesh's own space), the share of a cell kept clear along each side, and the share of the atlas a
// cell takes across (a little under 1 / pictures when they do not fill it to its edge).
uniform vec4 impostorShape;
uniform vec3 impostorCenter;  // the sphere's middle, in the mesh's own space

const float IMPOSTOR_TINY = 1e-6;  // a length this short has no direction
const float IMPOSTOR_HALF = 0.5;
const float GRID_SPAN = 2.0;       // the grid's -1..1, as 0..1 doubled
const float TWICE = 2.0;
const float IMPOSTOR_ON = 0.5;
const vec3 IMPOSTOR_UP = vec3(0.0, 1.0, 0.0);
const vec3 IMPOSTOR_SIDEWAYS = vec3(1.0, 0.0, 0.0);

bool drawsImpostor() { return impostorShape.x > IMPOSTOR_ON; }

// Where a direction toward the eye lies on the grid (0..1 each way); below the horizon, at it.
vec2 hemiOctahedral(vec3 toward) {
  toward.y = max(toward.y, 0.0);
  float sum = abs(toward.x) + toward.y + abs(toward.z);
  if (sum <= IMPOSTOR_TINY) return vec2(IMPOSTOR_HALF);
  vec2 xz = toward.xz / sum;
  return vec2(xz.x + xz.y, xz.x - xz.y) * IMPOSTOR_HALF + IMPOSTOR_HALF;
}

// The direction a point of the grid stands for.
vec3 hemiDirection(vec2 grid) {
  vec2 span = grid * GRID_SPAN - 1.0;
  vec2 xz = vec2(span.x + span.y, span.x - span.y) * IMPOSTOR_HALF;
  return normalize(vec3(xz.x, 1.0 - abs(xz.x) - abs(xz.y), xz.y));
}

// How a picture seen from `toward` is turned: its right, its up and toward the eye, as columns.
mat3 viewBasis(vec3 toward) {
  vec3 forward = normalize(toward);
  vec3 across = cross(IMPOSTOR_UP, forward);
  vec3 right = length(across) < IMPOSTOR_TINY ? IMPOSTOR_SIDEWAYS : normalize(across);
  return mat3(right, cross(forward, right), forward);
}
)GLSL";

// The vertex shaders' part: the quad's corner, turned to the eye of the pass. Needs matView,
// matProjection, vertexTexCoord and grass_blades.hpp's Blade before it.
inline constexpr const char* kImpostorVertex = R"GLSL(
flat out vec4 fragImpostorEye;   // toward the eye, in the copy's own space (xyz), and the copy's scale (w)
flat out vec4 fragImpostorView;  // where the eye is in the copy's own space (xyz), and 1; 0 for the sun
flat out vec4 fragImpostorTurn;  // how the copy is turned, as a quaternion
const float ORTHOGRAPHIC = 0.5;  // a projection whose last element is above this keeps sizes (the sun's)
const float QUARTER = 0.25;
const float WIDEST_QUAD = 3.0;   // times the sphere's radius the quad grows to at most, the eye near it

bool sunsEye() { return matProjection[3][3] > ORTHOGRAPHIC; }

// Toward the eye of the pass from `center` (in the world): the camera's, or the way to the sun.
vec3 towardEye(vec3 center) {
  if (sunsEye()) return vec3(matView[0][2], matView[1][2], matView[2][2]);
  return -transpose(mat3(matView)) * matView[3].xyz - center;
}

// The quaternion of a turn whose largest part is its w (`trace` above 0) or its x.
vec4 turnFromW(mat3 m, float trace) {
  float s = IMPOSTOR_HALF / sqrt(trace + 1.0);
  return vec4(m[1][2] - m[2][1], m[2][0] - m[0][2], m[0][1] - m[1][0], QUARTER / s / s) * s;
}
vec4 turnFromX(mat3 m) {
  float s = TWICE * sqrt(max(1.0 + m[0][0] - m[1][1] - m[2][2], IMPOSTOR_TINY));
  return vec4(QUARTER * s, (m[1][0] + m[0][1]) / s, (m[2][0] + m[0][2]) / s, (m[1][2] - m[2][1]) / s);
}
vec4 turnFromY(mat3 m) {
  float s = TWICE * sqrt(max(1.0 + m[1][1] - m[0][0] - m[2][2], IMPOSTOR_TINY));
  return vec4((m[1][0] + m[0][1]) / s, QUARTER * s, (m[2][1] + m[1][2]) / s, (m[2][0] - m[0][2]) / s);
}
vec4 turnFromZ(mat3 m) {
  float s = TWICE * sqrt(max(1.0 + m[2][2] - m[0][0] - m[1][1], IMPOSTOR_TINY));
  return vec4((m[2][0] + m[0][2]) / s, (m[2][1] + m[1][2]) / s, QUARTER * s, (m[0][1] - m[1][0]) / s);
}

// The quaternion of the turn in `placed` (a copy's matrix: its scale taken out).
vec4 turnOf(mat3 placed) {
  mat3 m = mat3(normalize(placed[0]), normalize(placed[1]), normalize(placed[2]));
  float trace = m[0][0] + m[1][1] + m[2][2];
  if (trace > 0.0) return turnFromW(m, trace);
  if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) return turnFromX(m);
  return m[1][1] > m[2][2] ? turnFromY(m) : turnFromZ(m);
}

// How much wider than the sphere the quad through its middle must be to hold its outline seen
// from `away` (from the middle to the eye, in the mesh's own space): an eye near it sees past the
// sphere's widest circle, toward its edge.
float quadReach(vec3 away) {
  if (sunsEye()) return 1.0;
  float near = min(impostorShape.y / max(length(away), IMPOSTOR_TINY), 1.0);
  return min(inversesqrt(max(1.0 - near * near, IMPOSTOR_TINY)), WIDEST_QUAD);
}

// The impostor's vertex in its mesh's own space: the corner of the quad its UVs say (0 or 1 each
// way), across the sphere and turned to the eye. Its normal is toward the eye.
Blade impostorVertex(mat4 toWorld) {
  vec3 center = (toWorld * vec4(impostorCenter, 1.0)).xyz;
  vec3 away = inverse(mat3(toWorld)) * towardEye(center);
  vec3 eye = normalize(away);
  mat3 basis = viewBasis(eye);
  vec2 corner = vertexTexCoord * GRID_SPAN - 1.0;
  vec3 position = impostorCenter + (basis[0] * corner.x + basis[1] * corner.y) * impostorShape.y * quadReach(away);
  fragImpostorView = vec4(impostorCenter + away, sunsEye() ? 0.0 : 1.0);
  fragImpostorEye = vec4(eye, length(toWorld[0].xyz));
  fragImpostorTurn = turnOf(mat3(toWorld));
  return Blade(position, eye, vertexTexCoord, vec3(1.0), NOT_ACROSS);
}
)GLSL";

// The fragment shaders' part: where a pixel of the quad falls on the atlas's pictures. Needs
// fragLocal (where on the quad, in the mesh's own space) before it.
inline constexpr const char* kImpostorPictures = R"GLSL(
flat in vec4 fragImpostorEye;
flat in vec4 fragImpostorView;
// The least a picture is taken to face the eye along: a ray grazing it would run off it.
const float IMPOSTOR_GRAZING = 0.05;

// Where `uv` of a picture (0..1 across it) is in the atlas: the picture in `cell`, its edges kept clear.
vec2 atlasUv(vec2 cell, vec2 uv) {
  float inset = impostorShape.z;
  return (cell + inset + clamp(uv, 0.0, 1.0) * (1.0 - TWICE * inset)) * impostorShape.w;
}

vec2 pictureUv(mat3 basis, vec3 point) { return vec2(dot(point, basis[0]), dot(point, basis[1])) * IMPOSTOR_HALF + IMPOSTOR_HALF; }

// 1 on a picture, 0 off it (where it shows nothing).
float onImpostorPicture(vec2 uv) { return step(0.0, min(uv.x, uv.y)) * step(max(uv.x, uv.y), 1.0); }

// The eye's direction and the pixel's point on the quad (from the sphere's middle, in radii), in
// the copy's own space.
vec3 impostorEye() { return normalize(fragImpostorEye.xyz); }
// Toward the eye from this pixel of the quad: each pixel's own ray, so that the pictures (taken
// from afar) are seen in perspective, as the mesh is near; the sun's rays are all alike.
vec3 impostorRay() {
  return fragImpostorView.w > IMPOSTOR_ON ? normalize(fragImpostorView.xyz - fragLocal) : impostorEye();
}
vec3 impostorPoint() { return (fragLocal - impostorCenter) / impostorShape.y; }

// How much of a pixel the pictures' alpha says is covered. Their smaller copies keep each texel's
// share of what was drawn (averaged), so from afar the alpha is that share as it is, and a crown
// drawn dithered or by the picture's samples by it keeps as much of the sky hidden as the mesh,
// soft, with its holes. Seen larger than its texels by more than twice (near), the alpha is
// sharpened about the middle, toward an edge about a pixel wide instead of a blur (a texel four
// pixels across, to about a pixel and a third). Not before: a texel a pixel or two across is mostly
// a share of leaves too small to draw, and sharpened about the middle (most a little over half
// covered) the crown came out denser than its mesh where the impostor takes over.
const float IMPOSTOR_CUT = 0.5;
const float SHARPEN_FROM = 2.0;  // pixels a texel spans before its alpha is sharpened
float pictureTexelsPerPixel() {
  vec3 point = impostorPoint();
  float across = max(length(dFdx(point)), length(dFdy(point)));
  float pictureTexels = impostorShape.w * float(textureSize(texture0, 0).x) * (1.0 - TWICE * impostorShape.z);
  return across * pictureTexels * IMPOSTOR_HALF;  // (the point spans the picture over 2)
}
float pixelCover(float alpha) {
  float sharpen = max(1.0 / max(pictureTexelsPerPixel(), IMPOSTOR_TINY) - (SHARPEN_FROM - 1.0), 1.0);
  return clamp((alpha - IMPOSTOR_CUT) * sharpen + IMPOSTOR_CUT, 0.0, 1.0);
}

// The three pictures nearest the eye's direction (on the grid's triangle it lies in) and their
// weights, each by how near it is.
struct ImpostorCells {
  vec2 first;
  vec2 second;
  vec2 third;
  vec3 weights;
};
ImpostorCells impostorCells(vec3 eye) {
  float last = impostorShape.x - 1.0;
  vec2 grid = hemiOctahedral(eye) * last;
  vec2 cell = clamp(floor(grid), vec2(0.0), vec2(last - 1.0));
  vec2 part = grid - cell;
  bool upper = part.x + part.y > 1.0;
  vec3 weights = upper ? vec3(part.x + part.y - 1.0, 1.0 - part.y, 1.0 - part.x) : vec3(1.0 - part.x - part.y, part.xy);
  return ImpostorCells(upper ? cell + 1.0 : cell, cell + vec2(1.0, 0.0), cell + vec2(0.0, 1.0), weights);
}
)GLSL";

// The shadow map's part: only how much an impostor covers a pixel, read from one of the three
// pictures nearest the eye's direction (the sun's, or a light's) where the eye's ray through the
// quad meets that picture's middle plane. Each square of 2 x 2 pixels picks its picture with the
// chance of the picture's weight, so that as the sun moves a shadow passes from one picture's
// outline to the next a square at a time, never all at once (its soft edges smooth that out). One
// texture read against the lit pass's nine (three pictures, each its depth, color and normal):
// every copy past its impostor_from is drawn into each cascade it reaches, its whole quad, and a
// shadow needs no more. Needs texture0 (the pictures' colors) and copy_fade.hpp's NOISE_WEIGHTS.
inline constexpr const char* kImpostorCoverage = R"GLSL(
uniform sampler2D impostorSurface;  // the pictures' normals and depths (a): where the surface it casts from lies

// Where on the atlas the eye's ray through `point` meets the middle plane of the picture in
// `cell` (xy), and 1 when that is on the picture, 0 off it (z).
vec3 coverageSpot(vec2 cell, vec3 point, vec3 eye) {
  mat3 basis = viewBasis(hemiDirection(cell / (impostorShape.x - 1.0)));
  vec3 onPlane = point - eye * (dot(point, basis[2]) / max(dot(eye, basis[2]), IMPOSTOR_GRAZING));
  vec2 uv = pictureUv(basis, onPlane);
  return vec3(atlasUv(cell, uv), onImpostorPicture(uv));
}

// 0..1 from one square of 2 x 2 pixels to the next (the squares the card works out a texture's
// smaller copy over: all of one reads the same picture), a noise of its own (rows and columns
// swapped), not the pattern that picks a fading copy's pixels.
const float PIXEL_SQUARE = 2.0;
float pickNoise() {
  vec2 square = floor(gl_FragCoord.yx / PIXEL_SQUARE);
  return fract(NOISE_WEIGHTS.z * fract(dot(square, NOISE_WEIGHTS.xy)));
}

vec2 pickedCell(ImpostorCells cells) {
  float pick = pickNoise();
  if (pick < cells.weights.x) return cells.first;
  return pick < cells.weights.x + cells.weights.y ? cells.second : cells.third;
}

// The picture whose direction lies nearest the eye's: the one the most weight goes to.
bool heaviest(float weight, float other, float last) { return weight >= other && weight >= last; }
vec2 heaviestCell(ImpostorCells cells) {
  vec3 w = cells.weights;
  if (heaviest(w.x, w.y, w.z)) return cells.first;
  return w.y >= w.z ? cells.second : cells.third;
}

// The pixel's pictures, where on the quad it lies and the eye's ray through it: set by
// impostorCoverage, for coverDepth.
ImpostorCells coverCells;
vec3 coverPoint = vec3(0.0);
vec3 coverRay = vec3(0.0);
float coverShare = 0.0;  // how much of the pixel the picture covers, before its dither

// How far toward the pass's eye (in radii from the sphere's middle) the surface lies at the pixel:
// the shadow is cast from there, not from the quad. Read from the picture nearest the eye's
// direction for every pixel (not the one each square picks), so that neighbouring squares cast
// from one surface, and at full size (the smaller copies average the leaves' depth with the empty
// texels' middle plane). Asked after impostorCoverage, only for the pixels it keeps.
float coverDepth() {
  vec2 spot = coverageSpot(heaviestCell(coverCells), coverPoint, coverRay).xy;
  return textureLod(impostorSurface, spot, 0.0).a * GRID_SPAN - 1.0;
}

// 1 where the picture covers the pixel, 0 where not: each pixel by the pixel's noise (copy_fade.hpp)
// against how much of it is covered, so a far crown's shadow keeps its share of light and dark.
float impostorCoverage() {
  coverCells = impostorCells(impostorEye());
  coverPoint = impostorPoint();
  coverRay = impostorRay();
  vec3 spot = coverageSpot(pickedCell(coverCells), coverPoint, coverRay);
  float cover = pixelCover(texture(texture0, spot.xy).a * spot.z);
  coverShare = cover;
  return cover > keptNoise(fragCopy) ? 1.0 : 0.0;
}

// How much a part covers a pixel at `uv` of its base color: its picture's, or the impostor's.
float coverageTexel(vec2 uv) { return drawsImpostor() ? impostorCoverage() : texture(texture0, uv).a; }
)GLSL";

// The lit and motion passes' part: what the impostor shows at a pixel, its three nearest pictures
// blended. Needs kImpostorPictures, kSrgbDecode and texture0 (the pictures' colors) before it.
inline constexpr const char* kImpostorFragment = R"GLSL(
uniform sampler2D impostorSurface;  // the pictures' normals (rgb, in the mesh's own space) and depths (a)

// What the impostor shows at a pixel: its color and cut-out, its normal, and where its surface is
// (from the sphere's middle, in radii), both in the copy's own space. The normal is the mean of
// the normals its texels averaged (each picture's smaller copies, and the three pictures blended),
// not made a unit long again: the shorter, the more the leaves under the pixel face every way
// (normalsAlike). A picture's color is sRGB, as stored; blended, the impostor's is linear light,
// so that pictures mix as light does.
struct ImpostorTexel {
  vec4 color;
  vec3 normal;
  vec3 surface;
};

// Where the eye's ray through `point` (`eye` toward the eye) meets the plane `depth` (in radii)
// in front of the picture's middle.
vec3 onDepth(mat3 basis, vec3 point, vec3 eye, float depth) {
  return point - eye * ((dot(point, basis[2]) - depth) / max(dot(eye, basis[2]), IMPOSTOR_GRAZING));
}
float depthAt(vec2 cell, mat3 basis, vec3 surface) {
  return texture(impostorSurface, atlasUv(cell, pictureUv(basis, surface))).a * GRID_SPAN - 1.0;
}

// The picture in `cell` at the surface the eye's ray through `point` meets (`eye` toward the eye):
// from where the ray crosses the picture's middle, each step moves to the depth the picture shows
// where the step before ended.
const int PARALLAX_STEPS = 2;
ImpostorTexel pictureTexel(vec2 cell, vec3 point, vec3 eye) {
  mat3 basis = viewBasis(hemiDirection(cell / (impostorShape.x - 1.0)));
  vec3 surface = onDepth(basis, point, eye, 0.0);
  for (int step = 0; step < PARALLAX_STEPS; ++step) surface = onDepth(basis, point, eye, depthAt(cell, basis, surface));
  vec2 uv = pictureUv(basis, surface);
  vec4 color = texture(texture0, atlasUv(cell, uv));
  color.a *= onImpostorPicture(uv);
  vec3 normal = texture(impostorSurface, atlasUv(cell, uv)).xyz * GRID_SPAN - 1.0;
  return ImpostorTexel(color, normal, surface);
}

// What three pictures cover together. A picture taken from round the crown misses, where the eye's
// ray lands in it, leaves another one shows (its parallax steps land in its gaps, or past the part
// of the crown it saw): their weighted mean alone thins the crown out wherever two disagree, the
// sky showing through it in pale blotches, the more the fewer the pictures (on a grid of 6 or 4 a
// side the nearest are far round). So the cover goes from that mean toward the most any one of
// them covers (each counted in full from a third of the weight up, less below), the more the more
// the mean already covers: inside a crown, a gap one picture shows and another fills is filled;
// at its edge, where they cover little, it stays near the mean, so the crown grows no wider ghost
// round it. A leaf only one picture shows still fades in and out with that picture's weight as
// the eye goes round (from 0 at the edge of its triangle on the grid), instead of popping. (The
// shadow pass, reading one picture a pixel, keeps the mean.)
const float COUNTED_IN_FULL = 3.0;  // 1 over the weight a picture's cover is counted in full from
float blendedCover(vec3 alphas, vec3 weights) {
  vec3 counted = alphas * min(weights * COUNTED_IN_FULL, vec3(1.0));
  float most = max(counted.x, max(counted.y, counted.z));
  float mean = dot(alphas, weights);
  return mix(mean, max(most, mean), mean);
}

// Three pictures' texels, each by its weight and how much of it is drawn; what they cover, as
// blendedCover says.
ImpostorTexel blended(ImpostorTexel a, ImpostorTexel b, ImpostorTexel c, vec3 weights) {
  vec3 alphas = vec3(a.color.a, b.color.a, c.color.a);
  float alpha = blendedCover(alphas, weights);
  vec3 share = weights * alphas;
  vec3 w = share / max(share.x + share.y + share.z, IMPOSTOR_TINY);
  vec3 color = linearFromSrgb(a.color.rgb) * w.x + linearFromSrgb(b.color.rgb) * w.y + linearFromSrgb(c.color.rgb) * w.z;
  vec3 normal = a.normal * w.x + b.normal * w.y + c.normal * w.z;
  vec3 surface = a.surface * w.x + b.surface * w.y + c.surface * w.z;
  return ImpostorTexel(vec4(color, alpha), normal, surface);
}

// What the impostor shows here: the three pictures nearest the eye's direction, blended.
ImpostorTexel impostorTexel() {
  vec3 ray = impostorRay();
  vec3 point = impostorPoint();
  ImpostorCells cells = impostorCells(impostorEye());
  return blended(pictureTexel(cells.first, point, ray), pictureTexel(cells.second, point, ray),
                 pictureTexel(cells.third, point, ray), cells.weights);
}

// What a part shows at `uv` of its base color: its picture's texel (sRGB), or the impostor's color
// (linear: see baseLinear).
ImpostorTexel impostorHere;  // (what the impostor showed, for the lit pass's light)
vec4 baseTexel(vec2 uv) {
  if (!drawsImpostor()) return texture(texture0, uv);
  impostorHere = impostorTexel();
  impostorHere.color.a = pixelCover(impostorHere.color.a);
  return impostorHere.color;
}

// A base color texel's light: a picture's decoded, an impostor's as blended.
vec3 baseLinear(vec3 texel) { return drawsImpostor() ? texel : linearFromSrgb(texel); }
)GLSL";

// The lit pass's part: an impostor's normal and surface in the world. Needs fragNormal, fragUp,
// fragCopy and fragPosition before it.
inline constexpr const char* kImpostorLit = R"GLSL(
flat in vec4 fragImpostorTurn;

vec3 turned(vec4 q, vec3 v) { return v + TWICE * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

// The surface's normal in the world: the impostor's, or the mesh's (each side of a two-sided
// surface its own, grass lit as the meadow it stands in).
vec3 surfaceNormal() {
  if (drawsImpostor()) {
    vec3 n = turned(fragImpostorTurn, impostorHere.normal);
    return n * inversesqrt(max(dot(n, n), IMPOSTOR_TINY));
  }
  vec3 n = normalize(fragNormal);
  if (!gl_FrontFacing) n = -n;
  if (fragCopy.z > 0.0) n = normalize(mix(n, fragUp, fragCopy.z));
  return n;
}

// How alike the normals under the pixel are: 1 for a mesh, and for an impostor the length of
// their mean. Far, a pixel of a crown's mesh shows leaves facing every way, some away from the sun
// and dark; its picture's smaller copies average their normals into one, which, made a unit long,
// faces the eye and catches the sun as no leaf does, or, the sun to its side, misses the sun the
// leaves turned toward it catch. The sun's and the lamps' light on the impostor is their light on
// the leaves the mean's length says it stands for (leavesLit).
float normalsAlike() { return drawsImpostor() ? clamp(length(impostorHere.normal), 0.0, 1.0) : 1.0; }

// The light on the leaves under the pixel, `n` their mean normal made a unit long (`v` toward the
// eye, `l` toward a light of color `light`). The mean, lit as one leaf, misses light: with the light
// off to its side, as many leaves turn toward it as away, and those toward it are lit on their face,
// those away through their back, while the mean, across the light, is lit neither way. The leaves
// are taken as some all facing the mean and the rest facing every way of the eye's side, each seen
// as much as it faces the eye (as a picture's texels saw them, so their mean is two thirds of a unit
// long), as many as the mean's length says. Those every way catch on their faces, on average,
// 2 / (3 pi) ((pi - a) cos a + sin a) of the light, `a` the angle between the mean and the light
// (two thirds facing it, a fifth across it, none facing away), and through their backs as much as
// the angle from the mean's back says; the glare round the light comes through the share of them
// turned away from it ((1 - facing) / 2). Their sheen averages out.
const float LEAVES_EVERY_WAY = 2.0 / 3.0;      // the mean's length, leaves seen facing every way of one side
const float LEAVES_CAUGHT = 2.0 / (3.0 * PI);  // (of the light those catch, the angle's terms aside)
const float LEAVES_HALF = 0.5;                 // the share of them turned away, the light at right angles
float caughtEveryWay(float facing) {
  float c = clamp(facing, -1.0, 1.0);
  return LEAVES_CAUGHT * ((PI - acos(c)) * c + sqrt(1.0 - c * c));
}
float leavesSpread() { return clamp((1.0 - normalsAlike()) / (1.0 - LEAVES_EVERY_WAY), 0.0, 1.0); }

// The same for every impostor: a rock's or a wall's texels, all but alike, are lit as their mean;
// leaves that let no light through (no translucency) are lit on their faces alone. A crown's edge,
// whose mean the empty texels round it shortened, is lit as leaves facing every way, not dimmed:
// how much of the pixel it covers is its cover's to say.
vec3 leavesLit(vec3 n, vec3 v, vec3 l, vec3 light, vec3 albedo, vec3 f0, float rough, float metal) {
  float facing = dot(n, l);
  float glare = pow(clamp(dot(-v, l), 0.0, 1.0), LEAF_GLARE_POWER);
  vec3 tint = leafTint(albedo) * light * foliageTranslucency;
  vec3 alike = lightSurface(n, v, l, light * PI, albedo, f0, rough, metal) + tint * (litThrough(n, l) ? mix(-facing, glare, LEAF_GLARE_SHARE) : 0.0);
  float spread = leavesSpread();
  vec3 faces = (1.0 - metal) * albedo * light * caughtEveryWay(facing);
  vec3 backs = tint * mix(caughtEveryWay(-facing), glare * (1.0 - facing) * LEAVES_HALF, LEAF_GLARE_SHARE);
  return mix(alike, faces + backs, spread);
}

// Where the surface is in the world: on the mesh, or where the impostor's pictures say, off its quad.
vec3 surfacePosition() {
  if (!drawsImpostor()) return fragPosition;
  vec3 off = (impostorHere.surface - impostorPoint()) * impostorShape.y * fragImpostorEye.w;
  return fragPosition + turned(fragImpostorTurn, off);
}
)GLSL";

// The bake: a mesh's part drawn into one picture of the atlas, its color in the first target
// and its normal and depth in the second.
inline constexpr const char* kImpostorBakeVertex = R"GLSL(
#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
in vec2 vertexTexCoord2;
uniform mat4 bakeView;       // the picture's orthographic view (render_math::bake_view)
uniform float baseColorSet;  // the UV set the base color reads
out vec2 fragTexCoord;
out vec3 fragNormal;
out vec4 fragColor;
out vec3 fragLocal;
const float SECOND_SET = 0.5;

void main() {
  fragTexCoord = baseColorSet > SECOND_SET ? vertexTexCoord2 : vertexTexCoord;
  fragNormal = vertexNormal;
  fragColor = vertexColor;
  fragLocal = vertexPosition;
  gl_Position = bakeView * vec4(vertexPosition, 1.0);
}
)GLSL";

inline constexpr const char* kImpostorBakeHead = R"GLSL(
#version 330
in vec2 fragTexCoord;
in vec3 fragNormal;
in vec4 fragColor;
in vec3 fragLocal;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform float alphaCutoff;
uniform vec4 bakeSphere;   // the sphere's middle and radius
uniform vec3 bakeToward;   // toward the picture's eye
layout(location = 0) out vec4 bakedColor;
layout(location = 1) out vec4 bakedSurface;
)GLSL";

inline constexpr const char* kImpostorBakeMain = R"GLSL(
const float BAKE_HALF = 0.5;
// The size a part's picture is cut out at: as a picture's texels see it, half a level sharper (its
// colors are read at full size, whatever its smaller copies mixed in round its edges). Its
// smaller copies thin a cut-out's leaves and needles out of the cut, and the far level of the mesh
// the impostor takes over from shows them so: read at full size, the pictures held all of each
// leaf, and the crown came out about a quarter denser than that mesh's. Half a level sharper, as a
// picture's texel is about one and a half pixels where impostors take over (the default atlas, a
// crown some 20 m across): from there out, the impostor's own smaller copies keep what was drawn.
const float BAKE_LEVEL_BIAS = -0.5;
void main() {
  vec4 texel = textureLod(texture0, fragTexCoord, 0.0);  // (its colors at full size)
  float cut = texture(texture0, fragTexCoord, BAKE_LEVEL_BIAS).a;
  if (cut * colDiffuse.a * fragColor.a < alphaCutoff) discard;
  vec3 color = srgbFromLinear(linearFromSrgb(texel.rgb) * colDiffuse.rgb * fragColor.rgb);
  vec3 n = normalize(fragNormal);
  if (!gl_FrontFacing) n = -n;
  float depth = dot(fragLocal - bakeSphere.xyz, bakeToward) / bakeSphere.w * BAKE_HALF + BAKE_HALF;
  bakedColor = vec4(color, 1.0);
  bakedSurface = vec4(n * BAKE_HALF + BAKE_HALF, depth);
}
)GLSL";

inline std::string impostor_bake_fragment() {
  return std::string(kImpostorBakeHead) + srgb_curves() + kImpostorBakeMain;
}

}  // namespace redgem::shaders
