#pragma once

// How shaders turn a picture's sRGB values (base colors, emission, ground colors) into linear light:
// the sRGB curve itself, a straight part near black and a 2.4 power above it, as image editors and
// offline renderers decode them. (A plain 2.2 power darkens the darkest tones by several levels.)
// render/srgb_mipmaps.hpp keeps the same numbers for the smaller copies made on the CPU.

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

}  // namespace redgem::shaders
