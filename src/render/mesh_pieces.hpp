#pragma once

// A mesh as the pieces it is drawn in. A piece holds at most as many vertices as 16-bit indices
// can name, so a larger primitive is cut up. No graphics card needed, so it can be tested.

#include <cstddef>
#include <vector>

#include "scene/scene_desc.hpp"

namespace redgem {

// How many vertices a primitive's positions make.
std::size_t vertex_count_of(const PrimitiveDesc& primitive);

// The optional data a primitive carries for every one of its vertices (data of another length
// is as good as none).
struct VertexData {
  bool texcoords = false;
  bool texcoords1 = false;  // the second UV set (see PrimitiveDesc::texcoords1)
  bool colors = false;
  bool tangents = false;  // a tangent (xyzw) a vertex (see PrimitiveDesc::tangents)
  bool skin = false;
};

VertexData vertex_data_of(const PrimitiveDesc& primitive);

// Vertices a piece of a primitive too large for one draw holds at most: smaller pieces than a draw
// could hold, so that a view leaves out more of it (render/piece_culling.hpp), for a few more draws.
inline constexpr std::size_t kCutPieceVertices = 8192;
// The most vertices each piece of `primitive` holds: kCutPieceVertices (or `max_vertices`, when
// that is less) when it is too large for one draw and ordered by place (each piece a compact part
// of it), `max_vertices` otherwise.
std::size_t piece_vertices(const PrimitiveDesc& primitive, std::size_t max_vertices);

// Splits a primitive into pieces of at most `max_vertices` vertices each (raylib meshes use 16-bit
// indices). Triangles are kept whole; each piece holds only the vertices its triangles use.
std::vector<PrimitiveDesc> split_primitive(const PrimitiveDesc& primitive, std::size_t max_vertices);

// The pieces a mesh is drawn as, in order: each of its primitives, split where it has more than
// `max_vertices` (into pieces of piece_vertices). The same mesh with its vertices moved gives the same pieces, moved:
// what is on the graphics card and what a reshaped mesh is cut into line up, piece for piece.
std::vector<PrimitiveDesc> mesh_pieces(const MeshDesc& mesh, std::size_t max_vertices);

}  // namespace redgem
