#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "render/coverage_mips.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {
constexpr int kChannels = 4;
constexpr int kAlpha = 3;
constexpr int kSide = 64;
// Leaves as noise: mostly faint alpha, a fifth of it over the cutoff (alpha = u^3 for u even in 0..1).
constexpr std::uint32_t kNoiseMultiplier = 1664525U;
constexpr std::uint32_t kNoiseIncrement = 1013904223U;
constexpr std::uint32_t kNoiseSteps = 1U << 16U;
constexpr int kLeafPower = 3;
constexpr double kLeafShare = 0.2;
constexpr float kCutoff = 0.5f;
constexpr int kAveraged = 4;          // texels a smaller copy averages
constexpr int kSmallestCounted = 16;  // a level this wide has texels enough to count a share in
constexpr double kShareTolerance = 0.05;
constexpr std::uint8_t kGreen = 200;
constexpr double kOpaque = 255.0;

struct Chain {
  std::vector<std::uint8_t> texels;
  int levels = 0;
};

std::size_t level_texels(int side) { return static_cast<std::size_t>(side) * static_cast<std::size_t>(side); }

std::vector<std::uint8_t> leaves() {
  std::vector<std::uint8_t> level(level_texels(kSide) * kChannels, 0);
  std::uint32_t noise = 1;
  for (std::size_t texel = 0; texel < level_texels(kSide); ++texel) {
    noise = noise * kNoiseMultiplier + kNoiseIncrement;
    const double even = static_cast<double>((noise >> 16U) % kNoiseSteps) / kNoiseSteps;
    double alpha = 1.0;
    for (int power = 0; power < kLeafPower; ++power) alpha *= even;
    level[texel * kChannels + 1] = kGreen;
    level[texel * kChannels + kAlpha] = static_cast<std::uint8_t>(alpha * kOpaque);
  }
  return level;
}

// The level after `level` (`side` wide), each texel the mean of four, as a box filter makes it.
std::vector<std::uint8_t> halved(const std::vector<std::uint8_t>& level, int side) {
  const int half = side / 2;
  std::vector<std::uint8_t> smaller(level_texels(half) * kChannels);
  for (int y = 0; y < half; ++y)
    for (int x = 0; x < half; ++x)
      for (int channel = 0; channel < kChannels; ++channel) {
        int sum = 0;
        for (int dy = 0; dy < 2; ++dy)
          for (int dx = 0; dx < 2; ++dx) sum += level[((2 * y + dy) * side + 2 * x + dx) * kChannels + channel];
        smaller[(y * half + x) * kChannels + channel] = static_cast<std::uint8_t>(sum / kAveraged);
      }
  return smaller;
}

Chain chain_of(std::vector<std::uint8_t> level) {
  Chain chain;
  for (int side = kSide; side >= 1; side /= 2) {
    chain.texels.insert(chain.texels.end(), level.begin(), level.end());
    ++chain.levels;
    if (side > 1) level = halved(level, side);
  }
  return chain;
}

// The share passing the cutoff of each level at least kSmallestCounted wide.
std::vector<double> shares(const Chain& chain) {
  std::vector<double> found;
  std::size_t offset = 0;
  for (int side = kSide; side >= kSmallestCounted; side /= 2) {
    found.push_back(share_passing(chain.texels.data() + offset, level_texels(side), kCutoff));
    offset += level_texels(side) * kChannels;
  }
  return found;
}

MaterialDesc material(AlphaMode mode, int image, float cutoff) {
  MaterialDesc made;
  made.alpha_mode = mode;
  made.base_color_image = image;
  made.alpha_cutoff = cutoff;
  return made;
}
}  // namespace

TEST_CASE("leaves thin out to nothing in the smaller copies a box filter makes") {
  const std::vector<double> found = shares(chain_of(leaves()));
  CHECK(found.front() == doctest::Approx(kLeafShare).epsilon(kShareTolerance * 2));
  CHECK(found.back() < kLeafShare * kShareTolerance);
}

TEST_CASE("a cut-out's smaller copies keep the share of it that passes its cutoff") {
  Chain chain = chain_of(leaves());
  keep_alpha_coverage(chain.texels.data(), kSide, kSide, chain.levels, kCutoff);
  const std::vector<double> found = shares(chain);
  for (const double share : found) CHECK(share == doctest::Approx(found.front()).epsilon(kShareTolerance));
}

TEST_CASE("keeping the coverage changes only alpha, and dims nothing") {
  const Chain before = chain_of(leaves());
  Chain after = before;
  keep_alpha_coverage(after.texels.data(), kSide, kSide, after.levels, kCutoff);
  for (std::size_t value = 0; value < before.texels.size(); ++value) {
    if (value % kChannels == kAlpha)
      CHECK(after.texels[value] >= before.texels[value]);
    else
      CHECK(after.texels[value] == before.texels[value]);
  }
}

TEST_CASE("a picture is a cut-out's when a Mask material takes it for base color, at the lowest cutoff") {
  const std::vector<MaterialDesc> materials{material(AlphaMode::Mask, 0, 0.6f), material(AlphaMode::Mask, 0, 0.3f),
                                            material(AlphaMode::Blend, 1, 0.1f), material(AlphaMode::Opaque, 2, 0.1f)};
  CHECK(cutoff_of_picture(materials, 0) == doctest::Approx(0.3f));
  CHECK_FALSE(cutoff_of_picture(materials, 1).has_value());
  CHECK_FALSE(cutoff_of_picture(materials, 2).has_value());
  CHECK_FALSE(cutoff_of_picture(materials, 3).has_value());
}

TEST_CASE("a picture a see-through material also shows keeps the usual copies; an opaque one's does not matter") {
  const std::vector<MaterialDesc> materials{
      material(AlphaMode::Mask, 0, kCutoff), material(AlphaMode::Blend, 0, kCutoff),
      material(AlphaMode::Mask, 1, kCutoff), material(AlphaMode::Opaque, 1, kCutoff)};
  CHECK_FALSE(cutoff_of_picture(materials, 0).has_value());
  CHECK(cutoff_of_picture(materials, 1) == doctest::Approx(kCutoff));
}

TEST_CASE("the smallest copy, a single texel, still passes the cutoff") {
  Chain chain = chain_of(leaves());
  keep_alpha_coverage(chain.texels.data(), kSide, kSide, chain.levels, kCutoff);
  const std::uint8_t last_alpha = chain.texels[chain.texels.size() - kChannels + kAlpha];
  CHECK(static_cast<double>(last_alpha) / kOpaque >= kCutoff);
}
