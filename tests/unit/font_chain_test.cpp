#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render/font_chain.hpp"

using namespace redgem;

namespace {
constexpr std::size_t kLatin = 0;
constexpr std::size_t kCjk = 1;
constexpr std::size_t kEmoji = 2;
constexpr std::size_t kChainFaces = 3;
constexpr int kLatinEnd = 0x250;  // Basic Latin up to Latin Extended-B
constexpr int kCjkFirst = 0x4e00;
constexpr int kCjkLast = 0x9fff;
constexpr int kEmojiFirst = 0x1f300;
constexpr int kEmojiLast = 0x1faff;
constexpr int kBeh = 0x628;    // Arabic beh
constexpr int kFatha = 0x64e;  // the vowel sign over it

bool in_range(int codepoint, int first, int last) { return codepoint >= first && codepoint <= last; }
// A Latin face, a CJK face and an emoji face, each with only its own letters.
bool covers(std::size_t face, int codepoint) {
  if (face == kLatin) return codepoint < kLatinEnd;
  if (face == kCjk) return in_range(codepoint, kCjkFirst, kCjkLast);
  return in_range(codepoint, kEmojiFirst, kEmojiLast);
}
bool everything(std::size_t, int) { return true; }
std::vector<TextRun> runs_of(const std::string& text) { return text_runs(visual_runs(text), kChainFaces, covers); }
// A run as expected, by the face and way it is drawn (its script is checked on its own).
TextRun run(std::size_t face, const std::string& text, bool right_to_left = false) {
  return {face, 0, right_to_left, text};
}
bool same_run(const TextRun& run, const TextRun& expected) {
  return run.face == expected.face && run.text == expected.text && run.right_to_left == expected.right_to_left;
}
bool same(const std::vector<TextRun>& runs, const std::vector<TextRun>& expected) {
  if (runs.size() != expected.size()) return false;
  for (std::size_t i = 0; i < runs.size(); ++i) {
    if (!same_run(runs[i], expected[i])) return false;
  }
  return true;
}
}  // namespace

TEST_CASE("a font chain is held as one name and read back face by face") {
  const std::vector<std::string> names{"latin", "cjk", "emoji"};
  CHECK(font_chain(names) == "latin:cjk:emoji");
  CHECK(font_chain_names("latin:cjk:emoji") == names);
  CHECK(font_chain_names("latin") == std::vector<std::string>{"latin"});
  CHECK(font_chain_names("").empty());
}

TEST_CASE("each letter is drawn with the first face of the chain that has it") {
  CHECK(same(runs_of("Hi 日本😀!"), {run(kLatin, "Hi "), run(kCjk, "日本"), run(kEmoji, "😀"), run(kLatin, "!")}));
  CHECK(same(runs_of("日本語"), {run(kCjk, "日本語")}));
}

TEST_CASE("a letter no face has goes to the last face, which shows its fallback glyph") {
  CHECK(same(runs_of("aΩb"), {run(kLatin, "a"), run(kEmoji, "Ω"), run(kLatin, "b")}));
  CHECK(same(runs_of("😀Ω"), {run(kEmoji, "😀Ω")}));
}

TEST_CASE("earlier faces win when several have a letter, and a script change still cuts the text") {
  const auto runs = text_runs(visual_runs("A日😀"), kChainFaces, everything);
  CHECK(same(runs, {run(kLatin, "A"), run(kLatin, "日😀")}));
  CHECK(runs.front().script != runs.back().script);
}

TEST_CASE("line breaks are pieces of their own and other control characters stay with their letter") {
  CHECK(same(runs_of("日\n本"), {run(kCjk, "日"), run(kLatin, "\n"), run(kCjk, "本")}));
  CHECK(same(runs_of("日\t本"), {run(kCjk, "日\t本")}));
  CHECK(is_line_break("\n"));
  CHECK_FALSE(is_line_break("a\n"));
}

TEST_CASE("a single face draws the whole text, cut where its script changes") {
  const auto runs = text_runs(visual_runs("Hi 日本"), 1, covers);
  CHECK(same(runs, {run(kLatin, "Hi "), run(kLatin, "日本")}));
}

TEST_CASE("a mark is shaped with its letter, by its letter's face") {
  // One face has the letter, another the mark over it: they still shape together.
  const auto split = [](std::size_t face, int codepoint) {
    return (face == kLatin && codepoint == kBeh) || (face == kCjk && codepoint == kFatha);
  };
  const auto runs = text_runs(visual_runs("بَ"), kChainFaces, split);
  CHECK(same(runs, {run(kLatin, "بَ", true)}));
  CHECK(attaches_to_letter(kFatha));
  CHECK(attaches_to_letter(0x200d));   // zero width joiner
  CHECK(attaches_to_letter(0x1f3fd));  // a skin tone
  CHECK_FALSE(attaches_to_letter('a'));
}

TEST_CASE("a text is cut where its script changes, digits and spaces staying with their letters") {
  const auto runs = text_runs(visual_runs("abc 123 क def"), kChainFaces, everything);
  CHECK(same(runs, {run(kLatin, "abc 123 "), run(kLatin, "क "), run(kLatin, "def")}));
}

TEST_CASE("right-to-left pieces keep their letters as written, for shaping to order") {
  const auto runs = text_runs(visual_runs("abc שלום def"), kChainFaces, everything);
  CHECK(same(runs, {run(kLatin, "abc "), run(kLatin, "שלום", true), run(kLatin, " def")}));
}
