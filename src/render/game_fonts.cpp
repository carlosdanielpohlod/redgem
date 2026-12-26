#include "render/game_fonts.hpp"

#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <set>
#include <utility>

#include "core/log.hpp"
#include "core/safe_path.hpp"
#include "render/bidi_text.hpp"
#include "render/font_chain.hpp"
#include "render/font_rasterizer.hpp"
#include "render/ui_font.hpp"

namespace redgem {
namespace {

// The raster sizes a face's atlases are made at, each half as tall again as the last: a text is
// drawn from the smallest at least as tall as it is, never shrunk by more than that. (Past the
// largest, it is stretched: an atlas any taller would not fit every graphics card's textures.)
constexpr int kRasterSizes[] = {16, 24, 36, 54, GameFonts::kDefaultPixels, 108, 144};
constexpr int kFirstLetter = 32;
constexpr int kLastInitialLetter = 255;
constexpr int kFallbackLetter = 63;  // '?', shown for a letter no face of the chain has
constexpr std::uint32_t kNotdefGlyph = 0;
constexpr std::size_t kMaxFontFaces = 5;     // built-in face and four game fonts (each at any raster size)
constexpr std::size_t kMaxFontAtlases = 16;  // past it, a face is drawn from the nearest atlas it has
constexpr std::size_t kMaxFontGlyphs = 2048;
constexpr std::size_t kMaxFontBytes = 32u * 1024u * 1024u;
constexpr const char* kFontExtensions[] = {"", ".ttf", ".otf"};
constexpr float kLineGap = 2.0f;  // the space between the lines of one text

std::vector<std::uint8_t> read_font(const std::filesystem::path& folder, const std::string& name) {
  const auto file = find_asset_file(folder, name, kFontExtensions);
  if (!file) return {};
  auto bytes = read_file_up_to(*file, kMaxFontBytes);
  if (!bytes) return {};
  return std::move(*bytes);
}
bool owns_font(const Font& font) { return font.glyphs != nullptr && font.glyphs != GetFontDefault().glyphs; }
bool usable_font(const Font& font) { return IsFontValid(font) && owns_font(font); }
void prepare_atlas(Font& font) {
  GenTextureMipmaps(&font.texture);
  SetTextureFilter(font.texture, TEXTURE_FILTER_TRILINEAR);
}
bool has_letter(const std::vector<int>& coverage, int codepoint) {
  return std::binary_search(coverage.begin(), coverage.end(), codepoint);
}

// Whether a raster size suits text `pixels` tall better than the best one found yet (any does,
// before there is one): one at least as tall beats one shorter (which would stretch its letters);
// then the nearer.
bool nearer(int raster, const int* best, int pixels) {
  if (best == nullptr) return true;
  const bool tall_enough = raster >= pixels;
  if (tall_enough != (*best >= pixels)) return tall_enough;
  return std::abs(raster - pixels) < std::abs(*best - pixels);
}

// A chain's faces by name: at most kMaxChainFaces game faces, then the built-in one.
std::vector<std::string> chain_faces(const std::string& chain) {
  std::vector<std::string> names = font_chain_names(chain);
  if (names.size() > kMaxChainFaces) names.resize(kMaxChainFaces);
  names.emplace_back();
  return names;
}
void place_pieces(std::vector<FontPiece>& pieces, float size, float spacing) {
  Vector2 pen{};
  for (FontPiece& piece : pieces) {
    piece.at = pen;
    if (is_line_break(piece.text)) {
      pen = {0.0f, pen.y + size + kLineGap};
      continue;
    }
    pen.x += piece.width + spacing;
  }
}

}  // namespace

bool GameFonts::has_room_for(const Face& face, int codepoint) {
  const ShapingFace* shaping = face.file->shaping.get();
  if (shaping == nullptr || !shaping->usable()) return false;
  return face.glyphs.count(shaping->glyph_for(codepoint)) != 0 || face.glyphs.size() < kMaxFontGlyphs;
}
// Whether a face has a letter and can still add its glyph to its atlas: a face that could not be
// decoded has none (its letters go to the next face of a chain).
bool GameFonts::can_draw(const Face& face, int codepoint) {
  return !face.failed && has_letter(face.file->coverage, codepoint) && has_room_for(face, codepoint);
}

float laid_out_width(const std::vector<FontPiece>& pieces) {
  float width = 0.0f;
  for (const FontPiece& piece : pieces) {
    if (!is_line_break(piece.text)) width = std::max(width, piece.at.x + piece.width);
  }
  return width;
}

void GameFonts::read_coverage(File& file) {
  file.coverage = font_coverage(file.bytes.data(), file.bytes.size());
  const FontMetrics metrics = font_metrics(file.bytes.data(), file.bytes.size());
  file.em_share = metrics.em_share;
  file.baseline_share = metrics.baseline_share;
}

int GameFonts::raster_pixels(int pixels) {
  for (const int size : kRasterSizes) {
    if (size >= pixels) return size;
  }
  return std::end(kRasterSizes)[-1];
}
void GameFonts::read_file(File& file, const std::string& name) const {
  if (name.empty()) {
    const EmbeddedFile embedded = embedded_ui_font();
    file.bytes.assign(embedded.data, embedded.data + embedded.size);
    return;
  }
  file.bytes = read_font(directory_, name);
  file.failed = file.bytes.empty();
  if (file.failed) log::warning("font '" + printable(name) + "' is missing or unreadable; using the built-in font");
}
GameFonts::File& GameFonts::file(const std::string& name) {
  const auto found = files_.find(name);
  if (found != files_.end()) return found->second;
  File& added = files_[name];
  read_file(added, name);
  if (!added.failed) {
    read_coverage(added);
    added.shaping = std::make_unique<ShapingFace>(added.bytes.data(), added.bytes.size());
    added.failed = added.coverage.empty() || !added.shaping->usable();
    if (added.failed && !name.empty())
      log::warning("font '" + printable(name) + "' could not be decoded; using the built-in font");
  }
  return added;
}
GameFonts::Face& GameFonts::add_face(const std::string& name, int pixels) {
  Face& added = faces_[{name, pixels}];
  added.file = &file(name);
  added.pixels = pixels;
  added.failed = added.file->failed;
  added.glyphs.insert(kNotdefGlyph);
  if (added.file->shaping != nullptr) {
    for (int code = kFirstLetter; code <= kLastInitialLetter; ++code) {
      const std::uint32_t glyph = added.file->shaping->glyph_for(code);
      if (glyph != kNotdefGlyph) added.glyphs.insert(glyph);
    }
  }
  return added;
}
bool GameFonts::no_room_for_file(const std::string& name) const {
  return files_.count(name) == 0 && files_.size() >= kMaxFontFaces;
}
// The atlas of the face `name` whose raster size is nearest `pixels`; null when it has none.
GameFonts::Face* GameFonts::nearest_atlas(const std::string& name, int pixels) {
  Face* nearest = nullptr;
  for (auto& [key, kept] : faces_) {
    if (key.first != name) continue;
    if (nearer(key.second, nearest ? &nearest->pixels : nullptr, pixels)) nearest = &kept;
  }
  return nearest;
}
// With every atlas taken: the face's own that suits the size best, or the built-in face's (a new
// one only when the built-in face has none at all).
GameFonts::Face& GameFonts::kept_atlas(const std::string& name, int pixels) {
  Face* kept = nearest_atlas(name, pixels);
  if (kept == nullptr) kept = nearest_atlas("", pixels);
  return kept ? *kept : add_face("", pixels);
}
GameFonts::Face& GameFonts::face(const std::string& name, int pixels) {
  if (files_.empty()) file("");  // the built-in face is always the first kept
  const auto found = faces_.find({name, pixels});
  if (found != faces_.end()) return found->second;
  if (no_room_for_file(name)) {
    if (!full_) log::warning("UI font cache is full; using the built-in font");
    full_ = true;
    return face("", pixels);
  }
  return faces_.size() >= kMaxFontAtlases ? kept_atlas(name, pixels) : add_face(name, pixels);
}
bool GameFonts::add_glyph(Face& face, std::uint32_t glyph) {
  if (face.glyphs.count(glyph) != 0) return false;
  if (face.glyphs.size() >= kMaxFontGlyphs) {
    if (!face.full) log::warning("UI font glyph limit reached; unsupported letters use the font's fallback");
    face.full = true;
    return false;
  }
  return face.glyphs.insert(glyph).second;
}
bool GameFonts::add_shaped(Face& face, const std::vector<ShapedGlyph>& glyphs) {
  bool changed = false;
  for (const ShapedGlyph& glyph : glyphs) changed = add_glyph(face, glyph.glyph) || changed;
  return changed;
}
void GameFonts::release_face(Face& face) {
  if (face.owned) {
    rlDrawRenderBatchActive();  // earlier HUD text may still refer to this atlas
    UnloadFont(face.font);
  }
  face.font = {};
  face.owned = false;
  face.in_atlas.clear();
}
void GameFonts::rebuild(Face& face) {
  Font font = rasterize_game_font(face.file->bytes, face.glyphs, face.pixels);
  if (usable_font(font)) prepare_atlas(font);
  release_face(face);
  face.font = font;
  face.owned = owns_font(font);
  face.failed = !usable_font(font);
  if (face.failed) {
    release_face(face);
    face.font = GetFontDefault();
    return;
  }
  index_atlas(face);
}
void GameFonts::index_atlas(Face& face) {
  for (int i = 0; i < face.font.glyphCount; ++i) {
    if (face.font.glyphs[i].value >= 0) face.in_atlas[static_cast<std::uint32_t>(face.font.glyphs[i].value)] = i;
  }
}
void GameFonts::ensure_atlas(Face& face) {
  if (!face.failed && face.font.texture.id == 0) rebuild(face);
}
const Font& GameFonts::fallback(const std::string& name, const std::string& text, int pixels) {
  return name.empty() ? face(name, raster_pixels(pixels)).font : get("", text, pixels);
}
const Font& GameFonts::get(const std::string& name, const std::string& text, int pixels) {
  Face& selected = face(name, raster_pixels(pixels));
  if (selected.failed) return fallback(name, text, pixels);
  const ShapingFace* shaping = selected.file->shaping.get();
  const bool changed = shaping != nullptr && add_shaped(selected, shaping->shape(text, false, 0));
  if (changed || selected.font.texture.id == 0) rebuild(selected);
  if (selected.failed && !name.empty()) {
    log::warning("font '" + printable(name) + "' could not be decoded; using the built-in font");
    return get("", text, pixels);
  }
  return selected.font;
}
bool GameFonts::covers(const std::string& name, int codepoint, int pixels) {
  return can_draw(face(name, raster_pixels(pixels)), codepoint);
}

// The run's letters as its face shapes them: a letter the face has no glyph for (one no face of
// the chain had, gone to the built-in face) becomes its '?'; a mark stays, to shape with its
// letter even when the face has no glyph for the mark itself.
std::string GameFonts::drawable_text(const TextRun& run, const Face& face) {
  std::string kept;
  const char* at = run.text.c_str();
  while (*at != '\0') {
    int bytes = 0;
    const int codepoint = GetCodepointNext(at, &bytes);
    if (bytes <= 0) break;
    if (has_letter(face.file->coverage, codepoint) || attaches_to_letter(codepoint) || codepoint < kFirstLetter)
      kept.append(at, static_cast<std::size_t>(bytes));
    else
      kept += '?';
    at += bytes;
  }
  return kept;
}

std::vector<GameFonts::ShapedRun> GameFonts::shape_runs(const std::vector<TextRun>& runs,
                                                        const std::vector<Face*>& faces) {
  std::vector<ShapedRun> shaped;
  shaped.reserve(runs.size());
  for (const TextRun& run : runs) {
    ShapedRun piece{&run, {}};
    Face& face = *faces[run.face];
    const ShapingFace* shaping = face.file->shaping.get();
    if (!is_line_break(run.text) && shaping != nullptr && shaping->usable())
      piece.glyphs = shaping->shape(drawable_text(run, face), run.right_to_left, run.script);
    shaped.push_back(std::move(piece));
  }
  return shaped;
}

// Every face's atlas made to hold the glyphs its pieces draw, rebuilt once for the whole text.
void GameFonts::hold_glyphs(const std::vector<ShapedRun>& shaped, const std::vector<Face*>& faces) {
  std::set<Face*> changed;
  for (const ShapedRun& piece : shaped) {
    Face& face = *faces[piece.run->face];
    if (add_shaped(face, piece.glyphs)) changed.insert(&face);
  }
  for (const ShapedRun& piece : shaped) {
    Face& face = *faces[piece.run->face];
    if (changed.count(&face) != 0)
      rebuild(face);
    else
      ensure_atlas(face);
  }
}

// A glyph drawn with the clear margin around it in its atlas: cut at its own edge, a letter drawn
// smaller than its atlas, or between two pixels, would lose the soft side of its strokes.
PlacedGlyph GameFonts::with_margin(const PlacedGlyph& glyph, float margin, float scale) {
  constexpr float kSides = 2.0f;  // a margin on each side
  const float drawn = margin * scale;
  PlacedGlyph wider = glyph;
  wider.source = {glyph.source.x - margin, glyph.source.y - margin, glyph.source.width + kSides * margin,
                  glyph.source.height + kSides * margin};
  wider.at = {glyph.at.x - drawn, glyph.at.y - drawn};
  wider.size = {glyph.size.x + kSides * drawn, glyph.size.y + kSides * drawn};
  return wider;
}

std::optional<PlacedGlyph> GameFonts::placed_glyph(const Face& face, const ShapedGlyph& glyph, float pen, float size,
                                                   float baseline_shift) {
  if (face.failed) return std::nullopt;
  const std::optional<int> place = atlas_place(face, glyph.glyph);
  if (!place.has_value()) return std::nullopt;
  const Rectangle source = face.font.recs[*place];
  if (source.width <= 0.0f || source.height <= 0.0f) return std::nullopt;
  const GlyphInfo& info = face.font.glyphs[*place];
  const float scale = size / static_cast<float>(face.pixels);
  const float em = size * face.file->em_share;
  PlacedGlyph placed;
  placed.source = source;
  placed.at = {pen + glyph.x_offset * em + static_cast<float>(info.offsetX) * scale,
               baseline_shift - glyph.y_offset * em + static_cast<float>(info.offsetY) * scale};
  placed.size = {source.width * scale, source.height * scale};
  return with_margin(placed, static_cast<float>(face.font.glyphPadding), scale);
}

void GameFonts::place_glyphs(FontPiece& piece, const ShapedRun& shaped, Face& face, float size, float between,
                             float baseline_shift) {
  float pen = 0.0f;
  bool first = true;
  for (const ShapedGlyph& glyph : shaped.glyphs) {
    if (!first) pen += between;
    first = false;
    if (const std::optional<PlacedGlyph> placed = placed_glyph(face, glyph, pen, size, baseline_shift))
      piece.glyphs.push_back(*placed);
    pen += glyph.x_advance * size * face.file->em_share;
  }
  piece.width = pen;
}

FontPiece GameFonts::piece_of(const ShapedRun& shaped, Face& face, float size, float spacing, float baseline_shift) {
  FontPiece piece;
  piece.text = shaped.run->text;
  const float between = script_takes_letter_spacing(shaped.run->script) ? spacing : 0.0f;
  place_glyphs(piece, shaped, face, size, between, baseline_shift);
  if (!face.failed && !piece.glyphs.empty()) piece.texture = &face.font.texture;
  return piece;
}

std::vector<FontPiece> GameFonts::layout(const std::string& chain, const std::string& text, float size, float spacing) {
  const int pixels = static_cast<int>(std::lround(size));
  const std::vector<std::string> names = chain_faces(chain);
  std::vector<Face*> faces;
  faces.reserve(names.size());
  for (const std::string& name : names) faces.push_back(&face(name, raster_pixels(pixels)));
  const auto has_glyph = [&faces](std::size_t index, int codepoint) { return can_draw(*faces[index], codepoint); };
  const std::vector<TextRun> runs = text_runs(visual_runs(text), names.size(), has_glyph);
  const std::vector<ShapedRun> shaped = shape_runs(runs, faces);
  hold_glyphs(shaped, faces);
  std::vector<FontPiece> pieces = pieces_of(shaped, faces, size, spacing);
  place_pieces(pieces, size, spacing);
  return pieces;
}
std::optional<float> GameFonts::chain_baseline(const std::vector<Face*>& faces) {
  for (const Face* face : faces) {
    if (!face->failed && face->file->baseline_share.has_value()) return face->file->baseline_share;
  }
  return std::nullopt;
}
std::vector<FontPiece> GameFonts::pieces_of(const std::vector<ShapedRun>& shaped, const std::vector<Face*>& faces,
                                            float size, float spacing) {
  // The faces of a chain line up on one baseline, so a text in the first usable face alone sits
  // where it always did, and a fallback face's glyphs move down (or up) by the difference
  // between the baselines. A face whose metrics could not be read keeps its own top.
  const std::optional<float> baseline = chain_baseline(faces);
  const auto shift_of = [baseline, size](const Face& face) {
    if (!baseline.has_value() || !face.file->baseline_share.has_value()) return 0.0f;
    return (*baseline - *face.file->baseline_share) * size;
  };
  std::vector<FontPiece> pieces;
  pieces.reserve(shaped.size());
  for (const ShapedRun& piece : shaped) {
    Face& face = *faces[piece.run->face];
    pieces.push_back(piece_of(piece, face, size, spacing, shift_of(face)));
  }
  return pieces;
}
void GameFonts::set_directory(const std::filesystem::path& directory) {
  if (directory == directory_) return;
  clear();
  directory_ = directory;
  full_ = false;
}
void GameFonts::clear() {
  for (auto& [key, face] : faces_) release_face(face);
  faces_.clear();
  files_.clear();
  full_ = false;
}

std::optional<int> GameFonts::atlas_place(const Face& face, std::uint32_t glyph) {
  const auto found = face.in_atlas.find(glyph);
  if (found != face.in_atlas.end()) return found->second;
  const ShapingFace* shaping = face.file->shaping.get();
  if (shaping == nullptr) return std::nullopt;
  const auto fallback = face.in_atlas.find(shaping->glyph_for(kFallbackLetter));
  if (fallback == face.in_atlas.end()) return std::nullopt;
  return fallback->second;
}

}  // namespace redgem
