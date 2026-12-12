#include "render/srgb_mipmaps.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "scene/color_space.hpp"
#include "scene/scene_config.hpp"

namespace redgem::render_detail {
namespace {

constexpr int kShrink = 2;  // each level is half the one before, each way
constexpr int kNoAlpha = -1;
constexpr std::size_t kBlockTexels = 4;  // a 2 by 2 block
constexpr float kQuarter = 0.25f;        // each of a 2 by 2 block's share of its average
constexpr float kRounding = 0.5f;
constexpr std::size_t kValues = config::kMaxColorByte + 1;
// Linear light back to sRGB through a table this fine: steps of 1/16383 keep every dark level apart.
constexpr std::size_t kEncodeSteps = 16384;

using DecodeTable = std::array<float, kValues>;
using EncodeTable = std::vector<std::uint8_t>;

const DecodeTable& decode_table() {
  static const DecodeTable table = [] {
    DecodeTable values{};
    for (std::size_t i = 0; i < kValues; ++i) values[i] = linear_from_srgb(static_cast<float>(i) / kMaxColorChannel);
    return values;
  }();
  return table;
}

const EncodeTable& encode_table() {
  static const EncodeTable table = [] {
    EncodeTable values(kEncodeSteps);
    const auto last = static_cast<float>(kEncodeSteps - 1);
    for (std::size_t i = 0; i < kEncodeSteps; ++i)
      values[i] =
          static_cast<std::uint8_t>(srgb_from_linear(static_cast<float>(i) / last) * kMaxColorChannel + kRounding);
    return values;
  }();
  return table;
}

std::uint8_t encoded(float linear) {
  const auto step = static_cast<std::size_t>(linear * static_cast<float>(kEncodeSteps - 1) + kRounding);
  return encode_table()[std::min(step, kEncodeSteps - 1)];
}

std::uint8_t plain_average(float sum) { return static_cast<std::uint8_t>(sum * kQuarter + kRounding); }

// A level's size: one of its sides, from the one before.
int smaller(int side) { return std::max(1, side / kShrink); }
bool shrinks(int width, int height) { return width > 1 || height > 1; }

// One level of a chain.
struct Level {
  const std::uint8_t* pixels;
  int width;
  int height;
  int channels;
  MipColors colors;
};

// Which channel holds alpha, averaged as it is: a gray and alpha picture's second, RGBA's last.
int alpha_channel(int channels) {
  if (channels == kGrayAlphaChannels) return kGrayAlphaChannels - 1;
  return channels == kRgbaChannels ? kRgbaChannels - 1 : kNoAlpha;
}

// Where the texels of the 2 by 2 block at (`x`, `y`) start (a side of 1 read twice).
using Block = std::array<std::size_t, kBlockTexels>;
Block block_at(const Level& from, int x, int y) {
  const int right = std::min(x + 1, from.width - 1);
  const int below = std::min(y + 1, from.height - 1);
  const auto at = [&from](int column, int row) {
    return (static_cast<std::size_t>(row) * static_cast<std::size_t>(from.width) + static_cast<std::size_t>(column)) *
           static_cast<std::size_t>(from.channels);
  };
  return {at(x, y), at(right, y), at(x, below), at(right, below)};
}

std::uint8_t plain_alpha(const Level& from, const Block& texels, int channel) {
  float sum = 0.0f;
  for (const std::size_t at : texels) sum += static_cast<float>(from.pixels[at + channel]);
  return plain_average(sum);
}

std::uint8_t plain_color(const Level& from, const Block& texels, int channel) {
  float sum = 0.0f;
  for (const std::size_t at : texels) sum += decode_table()[from.pixels[at + channel]];
  return encoded(sum * kQuarter);
}

// A color channel averaged by how much of each texel is there (its alpha): what lies round a
// cut-out's edge, never seen, is left out (a block with nothing in it is averaged plainly).
std::uint8_t covered_color(const Level& from, const Block& texels, int channel) {
  const int alpha = alpha_channel(from.channels);
  float cover = 0.0f;
  float sum = 0.0f;
  for (const std::size_t at : texels) {
    const auto share = static_cast<float>(from.pixels[at + alpha]);
    cover += share;
    sum += decode_table()[from.pixels[at + channel]] * share;
  }
  return cover > 0.0f ? encoded(sum / cover) : plain_color(from, texels, channel);
}

// Whether a level's colors are averaged by how much of each texel is there.
bool weighs_colors(const Level& from) {
  return from.colors == MipColors::ByCover && alpha_channel(from.channels) != kNoAlpha;
}

std::uint8_t averaged(const Level& from, const Block& texels, int channel) {
  if (channel == alpha_channel(from.channels)) return plain_alpha(from, texels, channel);
  return weighs_colors(from) ? covered_color(from, texels, channel) : plain_color(from, texels, channel);
}

// The level after `from`, each texel the average of the 2 by 2 block over it, written at `out`.
// Returns where the level after it starts. (An odd side's last row or column is left out, as the
// card's own copies leave it; a side of 1 is read twice.)
std::uint8_t* write_smaller(const Level& from, std::uint8_t* out) {
  const int width = smaller(from.width);
  const int height = smaller(from.height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const Block texels = block_at(from, x * kShrink, y * kShrink);
      for (int channel = 0; channel < from.channels; ++channel) *out++ = averaged(from, texels, channel);
    }
  }
  return out;
}

std::size_t level_bytes(int width, int height, int channels) {
  return static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * static_cast<std::size_t>(channels);
}

// Adds each level of one layer's chain (square, `side` across first) after that level's layers
// before it.
void append_layer(const MipChain& chain, int side, std::vector<std::vector<std::uint8_t>>& levels) {
  levels.resize(static_cast<std::size_t>(chain.levels));
  auto from = chain.bytes.begin();
  for (std::vector<std::uint8_t>& level : levels) {
    const auto bytes = static_cast<std::ptrdiff_t>(level_bytes(side, side, kRgbaChannels));
    level.insert(level.end(), from, from + bytes);
    from += bytes;
    side = smaller(side);
  }
}

}  // namespace

