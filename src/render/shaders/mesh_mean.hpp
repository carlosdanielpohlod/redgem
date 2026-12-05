#pragma once

// A mesh's linear color as it is seen from afar: raylib's default vertex shader feeds it
// (fragTexCoord, fragColor), drawn into a small target (see Renderer::Impl::measure_mesh_color).

namespace redgem::shaders {

// What the mesh shows of its material where it is opaque (rgb), and that it covers the pixel (a).
inline constexpr const char* kMeshMeanFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;  // the mesh's vertex colors
uniform sampler2D texture0;
uniform vec4 colDiffuse;
out vec4 finalColor;
const float GAMMA = 2.2;
const float CUTOFF = 0.5;
void main() {
  vec4 texel = textureLod(texture0, fragTexCoord, 0.0);  // smaller copies lose thin blades' alpha
  if (texel.a * colDiffuse.a * fragColor.a < CUTOFF) discard;
  finalColor = vec4(pow(texel.rgb, vec3(GAMMA)) * colDiffuse.rgb * fragColor.rgb, 1.0);
}
)GLSL";

}  // namespace redgem::shaders
