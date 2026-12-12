#include "render/piece_culling.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "render/culling.hpp"
#include "render/instance_records.hpp"

namespace redgem::render_math {
namespace {

constexpr std::size_t kAxes = 3;  // floats a position takes
constexpr std::size_t kX = 0;
constexpr std::size_t kY = 1;
constexpr std::size_t kZ = 2;
constexpr std::size_t kMove = 3;  // the model matrix's column that moves a copy

// Column `column` of a record's model matrix (its first three floats; null when missing).
const float* model_column(const TexelRows& texels, std::size_t record, std::size_t column) {
  return texels.texel(record_texel(record) + column);
}

Vec3 column_vector(const float* column) { return {column[kX], column[kY], column[kZ]}; }

}  // namespace

BoundingSphere piece_sphere(const PrimitiveDesc& piece) {
  Bounds box;
  for (std::size_t at = 0; at + kAxes <= piece.positions.size(); at += kAxes)
    box.include(vec3_from(&piece.positions[at]));
  if (!box.valid) return {};
  return {box.center(), length(box.half_extents())};
}

std::optional<BoundingSphere> placed_sphere(const TexelRows& texels, std::size_t record, const BoundingSphere& sphere) {
  std::array<Vec3, kMove + 1> columns{};
  for (std::size_t column = 0; column <= kMove; ++column) {
    const float* values = model_column(texels, record, column);
    if (values == nullptr) return std::nullopt;
    columns[column] = column_vector(values);
  }
  const Vec3 center =
      columns[kX] * sphere.center.x + columns[kY] * sphere.center.y + columns[kZ] * sphere.center.z + columns[kMove];
  const float scale = std::max({length(columns[kX]), length(columns[kY]), length(columns[kZ])});
  return BoundingSphere{center, sphere.radius * scale};
}

void copies_seeing_piece(const TexelRows& texels, const CopySlots& copies, const BoundingSphere& sphere,
                         const View& view, std::vector<float>& seen) {
  seen.clear();
  const std::vector<float>& slots = *copies.slots;
  for (std::size_t at = copies.first; at < copies.first + copies.count && at < slots.size(); ++at) {
    const auto record = static_cast<std::size_t>(slots[at]);
    const std::optional<BoundingSphere> placed = placed_sphere(texels, record, sphere);
    if (!placed || sphere_in_frustum(view.frustum, placed->center, placed->radius + view.sway))
      seen.push_back(slots[at]);
  }
}

}  // namespace redgem::render_math
