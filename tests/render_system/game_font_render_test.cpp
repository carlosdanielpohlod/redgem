#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "render/game_fonts.hpp"
#include "render/ui_font.hpp"
#include "render_system/render_stage.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {
constexpr const char* kUnicodeText = "€ Żółć ş Ω Ж";
constexpr std::size_t kEnoughPixels = 100;
constexpr unsigned char kDark = 100;
constexpr int kFirstLineRows = 50;
constexpr float kLayoutPixels = 28.0f;  // the size laid-out texts are measured at

class FontFiles {
 public:
  const std::filesystem::path folder = redgem::test::temp_root() / "redgem-font-render";
  FontFiles() {
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const EmbeddedFile inter = embedded_ui_font();
    std::ofstream file(folder / "custom.ttf", std::ios::binary);
    file.write(reinterpret_cast<const char*>(inter.data), inter.size);
    std::ofstream(folder / "broken.ttf", std::ios::binary) << "not a font";
  }
  ~FontFiles() { std::filesystem::remove_all(folder); }
};

HudItem text_item(const std::string& text, int down, const std::string& font = "") {
  HudItem item;
  item.text = text;
  item.font = font;
  item.x = 10;
  item.y = down;
  item.size = 28;
  item.color = {0, 0, 0, 1};
  return item;
}
bool dark(::Color color) { return color.r < kDark && color.g < kDark && color.b < kDark; }
}  // namespace

TEST_CASE("game fonts add non Latin-1 glyphs on demand and retain a visible fallback") {
  RenderStage stage;
  GameFonts fonts;
  const auto initial_count = fonts.get("", "ASCII").glyphCount;
  const Font& unicode = fonts.get("", kUnicodeText);
  CHECK(unicode.glyphCount > initial_count);
  for (const char* letter : {"€", "Ż", "ş", "Ω", "Ж"}) {
    const auto pieces = fonts.layout("", letter, kLayoutPixels, 0.0f);
    REQUIRE(pieces.size() == 1);
    REQUIRE(pieces[0].glyphs.size() == 1);
    CHECK(pieces[0].glyphs[0].source.width > 0.0f);
  }
  const auto cached = unicode.texture.id;
  CHECK(fonts.get("", kUnicodeText).texture.id == cached);
  const auto fallback = fonts.layout("", "\xf4\x8f\xbf\xbf", kLayoutPixels, 0.0f);
  const auto question = fonts.layout("", "?", kLayoutPixels, 0.0f);
  REQUIRE(fallback.size() == 1);
  REQUIRE(question.size() == 1);
  REQUIRE(fallback[0].glyphs.size() == 1);
  REQUIRE(question[0].glyphs.size() == 1);
  CHECK(fallback[0].glyphs[0].source.x == question[0].glyphs[0].source.x);
}

TEST_CASE("game-provided fonts load independently and missing or unsafe names use the built-in face") {
  RenderStage stage;
  FontFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  const auto builtin = fonts.get("", "test").texture.id;
  const auto custom = fonts.get("custom", "test").texture.id;
  REQUIRE(custom != 0);
  CHECK(custom != builtin);
  CHECK(fonts.get("custom", "test").texture.id == custom);
  CHECK(fonts.get("broken", "test").texture.id == builtin);
  CHECK(fonts.get("absent", "test").texture.id == builtin);
  CHECK(fonts.get("../outside", "test").texture.id == builtin);
  fonts.set_directory(files.folder / "new_game");
  const auto next_builtin = fonts.get("", "test").texture.id;
  CHECK(fonts.get("custom", "test").texture.id == next_builtin);
}

TEST_CASE("Unicode text and a game-provided font draw into the HUD together") {
  RenderStage stage;
  FontFiles files;
  std::filesystem::create_directories(files.folder / "images");
  std::filesystem::create_directories(files.folder / "fonts");
  std::filesystem::copy_file(files.folder / "custom.ttf", files.folder / "fonts/custom.ttf");
  stage.set_images_dir(files.folder / "images");
  const auto picture =
      stage.draw_hud({text_item(kUnicodeText, 10), text_item(kUnicodeText, 60, "custom")}, "unicode_game_fonts");
  CHECK(picture.find(dark).count > kEnoughPixels);
  CHECK(picture.at(0.05f, 0.8f).r > kDark);  // untouched background remains below the text
}

