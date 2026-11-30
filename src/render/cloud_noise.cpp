#include "render/cloud_noise.hpp"

#include <algorithm>
#include <cmath>

#include "core/math.hpp"

namespace redgem::render_math {
namespace {

constexpr int kShapePeriod = 4;   // cells of the broadest shapes across the tile
constexpr int kShapeOctaves = 6;  // each half the size and half as strong as the one before
constexpr int kBillowPeriod = 8;  // cells of the billows across the tile
constexpr int kBillowOctaves = 3;
constexpr float kOctaveGain = 0.5f;
constexpr int kOctaveScale = 2;
constexpr float kNoiseToByte = 255.0f;
constexpr float kShapeContrast = 0.75f;  // gradient noise rarely reaches its ends: spread over 0..1
// Hash constants (a 32-bit integer mix): any odd constants spread the bits well enough.
constexpr std::uint32_t kHashX = 0x8da6b343u;
constexpr std::uint32_t kHashY = 0xd8163841u;
constexpr std::uint32_t kHashMix = 0x27d4eb2du;
constexpr int kHashShift = 15;
constexpr float kHashToUnit = 1.0f / 4294967296.0f;  // 2^-32
constexpr float kFullTurn = kTwo * kPi;
constexpr float kNearestStart = 2.0f;  // more than any distance within a cell's neighbors

float blend(float a, float b, float t) { return a + (b - a) * t; }

int wrapped(int cell, int period) { return ((cell % period) + period) % period; }

// A number 0..1 for a cell of a tile `period` cells across, wrapped so the tile repeats.
float cell_hash(int x, int y, int period, std::uint32_t salt) {
  std::uint32_t h = static_cast<std::uint32_t>(wrapped(x, period)) * kHashX ^
                    static_cast<std::uint32_t>(wrapped(y, period)) * kHashY ^ salt;
  h = (h ^ (h >> kHashShift)) * kHashMix;
  h ^= h >> kHashShift;
  return static_cast<float>(h) * kHashToUnit;
}

// The slope a corner gives at (dx, dy) from it.
float corner_slope(int x, int y, int period, float dx, float dy) {
  const float angle = cell_hash(x, y, period, 0u) * kFullTurn;
  return std::cos(angle) * dx + std::sin(angle) * dy;
}

// The quintic that eases a cell into the next with no kink: 6t^5 - 15t^4 + 10t^3.
constexpr float kFadeFifth = 6.0f;
constexpr float kFadeFourth = 15.0f;
constexpr float kFadeThird = 10.0f;
float fade(float t) { return t * t * t * (t * (t * kFadeFifth - kFadeFourth) + kFadeThird); }

// Octaves of `noise` over a tile, each twice as fine and half as strong; about -1..1 (or 0..1).
template <typename Noise>
float octaves(float x, float y, int period, int count, Noise noise) {
  float sum = 0.0f;
  float weight = 1.0f;
  float total = 0.0f;
  for (int i = 0, scale = 1; i < count; ++i, scale *= kOctaveScale) {
    sum += noise(x * static_cast<float>(scale), y * static_cast<float>(scale), period * scale) * weight;
    total += weight;
    weight *= kOctaveGain;
  }
  return sum / total;
}

std::uint8_t to_byte(float unit) {
  return static_cast<std::uint8_t>(std::lround(std::clamp(unit, 0.0f, 1.0f) * kNoiseToByte));
}

// The distance from (x, y) to the nearest point of the 3 x 3 cells around it.
float nearest_point(float x, float y, int period) {
  const int cx = static_cast<int>(std::floor(x));
  const int cy = static_cast<int>(std::floor(y));
  float nearest = kNearestStart;
  for (int j = -1; j <= 1; ++j) {
    for (int i = -1; i <= 1; ++i) {
      const float px = static_cast<float>(cx + i) + cell_hash(cx + i, cy + j, period, kHashX);
      const float py = static_cast<float>(cy + j) + cell_hash(cx + i, cy + j, period, kHashY);
      nearest = std::min(nearest, std::hypot(px - x, py - y));
    }
  }
  return nearest;
}

}  // namespace

float tiling_noise(float x, float y, int period) {
  const int cx = static_cast<int>(std::floor(x));
  const int cy = static_cast<int>(std::floor(y));
  const float fx = x - static_cast<float>(cx);
  const float fy = y - static_cast<float>(cy);
  const float bottom =
      blend(corner_slope(cx, cy, period, fx, fy), corner_slope(cx + 1, cy, period, fx - 1.0f, fy), fade(fx));
  const float top = blend(corner_slope(cx, cy + 1, period, fx, fy - 1.0f),
                          corner_slope(cx + 1, cy + 1, period, fx - 1.0f, fy - 1.0f), fade(fx));
  return blend(bottom, top, fade(fy));
}

float tiling_cells(float x, float y, int period) { return std::clamp(1.0f - nearest_point(x, y, period), 0.0f, 1.0f); }

std::vector<std::uint8_t> cloud_noise() {
  std::vector<std::uint8_t> texels;
  texels.reserve(static_cast<std::size_t>(kCloudNoiseSide) * kCloudNoiseSide * kCloudNoiseChannels);
  const float cell = 1.0f / static_cast<float>(kCloudNoiseSide);
  for (int y = 0; y < kCloudNoiseSide; ++y) {
    for (int x = 0; x < kCloudNoiseSide; ++x) {
      const float u = (static_cast<float>(x) + kHalf) * cell;
      const float v = (static_cast<float>(y) + kHalf) * cell;
      const float shape = octaves(u * kShapePeriod, v * kShapePeriod, kShapePeriod, kShapeOctaves, tiling_noise);
      const float billow = octaves(u * kBillowPeriod, v * kBillowPeriod, kBillowPeriod, kBillowOctaves, tiling_cells);
      texels.insert(texels.end(), {to_byte(kHalf + shape * kShapeContrast), to_byte(billow), 0, 0});
    }
  }
  return texels;
}

}  // namespace redgem::render_math
