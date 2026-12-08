// What the CPU still reads of a scene's picture once its file's bytes are gone: the picture read
// back from its texture, the same where it is solid as the picture decoded from the file.
#include <doctest/doctest.h>
#include <raylib.h>

#include <string>
#include <vector>

#include "core/image_header.hpp"
#include "core/safe_path.hpp"
#include "render/blade_columns.hpp"
#include "render/texture_loading.hpp"
#include "render/texture_readback.hpp"
#include "render_system/render_stage.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr int kWidth = 16;
constexpr int kHeight = 8;
constexpr int kTallBlade = 3;   // a column solid from top to bottom
constexpr int kShortBlade = 9;  // a column solid from kShortTop down
constexpr int kShortTop = 4;
constexpr int kTopRow = 1;     // in the KTX2 fixture's solid top half
constexpr int kBottomRow = 6;  // in its see-through bottom half
constexpr unsigned char kSolid = 255;
constexpr unsigned char kClear = 0;
constexpr unsigned char kMostlyClear = 32;
constexpr unsigned char kMostlySolid = 223;
constexpr ::Color kGreen{40, 160, 60, kSolid};
constexpr ::Color kSeeThrough{0, 0, 0, kClear};

bool blade_texel(int x, int y) { return x == kTallBlade || (x == kShortBlade && y >= kShortTop); }

// A grass card: two green blades, see-through elsewhere, as a PNG file's bytes.
ImageData grass_card() {
  Image image = GenImageColor(kWidth, kHeight, kSeeThrough);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      if (blade_texel(x, y)) ImageDrawPixel(&image, x, y, kGreen);
    }
  }
  int count = 0;
  unsigned char* bytes = ExportImageToMemory(image, ".png", &count);
  ImageData data{{bytes, bytes + count}, ".png"};
  MemFree(bytes);
  UnloadImage(image);
  return data;
}

std::vector<render_math::BladeColumn> columns_of(Image picture) {
  ImageFormat(&picture, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  return render_math::blade_columns(static_cast<const std::uint8_t*>(picture.data), picture.width, picture.height);
}

bool same_columns(const std::vector<render_math::BladeColumn>& a, const std::vector<render_math::BladeColumn>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].u != b[i].u || a[i].v_tip != b[i].v_tip || a[i].v_root != b[i].v_root) return false;
  }
  return true;
}

}  // namespace

TEST_CASE("a picture read back from its texture shows where its blades are, as its file does") {
  RenderStage stage;  // (the window and its card)
  const ImageData card = grass_card();
  const Texture2D texture = render_detail::load_scene_texture(card, PictureUse::Color);
  Image from_file = render_detail::decode_picture(card.encoded);
  Image from_card = render_detail::picture_from_card(texture);
  REQUIRE(IsImageValid(from_card));
  CHECK(from_card.width == kWidth);
  CHECK(from_card.height == kHeight);
  CHECK(GetImageColor(from_card, kTallBlade, 0).a == kSolid);
  CHECK(GetImageColor(from_card, kShortBlade, 0).a == kClear);  // (rows top first)
  CHECK(GetImageColor(from_card, kShortBlade, kHeight - 1).a == kSolid);
  const auto expected = columns_of(from_file);
  CHECK(expected.size() == 2);
  CHECK(same_columns(columns_of(from_card), expected));
  UnloadImage(from_file);
  UnloadImage(from_card);
  UnloadTexture(texture);
}

TEST_CASE("a picture the card keeps compressed reads back too") {
  RenderStage stage;
  const auto bytes = read_file_up_to(test::fixture("images/uastc_alpha.ktx2"), kMaxEncodedImageBytes);
  REQUIRE(bytes.has_value());
  const Texture2D texture = render_detail::load_scene_texture(ImageData{*bytes, ".ktx2"}, PictureUse::Color);
  Image from_card = render_detail::picture_from_card(texture);
  REQUIRE(IsImageValid(from_card));
  CHECK(from_card.width == texture.width);
  CHECK(GetImageColor(from_card, 0, kTopRow).a > kMostlySolid);
  CHECK(GetImageColor(from_card, 0, kBottomRow).a < kMostlyClear);
  UnloadImage(from_card);
  UnloadTexture(texture);
}

TEST_CASE("no texture reads back as no picture") {
  RenderStage stage;
  Image nothing = render_detail::picture_from_card(Texture2D{});
  CHECK_FALSE(IsImageValid(nothing));
}
