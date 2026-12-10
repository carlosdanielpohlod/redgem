#pragma once

// Bloom's two full-screen passes (raylib's default vertex shader feeds them: fragTexCoord,
// fragColor).

namespace redgem::shaders {

// Keeps what is brighter than the threshold (drawn into a smaller target: the bloom source), as the
// picture will be exposed (the environment's exposure times auto exposure's adaptedScale, which
// with_adapted_scale puts in): what glows is what shows bright, however dark the scene the eye
// adapted to. Each texel of the target gathers every pixel of the picture under it, so a thin
// highlight neither flickers nor is missed. The sky has a higher threshold of its own: a bright
// overcast shows white but does not glow over the leaves in front of it; the sun's disc does.
inline constexpr const char* kBrightFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform sampler2D depthTexture;  // the scene's: its own size (the picture may be the output's)
uniform float threshold;
uniform float skyThreshold;
uniform float exposure;
uniform vec2 targetSize;        // texels of the target drawn into
out vec4 finalColor;
const float KNEE = 0.6;         // soft start above the threshold, at the threshold's own scale
const float MAX_BRIGHT = 8.0;   // tiny mirror-like highlights must not make the glow flicker
const float SKY_DEPTH = 0.99999;
const float LEAST_SCALE = 1e-6; // an exposure of 0 shows nothing, and must not divide by 0
const int MOST_GATHERED = 8;    // picture pixels a texel gathers along each side, at most

// One pixel's part of the glow, in the picture's own light.
vec3 bright(ivec2 at, float scale) {
  vec3 color = texelFetch(texture0, at, 0).rgb;
  // A broken pixel (not a number) must not be smeared over the screen by the blur.
  if (any(isnan(color)) || any(isinf(color))) return vec3(0.0);
  vec3 exposed = color * scale;
  float brightest = max(exposed.r, max(exposed.g, exposed.b));
  vec2 depthAt = (vec2(at) + 0.5) * vec2(textureSize(depthTexture, 0)) / vec2(textureSize(texture0, 0));
  float start = texelFetch(depthTexture, ivec2(depthAt), 0).r >= SKY_DEPTH ? skyThreshold : threshold;
  float rise = smoothstep(start, start * (1.0 + KNEE / threshold), brightest);
  return min(exposed, vec3(MAX_BRIGHT)) / scale * rise;
}

void main() {
  float scale = max(exposure * adaptedScale(), LEAST_SCALE);
  vec2 picture = vec2(textureSize(texture0, 0));
  vec2 texel = floor(fragTexCoord * targetSize);
  ivec2 first = ivec2(texel * picture / targetSize);
  ivec2 count = clamp(ivec2((texel + 1.0) * picture / targetSize) - first, ivec2(1), ivec2(MOST_GATHERED));
  ivec2 last = ivec2(picture) - ivec2(1);
  vec3 sum = vec3(0.0);
  for (int y = 0; y < count.y; y++) {
    for (int x = 0; x < count.x; x++) sum += bright(min(first + ivec2(x, y), last), scale);
  }
  finalColor = vec4(sum / float(count.x * count.y), 1.0);
}
)GLSL";

// One direction of a separable Gaussian blur (9 taps using bilinear filtering).
inline constexpr const char* kBlurFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform vec2 blurStep;  // one texel along the blur direction
out vec4 finalColor;
const float OFFSET_1 = 1.3846153846;
const float OFFSET_2 = 3.2307692308;
const float WEIGHT_0 = 0.2270270270;
const float WEIGHT_1 = 0.3162162162;
const float WEIGHT_2 = 0.0702702703;
void main() {
  vec3 color = texture(texture0, fragTexCoord).rgb * WEIGHT_0;
  color += texture(texture0, fragTexCoord + blurStep * OFFSET_1).rgb * WEIGHT_1;
  color += texture(texture0, fragTexCoord - blurStep * OFFSET_1).rgb * WEIGHT_1;
  color += texture(texture0, fragTexCoord + blurStep * OFFSET_2).rgb * WEIGHT_2;
  color += texture(texture0, fragTexCoord - blurStep * OFFSET_2).rgb * WEIGHT_2;
  finalColor = vec4(color, 1.0);
}
)GLSL";

}  // namespace redgem::shaders
