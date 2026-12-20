#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace redgem {

// One glyph of shaped text, in the order it is drawn (left to right on screen). Advances and
// offsets are in ems (font_em_share says how much of a text's size an em is): a glyph is drawn at
// the pen plus its offset (y up), and the pen then moves by its advance. The cluster is the byte
// offset in the shaped text of the letters the glyph stands for.
struct ShapedGlyph {
  std::uint32_t glyph = 0;  // the glyph's index in its face
  float x_advance = 0.0f;
  float y_advance = 0.0f;
  float x_offset = 0.0f;
  float y_offset = 0.0f;
  std::size_t cluster = 0;
};

// The script a letter belongs to, as its ISO 15924 tag packed in four bytes ("Latn", "Arab",
// "Deva"): what a run of text is shaped as. Letters of no script in particular (digits, spaces,
// punctuation) and marks that take the script of their letter report a common script.
std::uint32_t script_of(int codepoint);
bool script_is_common(std::uint32_t script);
// Whether extra space between letters may be put inside a run of this script. In scripts whose
// letters join or combine (Arabic, the Indic scripts, Thai and their kin) it would pull the
// letters apart, so their runs are drawn as shaped, with no added space.
bool script_takes_letter_spacing(std::uint32_t script);

// A font face ready to shape text with, by the OpenType rules the face itself carries (HarfBuzz):
// Arabic letters join, Indic conjuncts form and their vowels move to where they are drawn,
// ligatures and kerning apply. The face's bytes are read where they lie and have to outlive this.
class ShapingFace {
 public:
  ShapingFace(const std::uint8_t* data, std::size_t size);
  ~ShapingFace();
  ShapingFace(const ShapingFace&) = delete;
  ShapingFace& operator=(const ShapingFace&) = delete;
  // Whether the bytes were a face that can shape (a TrueType or OpenType font).
  bool usable() const;
  // The glyph a letter has in this face on its own, 0 when it has none.
  std::uint32_t glyph_for(int codepoint) const;
  // The text shaped as one run going the given way, in the given script (a common script lets
  // the shaper tell from the text). Glyphs come back in the order they are drawn.
  std::vector<ShapedGlyph> shape(const std::string& text, bool right_to_left, std::uint32_t script) const;

 private:
  struct Impl;
  static std::unique_ptr<Impl> make_impl(const std::uint8_t* data, std::size_t size);
  std::unique_ptr<Impl> impl_;
};

}  // namespace redgem
