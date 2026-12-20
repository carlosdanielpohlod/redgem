#include "core/block_texture_encoder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace redgem {
namespace {

constexpr int kBlockSide = 4;                 // the side of a compressed block, in texels
constexpr int kBlockPixels = 16;              // texels in a block
constexpr int kColorChannels = 3;             // red, green and blue
constexpr int kBlueChannel = 2;
constexpr int kAlphaChannel = 3;              // alpha's place in a four-channel texel
constexpr int kRgbChannels = 3;
constexpr int kRgbaChannels = 4;
constexpr int kOpaque = 255;                  // a channel's largest value, and full alpha
constexpr int kBitsPerByte = 8;
constexpr int kWordBytes = 4;                 // half of a color block
constexpr float kLeastWeight = 0.01f;         // what a fully clear texel's color still counts for
constexpr std::size_t kColorBlockBytes = 8;   // BC1, or the color half of BC3 and ETC2 with alpha
constexpr std::size_t kAlphaBlockBytes = 8;   // BC3's or EAC's alpha half
constexpr float kNoError = std::numeric_limits<float>::max();

using Color = std::array<float, kColorChannels>;
using ColorBlock = std::array<std::uint8_t, kColorBlockBytes>;

// One 4 by 4 block of a picture: its colors, how much each counts when they are fitted (a
// see-through texel's color is hardly seen, so it hardly counts), and its alpha.
struct Block {
  std::array<Color, kBlockPixels> colors{};
  std::array<float, kBlockPixels> weights{};
  std::array<int, kBlockPixels> alpha{};
};

float clamped(float value) { return std::clamp(value, 0.0f, static_cast<float>(kOpaque)); }
int clamped(int value) { return std::clamp(value, 0, kOpaque); }
int rounded(float value) { return static_cast<int>(std::lround(value)); }

bool usable(const BlockPictureView& picture) {
  const bool channels = picture.channels == kRgbChannels || picture.channels == kRgbaChannels;
  return picture.pixels != nullptr && picture.width > 0 && picture.height > 0 && channels;
}

bool has_alpha_format(GpuBlockFormat format) {
  return format == GpuBlockFormat::Bc3Rgba || format == GpuBlockFormat::Etc2Rgba;
}

bool is_bc_format(GpuBlockFormat format) {
  return format == GpuBlockFormat::Bc1Rgb || format == GpuBlockFormat::Bc3Rgba;
}

std::size_t block_bytes(GpuBlockFormat format) {
  if (format == GpuBlockFormat::Bc1Rgb || format == GpuBlockFormat::Etc1Rgb) return kColorBlockBytes;
  if (has_alpha_format(format)) return kColorBlockBytes + kAlphaBlockBytes;
  return 0;
}

int blocks_across(int side) { return (side + kBlockSide - 1) / kBlockSide; }

// The texel at (x, y) of the picture, held to its edges: a block past the side repeats the edge.
const std::uint8_t* texel_at(const BlockPictureView& picture, int x, int y) {
  const int held_x = std::clamp(x, 0, picture.width - 1);
  const int held_y = std::clamp(y, 0, picture.height - 1);
  const auto offset = (static_cast<std::size_t>(held_y) * picture.width + held_x) * picture.channels;
  return picture.pixels + offset;
}

int alpha_of(const BlockPictureView& picture, const std::uint8_t* texel) {
  return picture.channels == kRgbaChannels ? texel[kAlphaChannel] : kOpaque;
}

float weight_of(GpuBlockFormat format, int alpha) {
  if (!has_alpha_format(format)) return 1.0f;
  return std::max(kLeastWeight, static_cast<float>(alpha) / static_cast<float>(kOpaque));
}

void gather_texel(const BlockPictureView& picture, GpuBlockFormat format, int x, int y, int place, Block& block) {
  const std::uint8_t* texel = texel_at(picture, x, y);
  for (int channel = 0; channel < kColorChannels; ++channel)
    block.colors[place][channel] = static_cast<float>(texel[channel]);
  block.alpha[place] = alpha_of(picture, texel);
  block.weights[place] = weight_of(format, block.alpha[place]);
}

// The block whose corner is at (left, top) of the picture, texels row by row.
Block gather(const BlockPictureView& picture, GpuBlockFormat format, int left, int top) {
  Block block;
  for (int y = 0; y < kBlockSide; ++y)
    for (int x = 0; x < kBlockSide; ++x)
      gather_texel(picture, format, left + x, top + y, y * kBlockSide + x, block);
  return block;
}

float squared_error(const Color& color, const Color& wanted, float weight) {
  float error = 0.0f;
  for (int channel = 0; channel < kColorChannels; ++channel) {
    const float apart = color[channel] - wanted[channel];
    error += weight * apart * apart;
  }
  return error;
}

void put_little(std::uint8_t* out, std::uint32_t value, int bytes) {
  for (int byte = 0; byte < bytes; ++byte) out[byte] = static_cast<std::uint8_t>(value >> (byte * kBitsPerByte));
}

void put_big(std::uint8_t* out, std::uint32_t value, int bytes) {
  for (int byte = 0; byte < bytes; ++byte)
    out[byte] = static_cast<std::uint8_t>(value >> ((bytes - 1 - byte) * kBitsPerByte));
}

// A channel of `bits` bits back to eight, its top bits repeated into the low ones, as the card
// does; and a value of eight bits down to `bits`.
int expand_channel(int value, int bits) {
  return (value << (kBitsPerByte - bits)) | (value >> (bits + bits - kBitsPerByte));
}

int quantized(float value, int bits) {
  const float largest = static_cast<float>((1 << bits) - 1);
  return rounded(clamped(value) * largest / static_cast<float>(kOpaque));
}

// --- BC1 and BC3 colors ---------------------------------------------------------------------
// Two end colors in 5-6-5 bits and a two-bit choice a texel between them and their two mixes.

constexpr int kBcChoices = 4;
constexpr int kBcRefinements = 3;
constexpr int kBcIndexBits = 2;
constexpr int kEndpointBytes = 2;
constexpr int kRedBits = 5;
constexpr int kGreenBits = 6;
constexpr int kBlueBits = 5;
constexpr int kGreenShift = kBlueBits;
constexpr int kRedShift = kBlueBits + kGreenBits;
constexpr int kAxisTurns = 8;
constexpr float kBcInset = 16.0f;  // the ends start a sixteenth of the range in from the extremes
// How much of the first end color each choice holds: the ends, then the mixes between them.
constexpr std::array<float, kBcChoices> kBcMix{1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f};

std::uint16_t pack_565(const Color& color) {
  const int red = quantized(color[0], kRedBits);
  const int green = quantized(color[1], kGreenBits);
  const int blue = quantized(color[kBlueChannel], kBlueBits);
  return static_cast<std::uint16_t>((red << kRedShift) | (green << kGreenShift) | blue);
}

Color expand_565(std::uint16_t packed) {
  const int red = expand_channel((packed >> kRedShift) & ((1 << kRedBits) - 1), kRedBits);
  const int green = expand_channel((packed >> kGreenShift) & ((1 << kGreenBits) - 1), kGreenBits);
  const int blue = expand_channel(packed & ((1 << kBlueBits) - 1), kBlueBits);
  return {static_cast<float>(red), static_cast<float>(green), static_cast<float>(blue)};
}

Color mixed(const Color& first, const Color& second, float share) {
  Color color{};
  for (int channel = 0; channel < kColorChannels; ++channel)
    color[channel] = share * first[channel] + (1.0f - share) * second[channel];
  return color;
}

std::array<Color, kBcChoices> bc_palette(const Color& first, const Color& second) {
  std::array<Color, kBcChoices> palette{};
  for (int choice = 0; choice < kBcChoices; ++choice) palette[choice] = mixed(first, second, kBcMix[choice]);
  return palette;
}

// Which of the palette the texel is nearest.
int nearest_choice(const Color& wanted, const std::array<Color, kBcChoices>& palette, float weight) {
  int best = 0;
  float best_error = kNoError;
  for (int choice = 0; choice < kBcChoices; ++choice) {
    const float error = squared_error(palette[choice], wanted, weight);
    if (error < best_error) {
      best = choice;
      best_error = error;
    }
  }
  return best;
}

std::array<int, kBlockPixels> bc_choices(const Block& block, const std::array<Color, kBcChoices>& palette) {
  std::array<int, kBlockPixels> choices{};
  for (int texel = 0; texel < kBlockPixels; ++texel)
    choices[texel] = nearest_choice(block.colors[texel], palette, block.weights[texel]);
  return choices;
}

Color weighted_mean(const Block& block) {
  Color mean{0.0f, 0.0f, 0.0f};
  float weights = 0.0f;
  for (int texel = 0; texel < kBlockPixels; ++texel) {
    weights += block.weights[texel];
    for (int channel = 0; channel < kColorChannels; ++channel)
      mean[channel] += block.weights[texel] * block.colors[texel][channel];
  }
  for (int channel = 0; channel < kColorChannels; ++channel) mean[channel] /= weights;
  return mean;
}

// How the block's colors spread around their mean, channel against channel.
using Spread = std::array<std::array<float, kColorChannels>, kColorChannels>;
Spread spread_of(const Block& block, const Color& mean) {
  Spread spread{};
  for (int texel = 0; texel < kBlockPixels; ++texel)
    for (int row = 0; row < kColorChannels; ++row)
      for (int column = 0; column < kColorChannels; ++column)
        spread[row][column] += block.weights[texel] * (block.colors[texel][row] - mean[row]) *
                               (block.colors[texel][column] - mean[column]);
  return spread;
}

Color turned(const Spread& spread, const Color& axis) {
  Color next{0.0f, 0.0f, 0.0f};
  for (int row = 0; row < kColorChannels; ++row)
    for (int column = 0; column < kColorChannels; ++column) next[row] += spread[row][column] * axis[column];
  return next;
}

Color normalized(const Color& axis) {
  const float length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[kBlueChannel] * axis[kBlueChannel]);
  if (length == 0.0f) return {1.0f, 0.0f, 0.0f};
  return {axis[0] / length, axis[1] / length, axis[kBlueChannel] / length};
}

