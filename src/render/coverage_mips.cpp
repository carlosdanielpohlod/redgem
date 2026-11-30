#include "render/coverage_mips.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace redgem::render_math {
namespace {

constexpr int kChannels = 4;
constexpr int kAlpha = 3;
constexpr int kLevels = 256;  // the values an 8-bit alpha takes
constexpr float kOpaque = 255.0f;

using Histogram = std::array<std::size_t, kLevels>;

bool cuts_out_with(const MaterialDesc& material, std::size_t image) {
  return material.alpha_mode == AlphaMode::Mask && material.base_color_image == static_cast<int>(image);
}

bool blends_with(const MaterialDesc& material, std::size_t image) {
  return material.alpha_mode == AlphaMode::Blend && material.base_color_image == static_cast<int>(image);
}

// The lowest 8-bit alpha that passes `cutoff`.
int passing_alpha(float cutoff) { return std::clamp(static_cast<int>(std::ceil(cutoff * kOpaque)), 1, kLevels - 1); }

Histogram alpha_histogram(const std::uint8_t* rgba, std::size_t texels) {
  Histogram counts{};
  for (std::size_t texel = 0; texel < texels; ++texel) ++counts[rgba[texel * kChannels + kAlpha]];
  return counts;
}

// The highest alpha that at least `wanted` texels reach (1 when not even the faintest are that many).
int alpha_reached_by(const Histogram& counts, std::size_t wanted) {
  std::size_t reached = 0;
  for (int alpha = kLevels - 1; alpha > 1; --alpha) {
    reached += counts[static_cast<std::size_t>(alpha)];
    if (reached >= wanted) return alpha;
  }
  return 1;
}

// Scales one level's alpha so that `wanted` of its texels pass `cutoff` (none dimmed: a level
// that already has enough keeps its alpha).
void scale_level(std::uint8_t* rgba, std::size_t texels, std::size_t wanted, float cutoff) {
  const int threshold = alpha_reached_by(alpha_histogram(rgba, texels), wanted);
  const float scale = std::max(1.0f, static_cast<float>(passing_alpha(cutoff)) / static_cast<float>(threshold));
  for (std::size_t texel = 0; texel < texels; ++texel) {
    std::uint8_t& alpha = rgba[texel * kChannels + kAlpha];
    alpha = static_cast<std::uint8_t>(std::min(kOpaque, std::ceil(static_cast<float>(alpha) * scale)));
  }
}

std::size_t texels_of(int width, int height) {
  return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
}

}  // namespace

AlphaCutoff cutoff_of_picture(const std::vector<MaterialDesc>& materials, std::size_t image) {
  AlphaCutoff lowest;
  for (const MaterialDesc& material : materials) {
    if (blends_with(material, image)) return std::nullopt;  // its see-through would thicken far away
    if (cuts_out_with(material, image))
      lowest = std::min(lowest.value_or(material.alpha_cutoff), material.alpha_cutoff);
  }
  return lowest;
}

double share_passing(const std::uint8_t* rgba, std::size_t texels, float cutoff) {
  if (texels == 0) return 0.0;
  const Histogram counts = alpha_histogram(rgba, texels);
  std::size_t passing = 0;
  for (int alpha = passing_alpha(cutoff); alpha < kLevels; ++alpha) passing += counts[static_cast<std::size_t>(alpha)];
  return static_cast<double>(passing) / static_cast<double>(texels);
}

void keep_alpha_coverage(std::uint8_t* chain, int width, int height, int levels, float cutoff) {
  const double share = share_passing(chain, texels_of(width, height), cutoff);
  std::uint8_t* level = chain;
  for (int index = 1; index < levels; ++index) {
    level += texels_of(width, height) * kChannels;
    width = std::max(1, width / 2);
    height = std::max(1, height / 2);
    const std::size_t texels = texels_of(width, height);
    // (Rounded up: a level with any coverage keeps a texel passing, the smallest too.)
    scale_level(level, texels, static_cast<std::size_t>(std::ceil(share * static_cast<double>(texels))), cutoff);
  }
}

}  // namespace redgem::render_math
