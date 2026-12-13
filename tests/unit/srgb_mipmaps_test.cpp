#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

#include "render/srgb_mipmaps.hpp"
#include "scene/color_space.hpp"
#include "scene/scene_desc.hpp"

using namespace redgem;
using namespace redgem::render_detail;

namespace {

constexpr std::uint8_t kBlack = 0;
constexpr std::uint8_t kWhite = 255;
constexpr std::uint8_t kOpaque = 255;
constexpr std::uint8_t kClear = 0;
constexpr std::uint8_t kHalfLight = 188;  // sRGB of linear 0.5: what black and white average to
constexpr std::uint8_t kHalfAlpha = 128;  // alpha averages as it is
constexpr int kSide = 2;
constexpr int kOddWidth = 5;
constexpr int kOddHeight = 3;
constexpr std::size_t kOddChainTexels = 5 * 3 + 2 * 1 + 1 * 1;  // 5x3, then 2x1, then 1x1
constexpr int kOddChainLevels = 3;
constexpr float kMiddleShown = 0.5f;
constexpr float kMiddleLinear = 0.21404f;  // the sRGB curve's value there
constexpr float kNearBlack = 0.02f;        // on the curve's straight part
constexpr float kStraightSlope = 12.92f;
constexpr double kClose = 0.0001;
constexpr int kLevels = 255;
constexpr int kBaseColor = 0;
constexpr int kGlow = 1;
constexpr int kReflectionTint = 2;
constexpr int kNormals = 3;
constexpr std::size_t kPictures = 4;

}  // namespace

TEST_CASE("black and white texels shrink to the grey they show from afar, not a darker one") {
  const std::vector<std::uint8_t> checks = {kBlack, kBlack, kBlack, kWhite, kWhite, kWhite,
                                            kWhite, kWhite, kWhite, kBlack, kBlack, kBlack};
  const MipChain chain = srgb_mip_chain(checks.data(), kSide, kSide, kRgbChannels);
  REQUIRE(chain.levels == 2);
  REQUIRE(chain.bytes.size() == checks.size() + kRgbChannels);
  for (int channel = 0; channel < kRgbChannels; ++channel) CHECK(chain.bytes[checks.size() + channel] == kHalfLight);
}

TEST_CASE("alpha shrinks as it is, and the picture itself is kept as it was") {
  const std::vector<std::uint8_t> half = {kWhite, kWhite, kWhite, kOpaque, kWhite, kWhite, kWhite, kClear,
                                          kWhite, kWhite, kWhite, kOpaque, kWhite, kWhite, kWhite, kClear};
  const MipChain chain = srgb_mip_chain(half.data(), kSide, kSide, kRgbaChannels);
  REQUIRE(chain.levels == 2);
  CHECK(std::vector<std::uint8_t>(chain.bytes.begin(), chain.bytes.begin() + half.size()) == half);
  CHECK(chain.bytes[half.size()] == kWhite);
  CHECK(chain.bytes[half.size() + kRgbChannels] == kHalfAlpha);
}

TEST_CASE("a chain halves each side down to one texel, odd sides rounding down") {
  const std::vector<std::uint8_t> grey(static_cast<std::size_t>(kOddWidth) * kOddHeight * kRgbChannels, kHalfLight);
  const MipChain chain = srgb_mip_chain(grey.data(), kOddWidth, kOddHeight, kRgbChannels);
  CHECK(chain.levels == kOddChainLevels);
  CHECK(chain.bytes.size() == kOddChainTexels * kRgbChannels);
  for (const std::uint8_t value : chain.bytes) CHECK(value == kHalfLight);  // an even grey stays the same
  CHECK(srgb_chain_bytes(kOddWidth, kOddHeight, kRgbChannels) == chain.bytes.size());
}

TEST_CASE("the sRGB curve is the standard one, straight near black, and comes back to where it started") {
  CHECK(linear_from_srgb(kMiddleShown) == doctest::Approx(kMiddleLinear).epsilon(kClose));
  CHECK(linear_from_srgb(kNearBlack) == doctest::Approx(kNearBlack / kStraightSlope));
  for (int level = 0; level <= kLevels; ++level) {
    const float shown = static_cast<float>(level) / static_cast<float>(kLevels);
    CHECK(srgb_from_linear(linear_from_srgb(shown)) == doctest::Approx(shown).epsilon(kClose));
  }
}

