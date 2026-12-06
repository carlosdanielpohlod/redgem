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
uniform float bladeCount;    // 0: the mesh is not of blades
uniform vec4 bladeShape;     // the roots' radius, the shortest and longest blade, the width at the root
uniform vec4 bladeBend;      // the most tilt and curl (radians), the color at the root, how much wider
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

// How far out (x) and up (y) a blade `size` long has come at `t` of its length, leaning `tilt`
// from upright at its root and bending `curl` more by its tip at a steady rate.
vec2 bladeArc(float size, float tilt, float curl, float t) {
  float bend = tilt + curl * t;
  return size / curl * vec2(cos(tilt) - cos(bend), sin(bend) - sin(tilt));
}

// The blade vertex `encoded` (its blade, how far along it, its side) of the copy standing at `origin`.
Blade bladeAt(vec3 encoded, vec2 origin) {
  uint state = bladeSeed(origin, encoded.x);
  float reach = bladeShape.x * sqrt(bladeRandom(state));
  float around = BLADE_TAU * bladeRandom(state);
  float yaw = BLADE_TAU * bladeRandom(state);
  float size = mix(bladeShape.y, bladeShape.z, bladeRandom(state));
  float tilt = bladeBend.x * bladeRandom(state);
  float curl = max(bladeBend.y * pow(mix(BLADE_LEAST_CURL_SHARE, 1.0, bladeRandom(state)), BLADE_CURL_SPREAD),
                   BLADE_LEAST_CURL);
  vec3 picture = bladeColumns[int(min(floor(bladeRandom(state) * bladeColumnCount), bladeColumnCount - 1.0))];
  float t = encoded.y;
  vec3 facing = vec3(cos(yaw), 0.0, sin(yaw));
  vec3 across = vec3(-facing.z, 0.0, facing.x);
  vec2 spine = bladeArc(size, tilt, curl, t);
  float bend = tilt + curl * t;
  float halfWidth = 0.5 * bladeShape.w * bladeBend.w * pow(1.0 - t, BLADE_TAPER);
  Blade blade;
  blade.position = vec3(reach * cos(around), spine.y, reach * sin(around)) + facing * spine.x +
                   across * (halfWidth * encoded.z);
  blade.normal = normalize(cross(across, facing * sin(bend) + vec3(0.0, cos(bend), 0.0)));
  blade.uv = vec2(picture.x, mix(picture.z, picture.y, t));
  blade.shade = mix(bladeBend.z, 1.0, pow(t, BLADE_SHADE_RISE));
  return blade;
}

bool drawsBlades() { return bladeCount > 0.5; }

// Where a vertex of the copy standing at `origin` is in its mesh: its blade's, or its own.
vec3 meshVertex(vec2 origin) { return drawsBlades() ? bladeAt(vertexPosition, origin).position : vertexPosition; }

// A vertex's texture coordinates and color: its blade's (as solid as its picture is anywhere), or its own.
vec2 meshTexCoord(vec2 origin) { return drawsBlades() ? bladeAt(vertexPosition, origin).uv : vertexTexCoord; }
vec4 meshColor(vec2 origin) {
  return drawsBlades() ? vec4(vec3(bladeAt(vertexPosition, origin).shade), BLADE_SOLID) : vertexColor;
}
)GLSL";

// The numbers the blade shader and the engine agree on, as GLSL constants.
inline std::string blade_limits() {
  return "const int MAX_BLADE_COLUMNS = " + std::to_string(render_math::kMostBladeColumns) +
         ";\nconst float BLADE_CEILING = " + std::to_string(kBladeCeiling) + ".0;\n";
}

}  // namespace redgem::shaders
