#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/block_texture_encoder.hpp"

using namespace redgem;

namespace {

constexpr int kSide = 4;
constexpr int kPixels = 16;
constexpr int kChannels = 4;
constexpr int kAlpha = 3;
constexpr int kColorChannels = 3;
constexpr int kOpaque = 255;
constexpr int kBlockBytes = 8;
constexpr int kAlphaBlockBytes = 16;
constexpr int kBitsPerByte = 8;

using Texel = std::array<int, kChannels>;
using Picture = std::vector<std::uint8_t>;

Picture picture_of(const std::array<Texel, kPixels>& texels) {
  Picture picture;
  for (const Texel& texel : texels)
    for (const int channel : texel) picture.push_back(static_cast<std::uint8_t>(channel));
  return picture;
}

std::array<Texel, kPixels> solid(Texel texel) {
  std::array<Texel, kPixels> texels{};
  texels.fill(texel);
  return texels;
}

std::vector<std::uint8_t> encoded(GpuBlockFormat format, const Picture& picture, int width = kSide,
                                  int height = kSide) {
  return encode_block_picture(format, {picture.data(), width, height, kChannels});
}

int clamped(int value) { return std::clamp(value, 0, kOpaque); }

// The decoders below are the formats as their specifications define them, so what the encoder
// makes is checked against the reading a graphics card gives it.

std::uint32_t little(const std::uint8_t* bytes, int count) {
  std::uint32_t value = 0;
  for (int byte = count - 1; byte >= 0; --byte) value = (value << kBitsPerByte) | bytes[byte];
  return value;
}

std::uint64_t big(const std::uint8_t* bytes) {
  std::uint64_t value = 0;
  for (int byte = 0; byte < kBlockBytes; ++byte) value = (value << kBitsPerByte) | bytes[byte];
  return value;
}

int expand(int value, int bits) { return (value << (kBitsPerByte - bits)) | (value >> (bits + bits - kBitsPerByte)); }

Texel expand_565(std::uint32_t packed) {
  constexpr int kRedShift = 11;
  constexpr int kGreenShift = 5;
  constexpr int kFiveBits = 31;
  constexpr int kSixBits = 63;
  return {expand(static_cast<int>(packed >> kRedShift) & kFiveBits, 5),
          expand(static_cast<int>(packed >> kGreenShift) & kSixBits, 6),
          expand(static_cast<int>(packed) & kFiveBits, 5), kOpaque};
}

std::array<Texel, kPixels> decode_bc1(const std::uint8_t* block) {
  const Texel first = expand_565(little(block, 2));
  const Texel second = expand_565(little(block + 2, 2));
  std::array<Texel, 4> palette{first, second};
  for (int channel = 0; channel < kAlpha; ++channel) {
    palette[2][channel] = (2 * first[channel] + second[channel]) / 3;
    palette[3][channel] = (first[channel] + 2 * second[channel]) / 3;
  }
  palette[2][kAlpha] = kOpaque;
  palette[3][kAlpha] = kOpaque;
  const std::uint32_t choices = little(block + 4, 4);
  std::array<Texel, kPixels> texels{};
  for (int texel = 0; texel < kPixels; ++texel) texels[texel] = palette[(choices >> (2 * texel)) & 3];
  return texels;
}

std::array<int, 8> bc_alpha_values(int high, int low) {
  std::array<int, 8> values{high, low};
  for (int choice = 2; choice < 8; ++choice)
    values[choice] = static_cast<int>(std::lround(static_cast<float>((8 - choice) * high + (choice - 1) * low) / 7.0f));
  return values;
}

std::array<Texel, kPixels> decode_bc3(const std::uint8_t* block) {
  std::array<Texel, kPixels> texels = decode_bc1(block + kBlockBytes);
  const auto values = bc_alpha_values(block[0], block[1]);
  std::uint64_t choices = 0;
  for (int byte = 5; byte >= 0; --byte) choices = (choices << kBitsPerByte) | block[2 + byte];
  for (int texel = 0; texel < kPixels; ++texel) texels[texel][kAlpha] = values[(choices >> (3 * texel)) & 7];
  return texels;
}

constexpr std::array<std::array<int, 2>, 8> kEtcModifiers{
    {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}}};

std::array<int, 3> etc_base(std::uint64_t word, bool differential, int half) {
  std::array<int, 3> base{};
  for (int channel = 0; channel < 3; ++channel) {
    if (differential) {
      constexpr std::array<int, 8> kDifferences{0, 1, 2, 3, -4, -3, -2, -1};
      const int shift = 59 - channel * kBitsPerByte;
      const int first = static_cast<int>(word >> shift) & 31;
      const int apart = kDifferences[(word >> (shift - 3)) & 7];
      base[channel] = expand(half == 0 ? first : first + apart, 5);
    } else {
      const int shift = 60 - channel * kBitsPerByte - half * 4;
      base[channel] = expand(static_cast<int>(word >> shift) & 15, 4);
    }
  }
  return base;
}

