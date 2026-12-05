#pragma once

// Vertices a model repeats, made one: a file may give each triangle its own three corners (with a
// normal per face, or nearly so), and the graphics card then shades every corner of every
// triangle, three a triangle. Welded, a corner shared by several triangles is shaded once.

#include <cstddef>

#include "scene/scene_desc.hpp"

namespace redgem::mesh_welding {

// Corners at the same place, with the same texture coordinates, color, skin and shape keys, whose
// normals turn less than this from their mean and from the first of them, become one corner with
// that mean normal. Hard
// edges (between faces that turn more) stay sharp.
inline constexpr float kSameNormalDegrees = 15.0f;

// How many vertices a primitive had and has.
struct Welded {
  std::size_t before = 0;
  std::size_t after = 0;
};

// Welds a primitive's vertices, then orders them by when the triangles first use them. Unless
// `keep_triangle_order` (a blended surface, whose triangles are drawn in the file's order), the
// triangles are ordered so that the card reuses the corners it just shaded. A primitive none of
// whose vertices are alike is left as it is, its order too (a terrain's grid relies on it), as is
// one that primitive_shape_problem refuses or whose attributes or shape keys miss vertices.
Welded weld(PrimitiveDesc& primitive, bool keep_triangle_order);

// Welds every mesh of a scene that is played (not one the editor writes back to its file, whose
// vertices must stay the file's), keeping the triangle order of blended and water materials. What all its
// primitives had and have.
Welded weld_meshes(SceneDesc& scene);

// Orders a primitive's vertices by when its triangles first use them, leaving out those none uses.
void keep_used_vertices(PrimitiveDesc& primitive);

// Whether two normals (of any length but zero) turn less than kSameNormalDegrees apart.
bool same_normal(const float* a, const float* b);

}  // namespace redgem::mesh_welding
