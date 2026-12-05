#pragma once

// Lighter copies of a mesh made when a game loads it (its levels of detail): each about half, a
// quarter and a tenth of its triangles, simplified with meshoptimizer so that the surface, its
// normals and its texture coordinates move as little as they can. Each level says how far its
// surface strayed from the mesh's; the renderer draws it only once that is under a pixel or so
// (see switch_screen_size). A level that strays too far, or loses too much of what it covers (the
// thin blades and cards of foliage collapse), is not made.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "scene/scene_desc.hpp"

namespace redgem::detail_levels {

// How a level is simplified. Locked keeps every vertex on an open edge where it is (a card's
// outline, a blade's edge); Open lets them slide along their edge but keeps the outline's shape;
// Sloppy merges nearby vertices with no regard for the shape, for the farthest level only.
enum class Simplifier { Locked, Open, Sloppy };

// The shares of a mesh's triangles each level aims for, nearest level first.
inline constexpr float kLevelShares[] = {0.5f, 0.25f, 0.1f};
// Meshes with fewer triangles are not worth lighter levels.
inline constexpr std::size_t kLeastTriangles = 128;
// How far a level's surface may stray, as a share of the mesh's largest extent.
inline constexpr float kMostError = 0.05f;
// The least share of the area its triangles cover that a level must keep.
inline constexpr float kLeastArea = 0.8f;
// The largest error on screen a level may show where it takes over, as a share of the view's
// height: a quarter of a pixel of a 1080-pixel-high picture, at the best quality. Lower qualities
// bring the switches nearer (QualityCaps::level_detail): at a quarter of the distance, a pixel.
inline constexpr float kMostScreenError = 0.25f / 1080.0f;

// One level: for each part of the mesh, its triangles as indices into that part's vertices, and
// how far its surface strays from the mesh's (in the mesh's own units).
struct Level {
  std::vector<std::vector<std::uint32_t>> parts;
  float error = 0.0f;
};

// The triangles of `mesh` simplified toward `share` of them by `simplifier`. Empty parts mean the
// simplifier removed every triangle of that part.
Level simplified(const MeshDesc& mesh, float share, Simplifier simplifier);

// Whether a mesh may get levels: rigid (no skeleton, no shape keys), every part drawn opaque or
// cut out (`see_through` says which materials are not), and heavy enough.
bool simplifiable(const MeshDesc& mesh, const std::vector<bool>& see_through);

// How many triangles a level has.
std::size_t triangles(const Level& level);

// The share of the area of `mesh`'s triangles a level's triangles cover.
float area_share(const MeshDesc& mesh, const Level& level);

// Whether a level may be drawn in the mesh's place: lighter than `heavier` triangles, every part
// kept, close enough to the surface and covering enough of it.
bool acceptable(const MeshDesc& mesh, const Level& level, std::size_t heavier);

// The levels of a mesh, nearest first, each lighter than the one before; those found unfit are
// left out (none for a mesh that cannot be simplified).
std::vector<Level> make_levels(const MeshDesc& mesh);

// The share of the view's height a mesh's bounding sphere (`radius`) covers when a level `error`
// off is kMostScreenError off on screen: below it, the level may be drawn.
float switch_screen_size(float error, float radius);

// A mesh drawing `level` of `source`: its parts with only the vertices the level uses, in the
// order its triangles use them, and the source's bounds (levels are culled alike).
MeshDesc level_mesh(const MeshDesc& source, const Level& level, std::size_t number);

}  // namespace redgem::detail_levels
