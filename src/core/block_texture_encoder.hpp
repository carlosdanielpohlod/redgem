#pragma once

// The engine's own encoder for the compressed formats a graphics card takes (see
// gpu_texture_formats.hpp), so a decoded PNG, JPEG or WebP picture can go to the card compressed
// without being made into a KTX2 file first: BC1 and BC3 where the card takes BC formats, ETC2
// (the ETC1 modes every ETC2 card reads, with an EAC alpha block when the picture has alpha)
// where it takes ETC2, as every OpenGL ES 3 card does. There is no ASTC, BC5 or BC7 encoder: a
// card taking only ASTC gets the picture as it is. Nothing here talks to the card, so it can be
// tested; the renderer uploads what this makes (render/compressed_textures.hpp).

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/gpu_texture_formats.hpp"

namespace redgem {

// A decoded picture of 8-bit texels, row by row from the top: three channels (red, green, blue)
// or four (and alpha).
struct BlockPictureView {
  const std::uint8_t* pixels = nullptr;
  int width = 0;
  int height = 0;
  int channels = 0;
};

// The format this encoder makes for a card that takes `support`: BCn first (the desktop's own),
// then ETC2 (which an OpenGL ES 3 card always takes, ASTC or not), and RGBA8 when it can make
// nothing the card takes. A picture with no alpha in it takes the smaller opaque format.
GpuBlockFormat encodable_block_format(const GpuTextureSupport& support, bool has_alpha);

// Whether any texel of the picture is less than fully opaque (a three-channel picture never is).
bool picture_has_alpha(const BlockPictureView& picture);

// The bytes one level of `width` by `height` takes in `format` (blocks of 4 by 4, a side that is
// not a multiple of four rounded up); 0 for a format this encoder does not make (ASTC, RGBA8) or
// a size that is not a picture.
std::size_t encoded_block_bytes(GpuBlockFormat format, int width, int height);

// The picture's one level in `format`, block by block row by row, as the card reads it; empty
// when the format is not one this encoder makes or the picture is not three or four channels of
// a positive size. The opaque formats (BC1, ETC2 RGB) leave alpha out; the others keep it (a
// three-channel picture's alpha is opaque). A picture smaller than a block, or not a multiple of
// one, is padded with its own edge texels.
std::vector<std::uint8_t> encode_block_picture(GpuBlockFormat format, const BlockPictureView& picture);

}  // namespace redgem
