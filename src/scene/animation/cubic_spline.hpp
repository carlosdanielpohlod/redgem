#pragma once

// Animation keys with cubic-spline interpolation (glTF's CUBICSPLINE): each key holds an in-tangent,
// a value and an out-tangent, and the curve between two keys is the cubic Hermite spline those
// tangents shape. The keys are kept as they are (values in the channel, tangents beside them) and
// sampled on that curve exactly, so a pose between two keys is the authored one, not a linear step
// towards it.

#include <cstddef>
#include <vector>

namespace redgem {

// A cubic spline's keys taken apart: each key's value, and each key's in- and out-tangents.
struct SplineKeys {
  std::vector<float> values;
  std::vector<float> tangents;  // per key: its in-tangent, then its out-tangent
};

// The keys of a packed spline (`packed`: in-tangent, value and out-tangent of `width` floats each,
// per key, as glTF writes them) taken apart. Keys that do not hold three parts each come back with
// nothing.
SplineKeys spline_keys_of(const std::vector<float>& packed, std::size_t keys, std::size_t width);

// Whether `tangents` holds an in- and an out-tangent of `width` floats for each of `keys` keys:
// the mark of a channel whose keys are joined by their spline, not by straight lines.
bool spline_tangents_fit(const std::vector<float>& tangents, std::size_t keys, std::size_t width);

// The spline's value `t` (0 to 1) of the way through one stretch of it, written to `out` (`width`
// floats). `values` points at the stretch's first key's value (the next key's follows it) and
// `tangents` at that key's in-tangent (its out-tangent, then the next key's in-tangent, follow).
// The tangents are speeds, so they are scaled by `span`, the stretch's length in seconds, as glTF
// says. A rotation's value comes back as authored; scaling it to length 1 is the caller's.
void spline_value_at(const float* values, const float* tangents, std::size_t width, float span, float t, float* out);

}  // namespace redgem
