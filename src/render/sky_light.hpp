#pragma once

// Everything the renderer keeps of a sky picture, worked out once when it is loaded: the picture
// itself for the sky behind everything, the light it gives matte surfaces (sky_harmonics.hpp) and
// what glossy ones reflect of it (sky_specular.hpp). No window and no graphics card needed, so it
// can be tested.

#include <cstdint>
#include <limits>
#include <vector>

#include "core/float_image.hpp"
#include "render/sky_harmonics.hpp"

namespace redgem::render_math {

inline constexpr std::uint32_t kSkyPictureWidest = 8192;  // pixels of the sky drawn behind everything (an 8K sky)
inline constexpr std::uint32_t kSkyLightWidest = 512;     // pixels of the picture the light is worked out from
// The brightest a pixel of the picture lights the scene with (linear, its brightest channel): a
// sun in the picture would otherwise light everything a second time, on top of the scene's sun.
inline constexpr float kBrightestSkyLight = 32.0f;

struct SkyLight {
  SkyHarmonics irradiance{};
  std::vector<std::uint16_t> reflections;  // sky_reflection_cube
};

// What lights the scene from a picture of the sky (of any size: it is shrunk first).
SkyLight sky_light_of(const FloatImage& picture);

// The picture with no pixel brighter than kBrightestSkyLight, its colors kept.
FloatImage held_to_sky_light(FloatImage picture);

// Rows `rows.first` up to `rows.end` of the picture (past its last row: up to it) as half floats,
// four per texel, row by row from the top. A sky picture goes to the card a strip at a time: all
// its rows at once are another 268 MB of an 8K picture, and as much again while the driver holds them.
struct PictureRows {
  std::uint32_t first = 0;
  std::uint32_t end = std::numeric_limits<std::uint32_t>::max();  // (all of them, unless said)
};
std::vector<std::uint16_t> picture_texels(const FloatImage& picture, PictureRows rows);

}  // namespace redgem::render_math
