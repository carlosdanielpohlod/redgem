#include "render/texture_readback.hpp"

#include <rlgl.h>

namespace redgem::render_detail {
namespace {

constexpr unsigned char kFull = 255;
constexpr ::Color kSeeThrough{0, 0, 0, 0};
constexpr ::Color kUntinted{kFull, kFull, kFull, kFull};

// The texture drawn over the whole target as it is: its alpha written, not blended over the blank.
void draw_unblended(const RenderTexture2D& target, Texture2D texture) {
  BeginTextureMode(target);
  ClearBackground(kSeeThrough);
  rlSetBlendFactors(RL_ONE, RL_ZERO, RL_FUNC_ADD);
  BeginBlendMode(BLEND_CUSTOM);
  DrawTexture(texture, 0, 0, kUntinted);
  EndBlendMode();
  EndTextureMode();
}

}  // namespace

Image picture_from_card(Texture2D texture) {
  if (texture.id == 0) return Image{};
  const RenderTexture2D target = LoadRenderTexture(texture.width, texture.height);
  Image picture{};
  if (IsRenderTextureValid(target)) {
    draw_unblended(target, texture);
    picture = LoadImageFromTexture(target.texture);
  }
  UnloadRenderTexture(target);
  if (IsImageValid(picture)) ImageFlipVertical(&picture);  // (a target's rows start at the bottom)
  return picture;
}

}  // namespace redgem::render_detail