TEST_CASE("queued text remains visible when a later line grows the font atlas") {
  RenderStage stage;
  const auto picture = stage.draw_hud({text_item("ASCII", 10), text_item(kUnicodeText, 60)}, "unicode_atlas_growth");
  CHECK(picture.find(dark).count > kEnoughPixels);
  const auto end = picture.pixels.begin() + picture.width * kFirstLineRows;
  CHECK(std::count_if(picture.pixels.begin(), end, dark) > kEnoughPixels);  // earlier text survived atlas release
}

TEST_CASE("font glyph growth is bounded and changing games resets the glyph budget") {
  constexpr int kFirstRequested = 0x20;
  constexpr int kPastLastRequested = 0x3000;  // more distinct glyphs than an atlas holds
  constexpr int kLargestAtlas = 2048;
  RenderStage stage;
  GameFonts fonts;
  std::string many;
  for (int i = kFirstRequested; i < kPastLastRequested; ++i) {
    int bytes = 0;
    const char* encoded = CodepointToUTF8(i, &bytes);
    many.append(encoded, static_cast<std::size_t>(bytes));
  }
  const Font& bounded = fonts.get("", many);
  CHECK(bounded.texture.id != 0);
  CHECK(bounded.glyphCount <= kLargestAtlas);
  const auto saturated = bounded.texture.id;
  CHECK(fonts.get("", "€").texture.id == saturated);
  fonts.set_directory(redgem::test::temp_root() / "redgem-next-font-game");
  const auto euro = fonts.layout("", "€", kLayoutPixels, 0.0f);
  REQUIRE(euro.size() == 1);
  REQUIRE(euro[0].glyphs.size() == 1);
  CHECK(euro[0].glyphs[0].source.width > 0.0f);
}

TEST_CASE("named font cache is bounded and refuses oversized or invalid table directories") {
  constexpr int kNamedFaces = 4;
  constexpr std::uintmax_t kOversizedBytes = 33u * 1024u * 1024u;
  RenderStage stage;
  FontFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  const auto builtin = fonts.get("", "text").texture.id;
  std::ofstream(files.folder / "large.ttf", std::ios::binary);
  std::filesystem::resize_file(files.folder / "large.ttf", kOversizedBytes);
  CHECK(fonts.get("large", "text").texture.id == builtin);
  fonts.clear();
  const std::vector<unsigned char> invalid_tables{0,   1,   0, 0, 0, 1, 0,   0,   0,   0,   0, 0, 'c', 'm',
                                                  'a', 'p', 0, 0, 0, 0, 255, 255, 255, 255, 0, 0, 0,   8};
  std::ofstream malformed(files.folder / "tables.ttf", std::ios::binary);
  malformed.write(reinterpret_cast<const char*>(invalid_tables.data()),
                  static_cast<std::streamsize>(invalid_tables.size()));
  malformed.close();
  const auto fallback = fonts.get("", "text").texture.id;
  CHECK(fonts.get("tables", "text").texture.id == fallback);
  fonts.clear();
  const auto base = fonts.get("", "text").texture.id;
  for (int i = 0; i <= kNamedFaces; ++i) {
    const std::string name = "face" + std::to_string(i);
    std::filesystem::copy_file(files.folder / "custom.ttf", files.folder / (name + ".ttf"));
    const auto selected = fonts.get(name, "text").texture.id;
    if (i < kNamedFaces)
      CHECK(selected != base);
    else
      CHECK(selected == base);
  }
}

TEST_CASE("selecting the same font from disk retains the built-in text scale") {
  constexpr float kTextPixels = 28.0f;
  constexpr float kRoundingTolerance = 0.02f;
  RenderStage stage;
  FontFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  const auto builtin = laid_out_width(fonts.layout("", "Sample", kTextPixels, 0.0f));
  const auto custom = laid_out_width(fonts.layout("custom", "Sample", kTextPixels, 0.0f));
  CHECK(custom == doctest::Approx(builtin).epsilon(kRoundingTolerance));
}

namespace {
constexpr const char* kFullBlock = "█";  // in JetBrains Mono, not in the built-in face
constexpr int kFullBlockCode = 0x2588;
constexpr const char* kTurnedE = "Ǝ";  // in the built-in face, not in JetBrains Mono
constexpr int kTurnedECode = 0x018e;
constexpr int kChainPixels = 28;  // a chain's texts are this tall: their faces' atlases are made for it
constexpr float kChainTextPixels = static_cast<float>(kChainPixels);

// The built-in face as "latin" and the editor's code face as "mono": two faces with different letters.
class ChainFiles : public FontFiles {
 public:
  ChainFiles() {
    std::filesystem::copy_file(folder / "custom.ttf", folder / "latin.ttf");
    std::filesystem::copy_file(std::filesystem::path(REDGEM_EDITOR_FONTS_DIR) / "JetBrainsMono-Regular.ttf",
                               folder / "mono.ttf");
  }
};
unsigned atlas_of(GameFonts& fonts, const std::string& name, const std::string& text) {
  return fonts.get(name, text, kChainPixels).texture.id;
}
}  // namespace

