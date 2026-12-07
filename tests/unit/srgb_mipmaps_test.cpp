#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

#include "render/srgb_mipmaps.hpp"
#include "scene/color_space.hpp"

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