int widest_channel(const Spread& spread) {
  int widest = 0;
  for (int channel = 1; channel < kColorChannels; ++channel)
    if (spread[channel][channel] > spread[widest][widest]) widest = channel;
  return widest;
}

// The way the block's colors spread most, found by turning an axis toward it a few times.
Color main_axis(const Block& block, const Color& mean) {
  const Spread spread = spread_of(block, mean);
  Color axis{0.0f, 0.0f, 0.0f};
  axis[widest_channel(spread)] = 1.0f;
  for (int turn = 0; turn < kAxisTurns; ++turn) axis = normalized(turned(spread, axis));
  return axis;
}

float along(const Color& color, const Color& mean, const Color& axis) {
  float place = 0.0f;
  for (int channel = 0; channel < kColorChannels; ++channel)
    place += (color[channel] - mean[channel]) * axis[channel];
  return place;
}

Color at_place(const Color& mean, const Color& axis, float place) {
  Color color{};
  for (int channel = 0; channel < kColorChannels; ++channel)
    color[channel] = clamped(mean[channel] + axis[channel] * place);
  return color;
}

// The two end colors to start from: the block's extremes along its main axis, drawn a little in.
std::pair<Color, Color> first_ends(const Block& block, const Color& mean, const Color& axis) {
  float low = kNoError;
  float high = -kNoError;
  for (int texel = 0; texel < kBlockPixels; ++texel) {
    const float place = along(block.colors[texel], mean, axis);
    low = std::min(low, place);
    high = std::max(high, place);
  }
  const float inset = (high - low) / kBcInset;
  return {at_place(mean, axis, high - inset), at_place(mean, axis, low + inset)};
}

