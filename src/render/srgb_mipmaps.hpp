#pragma once

// The smaller copies (mipmaps) of a color picture, made on the CPU in linear light. A color
// picture's values are sRGB: averaged as they are (what the card's own mipmaps do), a fine pattern
// of dark and light texels shrinks to a darker grey than it shows from afar. Each level here is
// averaged after the sRGB curve is undone (scene/color_space.hpp), then stored as sRGB again; alpha
// is averaged as it is. A cut-out's colors can be averaged by each texel's alpha instead
// (MipColors::ByCover), so what lies round its edges, never seen, does not bleed into them from
// afar (a leaf on black would darken as it shrinks); its texels nothing covers, at every level the
// picture's own among them, then take the colors of the cut-out next to them, so that no filter
// mixes in what lay round it either, whatever level it reads. Gray pictures, with or without alpha, are
// made the same way. No window and no graphics card needed, so it can be tested.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace redgem::render_detail {

inline constexpr int kGrayChannels = 1;
inline constexpr int kGrayAlphaChannels = 2;
inline constexpr int kRgbChannels = 3;
inline constexpr int kRgbaChannels = 4;

// How a level's colors average the texels of the one before: alike, or each by its alpha.
enum class MipColors { Plain, ByCover };

// A picture of 8-bit channels (gray, gray and alpha, RGB or RGBA), row by row, and its smaller copies after it, each
// half as wide and half as tall as the one before (at least 1), down to 1 by 1: raylib's mipmap layout.
struct MipChain {
  std::vector<std::uint8_t> bytes;
  int levels = 0;
};

// The bytes the chain of a `width` by `height` picture of `channels` takes, every level in.
std::size_t srgb_chain_bytes(int width, int height, int channels);
// Writes that chain at `out` (srgb_chain_bytes long), the picture first (a cut-out's colors round
// what it covers filled in, by MipColors::ByCover). Returns its levels.
int write_srgb_mip_chain(const std::uint8_t* pixels, int width, int height, int channels, std::uint8_t* out,
                         MipColors colors = MipColors::Plain);
// The chain of a `width` by `height` picture of `channels` (kGrayChannels up to kRgbaChannels).
MipChain srgb_mip_chain(const std::uint8_t* pixels, int width, int height, int channels,
                        MipColors colors = MipColors::Plain);

// The levels of an array of `layers` square RGBA pictures `side` across (the layers one after the
// other), each made in linear light: every level holds all the layers at its size, the first one
// the pictures themselves.
std::vector<std::vector<std::uint8_t>> srgb_array_levels(const std::uint8_t* pixels, int side, int layers);

}  // namespace redgem::render_detail
