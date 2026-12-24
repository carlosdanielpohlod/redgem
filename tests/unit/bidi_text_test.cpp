#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render/bidi_text.hpp"

using namespace redgem;

namespace {
constexpr const char* kShalom = "שלום";       // Hebrew, as typed (logical order)
constexpr const char* kShalomDrawn = "םולש";  // the same letters, left to right on screen
constexpr const char* kArabicMarked = "بَت";   // beh with a fatha above it, then teh
constexpr const char* kArabicDrawn = "تبَ";    // teh, then beh still carrying its fatha

std::string repeated(const std::string& piece, std::size_t times) {
  std::string text;
  for (std::size_t i = 0; i < times; ++i) text += piece;
  return text;
}
}  // namespace

TEST_CASE("left-to-right text is drawn as written") {
  CHECK(visual_order("Score: 120 (best)") == "Score: 120 (best)");
  CHECK(visual_order("Żółć € Ω") == "Żółć € Ω");
  CHECK(visual_order("").empty());
}

TEST_CASE("a right-to-left word is drawn reversed") { CHECK(visual_order(kShalom) == kShalomDrawn); }

TEST_CASE("a right-to-left word inside a left-to-right line is reversed in place") {
  CHECK(visual_order(std::string("abc ") + kShalom + " def") == std::string("abc ") + kShalomDrawn + " def");
}

TEST_CASE("a right-to-left line keeps its Latin words and numbers readable, in right-to-left order") {
  CHECK(visual_order(std::string(kShalom) + " 123") == std::string("123 ") + kShalomDrawn);
  // (Digits after a Latin word belong to it: "abc 123" stays together, left to right.)
  CHECK(visual_order(std::string(kShalom) + " abc 123") == std::string("abc 123 ") + kShalomDrawn);
}

TEST_CASE("brackets in right-to-left text are mirrored") {
  CHECK(visual_order(std::string("(") + kShalom + ")") == std::string("(") + kShalomDrawn + ")");
}

TEST_CASE("marks stay on the letter they belong to") { CHECK(visual_order(kArabicMarked) == kArabicDrawn); }

TEST_CASE("emoji joined into one picture stay whole inside right-to-left text") {
  constexpr const char* kFamily = "👨‍👩";  // man, zero width joiner, woman
  CHECK(visual_order(std::string(kShalom) + " " + kFamily) == std::string(kFamily) + " " + kShalomDrawn);
}

TEST_CASE("each line takes its own direction and keeps its line break") {
  const std::string text = std::string(kShalom) + "\nabc " + kShalom;
  CHECK(visual_order(text) == std::string(kShalomDrawn) + "\nabc " + kShalomDrawn);
  CHECK(visual_order(std::string(kShalom) + "\n\n") == std::string(kShalomDrawn) + "\n\n");
}

TEST_CASE("a right-to-left text over 64 KB is ordered, line by line") {
  constexpr std::size_t kLongRepeats = 10000;  // 13 bytes a line: 130 KB in all
  const std::string text = repeated(std::string(kShalom) + " 123\n", kLongRepeats);
  CHECK(visual_order(text) == repeated(std::string("123 ") + kShalomDrawn + "\n", kLongRepeats));
}

TEST_CASE("one right-to-left paragraph over 64 KB is ordered whole, not in pieces") {
  constexpr std::size_t kLongRepeats = 10000;  // 8 bytes a word: an 80 KB paragraph
  const std::string text = repeated(kShalom, kLongRepeats) + " abc 123";
  // The Latin words belong at the left of the whole paragraph, however long it is.
  CHECK(visual_order(text) == "abc 123 " + repeated(kShalomDrawn, kLongRepeats));
}

TEST_CASE("a mixed text over 64 KB keeps each line's direction, in its runs too") {
  constexpr std::size_t kLongRepeats = 10000;  // 17 bytes a line: 170 KB in all
  const std::string text = repeated(std::string("abc ") + kShalom + " def\n", kLongRepeats);
  CHECK(visual_order(text) == repeated(std::string("abc ") + kShalomDrawn + " def\n", kLongRepeats));
  const std::vector<VisualRun> runs = visual_runs(text);
  constexpr std::size_t kRunsPerLine = 4;  // "abc ", the Hebrew word, " def", the line break
  REQUIRE(runs.size() == kRunsPerLine * kLongRepeats);
  CHECK(runs[1].text == kShalom);
  CHECK(runs[1].right_to_left);
  CHECK(runs[runs.size() - 3].text == kShalom);
  CHECK(runs[runs.size() - 3].right_to_left);
}

TEST_CASE("runs are in drawing order, their letters as written for shaping") {
  const std::vector<VisualRun> runs = visual_runs(std::string("abc ") + kShalom + " def");
  REQUIRE(runs.size() == 3);
  CHECK(runs[0].text == "abc ");
  CHECK_FALSE(runs[0].right_to_left);
  CHECK(runs[1].text == kShalom);  // not reversed: shaping orders its glyphs
  CHECK(runs[1].right_to_left);
  CHECK(runs[2].text == " def");
  CHECK_FALSE(runs[2].right_to_left);
}

TEST_CASE("a right-to-left line is one run, its brackets mirrored for shaping to place") {
  const std::vector<VisualRun> runs = visual_runs(std::string("(") + kShalom + ")");
  REQUIRE(runs.size() == 1);
  // Mirrored as written: shaping right to left draws the last letter first, so the brackets
  // land as "(" on the left and ")" on the right.
  CHECK(runs[0].text == std::string(")") + kShalom + "(");
  CHECK(runs[0].right_to_left);
}

TEST_CASE("runs keep line breaks as pieces of their own") {
  const std::vector<VisualRun> runs = visual_runs(std::string("abc\n") + kShalom + "\n\ndef");
  REQUIRE(runs.size() == 6);
  CHECK(runs[0].text == "abc");
  CHECK(runs[1].text == "\n");
  CHECK(runs[2].text == kShalom);
  CHECK(runs[2].right_to_left);
  CHECK(runs[3].text == "\n");
  CHECK(runs[4].text == "\n");
  CHECK(runs[5].text == "def");
}

TEST_CASE("plain and empty texts run left to right") {
  CHECK(visual_runs("").empty());
  const std::vector<VisualRun> runs = visual_runs("Score: 120\nbest");
  REQUIRE(runs.size() == 3);
  CHECK(runs[0].text == "Score: 120");
  CHECK(runs[1].text == "\n");
  CHECK(runs[2].text == "best");
  for (const VisualRun& run : runs) CHECK_FALSE(run.right_to_left);
}
