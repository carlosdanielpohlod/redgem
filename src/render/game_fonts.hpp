#pragma once

#include <raylib.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "render/text_shaping.hpp"

namespace redgem {

struct TextRun;

// One glyph of a laid-out piece: where in its face's atlas it is, and where and how large it is
// drawn, from the piece's top-left corner, in the text's pixels. Both hold the clear margin around
// the glyph in its atlas, so its soft edges are drawn whole.
struct PlacedGlyph {
  Rectangle source{};
  Vector2 at{};
  Vector2 size{};
};

// A piece of a text drawn with one face, where it starts from the text's top-left corner, and how
// wide it is. A line break is a piece with no texture and no glyphs.
struct FontPiece {
  const Texture2D* texture = nullptr;
  std::string text;
  Vector2 at{};
  float width = 0.0f;
  std::vector<PlacedGlyph> glyphs;
};

// How wide laid-out text is: its widest line.
float laid_out_width(const std::vector<FontPiece>& pieces);

// Glyphs requested by UI text, with bounded font files and atlases. GPU resources outlive queued text.
// Each face has an atlas for each of a few raster sizes: a text is drawn from the smallest one at
// least as tall as it is (the largest, above all of them), so it is not stretched to its size.
class GameFonts {
 public:
  ~GameFonts() { clear(); }
  GameFonts() = default;
  GameFonts(const GameFonts&) = delete;
  GameFonts& operator=(const GameFonts&) = delete;
  static constexpr int kDefaultPixels = 72;  // the raster size of a face asked for at no size
  // The face `name` (empty: the built-in one) with every glyph of `text` shaped in it, made for
  // text `pixels` tall.
  const Font& get(const std::string& name, const std::string& text, int pixels = kDefaultPixels);
  // The raster size a text `pixels` tall is drawn from.
  static int raster_pixels(int pixels);
  // The text laid out with a font chain (render/font_chain.hpp), `size` pixels tall: ordered by
  // direction (render/bidi_text.hpp), each piece shaped by the first face that has its letters
  // (render/text_shaping.hpp) and lined up on the first usable face's baseline, with `spacing`
  // extra pixels between letters where the script allows it.
  std::vector<FontPiece> layout(const std::string& chain, const std::string& text, float size, float spacing);
  // Whether a face has a glyph for a letter and room for it (the built-in face for an empty name).
  bool covers(const std::string& name, int codepoint, int pixels = kDefaultPixels);
  void set_directory(const std::filesystem::path& directory);
  void clear();

 private:
  struct File {
    std::vector<std::uint8_t> bytes;      // the built-in face's too, copied from where it is embedded
    std::vector<int> coverage;            // the letters the file has, in increasing order
    float em_share = 1.0f;                // how much of a text's size its em is (FontMetrics)
    std::optional<float> baseline_share;  // how far down a text its baseline sits (FontMetrics)
    bool failed = false;
    // Shapes with the bytes above, which it reads where they lie: let go before them.
    std::unique_ptr<ShapingFace> shaping;
  };
  struct Face {
    const File* file = nullptr;
    int pixels = kDefaultPixels;
    std::set<std::uint32_t> glyphs;         // the glyphs its atlas holds, by index in the face
    std::map<std::uint32_t, int> in_atlas;  // a glyph's place in the atlas font's glyphs
    Font font{};
    bool owned = false;
    bool failed = false;
    bool full = false;
  };
  // A run of a layout, shaped, before its face's atlas is made to hold its glyphs.
  struct ShapedRun {
    const TextRun* run = nullptr;
    std::vector<ShapedGlyph> glyphs;
  };
  using FaceKey = std::pair<std::string, int>;  // a face's name, and the raster size of its atlas
  Face& face(const std::string& name, int pixels);
  Face& add_face(const std::string& name, int pixels);
  File& file(const std::string& name);
  bool no_room_for_file(const std::string& name) const;
  Face* nearest_atlas(const std::string& name, int pixels);
  Face& kept_atlas(const std::string& name, int pixels);
  void read_file(File& file, const std::string& name) const;
  static void read_coverage(File& file);
  static bool has_room_for(const Face& face, int codepoint);
  static bool can_draw(const Face& face, int codepoint);
  static std::string drawable_text(const TextRun& run, const Face& face);
  std::vector<ShapedRun> shape_runs(const std::vector<TextRun>& runs, const std::vector<Face*>& faces);
  void hold_glyphs(const std::vector<ShapedRun>& shaped, const std::vector<Face*>& faces);
  FontPiece piece_of(const ShapedRun& shaped, Face& face, float size, float spacing, float baseline_shift);
  static void place_glyphs(FontPiece& piece, const ShapedRun& shaped, Face& face, float size, float between,
                           float baseline_shift);
  std::vector<FontPiece> pieces_of(const std::vector<ShapedRun>& shaped, const std::vector<Face*>& faces, float size,
                                   float spacing);
  // The baseline a chain lines up on, as a share of a text's size: its first usable face's.
  static std::optional<float> chain_baseline(const std::vector<Face*>& faces);
  // How far down a face's glyphs move, in a text `size` pixels tall, to line its baseline up
  // with the chain's; none when either baseline could not be read.
  static float baseline_shift(const Face& face, std::optional<float> baseline, float size);
  // Where a glyph is in its face's atlas; the face's '?' when the glyph has no room there.
  static std::optional<int> atlas_place(const Face& face, std::uint32_t glyph);
  // A shaped glyph placed at the pen, in a text `size` pixels tall, moved down by
  // `baseline_shift` so its face's baseline lines up with the chain's; none when it draws
  // nothing (a space, or a face that could not be decoded).
  static std::optional<PlacedGlyph> placed_glyph(const Face& face, const ShapedGlyph& glyph, float pen, float size,
                                                 float baseline_shift);
  static PlacedGlyph with_margin(const PlacedGlyph& glyph, float margin, float scale);
  static void index_atlas(Face& face);
  const Font& fallback(const std::string& name, const std::string& text, int pixels);
  bool add_glyph(Face& face, std::uint32_t glyph);
  bool add_shaped(Face& face, const std::vector<ShapedGlyph>& glyphs);
  void ensure_atlas(Face& face);
  void rebuild(Face& face);
  void release_face(Face& face);
  std::filesystem::path directory_;
  std::map<std::string, File> files_;
  std::map<FaceKey, Face> faces_;
  bool full_ = false;
};

}  // namespace redgem