int etc_modifier(int table, int choice) {
  const int step = kEtcModifiers[table][choice % 2];
  return choice < 2 ? step : -step;
}

std::array<Texel, kPixels> decode_etc(const std::uint8_t* block) {
  const std::uint64_t word = big(block);
  const bool stacked = (word >> 32) & 1;
  const bool differential = (word >> 33) & 1;
  std::array<Texel, kPixels> texels{};
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < kSide; ++x) {
      const int half = (stacked ? y : x) / 2;
      const int table = static_cast<int>(word >> (half == 0 ? 37 : 34)) & 7;
      const int down_column = x * kSide + y;
      const int choice = static_cast<int>(((word >> (16 + down_column)) & 1) << 1 | ((word >> down_column) & 1));
      const auto base = etc_base(word, differential, half);
      Texel texel{kOpaque, kOpaque, kOpaque, kOpaque};
      for (int channel = 0; channel < 3; ++channel)
        texel[channel] = clamped(base[channel] + etc_modifier(table, choice));
      texels[y * kSide + x] = texel;
    }
  return texels;
}

constexpr std::array<std::array<int, 8>, 16> kEacModifiers{{
    {-3, -6, -9, -15, 2, 5, 8, 14}, {-3, -7, -10, -13, 2, 6, 9, 12}, {-2, -5, -8, -13, 1, 4, 7, 12},
    {-2, -4, -6, -13, 1, 3, 5, 12}, {-3, -6, -8, -12, 2, 5, 7, 11},  {-3, -7, -9, -11, 2, 6, 8, 10},
    {-4, -7, -8, -11, 3, 6, 7, 10}, {-3, -5, -8, -11, 2, 4, 7, 10},  {-2, -6, -8, -10, 1, 5, 7, 9},
    {-2, -5, -8, -10, 1, 4, 7, 9},  {-2, -4, -8, -10, 1, 3, 7, 9},   {-2, -5, -7, -10, 1, 4, 6, 9},
    {-3, -4, -7, -10, 2, 3, 6, 9},  {-1, -2, -3, -10, 0, 1, 2, 9},   {-4, -6, -8, -9, 3, 5, 7, 8},
    {-3, -5, -7, -9, 2, 4, 6, 8},
}};

std::array<Texel, kPixels> decode_etc_alpha(const std::uint8_t* block) {
  std::array<Texel, kPixels> texels = decode_etc(block + kBlockBytes);
  const std::uint64_t word = big(block);
  const int base = static_cast<int>(word >> 56) & kOpaque;
  const int multiplier = static_cast<int>(word >> 52) & 15;
  const int table = static_cast<int>(word >> 48) & 15;
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < kSide; ++x) {
      const int down_column = x * kSide + y;
      const int choice = static_cast<int>(word >> ((kPixels - 1 - down_column) * 3)) & 7;
      texels[y * kSide + x][kAlpha] = clamped(base + kEacModifiers[table][choice] * multiplier);
    }
  return texels;
}

std::array<Texel, kPixels> decoded(GpuBlockFormat format, const std::vector<std::uint8_t>& block) {
  if (format == GpuBlockFormat::Bc1Rgb) return decode_bc1(block.data());
  if (format == GpuBlockFormat::Bc3Rgba) return decode_bc3(block.data());
  if (format == GpuBlockFormat::Etc2Rgba) return decode_etc_alpha(block.data());
  return decode_etc(block.data());
}

int largest_error(const std::array<Texel, kPixels>& wanted, const std::array<Texel, kPixels>& got, int channels) {
  int largest = 0;
  for (int texel = 0; texel < kPixels; ++texel)
    for (int channel = 0; channel < channels; ++channel)
      largest = std::max(largest, std::abs(wanted[texel][channel] - got[texel][channel]));
  return largest;
}

// A smooth picture, as a photograph's colors move: the encoder's error on it stays small.
Picture smooth_picture(int side) {
  Picture picture;
  for (int y = 0; y < side; ++y)
    for (int x = 0; x < side; ++x) {
      picture.push_back(static_cast<std::uint8_t>(clamped(static_cast<int>(std::lround(
          128.0 + 100.0 * std::sin(x * 0.11) + 40.0 * std::cos(y * 0.07))))));
      picture.push_back(static_cast<std::uint8_t>(
          clamped(static_cast<int>(std::lround(120.0 + 90.0 * std::sin(y * 0.09 + x * 0.03))))));
      picture.push_back(static_cast<std::uint8_t>(
          clamped(static_cast<int>(std::lround(80.0 + 60.0 * std::cos((x + y) * 0.05))))));
      picture.push_back(static_cast<std::uint8_t>(kOpaque));
    }
  return picture;
}

