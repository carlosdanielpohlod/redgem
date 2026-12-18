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

// Whether a level's colors are averaged by how much of each texel is there.
bool weighs_colors(const Level& from) {
  return from.colors == MipColors::ByCover && alpha_channel(from.channels) != kNoAlpha;
}

// A 2 by 2 block of a level: where its texels start, and each one's share of its colors' average.
struct Block {
  std::array<std::size_t, kBlockTexels> starts{};
  std::array<float, kBlockTexels> shares{kQuarter, kQuarter, kQuarter, kQuarter};
};

// Each texel's share by how much of it is there (its alpha), what lies round a cut-out's edge,
// never seen, left out; alike when nothing of the block is there.
void share_by_cover(const Level& from, Block& block) {
  const int alpha = alpha_channel(from.channels);
  float cover = 0.0f;
  for (const std::size_t at : block.starts) cover += static_cast<float>(from.pixels[at + alpha]);
  if (cover <= 0.0f) return;
  for (std::size_t i = 0; i < kBlockTexels; ++i)
    block.shares[i] = static_cast<float>(from.pixels[block.starts[i] + alpha]) / cover;
}

// The block at (`x`, `y`) (a side of 1 read twice).
Block block_at(const Level& from, int x, int y) {
  const int right = std::min(x + 1, from.width - 1);
  const int below = std::min(y + 1, from.height - 1);
  const auto at = [&from](int column, int row) {
    return (static_cast<std::size_t>(row) * static_cast<std::size_t>(from.width) + static_cast<std::size_t>(column)) *
           static_cast<std::size_t>(from.channels);
  };
  Block block;
  block.starts = {at(x, y), at(right, y), at(x, below), at(right, below)};
  if (weighs_colors(from)) share_by_cover(from, block);
  return block;
}

std::uint8_t plain_alpha(const Level& from, const Block& block, int channel) {
  float sum = 0.0f;
  for (const std::size_t at : block.starts) sum += static_cast<float>(from.pixels[at + channel]);
  return plain_average(sum);
}

std::uint8_t shared_color(const Level& from, const Block& block, int channel) {
  float sum = 0.0f;
  for (std::size_t i = 0; i < kBlockTexels; ++i)
    sum += decode_table()[from.pixels[block.starts[i] + channel]] * block.shares[i];
  return encoded(sum);
}

std::uint8_t averaged(const Level& from, const Block& block, int channel) {
  return channel == alpha_channel(from.channels) ? plain_alpha(from, block, channel)
                                                 : shared_color(from, block, channel);
}

// The level after `from`, each texel the average of the 2 by 2 block over it, written at `out`.
// Returns where the level after it starts. (An odd side's last row or column is left out, as the
// card's own copies leave it; a side of 1 is read twice.)
std::uint8_t* write_smaller(const Level& from, std::uint8_t* out) {
  const int width = smaller(from.width);
  const int height = smaller(from.height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const Block block = block_at(from, x * kShrink, y * kShrink);
      for (int channel = 0; channel < from.channels; ++channel) *out++ = averaged(from, block, channel);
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

// --- What lies round a cut-out, filled in -------------------------------------------------------

// Where a level of a chain starts, its sides, and which of its texels hold a color of the cut-out's:
// one it covers, or one filled from a coarser level's.
struct ChainLevel {
  std::uint8_t* pixels = nullptr;
  int width = 0;
  int height = 0;
  std::vector<bool> known;
};

std::size_t index_of(const ChainLevel& level, int x, int y) {
  return static_cast<std::size_t>(y) * static_cast<std::size_t>(level.width) + static_cast<std::size_t>(x);
}

std::size_t texel_at(const ChainLevel& level, int x, int y, int channels) {
  return index_of(level, x, y) * static_cast<std::size_t>(channels);
}

std::vector<ChainLevel> chain_levels(std::uint8_t* out, int width, int height, int channels, int levels) {
  std::vector<ChainLevel> chain;
  for (int level = 0; level < levels; ++level) {
    chain.push_back(ChainLevel{out, width, height, {}});
    out += level_bytes(width, height, channels);
    width = smaller(width);
    height = smaller(height);
  }
  return chain;
}

void note_covered(ChainLevel& level, int channels) {
  const int alpha = alpha_channel(channels);
  level.known.resize(static_cast<std::size_t>(level.width) * static_cast<std::size_t>(level.height));
  for (std::size_t i = 0; i < level.known.size(); ++i)
    level.known[i] = level.pixels[i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(alpha)] > 0;
}

// The texel of `fine` at (`x`, `y`), when nothing covers it, takes the colors of the texel of
// `coarse` over it, when that one has the cut-out's (its alpha left as it was).
void fill_texel(ChainLevel& fine, const ChainLevel& coarse, int x, int y, int channels) {
  const int cx = std::min(x / kShrink, coarse.width - 1);
  const int cy = std::min(y / kShrink, coarse.height - 1);
  if (fine.known[index_of(fine, x, y)] || !coarse.known[index_of(coarse, cx, cy)]) return;
  std::copy_n(coarse.pixels + texel_at(coarse, cx, cy, channels), alpha_channel(channels),
              fine.pixels + texel_at(fine, x, y, channels));
  fine.known[index_of(fine, x, y)] = true;
}

void fill_from(ChainLevel& fine, const ChainLevel& coarse, int channels) {
  for (int y = 0; y < fine.height; ++y) {
    for (int x = 0; x < fine.width; ++x) fill_texel(fine, coarse, x, y, channels);
  }
}

// A cut-out's texels nothing covers, round its edges, given the colors of what they lie next to,
// from the coarsest level to the picture itself: a filter reading across an edge, at any size,
// mixes the cut-out's color with its own, not with what lay round it (black round a scanned leaf).
void fill_round_cover(std::uint8_t* out, int width, int height, int channels, int levels) {
  std::vector<ChainLevel> chain = chain_levels(out, width, height, channels, levels);
  for (ChainLevel& level : chain) note_covered(level, channels);
  for (std::size_t level = chain.size() - 1; level > 0; --level) fill_from(chain[level - 1], chain[level], channels);
}

// Each level after the one at `out` (written), down to 1 by 1. Returns the levels, that one among them.
int write_smaller_levels(std::uint8_t* out, int width, int height, int channels, MipColors colors) {
  int levels = 1;
  for (; shrinks(width, height); width = smaller(width), height = smaller(height), ++levels) {
    std::uint8_t* next = out + level_bytes(width, height, channels);
    write_smaller(Level{out, width, height, channels, colors}, next);
    out = next;
  }
  return levels;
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
  const int levels = write_smaller_levels(out, width, height, channels, colors);
  if (weighs_colors(Level{out, width, height, channels, colors}))
    fill_round_cover(out, width, height, channels, levels);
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
