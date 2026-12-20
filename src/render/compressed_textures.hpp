#pragma once

// Compressed pictures onto the graphics card: which compressed formats it takes (read from its
// OpenGL extensions) and textures uploaded level by level as they are, with the mipmaps the
// picture brought (a compressed texture cannot have its mipmaps made by the card).

#include <raylib.h>

#include "core/gpu_texture_formats.hpp"
#include "core/ktx2_image.hpp"

namespace redgem::render_detail {

// What this graphics card takes, read once from its extensions (the window must be open).
const GpuTextureSupport& gpu_texture_support();

// A texture of the picture's levels in its compressed format, the full-size one first; an empty
// texture (id 0) when the picture is not compressed or the card refuses it.
Texture2D upload_compressed(const TranscodedPicture& picture);

// An RGB8 or RGBA8 picture the driver compresses as it goes up (BC1, or BC3 when it has alpha
// in it), with smaller copies made on the CPU when `make_mipmaps` (the card makes none for a
// compressed texture; a picture holding them keeps its own); an empty texture (id 0) for any
// other format, when the card takes no BC formats, on OpenGL ES, or when the driver refused it.
Texture2D upload_driver_compressed(const Image& picture, bool make_mipmaps = true);

// An RGB8 or RGBA8 picture compressed for this card however it can be: by the driver where it
// compresses (see above), and otherwise by the engine's own encoder (core/block_texture_encoder.hpp:
// BC1 or BC3 on a card taking BC formats, ETC2 on one taking ETC2, as OpenGL ES 3 cards do), the
// smaller opaque format when the picture has no alpha in it. An empty texture (id 0) for any
// other format, on a card taking neither BC nor ETC2 formats, or when the card refused it; the
// caller then uploads the picture as it is.
Texture2D upload_auto_compressed(const Image& picture, bool make_mipmaps = true);

}  // namespace redgem::render_detail
