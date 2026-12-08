#pragma once

// The meshes of grass blades the graphics card shapes (see blade_look.hpp): each vertex holds, in
// place of a position, the number of its blade, how far along the blade it is (0 at the root, 1 at
// the tip) and its side (-1 or 1 across the blade, 0 for the tip). A card's (a look with cards) are
// the same, but its tip has two sides, as its root does. Pure: no window needed.

#include <cstddef>
#include <string>
#include <vector>

#include "scene/blade_look.hpp"
#include "scene/scatter.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {

inline constexpr int kMostBladeSegments = 8;
inline constexpr int kMostBlades = 4096;

// Vertices and triangles of one blade of `segments` segments: two vertices a segment, then its
// tip; two triangles a segment but the last, which narrows to the tip in one.
std::size_t blade_vertices(int segments);
std::size_t blade_triangles(int segments);
// A card's (BladeLook::cards): two vertices at the start of each segment and two at its tip, and
// two triangles a segment.
std::size_t card_vertices(int segments);
std::size_t card_triangles(int segments);

// The mesh drawing `look`'s blades with `material`, its bounds wide and high enough for every
// blade it may grow (so its copies are culled right).
MeshDesc blade_mesh(const std::string& name, const BladeLook& look, int material);

// Where an encoded vertex says it is: its blade, how far along it, and its side.
struct BladeVertex {
  int blade = 0;
  float along = 0.0f;
  float side = 0.0f;
};
BladeVertex blade_vertex(const PrimitiveDesc& part, std::size_t vertex);

// Empties the blade meshes `gone` drew (its own and its levels') that no set of `sets` draws: a
// removed field's. Their places in `desc` stay (meshes are named by number), with nothing in them,
// and the renderer lets their buffers go (Renderer::follow_new_assets).
void empty_unused_blade_meshes(SceneDesc& desc, const std::vector<ScatterSet>& sets, const ScatterSet& gone);

}  // namespace redgem
