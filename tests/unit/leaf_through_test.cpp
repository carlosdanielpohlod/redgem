// How much light a leaf lets through on average by its translucency map (render/leaf_through.hpp).
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "render/leaf_through.hpp"

using redgem::render_math::kMostLeafSamples;
using redgem::render_math::mean_leaf_through;
using redgem::render_math::RgbaPicture;

namespace {

constexpr int kRed = 0;
constexpr int kAlpha = 3;
constexpr std::uint8_t kFull = 255;
constexpr std::uint8_t kHalf = 128;
constexpr float kCutoff = 0.5f;
constexpr float kByte = 255.0f;

// A picture of `width` x `height` texels, each `texel` (RGBA).
std::vector<std::uint8_t> filled(int width, int height, std::vector<std::uint8_t> texel) {
  std::vector<std::uint8_t> bytes;
  for (int i = 0; i < width * height; ++i) bytes.insert(bytes.end(), texel.begin(), texel.end());
  return bytes;
}

void set_texel(std::vector<std::uint8_t>& bytes, int width, int x, int y, std::vector<std::uint8_t> texel) {
  const std::size_t at = (static_cast<std::size_t>(y) * width + x) * texel.size();
  for (std::size_t c = 0; c < texel.size(); ++c) bytes[at + c] = texel[c];
}

}  // namespace

TEST_CASE("without a translucency map a leaf lets all of its light through") {
  CHECK(mean_leaf_through({}, kRed, {}, kCutoff) == 1.0f);
}

TEST_CASE("a translucency map's mean is its channel's, over all of it without a color picture") {
  constexpr int kSide = 4;
  std::vector<std::uint8_t> map = filled(kSide, kSide, {0, 0, 0, kFull});
  for (int y = 0; y < kSide; ++y) set_texel(map, kSide, 0, y, {kFull, 0, 0, 0});  // a bright column, no alpha
  const RgbaPicture picture{map.data(), kSide, kSide};
  CHECK(mean_leaf_through(picture, kRed, {}, kCutoff) == doctest::Approx(0.25f));
  CHECK(mean_leaf_through(picture, kAlpha, {}, kCutoff) == doctest::Approx(0.75f));
}

TEST_CASE("a translucency map's mean counts the leaves only, not what is cut away round them") {
  constexpr int kSide = 4;
  constexpr int kColorSide = 2;  // (another size: read at the same places)
  const std::vector<std::uint8_t> map = filled(kSide, kSide, {kHalf, 0, 0, kFull});
  std::vector<std::uint8_t> leaf_map = map;
  for (int y = 0; y < kSide; ++y) {
    for (int x = kSide / 2; x < kSide; ++x) set_texel(leaf_map, kSide, x, y, {0, 0, 0, kFull});  // black off the leaf
  }
  std::vector<std::uint8_t> color = filled(kColorSide, kColorSide, {0, kFull, 0, kFull});
  for (int y = 0; y < kColorSide; ++y) set_texel(color, kColorSide, 1, y, {0, 0, 0, 0});  // the right half cut away
  const float mean =
      mean_leaf_through({leaf_map.data(), kSide, kSide}, kRed, {color.data(), kColorSide, kColorSide}, kCutoff);
  CHECK(mean == doctest::Approx(kHalf / kByte));
  const std::vector<std::uint8_t> clear = filled(kColorSide, kColorSide, {0, 0, 0, 0});  // covers nothing
  const float all =
      mean_leaf_through({leaf_map.data(), kSide, kSide}, kRed, {clear.data(), kColorSide, kColorSide}, kCutoff);
  CHECK(all == doctest::Approx(kHalf / kByte / 2.0f));
}

TEST_CASE("a big translucency map is read on a grid, its mean the same") {
  constexpr int kBig = kMostLeafSamples * 4;
  std::vector<std::uint8_t> map = filled(kBig, kBig, {kFull, 0, 0, kFull});
  for (int y = 0; y < kBig; ++y) {
    for (int x = 0; x < kBig / 2; ++x) set_texel(map, kBig, x, y, {0, 0, 0, kFull});
  }
  CHECK(mean_leaf_through({map.data(), kBig, kBig}, kRed, {}, kCutoff) == doctest::Approx(0.5f));
}