double mean_error(GpuBlockFormat format, const Picture& picture, int side) {
  const std::vector<std::uint8_t> blocks = encoded(format, picture, side, side);
  double total = 0.0;
  const int block_bytes = format == GpuBlockFormat::Bc3Rgba || format == GpuBlockFormat::Etc2Rgba ? kAlphaBlockBytes
                                                                                                  : kBlockBytes;
  for (int top = 0; top < side; top += kSide)
    for (int left = 0; left < side; left += kSide) {
      const std::size_t at = static_cast<std::size_t>((top / kSide) * (side / kSide) + left / kSide) * block_bytes;
      const auto texels = decoded(format, {blocks.begin() + at, blocks.begin() + at + block_bytes});
      for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
          for (int channel = 0; channel < kColorChannels; ++channel) {
            const std::size_t wanted = (static_cast<std::size_t>(top + y) * side + left + x) * kChannels + channel;
            total += std::abs(static_cast<int>(picture[wanted]) - texels[y * kSide + x][channel]);
          }
    }
  return total / (side * side * kColorChannels);
}

}  // namespace

TEST_CASE("the encoder makes what the card takes: BC on the desktop, ETC2 on OpenGL ES, nothing for ASTC alone") {
  const GpuTextureSupport desktop{true, false, false};
  const GpuTextureSupport phone{false, true, true};
  const GpuTextureSupport older_phone{false, false, true};
  const GpuTextureSupport astc_only{false, true, false};
  const GpuTextureSupport none{};
  CHECK(encodable_block_format(desktop, false) == GpuBlockFormat::Bc1Rgb);
  CHECK(encodable_block_format(desktop, true) == GpuBlockFormat::Bc3Rgba);
  CHECK(encodable_block_format(phone, false) == GpuBlockFormat::Etc1Rgb);
  CHECK(encodable_block_format(phone, true) == GpuBlockFormat::Etc2Rgba);
  CHECK(encodable_block_format(older_phone, true) == GpuBlockFormat::Etc2Rgba);
  CHECK(encodable_block_format(astc_only, false) == GpuBlockFormat::Rgba8);
  CHECK(encodable_block_format(none, true) == GpuBlockFormat::Rgba8);
}

TEST_CASE("a picture has alpha only when a texel is less than opaque") {
  const Picture opaque = picture_of(solid({40, 160, 60, kOpaque}));
  CHECK_FALSE(picture_has_alpha({opaque.data(), kSide, kSide, kChannels}));
  Picture clear = opaque;
  clear[kAlpha] = 254;
  CHECK(picture_has_alpha({clear.data(), kSide, kSide, kChannels}));
  CHECK_FALSE(picture_has_alpha({opaque.data(), kSide, kSide, 3}));
  CHECK_FALSE(picture_has_alpha({nullptr, kSide, kSide, kChannels}));
}

TEST_CASE("a solid color survives BC1 and ETC2 nearly as it is") {
  const auto wanted = solid({40, 160, 60, kOpaque});
  const Picture picture = picture_of(wanted);
  for (const GpuBlockFormat format : {GpuBlockFormat::Bc1Rgb, GpuBlockFormat::Etc1Rgb}) {
    const std::vector<std::uint8_t> block = encoded(format, picture);
    REQUIRE(block.size() == kBlockBytes);
    CHECK(largest_error(wanted, decoded(format, block), kColorChannels) <= 8);
  }
}

TEST_CASE("two colors side by side survive BC1 exactly and ETC2 nearly") {
  std::array<Texel, kPixels> wanted{};
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < kSide; ++x)
      wanted[y * kSide + x] = x < 2 ? Texel{255, 0, 0, kOpaque} : Texel{0, 0, 255, kOpaque};
  const Picture picture = picture_of(wanted);
  const auto bc = decoded(GpuBlockFormat::Bc1Rgb, encoded(GpuBlockFormat::Bc1Rgb, picture));
  const auto etc = decoded(GpuBlockFormat::Etc1Rgb, encoded(GpuBlockFormat::Etc1Rgb, picture));
  CHECK(largest_error(wanted, bc, kColorChannels) == 0);
  CHECK(largest_error(wanted, etc, kColorChannels) <= 8);
}