// What fitting the end colors to the chosen mixes adds up: the shares against each other, and
// against the colors wanted.
struct FitSums {
  float first_first = 0.0f;
  float first_second = 0.0f;
  float second_second = 0.0f;
  Color first_wanted{0.0f, 0.0f, 0.0f};
  Color second_wanted{0.0f, 0.0f, 0.0f};
};

void add_fit_texel(const Block& block, int texel, int choice, FitSums& sums) {
  const float share = kBcMix[choice];
  const float weight = block.weights[texel];
  sums.first_first += weight * share * share;
  sums.first_second += weight * share * (1.0f - share);
  sums.second_second += weight * (1.0f - share) * (1.0f - share);
  for (int channel = 0; channel < kColorChannels; ++channel) {
    sums.first_wanted[channel] += weight * share * block.colors[texel][channel];
    sums.second_wanted[channel] += weight * (1.0f - share) * block.colors[texel][channel];
  }
}

FitSums fit_sums(const Block& block, const std::array<int, kBlockPixels>& choices) {
  FitSums sums;
  for (int texel = 0; texel < kBlockPixels; ++texel) add_fit_texel(block, texel, choices[texel], sums);
  return sums;
}

// One channel of the least-squares end colors for these sums.
std::pair<float, float> fitted_channel(const FitSums& sums, int channel, float determinant) {
  const float first = (sums.first_wanted[channel] * sums.second_second -
                       sums.second_wanted[channel] * sums.first_second) /
                      determinant;
  const float second = (sums.second_wanted[channel] * sums.first_first -
                        sums.first_wanted[channel] * sums.first_second) /
                       determinant;
  return {clamped(first), clamped(second)};
}

// The least-squares end colors for the texels as chosen; the ends as they were when the choices
// leave nothing to solve (every texel on one end).
std::pair<Color, Color> fitted_ends(const Block& block, const std::array<int, kBlockPixels>& choices,
                                    const std::pair<Color, Color>& ends) {
  const FitSums sums = fit_sums(block, choices);
  const float determinant = sums.first_first * sums.second_second - sums.first_second * sums.first_second;
  if (determinant == 0.0f) return ends;
  std::pair<Color, Color> fitted{};
  for (int channel = 0; channel < kColorChannels; ++channel) {
    const auto [first, second] = fitted_channel(sums, channel, determinant);
    fitted.first[channel] = first;
    fitted.second[channel] = second;
  }
  return fitted;
}

std::pair<Color, Color> refined_ends(const Block& block) {
  const Color mean = weighted_mean(block);
  std::pair<Color, Color> ends = first_ends(block, mean, main_axis(block, mean));
  for (int round = 0; round < kBcRefinements; ++round)
    ends = fitted_ends(block, bc_choices(block, bc_palette(ends.first, ends.second)), ends);
  return ends;
}

