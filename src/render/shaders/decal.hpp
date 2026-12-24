#pragma once

#include <string>

#include "render/shaders/atmosphere.hpp"
#include "render/shaders/lit_air.hpp"

namespace redgem::shaders {

// Decals: marks on the scene's surfaces, their corners given in the world. A decal darkens what is
// already drawn under it (it is mixed in by multiplying), so it takes that surface's light and
// shade: what comes out is the color to multiply by, white where the mark is not. A painted decal
// (paint: true) is laid over it in its own color instead, so it can be lighter than its surface:
// what comes out is that color, as opaque as the mark is there.
//
// The surface under a mark is already seen through the air (the fog, the haze and the
// atmosphere's), so a mark is put through the same air, worked out as the particles' is
// (particle.hpp): a painted mark's color is dimmed by what the air lets through and given the
// air's own light, and a darkening mark is drawn twice -- multiplied in, then given back the
// share of the air's light the multiplying took off it (the airGlow pass, added). Either way the
// mark fades into the fog with distance as its surface does.
inline constexpr const char* kDecalVertex = R"GLSL(
#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
uniform mat4 mvp;
out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragPosition;

void main() {
  fragTexCoord = vertexTexCoord;
  fragColor = vertexColor;
  fragPosition = vertexPosition;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

inline constexpr const char* kDecalFragmentHead = R"GLSL(
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragPosition;
uniform sampler2D texture0;
uniform float paint;    // 1 painted over what is under it, 0 multiplied into it
uniform float airGlow;  // 1: the air's light a darkening mark took off, to add back (see above)
uniform vec3 viewPos;
uniform vec3 sunDirection;
uniform vec3 sunColor;
uniform vec3 fogLight;  // the light the air throws toward the eye from all around (render_math::air_light)
uniform float decalAir;  // on when the atmosphere's air is
out vec4 finalColor;
const vec3 UNMARKED = vec3(1.0);  // multiplies what is under it by nothing
const float SWITCH_ON = 0.5;      // switches arrive as floats: on when above this
const float PI = 3.14159265;
const float AIR_SHORTEST = 0.0001;  // meters: a point at the eye still has a way to it
)GLSL";

inline constexpr const char* kDecalFragmentMain = R"GLSL(
// What the air between a point and the eye lets through of its light, and the light that air
// throws toward the eye of its own: the low fog and haze, lit as the sky's dome lights them
// (sky.hpp), then the atmosphere's haze when it is on (atmosphere.hpp), as a particle's air is
// worked out (particle.hpp).
struct DecalAir {
  vec3 through;
  vec3 glow;
};

DecalAir airToEye(vec3 point) {
  vec3 ray = point - viewPos;
  float meters = length(ray);
  vec3 way = meters > AIR_SHORTEST ? ray : -sunDirection;  // (a point at the eye: no way to it)
  AirWay air = airWay(viewPos, point, 0.0);
  float fog = layerDepth(fogDensity, fogFalloff, fogHeight, air.from, point) * air.share;
  vec3 depth = vec3(fog) + HAZE_SPECTRUM * layerDepth(hazeDensity, HAZE_FALLOFF, 0.0, air.from, point) * air.share;
  vec3 fogShare = fog / max(depth, vec3(AIR_SHORTEST));
  vec3 sunlit = sunColor * fogSunScatter * sunPhase(way) * fogShare;
  vec3 through = exp(-depth);
  vec3 glow = fogColor * (fogLight + sunlit) * (1.0 - through);
  if (decalAir > SWITCH_ON) {
    vec4 atmosphere = aerialAt(ray / max(meters, AIR_SHORTEST), airMeters(meters));
    through *= atmosphere.a;
    glow = glow * atmosphere.a + atmosphere.rgb;
  }
  return DecalAir(through, glow);
}

void main() {
  vec4 mark = texture(texture0, fragTexCoord) * fragColor;
  vec3 darkening = mix(UNMARKED, mark.rgb, mark.a);
  if (paint > SWITCH_ON) {
    DecalAir air = airToEye(fragPosition);
    finalColor = vec4(mark.rgb * air.through + air.glow, mark.a);
  } else if (airGlow > SWITCH_ON) {
    // What is under the mark was drawn through the air, so multiplying darkened the air's light
    // along with the surface; this puts the mark's share of that light back.
    finalColor = vec4(airToEye(fragPosition).glow * (UNMARKED - darkening), 1.0);
  } else {
    finalColor = vec4(darkening, 1.0);
  }
}
)GLSL";

inline std::string decal_fragment() {
  return std::string("#version 330\n") + kAtmosphereCommon + kAtmosphereReading + kDecalFragmentHead + kAirLayers +
         kDecalFragmentMain;
}

inline constexpr const char* kDecalPaint = "paint";
inline constexpr const char* kDecalAirGlow = "airGlow";
inline constexpr const char* kDecalAir = "decalAir";

}  // namespace redgem::shaders