TEST_CASE("a font chain draws each letter with the first face that has it") {
  RenderStage stage;
  ChainFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  CHECK(fonts.covers("mono", kFullBlockCode));
  CHECK_FALSE(fonts.covers("latin", kFullBlockCode));
  CHECK_FALSE(fonts.covers("mono", kTurnedECode));
  const auto pieces = fonts.layout("latin:mono", std::string("A") + kFullBlock + "B", kChainTextPixels, 0.0f);
  REQUIRE(pieces.size() == 3);
  CHECK(pieces[0].texture->id == atlas_of(fonts, "latin", "A"));
  CHECK(pieces[1].texture->id == atlas_of(fonts, "mono", kFullBlock));
  REQUIRE(pieces[1].glyphs.size() == 1);
  CHECK(pieces[1].glyphs[0].source.width > 0.0f);
  CHECK(pieces[1].at.x == doctest::Approx(pieces[0].width));
  CHECK(laid_out_width(pieces) == doctest::Approx(pieces[2].at.x + pieces[2].width));
  // A letter the whole chain lacks comes from the built-in face, tried after the chain.
  const auto fallback = fonts.layout("mono", kTurnedE, kChainTextPixels, 0.0f);
  REQUIRE(fallback.size() == 1);
  CHECK(fallback[0].texture->id == atlas_of(fonts, "", kTurnedE));
  REQUIRE(fallback[0].glyphs.size() == 1);
  CHECK(fallback[0].glyphs[0].source.width > 0.0f);
}

TEST_CASE("the faces of a chain line up on the first usable face's baseline") {
  // Inter's baseline sits 1984/2478 of the way down a text, JetBrains Mono's 1020/1320: at this
  // size the mono face's glyphs move down by the difference when Inter leads the chain, and
  // Inter's move up by it when mono leads, instead of both faces starting at the top.
  constexpr float kTallText = 144.0f;
  constexpr float kBaselineMove = 4.02f;
  constexpr double kRoundedShares = 0.02;
  RenderStage stage;
  ChainFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  const auto glyph_top = [&fonts](const std::string& chain, const std::string& text) {
    const auto pieces = fonts.layout(chain, text, kTallText, 0.0f);
    CHECK(pieces.size() == 1);
    CHECK(!pieces.empty() && pieces[0].glyphs.size() == 1);
    return pieces.empty() || pieces[0].glyphs.empty() ? 0.0f : pieces[0].glyphs[0].at.y;
  };
  const float block_alone = glyph_top("mono", kFullBlock);
  CHECK(glyph_top("latin:mono", kFullBlock) - block_alone == doctest::Approx(kBaselineMove).epsilon(kRoundedShares));
  const float turned_alone = glyph_top("latin", kTurnedE);
  CHECK(glyph_top("mono:latin", kTurnedE) - turned_alone == doctest::Approx(-kBaselineMove).epsilon(kRoundedShares));
  // The leading face itself does not move, and a broken leading face leaves the next face's
  // baseline as the one the chain lines up on.
  CHECK(glyph_top("latin:mono", "A") == glyph_top("latin", "A"));
  CHECK(glyph_top("broken:mono", kFullBlock) == block_alone);
}

TEST_CASE("letters are as far apart as the face says at the size they are drawn") {
  constexpr double kRoundedToPixels = 0.06;  // the glyphs' own sizes are whole pixels of their atlas
  RenderStage stage;
  ChainFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  // A full block is as wide as the room it takes: two of them touch, with no gap nor overlap.
  const auto blocks = fonts.layout("mono", std::string(kFullBlock) + kFullBlock, kChainTextPixels, 0.0f);
  REQUIRE(blocks.size() == 1);
  REQUIRE(blocks[0].glyphs.size() == 2);
  const float apart = blocks[0].glyphs[1].at.x - blocks[0].glyphs[0].at.x;
  const PlacedGlyph& block = blocks[0].glyphs[0];
  const float margins = 2.0f * static_cast<float>(fonts.get("mono", kFullBlock, kChainPixels).glyphPadding);
  REQUIRE(margins > 0.0f);
  const float inked = block.size.x * (block.source.width - margins) / block.source.width;
  CHECK(apart == doctest::Approx(inked).epsilon(kRoundedToPixels));
  CHECK(blocks[0].width == doctest::Approx(2.0f * apart));
}

