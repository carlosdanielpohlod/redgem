#include "render/leaf_through.hpp"

#include <algorithm>
#include <cstddef>

namespace redgem::render_math {

namespace {

constexpr int kChannels = 4;
constexpr int kLastChannel = kChannels - 1;
constexpr float kMaxByte = 255.0f;

bool has_texels(const RgbaPicture& picture) {
  return picture.rgba != nullptr && picture.width > 0 && picture.height > 0;
}

// The byte of `channel` at texel (x, y).
std::uint8_t byte_at(const RgbaPicture& picture, int x, int y, int channel) {
  const std::size_t texel = static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + x;
  return picture.rgba[texel * kChannels + static_cast<std::size_t>(channel)];
}

// The texel of `picture` at the same place as texel `i` of `count` across another.
int same_place(int i, int count, int size) {
  return std::min(static_cast<int>(static_cast<long long>(i) * size / count), size - 1);
}

// Whether `color` covers the place of the map's sample (x of `across`, y of `down`).
bool covered(const RgbaPicture& color, int x, int across, int y, int down, float cutoff) {
  if (!has_texels(color)) return true;
  const std::uint8_t alpha =
      byte_at(color, same_place(x, across, color.width), same_place(y, down, color.height), kLastChannel);
  return static_cast<float>(alpha) / kMaxByte >= cutoff;
}

struct Sums {
  double covered = 0.0;
  int covered_count = 0;
  double all = 0.0;
  int all_count = 0;
};

// The map's share at its sample (x of `across`, y of `down`), 0 to 1.
double share_at(const RgbaPicture& map, int x, int across, int y, int down, int channel) {
  return byte_at(map, same_place(x, across, map.width), same_place(y, down, map.height), channel) / kMaxByte;
}

void add(Sums& sums, double share, bool on_leaf) {
  sums.all += share;
  ++sums.all_count;
  if (!on_leaf) return;
  sums.covered += share;
  ++sums.covered_count;
}

// The map's samples summed, all of them and those on the leaves.
Sums sum_samples(const RgbaPicture& map, int channel, const RgbaPicture& color, float cutoff) {
  const int across = std::min(map.width, kMostLeafSamples);
  const int down = std::min(map.height, kMostLeafSamples);
  Sums sums;
  for (int y = 0; y < down; ++y) {
    for (int x = 0; x < across; ++x) {
      add(sums, share_at(map, x, across, y, down, channel), covered(color, x, across, y, down, cutoff));
    }
  }
  return sums;
}

}  // namespace

float mean_leaf_through(const RgbaPicture& map, int channel, const RgbaPicture& color, float cutoff) {
  if (!has_texels(map)) return kAllLeafThrough;
  const Sums sums = sum_samples(map, std::clamp(channel, 0, kLastChannel), color, cutoff);
  if (sums.covered_count == 0) return static_cast<float>(sums.all / sums.all_count);
  return static_cast<float>(sums.covered / sums.covered_count);
}

}  // namespace redgem::render_math