std::size_t srgb_chain_bytes(int width, int height, int channels) {
  std::size_t total = level_bytes(width, height, channels);
  for (; shrinks(width, height); width = smaller(width), height = smaller(height))
    total += level_bytes(smaller(width), smaller(height), channels);
  return total;
}

int write_srgb_mip_chain(const std::uint8_t* pixels, int width, int height, int channels, std::uint8_t* out,
                         MipColors colors) {
  std::copy(pixels, pixels + level_bytes(width, height, channels), out);
  int levels = 1;
  for (; shrinks(width, height); width = smaller(width), height = smaller(height), ++levels) {
    std::uint8_t* next = out + level_bytes(width, height, channels);
    write_smaller(Level{out, width, height, channels, colors}, next);
    out = next;
  }
  return levels;
}

MipChain srgb_mip_chain(const std::uint8_t* pixels, int width, int height, int channels, MipColors colors) {
  MipChain chain;
  chain.bytes.resize(srgb_chain_bytes(width, height, channels));
  chain.levels = write_srgb_mip_chain(pixels, width, height, channels, chain.bytes.data(), colors);
  return chain;
}

std::vector<std::vector<std::uint8_t>> srgb_array_levels(const std::uint8_t* pixels, int side, int layers) {
  const std::size_t layer_bytes = level_bytes(side, side, kRgbaChannels);
  std::vector<std::vector<std::uint8_t>> levels;
  for (int layer = 0; layer < layers; ++layer) {
    const std::uint8_t* first = pixels + layer_bytes * static_cast<std::size_t>(layer);
    append_layer(srgb_mip_chain(first, side, side, kRgbaChannels), side, levels);
  }
  return levels;
}

}  // namespace redgem::render_detail
