#pragma once

// A far meadow: scattered copies that end at some distance (Scatter.place's cover_from:) hand over
// to the ground layer they grow on, which takes their color from there out, so a field stays green
// to the horizon without its grass drawn there. What the lit shader is told of it per layer (see
// shaders/lit_terrain.hpp), worked out here from each set's color, how much ground it covers and
// where it ends. No window and no graphics card needed, so it can be tested.

#include <array>
#include <vector>

#include "core/math.hpp"
#include "render/terrain_look.hpp"
#include "scene/scatter.hpp"

namespace redgem::render_math {

inline constexpr std::size_t kCoverNumbers = 4;  // a layer's linear red, green, blue, and how much it covers
inline constexpr std::size_t kRangeNumbers = 2;  // where the cover starts and where it is whole, in meters
inline constexpr float kWholeCover = 1.0f;

// What one set brings to its layer: the copies' mean linear color, how much ground they cover
// (square meters, any scale: only shares matter), and the meters over which they fade out.
struct CoverShare {
  int layer = 0;
  Vec3 color;
  float weight = 0.0f;
  float from = 0.0f;
  float to = 0.0f;
};

// Every layer of one terrain: its color past where its copies end, mixed by how much ground each
// set covers, and from where to where it takes over (from the nearest set's fade to the farthest
// set's end). A layer no set covers covers nothing.
struct GroundCover {
  int node = kNoIndex;  // the terrain's
  std::array<float, kCoverNumbers * kMaxTerrainLayers> colors{};
  std::array<float, kRangeNumbers * kMaxTerrainLayers> ranges{};
};
GroundCover ground_cover(int node, const std::vector<CoverShare>& shares);

// A set's share before its mesh's color is known: the terrain and mesh, and the share with the
// set's mean tint for its color (the mesh's color multiplies it once measured).
struct CoverSource {
  int node = kNoIndex;
  int mesh = kNoIndex;
  CoverShare share;
};
// The source of a thinned set that hands over to its layer (it has cover_node and cover_layer),
// its color taken from `mesh` (its farthest level's), of `bounds`.
CoverSource cover_source(const ScatterSet& set, int mesh, const Bounds& bounds);

// How much ground a set's copies cover: as many as there are, each the size of the mesh's
// footprint (its bounds seen from above) times its own scale.
float covered_ground(const ScatterSet& set, const Bounds& bounds);
// A set's own tint, times its copies' mean one.
Vec3 mean_tint(const ScatterSet& set);

}  // namespace redgem::render_math
