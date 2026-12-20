#include "render/font_chain.hpp"

#include <SheenBidi/SheenBidi.h>

#include <sstream>
#include <string_view>

#include "render/text_shaping.hpp"

namespace redgem {
namespace {

constexpr int kFirstPrintable = 0x20;  // below it are control characters, drawn by no face
constexpr char kLineBreak = '\n';
constexpr int kZeroWidthNonJoiner = 0x200c;  // keeps Arabic letters from joining
constexpr int kZeroWidthJoiner = 0x200d;     // joins emoji into one picture (a family)
constexpr int kTextPresentation = 0xfe0e;    // asks for the letter, not the emoji, before it
constexpr int kEmojiPresentation = 0xfe0f;   // asks for the emoji before it
constexpr int kFirstSkinTone = 0x1f3fb;      // emoji modifiers, which tint the emoji before them
constexpr int kLastSkinTone = 0x1f3ff;

// The first face with the letter; the last one (the built-in face in a layout) when none has it.
std::size_t first_face_with(int codepoint, std::size_t faces, const HasGlyph& has_glyph) {
  for (std::size_t face = 0; face < faces; ++face) {
    if (has_glyph(face, codepoint)) return face;
  }
  return faces == 0 ? 0 : faces - 1;
}
bool is_control(int codepoint) { return codepoint < kFirstPrintable; }
bool is_mark(int codepoint) {
  return SBGeneralCategoryIsMark(SBCodepointGetGeneralCategory(static_cast<SBCodepoint>(codepoint)));
}
bool in_range(int codepoint, int first, int last) { return codepoint >= first && codepoint <= last; }

// Cuts a text into the pieces one face shapes at a time, remembering the letter before within
// each piece of one direction, so what belongs to it stays with it.
struct Itemizer {
  Itemizer(std::size_t faces_, const HasGlyph& has_glyph_) : faces(faces_), has_glyph(has_glyph_) {}
  std::size_t faces;
  const HasGlyph& has_glyph;
  std::vector<TextRun> runs;

  void add_visual(const VisualRun& visual) {
    right_to_left_ = visual.right_to_left;
    have_previous_ = false;
    if (is_line_break(visual.text)) {
      runs.push_back({0, 0, false, visual.text});
      return;
    }
    const auto* bytes = reinterpret_cast<const SBUInt8*>(visual.text.data());
    SBUInteger index = 0;
    while (index < visual.text.size()) {
      const SBUInteger start = index;
      const int codepoint = static_cast<int>(SBCodepointDecodeNextFromUTF8(bytes, visual.text.size(), &index));
      add_letter(codepoint, std::string_view(visual.text.data() + start, index - start));
    }
  }

 private:
  bool stays_with_previous(int codepoint) const {
    return have_previous_ && (attaches_to_letter(codepoint) || is_control(codepoint));
  }
  std::size_t face_for(int codepoint) const {
    if (stays_with_previous(codepoint)) return previous_face_;
    if (is_control(codepoint)) return 0;
    return first_face_with(codepoint, faces, has_glyph);
  }
  std::uint32_t script_for(int codepoint) const {
    const std::uint32_t script = script_of(codepoint);
    if (have_previous_ && (script_is_common(script) || attaches_to_letter(codepoint))) return previous_script_;
    return script;
  }
  // Whether the letter goes on the piece before it: same face and way, and the same script, or
  // a piece of letters of no script yet (digits, spaces, brackets), which take this one's.
  bool joins(const TextRun& run, std::size_t face, std::uint32_t script) const {
    return run.face == face && run.right_to_left == right_to_left_ && !is_line_break(run.text) &&
           (run.script == script || script_is_common(run.script));
  }
  void add_letter(int codepoint, std::string_view bytes) {
    const std::size_t face = face_for(codepoint);
    const std::uint32_t script = script_for(codepoint);
    if (!runs.empty() && joins(runs.back(), face, script)) {
      if (script_is_common(runs.back().script)) runs.back().script = script;
      runs.back().text.append(bytes);
    } else {
      runs.push_back({face, script, right_to_left_, std::string(bytes)});
    }
    previous_face_ = face;
    previous_script_ = script;
    have_previous_ = true;
  }

  bool right_to_left_ = false;
  bool have_previous_ = false;
  std::size_t previous_face_ = 0;
  std::uint32_t previous_script_ = 0;
};

}  // namespace

bool is_line_break(const std::string& piece) { return piece.size() == 1 && piece.front() == kLineBreak; }

bool attaches_to_letter(int codepoint) {
  return is_mark(codepoint) || codepoint == kZeroWidthNonJoiner || codepoint == kZeroWidthJoiner ||
         codepoint == kTextPresentation || codepoint == kEmojiPresentation ||
         in_range(codepoint, kFirstSkinTone, kLastSkinTone);
}

std::vector<std::string> font_chain_names(const std::string& chain) {
  std::vector<std::string> names;
  std::istringstream parts(chain);
  for (std::string name; std::getline(parts, name, kFontChainSeparator);) names.push_back(name);
  return names;
}

std::string font_chain(const std::vector<std::string>& names) {
  std::string chain;
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (i > 0) chain += kFontChainSeparator;
    chain += names[i];
  }
  return chain;
}

std::vector<TextRun> text_runs(const std::vector<VisualRun>& visual, std::size_t faces, const HasGlyph& has_glyph) {
  Itemizer itemizer(faces, has_glyph);
  for (const VisualRun& run : visual) itemizer.add_visual(run);
  return itemizer.runs;
}

}  // namespace redgem
