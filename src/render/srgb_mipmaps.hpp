#pragma once

// The smaller copies (mipmaps) of a color picture, made on the CPU in linear light. A color
// picture's values are sRGB: averaged as they are (what the card's own mipmaps do), a fine pattern
// of dark and light texels shrinks to a darker grey than it shows from afar. Each level here is
// averaged after the sRGB curve is undone (scene/color_space.hpp), then stored as sRGB again; alpha
// is averaged as it is. No window and no graphics card needed, so it can be tested.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace redgem::render_detail {

inline constexpr int kRgbChannels = 3;
inline constexpr int kRgbaChannels = 4;

// A picture of 8-bit channels (RGB or RGBA), row by row, and its smaller copies after it, each half
// as wide and half as tall as the one before (at least 1), down to 1 by 1: raylib's mipmap layout.
struct MipChain {
  std::vector<std::uint8_t> bytes;
  int levels = 0;
};

// The bytes the chain of a `width` by `height` picture of `channels` takes, every level in.
std::size_t srgb_chain_bytes(int width, int height, int channels);
// Writes that chain at `out` (srgb_chain_bytes long), the picture first. Returns its levels.
int write_srgb_mip_chain(const std::uint8_t* pixels, int width, int height, int channels, std::uint8_t* out);
// The chain of a `width` by `height` picture of `channels` (kRgbChannels or kRgbaChannels).
MipChain srgb_mip_chain(const std::uint8_t* pixels, int width, int height, int channels);

}  // namespace redgem::render_detail