TEST_CASE("a smooth picture compresses with a small mean error, in every format") {
  constexpr int kSmoothSide = 64;
  const Picture picture = smooth_picture(kSmoothSide);
  CHECK(mean_error(GpuBlockFormat::Bc1Rgb, picture, kSmoothSide) < 6.0);
  CHECK(mean_error(GpuBlockFormat::Etc1Rgb, picture, kSmoothSide) < 7.0);
  CHECK(mean_error(GpuBlockFormat::Bc3Rgba, picture, kSmoothSide) < 6.0);
  CHECK(mean_error(GpuBlockFormat::Etc2Rgba, picture, kSmoothSide) < 7.0);
}

TEST_CASE("alpha survives BC3 and ETC2 with alpha, flat exactly and graded nearly") {
  const auto flat = solid({40, 160, 60, 200});
  const Picture flat_picture = picture_of(flat);
  for (const GpuBlockFormat format : {GpuBlockFormat::Bc3Rgba, GpuBlockFormat::Etc2Rgba}) {
    const std::vector<std::uint8_t> block = encoded(format, flat_picture);
    REQUIRE(block.size() == kAlphaBlockBytes);
    CHECK(largest_error(flat, decoded(format, block), kChannels) <= 8);
    for (const Texel& texel : decoded(format, block)) CHECK(texel[kAlpha] == 200);
  }
  std::array<Texel, kPixels> graded{};
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < kSide; ++x) graded[y * kSide + x] = {40, 160, 60, clamped(x * 17 + y * 40)};
  const Picture graded_picture = picture_of(graded);
  for (const GpuBlockFormat format : {GpuBlockFormat::Bc3Rgba, GpuBlockFormat::Etc2Rgba}) {
    const auto got = decoded(format, encoded(format, graded_picture));
    int largest_alpha = 0;
    for (int texel = 0; texel < kPixels; ++texel)
      largest_alpha = std::max(largest_alpha, std::abs(graded[texel][kAlpha] - got[texel][kAlpha]));
    CHECK(largest_alpha <= 32);
  }
}

TEST_CASE("what is see-through does not bleed its color into what is seen") {
  std::array<Texel, kPixels> wanted{};
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < kSide; ++x)
      wanted[y * kSide + x] = x < 2 ? Texel{255, 0, 0, kOpaque} : Texel{0, 0, 0, 0};
  const Picture picture = picture_of(wanted);
  for (const GpuBlockFormat format : {GpuBlockFormat::Bc3Rgba, GpuBlockFormat::Etc2Rgba}) {
    const auto got = decoded(format, encoded(format, picture));
    for (int y = 0; y < kSide; ++y)
      for (int x = 0; x < 2; ++x) CHECK(std::abs(got[y * kSide + x][0] - 255) <= 8);
  }
}

TEST_CASE("a picture that is not a multiple of a block is padded with its edges, and counted so") {
  constexpr int kOddWidth = 101;
  constexpr int kOddHeight = 37;
  const Picture picture(static_cast<std::size_t>(kOddWidth) * kOddHeight * kChannels, 128);
  CHECK(encoded_block_bytes(GpuBlockFormat::Bc1Rgb, kOddWidth, kOddHeight) == 26 * 10 * kBlockBytes);
  CHECK(encoded(GpuBlockFormat::Bc1Rgb, picture, kOddWidth, kOddHeight).size() == 26 * 10 * kBlockBytes);
  CHECK(encoded(GpuBlockFormat::Etc2Rgba, picture, kOddWidth, kOddHeight).size() == 26 * 10 * kAlphaBlockBytes);
  const Picture one = picture_of(solid({40, 160, 60, kOpaque}));
  CHECK(encoded(GpuBlockFormat::Etc1Rgb, one, 1, 1).size() == kBlockBytes);
  CHECK(encoded_block_bytes(GpuBlockFormat::Astc4x4Rgba, kSide, kSide) == 0);
  CHECK(encoded_block_bytes(GpuBlockFormat::Rgba8, kSide, kSide) == 0);
  CHECK(encoded_block_bytes(GpuBlockFormat::Bc1Rgb, 0, kSide) == 0);
}

TEST_CASE("what the encoder does not make, or cannot read, comes back empty") {
  const Picture picture = picture_of(solid({40, 160, 60, kOpaque}));
  CHECK(encoded(GpuBlockFormat::Astc4x4Rgba, picture).empty());
  CHECK(encoded(GpuBlockFormat::Rgba8, picture).empty());
  CHECK(encode_block_picture(GpuBlockFormat::Bc1Rgb, {nullptr, kSide, kSide, kChannels}).empty());
  CHECK(encode_block_picture(GpuBlockFormat::Bc1Rgb, {picture.data(), kSide, kSide, 2}).empty());
  CHECK(encode_block_picture(GpuBlockFormat::Bc1Rgb, {picture.data(), 0, kSide, kChannels}).empty());
}