ColorBlock pack_bc_color(std::uint16_t first, std::uint16_t second, const std::array<int, kBlockPixels>& choices) {
  ColorBlock out{};
  put_little(out.data(), first, kEndpointBytes);
  put_little(out.data() + kEndpointBytes, second, kEndpointBytes);
  std::uint32_t bits = 0;
  for (int texel = 0; texel < kBlockPixels; ++texel)
    bits |= static_cast<std::uint32_t>(choices[texel]) << (kBcIndexBits * texel);
  put_little(out.data() + kWordBytes, bits, kWordBytes);
  return out;
}

// The block's colors as BC1 (or BC3's color half). The first end is never the smaller packed
// value, which is how the card tells the four-color reading from the see-through one.
ColorBlock encode_bc_color(const Block& block) {
  const std::pair<Color, Color> ends = refined_ends(block);
  std::uint16_t first = pack_565(ends.first);
  std::uint16_t second = pack_565(ends.second);
  if (first < second) std::swap(first, second);
  const auto palette = bc_palette(expand_565(first), expand_565(second));
  return pack_bc_color(first, second, bc_choices(block, palette));
}

// --- BC3 alpha ------------------------------------------------------------------------------
// The two extreme alphas and a three-bit choice a texel among them and their six mixes.

constexpr int kBcAlphaChoices = 8;
constexpr int kBcAlphaIndexBits = 3;
constexpr int kBcAlphaChoiceBytes = 6;
constexpr int kFirstMixedAlpha = 2;  // the choices after the two extremes themselves

std::array<int, kBcAlphaChoices> bc_alpha_values(int high, int low) {
  std::array<int, kBcAlphaChoices> values{high, low};
  for (int choice = kFirstMixedAlpha; choice < kBcAlphaChoices; ++choice)
    values[choice] = rounded(static_cast<float>((kBcAlphaChoices - choice) * high + (choice - 1) * low) /
                             static_cast<float>(kBcAlphaChoices - 1));
  return values;
}

int nearest_alpha(const std::array<int, kBcAlphaChoices>& values, int wanted) {
  int best = 0;
  for (int choice = 1; choice < kBcAlphaChoices; ++choice)
    if (std::abs(values[choice] - wanted) < std::abs(values[best] - wanted)) best = choice;
  return best;
}

void pack_bc_alpha_choices(ColorBlock& out, const Block& block, const std::array<int, kBcAlphaChoices>& values) {
  std::uint64_t bits = 0;
  for (int texel = 0; texel < kBlockPixels; ++texel)
    bits |= static_cast<std::uint64_t>(nearest_alpha(values, block.alpha[texel])) << (kBcAlphaIndexBits * texel);
  for (int byte = 0; byte < kBcAlphaChoiceBytes; ++byte)
    out[kEndpointBytes + byte] = static_cast<std::uint8_t>(bits >> (byte * kBitsPerByte));
}

ColorBlock encode_bc_alpha(const Block& block) {
  const auto [low, high] = std::minmax_element(block.alpha.begin(), block.alpha.end());
  ColorBlock out{};
  out[0] = static_cast<std::uint8_t>(*high);
  out[1] = static_cast<std::uint8_t>(*low);
  if (*low != *high) pack_bc_alpha_choices(out, block, bc_alpha_values(*high, *low));
  return out;
}

// --- ETC2 colors ----------------------------------------------------------------------------
// The ETC1 modes, which every ETC2 card reads: the block split in two halves (side by side or
// stacked), each half a base color brightened or darkened a texel at a time by one of eight
// modifier tables. The halves' bases are either four bits a channel each (individual) or five
// bits and a small difference (differential); both are tried, and the nearer kept. ETC2's own
// T, H and planar modes are not made.

constexpr int kEtcTables = 8;
constexpr int kEtcChoices = 4;
constexpr int kEtcHalfPixels = 8;
constexpr int kEtcHalves = 2;
constexpr int kIndividualBits = 4;
constexpr int kDifferentialBits = 5;
constexpr int kLeastDifference = -4;  // a differential half's base may move this far, in five-bit steps
constexpr int kMostDifference = 3;
constexpr int kDifferenceBits = 3;
constexpr int kDifferenceMask = 7;
constexpr int kFirstTableShift = 5;
constexpr int kSecondTableShift = 2;
constexpr std::uint32_t kDifferentialBit = 2;
constexpr std::uint32_t kStackedBit = 1;
constexpr int kIndividualTopShift = 28;    // the first half's red, in the block's first word
constexpr int kDifferentialTopShift = 27;
constexpr int kOffsetSteps = 3;            // a searched base moves a step either way, or stays
constexpr int kSearchedBases = 27;         // those steps, channel by channel
// Each table's two steps: a texel takes +small, +large, -small or -large, as its two bits say.
constexpr std::array<std::array<int, kEtcHalves>, kEtcTables> kEtcModifiers{
    {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}}};

using EtcBase = std::array<int, kColorChannels>;

// How one half of a block came out: its error, its modifier table, and each texel's choice.
struct EtcHalf {
  float error = kNoError;
  int table = 0;
  std::array<int, kEtcHalfPixels> choices{};
};