TEST_CASE("base color, glow and reflection tint pictures are colors; the others are numbers") {
  MaterialDesc material;
  material.base_color_image = kBaseColor;
  material.emissive_image = kGlow;
  material.specular.color_image = kReflectionTint;
  material.normal_image = kNormals;
  const std::vector<MaterialDesc> materials = {material};
  const std::vector<PictureUse> uses = picture_uses(materials, kPictures);
  for (const int color : {kBaseColor, kGlow, kReflectionTint}) {
    CHECK(uses[static_cast<std::size_t>(color)] == PictureUse::Color);
    CHECK(picture_use(materials, color) == PictureUse::Color);
  }
  CHECK(uses[kNormals] == PictureUse::Data);
  CHECK(picture_use(materials, kNormals) == PictureUse::Data);
}

TEST_CASE("a gray picture shrinks in linear light too, and its alpha as it is") {
  const std::vector<std::uint8_t> gray = {kBlack, kWhite, kWhite, kBlack};
  const MipChain plain = srgb_mip_chain(gray.data(), kSide, kSide, kGrayChannels);
  REQUIRE(plain.levels == 2);
  CHECK(plain.bytes[gray.size()] == kHalfLight);
  const std::vector<std::uint8_t> with_alpha = {kBlack, kOpaque, kWhite, kClear, kWhite, kOpaque, kBlack, kClear};
  const MipChain chain = srgb_mip_chain(with_alpha.data(), kSide, kSide, kGrayAlphaChannels);
  REQUIRE(chain.bytes.size() == with_alpha.size() + kGrayAlphaChannels);
  CHECK(chain.bytes[with_alpha.size()] == kHalfLight);
  CHECK(chain.bytes[with_alpha.size() + 1] == kHalfAlpha);
}

TEST_CASE("an array's levels hold every layer at each size, each made in linear light") {
  constexpr int kLayers = 2;
  constexpr std::size_t kLayerBytes = static_cast<std::size_t>(kSide) * kSide * kRgbaChannels;
  std::vector<std::uint8_t> pixels(kLayerBytes * kLayers, kOpaque);
  for (std::size_t at = 0; at < kLayerBytes; at += kRgbaChannels * 2)
    pixels[at] = pixels[at + 1] = pixels[at + 2] = kBlack;
  const auto levels = srgb_array_levels(pixels.data(), kSide, kLayers);
  REQUIRE(levels.size() == 2);
  CHECK(levels[0] == pixels);
  REQUIRE(levels[1].size() == static_cast<std::size_t>(kRgbaChannels) * kLayers);
  CHECK(levels[1][0] == kHalfLight);               // the checked layer: grey, as it shows from afar
  CHECK(levels[1][kRgbaChannels] == kWhite);       // the white one stays white
  CHECK(levels[1][kRgbaChannels - 1] == kOpaque);  // alpha as it is
}

namespace {

constexpr std::uint8_t kLeafGreen = 160;  // a leaf's green, cut out of a black surround

// A 2 by 2 RGBA picture: a green leaf in its left column, black and clear round it in its right.
std::vector<std::uint8_t> leaf_on_black() {
  return {kBlack, kLeafGreen, kBlack, kOpaque, kBlack, kBlack, kBlack, kClear,
          kBlack, kLeafGreen, kBlack, kOpaque, kBlack, kBlack, kBlack, kClear};
}

}  // namespace

TEST_CASE("a cut-out's smaller copies keep its color, leaving out what lies round it") {
  const std::vector<std::uint8_t> leaf = leaf_on_black();
  const MipChain plain = srgb_mip_chain(leaf.data(), kSide, kSide, kRgbaChannels);
  const MipChain covered = srgb_mip_chain(leaf.data(), kSide, kSide, kRgbaChannels, MipColors::ByCover);
  CHECK(plain.bytes[leaf.size() + 1] < kLeafGreen);  // averaged plainly, the black darkens it
  CHECK(covered.bytes[leaf.size() + 1] == kLeafGreen);
  CHECK(covered.bytes[leaf.size() + kRgbaChannels - 1] == kHalfAlpha);  // its cover as it was
}

