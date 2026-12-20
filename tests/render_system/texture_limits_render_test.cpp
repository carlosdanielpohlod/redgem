// System test: a game's cap on its scene textures, and their compression, on a real card.
#include <doctest/doctest.h>

#include <raylib.h>

#include <cstdint>
#include <vector>

#include "render/compressed_textures.hpp"
#include "render/texture_loading.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr int kWide = 512;
constexpr int kTall = 256;
constexpr int kCap = 128;
constexpr ::Color kGreen{40, 160, 60, 255};

// Rows of RGB8 pixels this wide are not a multiple of 4 bytes long.
constexpr int kOddWide = 101;

// A scene's picture, as a PNG of one color, `wide` by kTall, with an alpha channel or without.
ImageData green_picture(int wide = kWide, bool alpha = true) {
  Image image = GenImageColor(wide, kTall, kGreen);
  if (!alpha) ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
  int bytes = 0;
  unsigned char* png = ExportImageToMemory(image, ".png", &bytes);
  UnloadImage(image);
  ImageData picture{std::vector<std::uint8_t>(png, png + bytes), ".png"};
  MemFree(png);
  return picture;
}

// The picture as the scenes loaded under `limits` get it.
Texture2D loaded_under(const TextureLimits& limits, const ImageData& picture) {
  render_detail::set_scene_texture_limits(limits);
  const Texture2D texture = render_detail::load_scene_texture(picture, PictureUse::Color);
  render_detail::set_scene_texture_limits({});
  return texture;
}

}  // namespace

TEST_CASE("a game's cap scales its scene textures down, in proportion, as they load") {
  RenderStage stage;  // (a window, so that there is a card to load onto)
  const ImageData picture = green_picture();
  const Texture2D full = loaded_under({}, picture);
  CHECK(full.width == kWide);
  CHECK(full.height == kTall);
  const Texture2D capped = loaded_under({kCap, TextureCompression::None}, picture);
  CHECK(capped.width == kCap);
  CHECK(capped.height == kCap * kTall / kWide);
  CHECK(capped.mipmaps > 1);
  UnloadTexture(full);
  UnloadTexture(capped);
}

TEST_CASE("a game that asks for it gets its scene textures compressed by the driver, where the card can") {
  RenderStage stage;
  // The picture is opaque, alpha channel or not, so it takes the smaller BC1.
  const Texture2D texture = loaded_under({kUncappedTextureSize, TextureCompression::Driver}, green_picture());
  CHECK(texture.id != 0);
  CHECK(texture.mipmaps > 1);
  if (render_detail::gpu_texture_support().bc) CHECK(texture.format == PIXELFORMAT_COMPRESSED_DXT1_RGB);
  UnloadTexture(texture);
}

TEST_CASE("a picture with alpha in it is compressed with its alpha, by the driver or automatically") {
  RenderStage stage;
  constexpr ::Color kSeeThroughGreen{40, 160, 60, 128};
  Image image = GenImageColor(kWide, kTall, kSeeThroughGreen);
  int bytes = 0;
  unsigned char* png = ExportImageToMemory(image, ".png", &bytes);
  UnloadImage(image);
  const ImageData picture{std::vector<std::uint8_t>(png, png + bytes), ".png"};
  MemFree(png);
  for (const TextureCompression compression : {TextureCompression::Driver, TextureCompression::Auto}) {
    const Texture2D texture = loaded_under({kUncappedTextureSize, compression}, picture);
    CHECK(texture.id != 0);
    CHECK(texture.mipmaps > 1);
    if (render_detail::gpu_texture_support().bc) CHECK(texture.format == PIXELFORMAT_COMPRESSED_DXT5_RGBA);
    UnloadTexture(texture);
  }
}

TEST_CASE("a game that asks for automatic compression gets it where the card takes BC or ETC2") {
  RenderStage stage;
  const Texture2D texture = loaded_under({kUncappedTextureSize, TextureCompression::Auto}, green_picture());
  CHECK(texture.id != 0);
  CHECK(texture.mipmaps > 1);
  const GpuTextureSupport& support = render_detail::gpu_texture_support();
  if (support.bc) CHECK(texture.format == PIXELFORMAT_COMPRESSED_DXT1_RGB);
  if (!support.bc && support.etc2) CHECK(texture.format == PIXELFORMAT_COMPRESSED_ETC2_RGB);
  UnloadTexture(texture);
}

TEST_CASE("a picture with no alpha channel is compressed by the driver to BC1, whatever its width") {
  RenderStage stage;
  const Texture2D texture =
      loaded_under({kUncappedTextureSize, TextureCompression::Driver}, green_picture(kOddWide, false));
  CHECK(texture.id != 0);
  CHECK(texture.width == kOddWide);
  if (render_detail::gpu_texture_support().bc) CHECK(texture.format == PIXELFORMAT_COMPRESSED_DXT1_RGB);
  UnloadTexture(texture);
}
