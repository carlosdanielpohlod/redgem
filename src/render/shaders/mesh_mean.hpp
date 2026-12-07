#pragma once

// A mesh's linear color as it is seen from afar, drawn into a small target (see
// Renderer::Impl::measure_mesh_color): its own vertices, or the blades a blade mesh grows.

#include <string>

#include "render/shaders/grass_blades.hpp"
#include "render/shaders/srgb_decode.hpp"

namespace redgem::shaders {

inline constexpr const char* kMeshMeanVertexHead = R"GLSL(
#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform vec3 viewPos;     // (never sent: blades are measured as near as they are drawn)
uniform float levelScale;
out vec2 fragTexCoord;
out vec4 fragColor;
)GLSL";

// The blades of a patch standing at the middle of the mesh's bounds, or the mesh's own vertices.
inline constexpr const char* kMeshMeanVertexMain = R"GLSL(
void main() {
  Blade blade = Blade(vertexPosition, vertexNormal, vertexTexCoord, vec3(1.0), NOT_ACROSS);
  if (drawsBlades()) blade = bladeAt(vertexPosition, vec3(0.0));
  fragTexCoord = blade.uv;
  fragColor = drawsBlades() ? vec4(blade.color, BLADE_SOLID) : vertexColor;
  gl_Position = mvp * vec4(blade.position, 1.0);
}
)GLSL";

inline std::string mesh_mean_vertex() {
  return std::string(kMeshMeanVertexHead) + blade_limits() + kGrassBlades + kMeshMeanVertexMain;
}

inline constexpr const char* kMeanCutoff = "alphaCutoff";

// What the mesh shows of its material where it is opaque (rgb), and that it covers the pixel (a).
inline constexpr const char* kMeshMeanFragmentHead = R"GLSL(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;  // the mesh's vertex colors
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform float alphaCutoff;  // the material's: below it, a texel is not drawn (0: every one is)
out vec4 finalColor;
)GLSL";

inline constexpr const char* kMeshMeanFragmentMain = R"GLSL(
void main() {
  vec4 texel = textureLod(texture0, fragTexCoord, 0.0);  // smaller copies lose thin blades' alpha
  if (texel.a * colDiffuse.a * fragColor.a < alphaCutoff) discard;
  finalColor = vec4(linearFromSrgb(texel.rgb) * colDiffuse.rgb * fragColor.rgb, 1.0);
}
)GLSL";

inline std::string mesh_mean_fragment() {
  return std::string(kMeshMeanFragmentHead) + kSrgbDecode + kMeshMeanFragmentMain;
}

}  // namespace redgem::shaders
