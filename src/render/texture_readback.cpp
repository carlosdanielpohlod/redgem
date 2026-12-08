#include "render/texture_readback.hpp"

#include <rlgl.h>

namespace redgem::render_detail {
namespace {

constexpr unsigned char kFull = 255;
constexpr ::Color kSeeThrough{0, 0, 0, 0};
constexpr ::Color kUntinted{kFull, kFull, kFull, kFull};
constexpr int kOneLevel = 1;
constexpr int kFirstColorAttachment = 0;

// A target of the texture's size with a color picture only: nothing it is drawn with needs depth.
RenderTexture2D color_target(int width, int height) {
  RenderTexture2D target{};
  target.id = rlLoadFramebuffer();
  if (target.id == 0) return target;
  const unsigned int color = rlLoadTexture(nullptr, width, height, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, kOneLevel);
  target.texture = Texture2D{color, width, height, kOneLevel, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  if (color != 0) {
    rlFramebufferAttach(target.id, color, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, kFirstColorAttachment);
  }
  return target;
}

bool usable(const RenderTexture2D& target) { return target.texture.id != 0 && rlFramebufferComplete(target.id); }

void release(const RenderTexture2D& target) {
  if (target.texture.id != 0) rlUnloadTexture(target.texture.id);
  if (target.id != 0) rlUnloadFramebuffer(target.id);
}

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
  const RenderTexture2D target = color_target(texture.width, texture.height);
  Image picture{};
  if (usable(target)) {
    draw_unblended(target, texture);
    picture = LoadImageFromTexture(target.texture);
  }
  release(target);
  if (IsImageValid(picture)) ImageFlipVertical(&picture);  // (a target's rows start at the bottom)
  return picture;
}

}  // namespace redgem::render_detail