// A whole block as ETC2: its error and the word the card reads (the choices are packed later,
// once the better split is known).
struct EtcCandidate {
  float error = kNoError;
  std::uint32_t high = 0;
  bool stacked = false;
  std::array<EtcHalf, kEtcHalves> halves{};
};

// The texels of one half (0 or 1) of a block, by their place in it: side by side, or stacked
// when `stacked`.
std::array<int, kEtcHalfPixels> half_texels(bool stacked, int half) {
  std::array<int, kEtcHalfPixels> texels{};
  int place = 0;
  for (int y = 0; y < kBlockSide; ++y)
    for (int x = 0; x < kBlockSide; ++x)
      if ((stacked ? y : x) / kEtcHalves == half) texels[place++] = y * kBlockSide + x;
  return texels;
}

Color half_mean(const Block& block, const std::array<int, kEtcHalfPixels>& texels) {
  Color mean{0.0f, 0.0f, 0.0f};
  float weights = 0.0f;
  for (const int texel : texels) {
    weights += block.weights[texel];
    for (int channel = 0; channel < kColorChannels; ++channel)
      mean[channel] += block.weights[texel] * block.colors[texel][channel];
  }
  for (int channel = 0; channel < kColorChannels; ++channel) mean[channel] /= weights;
  return mean;
}

int etc_modifier(int table, int choice) {
  const int step = kEtcModifiers[table][choice % kEtcHalves];
  return choice < kEtcHalves ? step : -step;
}

Color etc_color(const EtcBase& base, int modifier) {
  Color color{};
  for (int channel = 0; channel < kColorChannels; ++channel)
    color[channel] = static_cast<float>(clamped(base[channel] + modifier));
  return color;
}

// A texel's nearest choice in one table, and how far it is.
std::pair<int, float> etc_choice(const Block& block, int texel, const EtcBase& base, int table) {
  int best = 0;
  float best_error = kNoError;
  for (int choice = 0; choice < kEtcChoices; ++choice) {
    const float error =
        squared_error(etc_color(base, etc_modifier(table, choice)), block.colors[texel], block.weights[texel]);
    if (error < best_error) {
      best = choice;
      best_error = error;
    }
  }
  return {best, best_error};
}

EtcHalf etc_half_in_table(const Block& block, const std::array<int, kEtcHalfPixels>& texels, const EtcBase& base,
                          int table) {
  EtcHalf half;
  half.error = 0.0f;
  half.table = table;
  for (int place = 0; place < kEtcHalfPixels; ++place) {
    const auto [choice, error] = etc_choice(block, texels[place], base, table);
    half.choices[place] = choice;
    half.error += error;
  }
  return half;
}

// One half with this base color, in whichever modifier table comes nearest.
EtcHalf best_etc_half(const Block& block, const std::array<int, kEtcHalfPixels>& texels, const EtcBase& base) {
  EtcHalf best;
  for (int table = 0; table < kEtcTables; ++table) {
    const EtcHalf half = etc_half_in_table(block, texels, base, table);
    if (half.error < best.error) best = half;
  }
  return best;
}

EtcBase expand_etc_base(const EtcBase& packed, int bits) {
  EtcBase base{};
  for (int channel = 0; channel < kColorChannels; ++channel) base[channel] = expand_channel(packed[channel], bits);
  return base;
}

EtcBase quantized_etc_base(const Color& color, int bits) {
  EtcBase packed{};
  for (int channel = 0; channel < kColorChannels; ++channel) packed[channel] = quantized(color[channel], bits);
  return packed;
}

// One half in individual mode, and the four-bit base it settled on.
struct IndividualHalf {
  EtcBase packed{};
  EtcHalf half{};
};

// The base a step either way of `mean`, as `steps` counts them out channel by channel.
EtcBase stepped_base(const EtcBase& mean, int steps) {
  EtcBase packed{};
  for (int channel = 0; channel < kColorChannels; ++channel) {
    const int step = steps % kOffsetSteps - 1;
    steps /= kOffsetSteps;
    packed[channel] = std::clamp(mean[channel] + step, 0, (1 << kIndividualBits) - 1);
  }
  return packed;
}

void try_individual_base(const Block& block, const std::array<int, kEtcHalfPixels>& texels, const EtcBase& packed,
                         IndividualHalf& best) {
  const EtcHalf half = best_etc_half(block, texels, expand_etc_base(packed, kIndividualBits));
  if (half.error < best.half.error) best = {packed, half};
}

// Four bits a channel is coarse, so the base is searched a step either way of the half's mean.
IndividualHalf individual_half(const Block& block, const std::array<int, kEtcHalfPixels>& texels) {
  const EtcBase mean = quantized_etc_base(half_mean(block, texels), kIndividualBits);
  IndividualHalf best;
  for (int steps = 0; steps < kSearchedBases; ++steps)
    try_individual_base(block, texels, stepped_base(mean, steps), best);
  return best;
}