TEST_CASE("a cut-out's texels round what it covers take its color at every level, their alpha kept") {
  const std::vector<std::uint8_t> leaf = leaf_on_black();
  const MipChain covered = srgb_mip_chain(leaf.data(), kSide, kSide, kRgbaChannels, MipColors::ByCover);
  constexpr std::size_t kClearTexel = 1;  // (leaf_on_black's second texel: black, clear)
  const std::size_t at = kClearTexel * kRgbaChannels;
  CHECK(covered.bytes[at + 1] == kLeafGreen);  // a filter across the edge no longer mixes in the black
  CHECK(covered.bytes[at + kRgbaChannels - 1] == kClear);
  const MipChain plain = srgb_mip_chain(leaf.data(), kSide, kSide, kRgbaChannels);
  CHECK(plain.bytes[at + 1] == kBlack);  // a plain picture is kept as it was
}

TEST_CASE("a cut-out block with nothing in it shrinks plainly") {
  const std::vector<std::uint8_t> clear = {kBlack, kBlack, kBlack, kClear, kWhite, kWhite, kWhite, kClear,
                                           kWhite, kWhite, kWhite, kClear, kBlack, kBlack, kBlack, kClear};
  const MipChain chain = srgb_mip_chain(clear.data(), kSide, kSide, kRgbaChannels, MipColors::ByCover);
  CHECK(chain.bytes[clear.size()] == kHalfLight);
  CHECK(chain.bytes[clear.size() + kRgbaChannels - 1] == kClear);
}

TEST_CASE("a picture without alpha shrinks plainly even when asked to weigh its colors by it") {
  const std::vector<std::uint8_t> checks = {kBlack, kBlack, kBlack, kWhite, kWhite, kWhite,
                                            kWhite, kWhite, kWhite, kBlack, kBlack, kBlack};
  const MipChain chain = srgb_mip_chain(checks.data(), kSide, kSide, kRgbChannels, MipColors::ByCover);
  CHECK(chain.bytes[checks.size()] == kHalfLight);
}

TEST_CASE("the base color of a material cut out by its alpha is read as a cut-out's colors") {
  MaterialDesc leaves;
  leaves.alpha_mode = AlphaMode::Mask;
  leaves.base_color_image = kBaseColor;
  leaves.emissive_image = kGlow;
  leaves.normal_image = kNormals;
  MaterialDesc bark;  // opaque, reading the leaves' picture as numbers
  bark.normal_image = kBaseColor;
  const std::vector<MaterialDesc> materials = {bark, leaves, bark};
  const std::vector<PictureUse> uses = picture_uses(materials, kPictures);
  CHECK(uses[kBaseColor] == PictureUse::CutOutColor);
  CHECK(picture_use(materials, kBaseColor) == PictureUse::CutOutColor);
  CHECK(uses[kGlow] == PictureUse::Color);  // a glow is not cut out
  CHECK(uses[kNormals] == PictureUse::Data);
  CHECK(picture_use(materials, kNormals) == PictureUse::Data);
}

TEST_CASE("a cut-out's picture another material draws whole is read as plain colors") {
  MaterialDesc leaves;
  leaves.alpha_mode = AlphaMode::Mask;
  leaves.base_color_image = kBaseColor;
  MaterialDesc bark;  // opaque: its far colors are the whole picture's
  bark.base_color_image = kBaseColor;
  for (const std::vector<MaterialDesc>& materials :
       {std::vector<MaterialDesc>{leaves, bark}, std::vector<MaterialDesc>{bark, leaves}}) {
    CHECK(picture_uses(materials, kPictures)[kBaseColor] == PictureUse::Color);
    CHECK(picture_use(materials, kBaseColor) == PictureUse::Color);
  }
}
