#pragma once

#include <string>
#include <vector>

namespace redgem {

// The text in the order its letters are drawn, left to right, by the Unicode Bidirectional
// Algorithm: a right-to-left run (Arabic, Hebrew) is reversed, its brackets mirrored, and each
// letter keeps the marks that follow it (vowel signs stay on their letter). Every line is its own
// paragraph, going the way of its first strong letter (left to right when it has none).
std::string visual_order(const std::string& text);

// A piece of a text that goes one way, in the order pieces are drawn. The letters inside a piece
// are as written (logical order), its brackets mirrored when it goes right to left: shaping a
// piece that way joins its letters and puts its glyphs in drawing order. A line break is a piece
// of its own.
struct VisualRun {
  std::string text;
  bool right_to_left = false;
};

// The text cut into pieces by direction, by the same algorithm and line by line as visual_order.
std::vector<VisualRun> visual_runs(const std::string& text);

}  // namespace redgem
