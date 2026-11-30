#pragma once

// The picture clouds are shaped from (see shaders/clouds.hpp): noise that tiles, so the sky can
// repeat it without a seam. Red is the clouds' broad shapes (gradient noise over several sizes),
// green the billows that wear their edges (cells, inverted). Made once, without a graphics card.

#include <cstdint>
#include <vector>

namespace redgem::render_math {

inline constexpr int kCloudNoiseSide = 256;    // texels a side
inline constexpr int kCloudNoiseChannels = 4;  // red, green, blue, alpha bytes per texel

// Gradient noise of `period` cells across a tile, at (x, y) in cells: about -1..1, and the same at
// x and x + period (y alike).
float tiling_noise(float x, float y, int period);

// Inverted cell noise: 1 at the middle of each of `period` x `period` cells' points, falling to 0
// between them, tiling the same way.
float tiling_cells(float x, float y, int period);

// The whole picture, kCloudNoiseSide a side, row by row.
std::vector<std::uint8_t> cloud_noise();

}  // namespace redgem::render_math
