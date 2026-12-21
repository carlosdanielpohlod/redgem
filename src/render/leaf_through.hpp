#pragma once

// How much light a leaf lets through on average, by its translucency map
// (MaterialDesc::translucency_image): what a far tree's impostor, drawn without the map, lets
// through all over, so that a crown is as bright lit from behind on either side of the switch.
// Pure: no window needed.

#include <cstdint>

namespace redgem::render_math {

// A picture of `width` x `height` RGBA bytes, rows top first (none: `rgba` null).
struct RgbaPicture {
  const std::uint8_t* rgba = nullptr;
  int width = 0;
  int height = 0;
};

inline constexpr float kAllLeafThrough = 1.0f;  // a leaf without a map lets all of its light through

// The most texels of a map read each way: a bigger one is read on a grid that many across.
inline constexpr int kMostLeafSamples = 256;

// The mean of `channel` (0 red to 3 alpha) of `map`, 0 to 1, over the texels where `color` (a
// picture of any size, laid over the same texture coordinates) has at least `cutoff` alpha: the
// leaves, not what is cut away round them. All of the map where `color` is none or covers
// nothing; 1 when there is no map.
float mean_leaf_through(const RgbaPicture& map, int channel, const RgbaPicture& color, float cutoff);

}  // namespace redgem::render_math