// The tables, the split and the mode, as the low byte of an ETC2 block's first word.
std::uint32_t etc_low_byte(const EtcCandidate& candidate, bool differential) {
  std::uint32_t low = static_cast<std::uint32_t>(candidate.halves[0].table << kFirstTableShift);
  low |= static_cast<std::uint32_t>(candidate.halves[1].table << kSecondTableShift);
  if (differential) low |= kDifferentialBit;
  if (candidate.stacked) low |= kStackedBit;
  return low;
}

EtcCandidate finished_candidate(bool stacked, const std::array<EtcHalf, kEtcHalves>& halves, std::uint32_t high,
                                bool differential) {
  EtcCandidate candidate;
  candidate.stacked = stacked;
  candidate.halves = halves;
  candidate.error = halves[0].error + halves[1].error;
  candidate.high = high | etc_low_byte(candidate, differential);
  return candidate;
}

std::uint32_t individual_high(const std::array<EtcBase, kEtcHalves>& packed) {
  std::uint32_t high = 0;
  for (int channel = 0; channel < kColorChannels; ++channel)
    for (int half = 0; half < kEtcHalves; ++half) {
      const int shift = kIndividualTopShift - channel * kBitsPerByte - half * kIndividualBits;
      high |= static_cast<std::uint32_t>(packed[half][channel]) << shift;
    }
  return high;
}

EtcCandidate individual_candidate(const Block& block, bool stacked) {
  std::array<EtcBase, kEtcHalves> packed{};
  std::array<EtcHalf, kEtcHalves> halves{};
  for (int half = 0; half < kEtcHalves; ++half) {
    const IndividualHalf fitted = individual_half(block, half_texels(stacked, half));
    packed[half] = fitted.packed;
    halves[half] = fitted.half;
  }
  return finished_candidate(stacked, halves, individual_high(packed), false);
}

// How far the second half's base sits from the first, channel by channel, held to what three
// signed bits say and to the five-bit range (past it the card would read another ETC2 mode).
EtcBase etc_difference(const EtcBase& first, const EtcBase& second) {
  EtcBase difference{};
  for (int channel = 0; channel < kColorChannels; ++channel) {
    const int wanted = std::clamp(second[channel] - first[channel], kLeastDifference, kMostDifference);
    difference[channel] = std::clamp(wanted, -first[channel], ((1 << kDifferentialBits) - 1) - first[channel]);
  }
  return difference;
}

EtcBase shifted_base(const EtcBase& base, const EtcBase& difference) {
  EtcBase shifted{};
  for (int channel = 0; channel < kColorChannels; ++channel) shifted[channel] = base[channel] + difference[channel];
  return shifted;
}

std::uint32_t differential_high(const EtcBase& first, const EtcBase& difference) {
  std::uint32_t high = 0;
  for (int channel = 0; channel < kColorChannels; ++channel) {
    const int shift = kDifferentialTopShift - channel * kBitsPerByte;
    high |= static_cast<std::uint32_t>(first[channel]) << shift;
    high |= static_cast<std::uint32_t>(difference[channel] & kDifferenceMask) << (shift - kDifferenceBits);
  }
  return high;
}

std::array<EtcHalf, kEtcHalves> differential_halves(const Block& block, bool stacked,
                                                    const std::array<EtcBase, kEtcHalves>& packed) {
  std::array<EtcHalf, kEtcHalves> halves{};
  for (int half = 0; half < kEtcHalves; ++half)
    halves[half] =
        best_etc_half(block, half_texels(stacked, half), expand_etc_base(packed[half], kDifferentialBits));
  return halves;
}

EtcCandidate differential_candidate(const Block& block, bool stacked) {
  const EtcBase first = quantized_etc_base(half_mean(block, half_texels(stacked, 0)), kDifferentialBits);
  const EtcBase second = quantized_etc_base(half_mean(block, half_texels(stacked, 1)), kDifferentialBits);
  const EtcBase difference = etc_difference(first, second);
  const std::array<EtcBase, kEtcHalves> packed{first, shifted_base(first, difference)};
  return finished_candidate(stacked, differential_halves(block, stacked, packed),
                            differential_high(first, difference), true);
}

// One half's choices into the block's second word: each texel's two bits split, the high bits in
// the word's high half and the low bits in its low half, texels running down the columns.
void add_half_choices(std::uint32_t& word, const EtcCandidate& candidate, int half) {
  const auto texels = half_texels(candidate.stacked, half);
  for (int place = 0; place < kEtcHalfPixels; ++place) {
    const int texel = texels[place];
    const int down_column = (texel % kBlockSide) * kBlockSide + texel / kBlockSide;
    const int choice = candidate.halves[half].choices[place];
    if (choice & kEtcHalves) word |= 1u << (kBlockPixels + down_column);
    if (choice & 1) word |= 1u << down_column;
  }
}

std::uint32_t etc_choices_word(const EtcCandidate& candidate) {
  std::uint32_t word = 0;
  for (int half = 0; half < kEtcHalves; ++half) add_half_choices(word, candidate, half);
  return word;
}

