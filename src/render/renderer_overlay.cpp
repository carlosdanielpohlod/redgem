// What is drawn flat over the picture: the game's texts, rectangles and images, and a touch
// screen's controls.

#include "render/renderer_impl.hpp"

#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace redgem {
namespace {

using render_math::to_raylib;

// On-screen touch controls: white, see-through, more solid under a finger.
constexpr unsigned char kTouchShade = config::kMaxColorByte;
constexpr unsigned char kTouchBaseAlpha = 28;
constexpr unsigned char kTouchRestingAlpha = 70;
constexpr unsigned char kTouchPressedAlpha = 150;
constexpr float kUiLetterSpacing = 0.0f;  // extra space between letters, as a share of the text size
constexpr int kUiCornerSegments = 8;      // straight pieces each rounded corner is drawn with

Rectangle box_of(const HudItem& item) {
  return {static_cast<float>(item.x), static_cast<float>(item.y), static_cast<float>(item.width),
          static_cast<float>(item.height)};
}

void draw_hud_rect(const HudItem& item) {
  const Rectangle box = box_of(item);
  const float roundness = render_math::corner_roundness(item.radius, box.width, box.height);
  if (roundness > render_math::kSquareCorners) {
    DrawRectangleRounded(box, roundness, kUiCornerSegments, to_raylib(item.color));
  } else {
    DrawRectangleRec(box, to_raylib(item.color));
  }
}

// A gradient from its top color to its bottom one.
void draw_hud_gradient(const HudItem& item) {
  DrawRectangleGradientV(item.x, item.y, item.width, item.height, to_raylib(item.color), to_raylib(item.bottom));
}

// The part of a picture an item draws: the whole of it unless the item names one.
Rectangle part_of(const HudItem& item, const Texture2D& picture) {
  const PicturePart& part = item.part;
  if (part.width > 0.0f && part.height > 0.0f) return {part.x, part.y, part.width, part.height};
  return {0.0f, 0.0f, static_cast<float>(picture.width), static_cast<float>(picture.height)};
}

// A side of an image drawn at its own size, in pixels at the interface's scale: never less than one.
int scaled_side(int side, float scale) {
  return std::max(1, static_cast<int>(std::lround(static_cast<float>(side) * scale)));
}

bool is_clip(HudItem::Kind kind) { return kind == HudItem::Kind::Clip || kind == HudItem::Kind::Unclip; }

// Cuts what follows to the item's box (Clip), or stops cutting it (Unclip); returns whether it is cut.
bool clip_hud(const HudItem& item) {
  if (item.kind == HudItem::Kind::Unclip) {
    EndScissorMode();
    return false;
  }
  BeginScissorMode(item.x, item.y, item.width, item.height);
  return true;
}

// Blends what is drawn over the picture by its opacity, and leaves the picture itself opaque: blended
// as the colors are, a half-seen panel would make it see-through where the panel lies.
void begin_drawing_over_picture() {
  rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD,
                            RL_FUNC_ADD);
  BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}

unsigned char control_alpha(ControlCircle::Look look) {
  if (look == ControlCircle::Look::Base) return kTouchBaseAlpha;
  return look == ControlCircle::Look::Pressed ? kTouchPressedAlpha : kTouchRestingAlpha;
}

}  // namespace

// A text in its font chain: each piece shaped by the face that has its letters, its glyphs drawn
// where shaping put them, from the face's atlas made nearest above its size (never stretched).
void Renderer::Impl::draw_hud_text(const HudItem& item) {
  const float size = static_cast<float>(item.size);
  const float spacing = size * kUiLetterSpacing;
  for (const FontPiece& piece : ui_fonts.layout(item.font, item.text, size, spacing)) {
    if (piece.texture == nullptr) continue;  // a line break
    const Vector2 at{static_cast<float>(item.x) + piece.at.x, static_cast<float>(item.y) + piece.at.y};
    for (const PlacedGlyph& glyph : piece.glyphs) {
      const Rectangle dest{at.x + glyph.at.x, at.y + glyph.at.y, glyph.size.x, glyph.size.y};
      DrawTexturePro(*piece.texture, glyph.source, dest, Vector2{0.0f, 0.0f}, 0.0f, to_raylib(item.color));
    }
  }
}

void Renderer::Impl::draw_hud_image(const HudItem& item) {
  const Texture2D* picture = ui_image(item.text);
  if (picture == nullptr) return;
  const Rectangle part = part_of(item, *picture);
  const render_math::Size size =
      render_math::image_size(item.width, item.height, scaled_side(static_cast<int>(part.width), item.scale),
                              scaled_side(static_cast<int>(part.height), item.scale));
  DrawTexturePro(*picture, part, {static_cast<float>(item.x), static_cast<float>(item.y), size.width, size.height},
                 {0.0f, 0.0f}, 0.0f, to_raylib(item.color));
}