TEST_CASE("a font chain draws into the HUD and lays lines out below each other") {
  RenderStage stage;
  ChainFiles files;
  std::filesystem::create_directories(files.folder / "images");
  std::filesystem::create_directories(files.folder / "fonts");
  std::filesystem::copy_file(files.folder / "mono.ttf", files.folder / "fonts/mono.ttf");
  stage.set_images_dir(files.folder / "images");
  const std::string blocks = std::string(kFullBlock) + kFullBlock + kFullBlock;
  const auto picture = stage.draw_hud({text_item(blocks, 10, "mono:custom")}, "font_chain_blocks");
  CHECK(picture.find(dark).count > kEnoughPixels);
  GameFonts fonts;
  const auto lines = fonts.layout("", "one\ntwo", kChainTextPixels, 0.0f);
  REQUIRE(lines.size() == 3);
  CHECK(lines[1].texture == nullptr);
  CHECK(lines[2].at.x == doctest::Approx(0.0f));
  CHECK(lines[2].at.y > kChainTextPixels);
}

TEST_CASE("every face of a chain keeps its glyph cache bounded") {
  constexpr int kRequestedLetters = 4096;
  constexpr int kFirstRequested = 0x2190;  // arrows, math and box drawing: in both faces' ranges
  constexpr int kLargestAtlas = 2048;
  RenderStage stage;
  ChainFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  std::string many;
  for (int i = 0; i < kRequestedLetters; ++i) {
    int bytes = 0;
    const char* encoded = CodepointToUTF8(kFirstRequested + i, &bytes);
    many.append(encoded, static_cast<std::size_t>(bytes));
  }
  fonts.layout("latin:mono", many, kChainTextPixels, 0.0f);
  CHECK(fonts.get("latin", "", kChainPixels).glyphCount <= kLargestAtlas);
  CHECK(fonts.get("mono", "", kChainPixels).glyphCount <= kLargestAtlas);
  CHECK(atlas_of(fonts, "mono", kFullBlock) != 0);
}

TEST_CASE("a letter no face of a chain has shows the built-in question mark without growing its atlas") {
  RenderStage stage;
  ChainFiles files;
  GameFonts fonts;
  fonts.set_directory(files.folder);
  const int letters_before = fonts.get("", "A", kChainPixels).glyphCount;
  const auto pieces = fonts.layout("latin:mono", "\xf4\x8f\xbf\xbf", kChainTextPixels, 0.0f);
  REQUIRE(pieces.size() == 1);
  REQUIRE(pieces[0].texture != nullptr);  // drawn, not taken for a line break
  CHECK(fonts.get("", "A", kChainPixels).glyphCount == letters_before);
  const auto question = fonts.layout("", "?", kChainTextPixels, 0.0f);
  REQUIRE(pieces[0].glyphs.size() == 1);
  REQUIRE(question.size() == 1);
  REQUIRE(question[0].glyphs.size() == 1);
  CHECK(pieces[0].glyphs[0].source.x == question[0].glyphs[0].source.x);
}

TEST_CASE("a text is drawn from an atlas made at least as tall as it is, never stretched up to the largest") {
  constexpr int kSmallText = 20;
  constexpr int kLargeText = 100;
  constexpr int kHugeText = 300;
  RenderStage stage;
  GameFonts fonts;
  CHECK(GameFonts::raster_pixels(GameFonts::kDefaultPixels) == GameFonts::kDefaultPixels);
  CHECK(fonts.get("", "Sharp", kSmallText).baseSize == GameFonts::raster_pixels(kSmallText));
  CHECK(GameFonts::raster_pixels(kSmallText) >= kSmallText);
  CHECK(fonts.get("", "Sharp", kLargeText).baseSize >= kLargeText);
  CHECK(fonts.get("", "Sharp", kHugeText).baseSize == GameFonts::raster_pixels(kHugeText));  // the largest
  CHECK(fonts.get("", "Sharp", kSmallText).texture.id != fonts.get("", "Sharp", kLargeText).texture.id);
}