void try_etc_candidate(const EtcCandidate& candidate, EtcCandidate& best) {
  if (candidate.error < best.error) best = candidate;
}

ColorBlock encode_etc_color(const Block& block) {
  EtcCandidate best;
  for (const bool stacked : {false, true}) {
    try_etc_candidate(individual_candidate(block, stacked), best);
    try_etc_candidate(differential_candidate(block, stacked), best);
  }
  ColorBlock out{};
  put_big(out.data(), best.high, kWordBytes);
  put_big(out.data() + kWordBytes, etc_choices_word(best), kWordBytes);
  return out;
}

// --- EAC alpha (ETC2 with alpha) ------------------------------------------------------------
// A base alpha, a multiplier and one of sixteen modifier tables; a three-bit choice a texel.

constexpr int kEacTables = 16;
constexpr int kEacChoices = 8;
constexpr int kEacRefinements = 2;
constexpr int kEacIndexBits = 3;
constexpr int kMostMultiplier = 15;
constexpr int kMultiplierReach = 28;  // a table's steps span about this, times the multiplier
constexpr int kMultiplierSearch = 2;  // multipliers tried either side of the one the range asks for
constexpr int kMultiplierTried = 5;
constexpr int kSolidTable = 13;       // the table holding a step of nothing, for a flat alpha
constexpr int kSolidChoice = 4;
constexpr int kEacBaseShift = 56;
constexpr int kEacMultiplierShift = 52;
constexpr int kEacTableShift = 48;
constexpr std::array<std::array<int, kEacChoices>, kEacTables> kEacModifiers{{
    {-3, -6, -9, -15, 2, 5, 8, 14}, {-3, -7, -10, -13, 2, 6, 9, 12}, {-2, -5, -8, -13, 1, 4, 7, 12},
    {-2, -4, -6, -13, 1, 3, 5, 12}, {-3, -6, -8, -12, 2, 5, 7, 11},  {-3, -7, -9, -11, 2, 6, 8, 10},
    {-4, -7, -8, -11, 3, 6, 7, 10}, {-3, -5, -8, -11, 2, 4, 7, 10},  {-2, -6, -8, -10, 1, 5, 7, 9},
    {-2, -5, -8, -10, 1, 4, 7, 9},  {-2, -4, -8, -10, 1, 3, 7, 9},   {-2, -5, -7, -10, 1, 4, 6, 9},
    {-3, -4, -7, -10, 2, 3, 6, 9},  {-1, -2, -3, -10, 0, 1, 2, 9},   {-4, -6, -8, -9, 3, 5, 7, 8},
    {-3, -5, -7, -9, 2, 4, 6, 8},
}};

struct EacCandidate {
  float error = kNoError;
  int base = 0;
  int multiplier = 0;
  int table = 0;
  std::array<int, kBlockPixels> choices{};
};

int eac_value(int base, int multiplier, int table, int choice) {
  return clamped(base + kEacModifiers[table][choice] * multiplier);
}

int eac_choice(const Block& block, int texel, int base, int multiplier, int table) {
  int best = 0;
  for (int choice = 1; choice < kEacChoices; ++choice)
    if (std::abs(eac_value(base, multiplier, table, choice) - block.alpha[texel]) <
        std::abs(eac_value(base, multiplier, table, best) - block.alpha[texel]))
      best = choice;
  return best;
}

std::array<int, kBlockPixels> eac_choices(const Block& block, int base, int multiplier, int table) {
  std::array<int, kBlockPixels> choices{};
  for (int texel = 0; texel < kBlockPixels; ++texel) choices[texel] = eac_choice(block, texel, base, multiplier, table);
  return choices;
}

// The base that centers this table and multiplier on the block's alphas, as chosen.
int eac_base(const Block& block, int multiplier, int table, const std::array<int, kBlockPixels>& choices) {
  int total = 0;
  for (int texel = 0; texel < kBlockPixels; ++texel)
    total += block.alpha[texel] - kEacModifiers[table][choices[texel]] * multiplier;
  return clamped(rounded(static_cast<float>(total) / static_cast<float>(kBlockPixels)));
}

float eac_error(const Block& block, const EacCandidate& candidate) {
  float error = 0.0f;
  for (int texel = 0; texel < kBlockPixels; ++texel) {
    const int apart = eac_value(candidate.base, candidate.multiplier, candidate.table, candidate.choices[texel]) -
                      block.alpha[texel];
    error += static_cast<float>(apart * apart);
  }
  return error;
}

EacCandidate eac_candidate(const Block& block, int multiplier, int table, int mean) {
  EacCandidate candidate;
  candidate.multiplier = multiplier;
  candidate.table = table;
  candidate.base = mean;
  for (int round = 0; round < kEacRefinements; ++round) {
    candidate.choices = eac_choices(block, candidate.base, multiplier, table);
    candidate.base = eac_base(block, multiplier, table, candidate.choices);
  }
  candidate.choices = eac_choices(block, candidate.base, multiplier, table);
  candidate.error = eac_error(block, candidate);
  return candidate;
}

