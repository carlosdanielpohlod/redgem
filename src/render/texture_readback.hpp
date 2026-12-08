#pragma once

// A picture read back from the graphics card, for what the CPU still has to look at once the
// picture's file bytes were let go (where a grass card's blades run): drawn into a plain RGBA8
// target first, so that a texture of any format the card keeps (compressed ones too) reads back.

#include <raylib.h>

namespace redgem::render_detail {

// The full-size level of `texture` as RGBA8 bytes, its rows top first, alpha as it is (colors as the
// card samples them); an invalid image when there is none or the card cannot draw into one that
// big. Caller releases it. Call it outside any BeginTextureMode.
Image picture_from_card(Texture2D texture);

}  // namespace redgem::render_detail
