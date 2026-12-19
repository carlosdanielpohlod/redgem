#pragma once

namespace redgem::shaders {

// Decals: marks on the scene's surfaces, their corners given in the world. A decal darkens what is
// already drawn under it (it is mixed in by multiplying), so it takes that surface's light and
// shade: what comes out is the color to multiply by, white where the mark is not. A painted decal
// (paint: true) is laid over it in its own color instead, so it can be lighter than its surface:
// what comes out is that color, as opaque as the mark is there.
inline constexpr const char* kDecalVertex = R"GLSL(
#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
uniform mat4 mvp;
out vec2 fragTexCoord;
out vec4 fragColor;

void main() {
  fragTexCoord = vertexTexCoord;
  fragColor = vertexColor;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

inline constexpr const char* kDecalFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform float paint;  // 1 painted over what is under it, 0 multiplied into it
out vec4 finalColor;
const vec3 UNMARKED = vec3(1.0);  // multiplies what is under it by nothing

void main() {
  vec4 mark = texture(texture0, fragTexCoord) * fragColor;
  vec4 darkening = vec4(mix(UNMARKED, mark.rgb, mark.a), 1.0);
  vec4 painted = vec4(mark.rgb, mark.a);
  finalColor = mix(darkening, painted, paint);
}
)GLSL";

inline constexpr const char* kDecalPaint = "paint";

}  // namespace redgem::shaders
