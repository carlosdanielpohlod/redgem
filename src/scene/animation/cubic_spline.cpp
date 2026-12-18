#include "scene/animation/cubic_spline.hpp"

namespace redgem {
namespace {

constexpr std::size_t kPartsPerKey = 3;  // in-tangent, value, out-tangent
constexpr std::size_t kTangentsPerKey = 2;
constexpr std::size_t kValuePart = 1;
constexpr float kTwo = 2.0f;
constexpr float kThree = 3.0f;

// The cubic Hermite basis at `t`: how much of the start value, its out-tangent, the end value and
// its in-tangent the curve there is made of.
struct Basis {
  float start;
  float leaving;
  float end;
  float arriving;
};

Basis basis_at(float t) {
  const float t2 = t * t;
  const float t3 = t2 * t;
  return {kTwo * t3 - kThree * t2 + 1.0f, t3 - kTwo * t2 + t, -kTwo * t3 + kThree * t2, t3 - t2};
}

bool whole_keys(const std::vector<float>& packed, std::size_t keys, std::size_t width) {
  return width > 0 && keys > 0 && packed.size() == keys * kPartsPerKey * width;
}

// `width` floats of `packed` from float `first`, put on the end of `out`.
void take_part(const std::vector<float>& packed, std::size_t first, std::size_t width, std::vector<float>& out) {
  const auto begin = packed.begin() + static_cast<std::ptrdiff_t>(first);
  out.insert(out.end(), begin, begin + static_cast<std::ptrdiff_t>(width));
}

}  // namespace

SplineKeys spline_keys_of(const std::vector<float>& packed, std::size_t keys, std::size_t width) {
  SplineKeys taken;
  if (!whole_keys(packed, keys, width)) return taken;
  taken.values.reserve(keys * width);
  taken.tangents.reserve(keys * kTangentsPerKey * width);
  for (std::size_t key = 0; key < keys; ++key) {
    const std::size_t first = key * kPartsPerKey * width;
    // In-tangent, value, out-tangent.
    take_part(packed, first, width, taken.tangents);
    take_part(packed, first + kValuePart * width, width, taken.values);
    take_part(packed, first + kTangentsPerKey * width, width, taken.tangents);
  }
  return taken;
}

bool spline_tangents_fit(const std::vector<float>& tangents, std::size_t keys, std::size_t width) {
  return width > 0 && keys > 0 && tangents.size() == keys * kTangentsPerKey * width;
}

void spline_value_at(const float* values, const float* tangents, std::size_t width, float span, float t, float* out) {
  const Basis basis = basis_at(t);
  // The first key's out-tangent, and the next key's in-tangent.
  const float* leaving = tangents + width;
  const float* arriving = tangents + kTangentsPerKey * width;
  for (std::size_t i = 0; i < width; ++i)
    out[i] = basis.start * values[i] + basis.leaving * leaving[i] * span + basis.end * values[width + i] +
             basis.arriving * arriving[i] * span;
}

}  // namespace redgem
