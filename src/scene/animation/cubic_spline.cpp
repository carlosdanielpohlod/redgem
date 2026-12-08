#include "scene/animation/cubic_spline.hpp"

#include <cmath>

namespace redgem {
namespace {

constexpr std::size_t kPartsPerKey = 3;  // in-tangent, value, out-tangent
constexpr std::size_t kInTangent = 0;
constexpr std::size_t kValue = 1;
constexpr std::size_t kOutTangent = 2;
constexpr float kTwo = 2.0f;
constexpr float kThree = 3.0f;

// One stretch of the spline: from key `from` to the next, `width` floats a part.
struct Stretch {
  const std::vector<float>& times;
  const std::vector<float>& values;
  std::size_t width;
  std::size_t from;
};

float part_of(const Stretch& stretch, std::size_t key, std::size_t part, std::size_t i) {
  return stretch.values[(key * kPartsPerKey + part) * stretch.width + i];
}

// The Hermite curve's float `i` at `t` (0 to 1) of the stretch.
float hermite(const Stretch& stretch, std::size_t i, float t) {
  const float span = stretch.times[stretch.from + 1] - stretch.times[stretch.from];
  const float t2 = t * t;
  const float t3 = t2 * t;
  const float start = part_of(stretch, stretch.from, kValue, i);
  const float leaving = part_of(stretch, stretch.from, kOutTangent, i) * span;
  const float end = part_of(stretch, stretch.from + 1, kValue, i);
  const float arriving = part_of(stretch, stretch.from + 1, kInTangent, i) * span;
  return (kTwo * t3 - kThree * t2 + 1.0f) * start + (t3 - kTwo * t2 + t) * leaving + (-kTwo * t3 + kThree * t2) * end +
         (t3 - t2) * arriving;
}

// Scales the last `width` floats to length 1 (all zeros stay so).
void unit_length(std::vector<float>& values, std::size_t width) {
  float squares = 0.0f;
  for (std::size_t i = values.size() - width; i < values.size(); ++i) squares += values[i] * values[i];
  const float scale = squares > 0.0f ? 1.0f / std::sqrt(squares) : 0.0f;
  for (std::size_t i = values.size() - width; i < values.size(); ++i) values[i] *= scale;
}

void add_key(LinearKeys& keys, float time, const std::vector<float>& value, bool unit) {
  keys.times.push_back(time);
  keys.values.insert(keys.values.end(), value.begin(), value.end());
  if (unit) unit_length(keys.values, value.size());
}

// The linear keys of one stretch, its start and the points along it (its end is the next one's start).
void add_stretch(LinearKeys& keys, const Stretch& stretch, bool unit) {
  const float start = stretch.times[stretch.from];
  const float span = stretch.times[stretch.from + 1] - start;
  std::vector<float> value(stretch.width);
  for (std::size_t step = 0; step < kSplineStepsPerKey; ++step) {
    const float t = static_cast<float>(step) / static_cast<float>(kSplineStepsPerKey);
    for (std::size_t i = 0; i < stretch.width; ++i) value[i] = hermite(stretch, i, t);
    add_key(keys, start + span * t, value, unit);
  }
}

// The value of the last key, as it is.
std::vector<float> last_value(const std::vector<float>& values, std::size_t width, std::size_t key) {
  const auto first = values.begin() + static_cast<std::ptrdiff_t>((key * kPartsPerKey + kValue) * width);
  return {first, first + static_cast<std::ptrdiff_t>(width)};
}

bool whole_keys(const std::vector<float>& times, const std::vector<float>& values, std::size_t width) {
  return width > 0 && !times.empty() && values.size() == times.size() * kPartsPerKey * width;
}

}  // namespace

LinearKeys linear_keys_of_spline(const std::vector<float>& times, const std::vector<float>& values, std::size_t width,
                                 bool unit) {
  LinearKeys keys;
  if (!whole_keys(times, values, width)) return keys;
  for (std::size_t from = 0; from + 1 < times.size(); ++from) add_stretch(keys, {times, values, width, from}, unit);
  add_key(keys, times.back(), last_value(values, width, times.size() - 1), unit);
  return keys;
}

}  // namespace redgem
