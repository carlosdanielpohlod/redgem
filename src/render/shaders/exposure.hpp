#pragma once

// Auto exposure on the graphics card (see auto_exposure.hpp, whose math these follow): the lit
// picture's brightness measured into a small target, then averaged and adapted into a target of a
// single texel, which the tone mapping pass reads. Full-screen passes: raylib's default vertex
// shader feeds them (fragTexCoord).

#include <string>

namespace redgem::shaders {

// What a pass needs to expose its light as auto exposure has adapted it (the bloom threshold and
// tone mapping): put right after its version line by with_adapted_scale.
inline constexpr const char* kAdaptedScale = R"GLSL(
uniform sampler2D exposureTexture;   // the brightness adapted to (EV, in red), a single texel
uniform float autoExposure;          // on: the picture is exposed for that brightness
uniform float exposureCompensation;  // EV the adapted picture is brightened by
const float AUTO_EXPOSURE_ON = 0.5;
const vec2 EXPOSURE_TEXEL = vec2(0.5);  // the middle of its single texel

// What auto exposure multiplies the picture's light by (render_math::exposure_scale): 1 when off.
float adaptedScale() {
  if (autoExposure < AUTO_EXPOSURE_ON) return 1.0;
  return exp2(exposureCompensation - texture(exposureTexture, EXPOSURE_TEXEL).r);
}
)GLSL";

inline constexpr const char* kVersionDirective = "#version";

// A full-screen pass's source with kAdaptedScale right after its version line.
inline std::string with_adapted_scale(const char* source) {
  std::string text = source;
  const std::size_t line_end = text.find('\n', text.find(kVersionDirective));
  return text.insert(line_end + 1, kAdaptedScale);
}

// The lit picture -> the mean log2 luminance of each cell of a small target (in red). Each texel of
// the target gathers a grid of taps across its cell of the picture.
inline constexpr const char* kLuminanceFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform vec2 cellSize;       // of a texel of the target, in the picture's texture coordinates
out vec4 finalColor;
const int TAPS = 8;          // along each side of a cell
const vec3 LUMINANCE = vec3(0.2126, 0.7152, 0.0722);  // linear Rec. 709
const float DARKEST = 1.0 / 65536.0;  // black counts as this dark: log2 of nothing has no end
const float HALF = 0.5;

// Whether a pixel is broken (not a number, or endless): it would spoil the whole average.
bool broken(float luminance) { return isnan(luminance) || isinf(luminance); }

void main() {
  vec2 corner = fragTexCoord - cellSize * HALF;
  float sum = 0.0;
  for (int y = 0; y < TAPS; ++y) {
    for (int x = 0; x < TAPS; ++x) {
      vec2 at = corner + (vec2(x, y) + HALF) / float(TAPS) * cellSize;
      float luminance = dot(texture(texture0, at).rgb, LUMINANCE);
      sum += log2(broken(luminance) ? DARKEST : max(luminance, DARKEST));  // (broken: as black)
    }
  }
  finalColor = vec4(sum / float(TAPS * TAPS), 0.0, 0.0, 1.0);
}
)GLSL";

// The exposure's brightness last frame (texture0, a single texel) and the measured cells -> the
// brightness it is adapted to now (in red), as render_math::target_ev and adapted_ev work it out:
// the cells' mean, and how bright their brightest share is (counted in bins of log2 luminance).
inline constexpr const char* kAdaptFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform sampler2D luminanceTexture;
uniform int luminanceSide;   // texels along each side of it
uniform float minEv;
uniform float maxEv;
uniform float speedUp;       // per second, when the scene got brighter
uniform float speedDown;     // per second, when it got darker
uniform float adaptSeconds;  // since the last frame
uniform float startAnew;     // on: straight to the scene's brightness (a cut, a new scene)
out vec4 finalColor;
const float MIDDLE_GREY_LOG2 = -2.473931;  // log2(0.18)
const float HIGHLIGHT_SHARE = 0.05;        // render_math::kHighlightShare
const float HIGHLIGHT_ROOM = 2.5;          // render_math::kHighlightRoom, EV
const float HIGHLIGHT_GUARD = 0.7;         // render_math::kHighlightGuard
const int HIGHLIGHT_BINS = 64;             // render_math::kHighlightBins
const float HIGHLIGHT_BIN_LOW = -16.0;     // render_math::kHighlightBinLow
const float HIGHLIGHT_BIN_WIDTH = 0.5;     // render_math::kHighlightBinWidth
const float SWITCH_ON = 0.5;
const float HALF = 0.5;
const vec2 MIDDLE = vec2(0.5);

float cellAt(int x, int y) { return texelFetch(luminanceTexture, ivec2(x, y), 0).r; }

int binOf(float log2Luminance) {
  return clamp(int(floor((log2Luminance - HIGHLIGHT_BIN_LOW) / HIGHLIGHT_BIN_WIDTH)), 0, HIGHLIGHT_BINS - 1);
}

// The log2 luminance the brightest HIGHLIGHT_SHARE of the cells reach (the middle of its bin).
float brightLog2() {
  float counts[HIGHLIGHT_BINS];
  for (int i = 0; i < HIGHLIGHT_BINS; ++i) counts[i] = 0.0;
  for (int y = 0; y < luminanceSide; ++y) {
    for (int x = 0; x < luminanceSide; ++x) counts[binOf(cellAt(x, y))] += 1.0;
  }
  float wanted = float(luminanceSide * luminanceSide) * HIGHLIGHT_SHARE;
  float seen = 0.0;
  for (int i = HIGHLIGHT_BINS - 1; i >= 0; --i) {
    seen += counts[i];
    if (seen >= wanted) return HIGHLIGHT_BIN_LOW + (float(i) + HALF) * HIGHLIGHT_BIN_WIDTH;
  }
  return HIGHLIGHT_BIN_LOW;
}

float meanLog2() {
  float sum = 0.0;
  for (int y = 0; y < luminanceSide; ++y) {
    for (int x = 0; x < luminanceSide; ++x) sum += cellAt(x, y);
  }
  return sum / float(luminanceSide * luminanceSide);
}

void main() {
  float mean = meanLog2() - MIDDLE_GREY_LOG2;
  float pastRoom = brightLog2() - MIDDLE_GREY_LOG2 - HIGHLIGHT_ROOM - mean;
  float target = clamp(mean + HIGHLIGHT_GUARD * max(pastRoom, 0.0), minEv, max(maxEv, minEv));
  float current = texture(texture0, MIDDLE).r;
  float speed = max(target > current ? speedUp : speedDown, 0.0);
  float adapted = current + (target - current) * (1.0 - exp(-speed * adaptSeconds));
  finalColor = vec4(startAnew > SWITCH_ON ? target : adapted, 0.0, 0.0, 1.0);
}
)GLSL";

}  // namespace redgem::shaders
