#pragma once

#include <raylib.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <vector>

namespace redgem {

// Decodes a bounded face with FreeType, returning an owned raylib font or an empty one: its atlas
// holds the given glyphs, by their index in the face (what shaping asks for), each glyph's value
// being that index.
Font rasterize_game_font(const std::vector<std::uint8_t>& bytes, const std::set<std::uint32_t>& glyphs, int pixels);
// The codepoints a face has glyphs for, in increasing order; none when it cannot be decoded.
std::vector<int> font_coverage(const std::uint8_t* data, std::size_t size);
// How a face's own measures sit inside a text's size. Text is sized by the face's height, from
// its ascent to its descent, which is usually more than its em.
struct FontMetrics {
  // How much of a text's size the face's em is: what shaping measures in ems is scaled by this to
  // match the glyphs rasterized here. 1 when the face cannot be decoded.
  float em_share = 1.0f;
  // How far down a text the face's baseline sits, as a share of the text's size: its ascent over
  // its height. None when the face cannot be decoded, or its ascent and descent give no height.
  std::optional<float> baseline_share;
};
FontMetrics font_metrics(const std::uint8_t* data, std::size_t size);

}  // namespace redgem
