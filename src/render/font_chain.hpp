#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "render/bidi_text.hpp"

namespace redgem {

// A UI font chain held as one name: the faces' names joined by a separator no font file name may
// hold (see safe_asset_name), e.g. "latin:cjk:emoji". A letter is drawn with the first face that
// has it; the built-in face is always tried after the chain.
inline constexpr char kFontChainSeparator = ':';
inline constexpr std::size_t kMaxChainFaces = 4;  // game faces in one chain (the built-in one aside)

std::vector<std::string> font_chain_names(const std::string& chain);
std::string font_chain(const std::vector<std::string>& names);

// A piece of a text that one face shapes and draws, by its place in the chain, going one way and
// in one script. A line break is a piece of its own.
struct TextRun {
  std::size_t face = 0;
  std::uint32_t script = 0;  // render/text_shaping.hpp's script_of; a common script when it has none
  bool right_to_left = false;
  std::string text;
};
bool is_line_break(const std::string& piece);
using HasGlyph = std::function<bool(std::size_t face, int codepoint)>;

// Whether a letter belongs to the letter before it (a mark, a joiner, a variation selector, an
// emoji's skin tone): it is shaped with that letter, by that letter's face, even when another
// face of the chain has it and that one does not.
bool attaches_to_letter(int codepoint);

// The text cut where the face, the script or the direction that draws it changes: each letter
// goes to the first of `faces` faces that has it, or to the last face (the built-in one, which
// shows its "?") when none has it. Letters of no script in particular (digits, spaces,
// punctuation) and control characters stay with the letter before them.
std::vector<TextRun> text_runs(const std::vector<VisualRun>& visual, std::size_t faces, const HasGlyph& has_glyph);

}  // namespace redgem