void Renderer::Impl::hold_picture(const HudItem& item) {
  rlDrawRenderBatchActive();  // (what was drawn so far is in the target)
  const unsigned int drawn = rlGetActiveFramebuffer();
  const auto [width, height] = render_detail::drawn_sides();
  if (held_picture.texture.width != width || held_picture.texture.height != height) {
    if (render_detail::loaded(held_picture)) UnloadRenderTexture(held_picture);
    held_picture = LoadRenderTexture(width, height);
  }
  render_detail::copy_buffer(drawn, held_picture.id, width, height, render_detail::Buffer::Color);
  rlEnableFramebuffer(drawn);  // (drawn into again, the target it was: read and written)
  held_frame = item.kept_frame;
}

bool Renderer::Impl::keeps_picture_of(long long frame) const {
  return render_detail::loaded(held_picture) && held_frame == frame;
}

// (A target's picture is stored bottom row first: read upside down. A wipe has taken `wiped` of
// its width from the left: what is left of it is drawn where it was, the new view showing through
// where the edge has passed.)
void Renderer::Impl::draw_held_picture(const HudItem& item) {
  if (!keeps_picture_of(item.kept_frame)) return;
  const Texture2D& picture = held_picture.texture;
  const float wiped = std::clamp(item.wiped, 0.0f, 1.0f);
  const Rectangle kept{wiped * static_cast<float>(picture.width), 0.0f,
                       (1.0f - wiped) * static_cast<float>(picture.width), -static_cast<float>(picture.height)};
  const Rectangle over{static_cast<float>(item.x) + wiped * static_cast<float>(item.width), static_cast<float>(item.y),
                       (1.0f - wiped) * static_cast<float>(item.width), static_cast<float>(item.height)};
  DrawTexturePro(picture, kept, over, {0.0f, 0.0f}, 0.0f, to_raylib(item.color));
}

bool Renderer::Impl::draw_kept(const HudItem& item) {
  if (item.kind == HudItem::Kind::Hold) {
    hold_picture(item);
  } else if (item.kind == HudItem::Kind::Held) {
    draw_held_picture(item);
  } else {
    return false;
  }
  return true;
}

bool Renderer::Impl::draw_hud_item(const HudItem& item, bool clipped) {
  if (is_clip(item.kind)) return clip_hud(item);
  if (!draw_kept(item)) draw_hud_picture(item);
  return clipped;
}

void Renderer::Impl::draw_hud_picture(const HudItem& item) {
  switch (item.kind) {
    case HudItem::Kind::Text:
      draw_hud_text(item);
      break;
    case HudItem::Kind::Rect:
      draw_hud_rect(item);
      break;
    case HudItem::Kind::Gradient:
      draw_hud_gradient(item);
      break;
    default:  // an image (clips are not pictures)
      draw_hud_image(item);
      break;
  }
}

// A clip still on at the end (a script that never ended it) ends there: nothing after the HUD is cut.
void Renderer::draw_hud(const std::vector<HudItem>& hud) {
  bool clipped = false;
  begin_drawing_over_picture();
  for (const HudItem& item : hud) clipped = impl_->draw_hud_item(item, clipped);
  if (clipped) EndScissorMode();
  EndBlendMode();
}

int Renderer::text_width(const std::string& text, int size) const { return impl_->laid_text_width(text, size, ""); }

int Renderer::font_text_width(const std::string& text, int size, const std::string& font,
                              const std::filesystem::path& folder) const {
  impl_->ui_fonts.set_directory(folder);
  return impl_->laid_text_width(text, size, font);
}

int Renderer::Impl::laid_text_width(const std::string& text, int size, const std::string& font) {
  const float pixels = static_cast<float>(size);
  return static_cast<int>(std::ceil(laid_out_width(ui_fonts.layout(font, text, pixels, pixels * kUiLetterSpacing))));
}

void Renderer::draw_controls(const std::vector<ControlCircle>& controls) {
  begin_drawing_over_picture();
  for (const ControlCircle& circle : controls) {
    const ::Color fill{kTouchShade, kTouchShade, kTouchShade, control_alpha(circle.look)};
    DrawCircleV({circle.x, circle.y}, circle.radius, fill);
  }
  EndBlendMode();
}

}  // namespace redgem
