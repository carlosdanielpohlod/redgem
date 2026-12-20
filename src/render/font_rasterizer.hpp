#pragma once

#include <raylib.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace redgem {

// Decodes a bounded face with FreeType, returning an owned raylib font or an empty one: its atlas
// holds the given glyphs, by their index in the face (what shaping asks for), each glyph's value
// being that index.
Font rasterize_game_font(const std::vector<std::uint8_t>& bytes, const std::set<std::uint32_t>& glyphs, int pixels);
// The codepoints a face has glyphs for, in increasing order; none when it cannot be decoded.
std::vector<int> font_coverage(const std::uint8_t* data, std::size_t size);

}  // namespace redgem
