#pragma once

// How shaders turn a picture's sRGB values (base colors, emission, ground colors) into linear light,
// and the finished picture's linear light into the screen's sRGB values: the sRGB curve itself, a
// straight part near black and a 2.4 power above it, as image editors and offline renderers use it.
// (A plain 2.2 power darkens the darkest tones by several levels.) Decode and encode are exact
// inverses, so a picture's color shows on screen as it was painted. scene/color_space.hpp keeps the
// same numbers on the CPU.

#include <string>

namespace redgem::shaders {

inline constexpr const char* kSrgbDecode = R"GLSL(
const float SRGB_STRAIGHT_BELOW = 0.04045;  // under this, the curve is a straight line
const float SRGB_STRAIGHT_SLOPE = 12.92;
const float SRGB_OFFSET = 0.055;
const float SRGB_SCALE = 1.055;
const float SRGB_POWER = 2.4;

// (pow of a negative is undefined: a value under 0 takes the straight part.)
vec3 linearFromSrgb(vec3 shown) {
  vec3 curved = pow(max(shown + SRGB_OFFSET, 0.0) / SRGB_SCALE, vec3(SRGB_POWER));
  return mix(shown / SRGB_STRAIGHT_SLOPE, curved, step(SRGB_STRAIGHT_BELOW, shown));
}
)GLSL";

// The other way, for the picture sent to the screen (light from 0 to 1 -> the values it shows).
inline constexpr const char* kSrgbEncode = R"GLSL(
const float LINEAR_STRAIGHT_BELOW = 0.0031308;  // the linear light at the curve's bend

vec3 srgbFromLinear(vec3 linear) {
  vec3 curved = SRGB_SCALE * pow(max(linear, 0.0), vec3(1.0 / SRGB_POWER)) - SRGB_OFFSET;
  return mix(linear * SRGB_STRAIGHT_SLOPE, curved, step(LINEAR_STRAIGHT_BELOW, linear));
}
)GLSL";

// Both, for a shader that reads the curve each way. (kSrgbEncode needs kSrgbDecode's constants.)
inline std::string srgb_curves() { return std::string(kSrgbDecode) + kSrgbEncode; }

}  // namespace redgem::shaders
