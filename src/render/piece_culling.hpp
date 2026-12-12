#pragma once

// A mesh too large for one draw is cut into pieces (mesh_pieces.hpp), and a played scene's large
// primitives have their triangles ordered by where they are (mesh_welding.hpp's order_by_place), so
// each piece is a compact part of it: a tree's crown apart from its trunk. A pass draws a piece
// only for the copies whose piece it can see, so the crown of a tree the camera stands under, above
// the picture, is not drawn. No window and no graphics card needed, so it can be tested.

#include <cstddef>
#include <optional>
#include <vector>

#include "render/texel_rows.hpp"
#include "render/visibility.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_math {

// The sphere round a piece's vertices, in its mesh's own space (no radius: it has none).
BoundingSphere piece_sphere(const PrimitiveDesc& piece);

// Where a piece's sphere is for the copy whose record is number `record` in `texels`
// (instance_records.hpp): moved, turned and scaled by its model matrix. None past the texels.
std::optional<BoundingSphere> placed_sphere(const TexelRows& texels, std::size_t record, const BoundingSphere& sphere);

// `count` copies: their record numbers are `slots` from `first` on.
struct CopySlots {
  const std::vector<float>* slots = nullptr;
  std::size_t first = 0;
  std::size_t count = 0;
};

// Of the `copies`, the record numbers of those whose piece (`sphere`) is in `view`'s volume, the
// wind's reach (`view.sway`) round it, into `seen` (emptied first). A copy whose record is missing
// counts as seen.
void copies_seeing_piece(const TexelRows& texels, const CopySlots& copies, const BoundingSphere& sphere,
                         const View& view, std::vector<float>& seen);

}  // namespace redgem::render_math