int alpha_mean(const Block& block) {
  int total = 0;
  for (const int alpha : block.alpha) total += alpha;
  return rounded(static_cast<float>(total) / static_cast<float>(kBlockPixels));
}

void try_eac(const Block& block, int wanted, int mean, int tried, EacCandidate& best) {
  const int table = tried / kMultiplierTried;
  const int multiplier = std::clamp(wanted + tried % kMultiplierTried - kMultiplierSearch, 0, kMostMultiplier);
  const EacCandidate candidate = eac_candidate(block, multiplier, table, mean);
  if (candidate.error < best.error) best = candidate;
}

EacCandidate best_eac(const Block& block) {
  const auto [low, high] = std::minmax_element(block.alpha.begin(), block.alpha.end());
  const int wanted = std::max(1, rounded(static_cast<float>(*high - *low) / static_cast<float>(kMultiplierReach)));
  EacCandidate best;
  for (int tried = 0; tried < kEacTables * kMultiplierTried; ++tried)
    try_eac(block, wanted, alpha_mean(block), tried, best);
  return best;
}

std::uint64_t eac_word(const EacCandidate& candidate) {
  std::uint64_t word = static_cast<std::uint64_t>(candidate.base) << kEacBaseShift;
  word |= static_cast<std::uint64_t>(candidate.multiplier) << kEacMultiplierShift;
  word |= static_cast<std::uint64_t>(candidate.table) << kEacTableShift;
  for (int texel = 0; texel < kBlockPixels; ++texel) {
    const int down_column = (texel % kBlockSide) * kBlockSide + texel / kBlockSide;
    const int shift = (kBlockPixels - 1 - down_column) * kEacIndexBits;
    word |= static_cast<std::uint64_t>(candidate.choices[texel]) << shift;
  }
  return word;
}

ColorBlock pack_eac(const EacCandidate& candidate) {
  const std::uint64_t word = eac_word(candidate);
  ColorBlock out{};
  for (int byte = 0; byte < static_cast<int>(out.size()); ++byte)
    out[byte] = static_cast<std::uint8_t>(word >> ((static_cast<int>(out.size()) - 1 - byte) * kBitsPerByte));
  return out;
}

ColorBlock encode_eac_alpha(const Block& block) {
  const auto [low, high] = std::minmax_element(block.alpha.begin(), block.alpha.end());
  if (*low != *high) return pack_eac(best_eac(block));
  EacCandidate flat;
  flat.base = *low;
  flat.table = kSolidTable;
  flat.choices.fill(kSolidChoice);
  return pack_eac(flat);
}

void append_block(std::vector<std::uint8_t>& out, const ColorBlock& block) {
  out.insert(out.end(), block.begin(), block.end());
}

void append_encoded(std::vector<std::uint8_t>& out, GpuBlockFormat format, const Block& block) {
  if (format == GpuBlockFormat::Bc3Rgba) append_block(out, encode_bc_alpha(block));
  if (format == GpuBlockFormat::Etc2Rgba) append_block(out, encode_eac_alpha(block));
  append_block(out, is_bc_format(format) ? encode_bc_color(block) : encode_etc_color(block));
}

}  // namespace

GpuBlockFormat encodable_block_format(const GpuTextureSupport& support, bool has_alpha) {
  if (support.bc) return has_alpha ? GpuBlockFormat::Bc3Rgba : GpuBlockFormat::Bc1Rgb;
  if (support.etc2) return has_alpha ? GpuBlockFormat::Etc2Rgba : GpuBlockFormat::Etc1Rgb;
  return GpuBlockFormat::Rgba8;
}

bool picture_has_alpha(const BlockPictureView& picture) {
  if (!usable(picture) || picture.channels != kRgbaChannels) return false;
  const auto texels = static_cast<std::size_t>(picture.width) * picture.height;
  for (std::size_t texel = 0; texel < texels; ++texel)
    if (picture.pixels[texel * kRgbaChannels + kAlphaChannel] < kOpaque) return true;
  return false;
}

std::size_t encoded_block_bytes(GpuBlockFormat format, int width, int height) {
  if (width <= 0 || height <= 0) return 0;
  const auto blocks = static_cast<std::size_t>(blocks_across(width)) * blocks_across(height);
  return blocks * block_bytes(format);
}

std::vector<std::uint8_t> encode_block_picture(GpuBlockFormat format, const BlockPictureView& picture) {
  if (!usable(picture) || block_bytes(format) == 0) return {};
  std::vector<std::uint8_t> out;
  out.reserve(encoded_block_bytes(format, picture.width, picture.height));
  for (int top = 0; top < picture.height; top += kBlockSide)
    for (int left = 0; left < picture.width; left += kBlockSide)
      append_encoded(out, format, gather(picture, format, left, top));
  return out;
}

}  // namespace redgem
