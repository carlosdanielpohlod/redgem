#pragma once

// Animation keys with cubic-spline interpolation (glTF's CUBICSPLINE): each key holds an in-tangent,
// a value and an out-tangent, and the curve between two keys is a cubic Hermite spline. They are
// played as linear keys laid closely along that curve, so the rest of the engine (sampling, root
// motion, the network) sees one kind of key.

#include <cstddef>
#include <vector>

namespace redgem {

// Linear keys laid along a cubic spline: their times and values.
struct LinearKeys {
  std::vector<float> times;
  std::vector<float> values;
};

// How many linear keys stand for each stretch between two cubic-spline keys.
inline constexpr std::size_t kSplineStepsPerKey = 8;

// The spline of `times` (seconds, increasing) and `values` (in-tangent, value and out-tangent of
// `width` floats each, per key) as linear keys. `unit`: each value is a rotation (x y z w), scaled
// back to length 1. Keys that do not hold three parts each come back with nothing.
LinearKeys linear_keys_of_spline(const std::vector<float>& times, const std::vector<float>& values, std::size_t width,
                                 bool unit);

}  // namespace redgem
