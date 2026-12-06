#pragma once

// Grass blades shaped by the vertex shader (scene/blade_look.hpp): a blade mesh's vertices hold
// their blade's number, how far along it they are and their side (scene/blade_mesh.hpp). Each
// blade's root, turn, length, lean, curl and picture come from a hash of its copy's place and its
// number, the same in every pass and every frame, so the shadow maps, the motion pass and the
// picture all see the same blade. A blade bends at a steady rate along its length (an arc), and
// narrows to a point. Its picture is one blade of its material's own picture (bladeColumns: where
// a blade of it runs, found when the mesh was put on the card, render/blade_columns.hpp).

#include <string>

#include "render/blade_columns.hpp"
#include "render/material_alpha.hpp"

namespace redgem::shaders {

// A blade's alpha, times its picture's (BLADE_SOLID): so far over 1 that a blade's picture,
// thinned out far off, is never cut out, and still under the alpha a pass leaves out as too opaque.
inline constexpr int kBladeCeiling = static_cast<int>(render_math::kNoCeiling);
static_assert(static_cast<float>(kBladeCeiling) == render_math::kNoCeiling, "the ceiling is written as a whole number");

inline constexpr const char* kGrassBlades = R"GLSL(
uniform float bladeCount;    // how many blades the mesh has: 0, it is not of blades
uniform float bladeSegments; // how many segments each has
uniform vec4 bladeShape;     // the roots' radius, the shortest and longest blade, the width at the root
uniform vec4 bladeBend;      // the most tilt and curl (radians), the color at the root, how much wider
// Where its blades thin out toward the next level: from and to (meters; negative, a switch between
// levels, judged as the pass judges them), the share of them kept at the end, and the next level's
// segments (0: none; at the field's end, none kept).
uniform vec4 bladeLevels;
uniform vec3 bladeColumns[MAX_BLADE_COLUMNS];  // a picture's blades: u, v at the tip, v at the root
uniform float bladeColumnCount;

const float BLADE_TAU = 6.2831853;
const float BLADE_LEAST_CURL = 1e-3; // radians: straighter blades are bent this little
const float BLADE_PLACE_STEP = 100.0;  // a copy's place is hashed to the centimeter
const float BLADE_LEAST_CURL_SHARE = 0.1;
const float BLADE_CURL_SPREAD = 0.7;   // below 1: most blades curl more than half the most
const float BLADE_TAPER = 0.5;         // how a blade's width falls toward its tip
const float BLADE_SHADE_RISE = 0.8;    // how its color rises from the root's
const float BLADE_UNIT = 1.0 / 16777216.0;
const float BLADE_SOLID = BLADE_CEILING * 0.95;  // just under the alpha left out as too opaque

struct Blade {
  vec3 position;
  vec3 normal;
  vec2 uv;
  float shade;
};

// What a blade is, from its hash: where it stands and which way it faces, how long it is, how it
// leans and curls, and which blade of the picture it shows.
struct BladeForm {
  vec2 root;
  vec3 facing;
  vec3 across;
  float size;
  float tilt;
  float curl;
  float halfWidth;  // at the root
  vec3 picture;
};

uint bladeMix(uint x) {
  x ^= x >> 16u;
  x *= 0x7feb352du;
  x ^= x >> 15u;
  x *= 0x846ca68bu;
  x ^= x >> 16u;
  return x;
}

// From 0 up to 1, the next of a blade's numbers.
float bladeRandom(inout uint state) {
  state = bladeMix(state + 0x9e3779b9u);
  return float(state >> 8u) * BLADE_UNIT;
}

uint bladeSeed(vec2 origin, float blade) {
  ivec2 cell = ivec2(floor(origin * BLADE_PLACE_STEP));
  return bladeMix(uint(cell.x) * 73856093u ^ uint(cell.y) * 19349663u ^ uint(blade + 0.5) * 83492791u);
}

BladeForm bladeForm(float blade, vec2 origin) {
  uint state = bladeSeed(origin, blade);
  float reach = bladeShape.x * sqrt(bladeRandom(state));
  float around = BLADE_TAU * bladeRandom(state);
  float yaw = BLADE_TAU * bladeRandom(state);
  BladeForm form;
  form.root = reach * vec2(cos(around), sin(around));
  form.facing = vec3(cos(yaw), 0.0, sin(yaw));
  form.across = vec3(-form.facing.z, 0.0, form.facing.x);
  form.size = mix(bladeShape.y, bladeShape.z, bladeRandom(state));
  form.tilt = bladeBend.x * bladeRandom(state);
  form.curl = max(bladeBend.y * pow(mix(BLADE_LEAST_CURL_SHARE, 1.0, bladeRandom(state)), BLADE_CURL_SPREAD),
                  BLADE_LEAST_CURL);
  form.picture = bladeColumns[int(min(floor(bladeRandom(state) * bladeColumnCount), bladeColumnCount - 1.0))];
  form.halfWidth = 0.5 * bladeShape.w * bladeBend.w;
  return form;
}

// How far out (x) and up (y) a blade `size` long has come at `t` of its length, leaning `tilt`
// from upright at its root and bending `curl` more by its tip at a steady rate.
vec2 bladeArc(float size, float tilt, float curl, float t) {
  float bend = tilt + curl * t;
  return size / curl * vec2(cos(tilt) - cos(bend), sin(bend) - sin(tilt));
}

// The blade's point `t` along it on `side`, `grown` of its size and `widened` its width.
Blade bladePoint(BladeForm form, float t, float side, float grown, float widened) {
  vec2 spine = bladeArc(form.size * grown, form.tilt, form.curl, t);
  float bend = form.tilt + form.curl * t;
  float halfWidth = form.halfWidth * grown * widened * pow(1.0 - t, BLADE_TAPER);
  Blade blade;
  blade.position = vec3(form.root.x, spine.y, form.root.y) + form.facing * spine.x + form.across * (halfWidth * side);
  blade.normal = cross(form.across, form.facing * sin(bend) + vec3(0.0, cos(bend), 0.0));
  blade.uv = vec2(form.picture.x, mix(form.picture.z, form.picture.y, t));
  blade.shade = mix(bladeBend.z, 1.0, pow(t, BLADE_SHADE_RISE));
  return blade;
}

Blade bladeBetween(Blade one, Blade other, float share) {
  return Blade(mix(one.position, other.position, share), mix(one.normal, other.normal, share),
               mix(one.uv, other.uv, share), mix(one.shade, other.shade, share));
}

// How far the copy standing at `origin` has gone from here toward the next level (0 to 1).
float bladeThinning(vec3 origin) {
  float from = abs(bladeLevels.x);
  float to = abs(bladeLevels.y);
  if (to <= from) return 0.0;
  float distance = length(origin - viewPos);
  float judged = bladeLevels.y < 0.0 && levelScale > 0.0 ? distance * levelScale : distance;
  return clamp((judged - from) / (to - from), 0.0, 1.0);
}

// The point at `t` as the next level, with fewer segments, has it: on the straight line between
// its two nearest vertices.
Blade bladeCoarse(BladeForm form, float t, float side, float grown, float widened, float segments) {
  float before = min(floor(t * segments), segments - 1.0) / segments;
  float after = before + 1.0 / segments;
  float share = (t - before) * segments;
  return bladeBetween(bladePoint(form, before, side, grown, widened), bladePoint(form, after, side, grown, widened), share);
}

// The blade vertex `encoded` (its blade, how far along it, its side) of the copy standing at
// `origin`. Toward the next level the blades it leaves out shrink away one by one, last first, the
// others widen to cover as much, and the vertices it does not have slide onto its segments: at the
// switch this level is drawn as the next one.
Blade bladeAt(vec3 encoded, vec3 origin) {
  BladeForm form = bladeForm(encoded.x, origin.xz);
  float thinning = bladeThinning(origin);
  float kept = mix(1.0, bladeLevels.z, thinning) * bladeCount;
  float grown = clamp(kept - encoded.x, 0.0, 1.0);
  float widened = bladeLevels.z > 0.0 ? mix(1.0, inversesqrt(bladeLevels.z), thinning) : 1.0;
  Blade blade = bladePoint(form, encoded.y, encoded.z, grown, widened);
  float next = bladeLevels.w;
  if (next > 0.0 && next < bladeSegments)
    blade = bladeBetween(blade, bladeCoarse(form, encoded.y, encoded.z, grown, widened, next), thinning);
  blade.normal = normalize(blade.normal);
  return blade;
}

bool drawsBlades() { return bladeCount > 0.5; }

// Where a vertex of the copy standing at `origin` is in its mesh: its blade's, or its own.
vec3 meshVertex(vec3 origin) { return drawsBlades() ? bladeAt(vertexPosition, origin).position : vertexPosition; }

// How much of a copy is kept as it fades out (keptOf's): a blade mesh's all of it, as its blades
// thin out themselves.
float bladesKept(float kept) { return drawsBlades() ? 1.0 : kept; }
)GLSL";

// The numbers the blade shader and the engine agree on, as GLSL constants.
inline std::string blade_limits() {
  return "const int MAX_BLADE_COLUMNS = " + std::to_string(render_math::kMostBladeColumns) +
         ";\nconst float BLADE_CEILING = " + std::to_string(kBladeCeiling) + ".0;\n";
}

}  // namespace redgem::shaders
