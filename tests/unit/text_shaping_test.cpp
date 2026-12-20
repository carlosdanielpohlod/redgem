#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "render/text_shaping.hpp"

using namespace redgem;

namespace {
// The faces HarfBuzz's own archive carries for its benchmarks and subset tests: real Arabic,
// Devanagari and Latin faces, shaped here as a game's faces are.
constexpr const char* kArabicFont = REDGEM_HARFBUZZ_DIR "/perf/fonts/Amiri-Regular.ttf";
constexpr const char* kDevanagariFont = REDGEM_HARFBUZZ_DIR "/test/subset/data/fonts/NotoSansDevanagari-Regular.ttf";
constexpr const char* kLatinFont = REDGEM_HARFBUZZ_DIR "/perf/fonts/Roboto-Regular.ttf";
constexpr int kBeh = 0x628;          // Arabic beh
constexpr int kCjk = 0x4e2d;         // a Chinese letter no Latin face has
constexpr float kNoAdvance = 0.01f;  // a mark's advance, in ems, is none to speak of

struct LoadedFace {
  std::vector<std::uint8_t> bytes;
  ShapingFace face;
  explicit LoadedFace(const char* path) : bytes(read(path)), face(bytes.data(), bytes.size()) {}
  static std::vector<std::uint8_t> read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  }
};

float width_of(const std::vector<ShapedGlyph>& glyphs) {
  float width = 0.0f;
  for (const ShapedGlyph& glyph : glyphs) width += glyph.x_advance;
  return width;
}
}  // namespace

TEST_CASE("Arabic letters join into their contextual forms") {
  LoadedFace arabic(kArabicFont);
  REQUIRE(arabic.face.usable());
  // Lam-alef: Amiri draws the pair as two joined contextual forms, neither the isolated letter.
  const std::vector<ShapedGlyph> lam_alef = arabic.face.shape("لا", true, script_of(0x644));
  REQUIRE(lam_alef.size() == 2);
  CHECK(lam_alef[0].glyph != arabic.face.glyph_for(0x627));
  CHECK(lam_alef[1].glyph != arabic.face.glyph_for(0x644));
  const std::vector<ShapedGlyph> joined = arabic.face.shape("بب", true, script_of(kBeh));
  REQUIRE(joined.size() == 2);
  // Neither beh keeps its isolated form: one is final, the other initial.
  CHECK(joined[0].glyph != arabic.face.glyph_for(kBeh));
  CHECK(joined[1].glyph != arabic.face.glyph_for(kBeh));
  CHECK(joined[0].glyph != joined[1].glyph);
}

TEST_CASE("a shaped right-to-left run comes back in drawing order") {
  LoadedFace arabic(kArabicFont);
  const std::vector<ShapedGlyph> glyphs = arabic.face.shape("سلام", true, script_of(0x633));
  REQUIRE(glyphs.size() == 4);  // seen, lam, alef, meem, drawn last letter first
  CHECK(glyphs.front().cluster > glyphs.back().cluster);
  CHECK(width_of(glyphs) > 0.0f);
}

TEST_CASE("an Arabic vowel sign rides on its letter and takes no room") {
  LoadedFace arabic(kArabicFont);
  const std::vector<ShapedGlyph> glyphs = arabic.face.shape("بَ", true, script_of(kBeh));
  REQUIRE(glyphs.size() == 2);
  const ShapedGlyph& mark = glyphs.front().cluster == 0 ? glyphs.back() : glyphs.front();
  CHECK(std::abs(mark.x_advance) < kNoAdvance);
}

TEST_CASE("Indic conjuncts form and vowels move to where they are drawn") {
  LoadedFace devanagari(kDevanagariFont);
  REQUIRE(devanagari.face.usable());
  CHECK(devanagari.face.shape("क्ष", false, script_of(0x915)).size() == 1);  // ka, virama, ssa
  const std::vector<ShapedGlyph> ki = devanagari.face.shape("कि", false, script_of(0x915));
  REQUIRE(ki.size() >= 2);
  // The i vowel is written after the ka and drawn before it.
  CHECK(ki.front().cluster > ki.back().cluster);
  CHECK(devanagari.face.shape("हिन्दी", false, script_of(0x939)).size() < 6);
}

TEST_CASE("Latin ligatures and kerning come from the face") {
  LoadedFace latin(kLatinFont);
  REQUIRE(latin.face.usable());
  CHECK(latin.face.shape("fi", false, script_of('f')).size() == 1);
  CHECK(latin.face.shape("office", false, script_of('o')).size() < 6);
  const float kerned = width_of(latin.face.shape("AV", false, script_of('A')));
  const float apart =
      width_of(latin.face.shape("A", false, script_of('A'))) + width_of(latin.face.shape("V", false, script_of('V')));
  CHECK(kerned < apart);
}

TEST_CASE("a letter the face has no glyph for shapes as its fallback glyph") {
  LoadedFace latin(kLatinFont);
  CHECK(latin.face.glyph_for(kCjk) == 0);
  const std::vector<ShapedGlyph> glyphs = latin.face.shape("中", false, script_of(kCjk));
  REQUIRE(glyphs.size() == 1);
  CHECK(glyphs.front().glyph == 0);
}

TEST_CASE("bytes that are no face shape nothing") {
  const std::string garbage = "not a font at all";
  const ShapingFace face(reinterpret_cast<const std::uint8_t*>(garbage.data()), garbage.size());
  CHECK_FALSE(face.usable());
  CHECK(face.shape("abc", false, script_of('a')).empty());
  CHECK(face.glyph_for('a') == 0);
  const ShapingFace none(nullptr, 0);
  CHECK_FALSE(none.usable());
}

TEST_CASE("scripts are told apart, and joining ones take no letter spacing") {
  CHECK(script_of('a') != script_of(kBeh));
  CHECK(script_is_common(script_of('1')));
  CHECK(script_is_common(script_of(' ')));
  CHECK(script_takes_letter_spacing(script_of('a')));
  CHECK(script_takes_letter_spacing(script_of(kCjk)));
  CHECK_FALSE(script_takes_letter_spacing(script_of(kBeh)));
  CHECK_FALSE(script_takes_letter_spacing(script_of(0x915)));  // Devanagari ka
}
