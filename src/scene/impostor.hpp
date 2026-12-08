#pragma once

// Far copies of a mesh drawn as impostors: a quad turned to the eye that shows pictures of the mesh
// taken from many directions over the upper half of a sphere (render/impostor_atlas.hpp), in place
// of its triangles. A tree a few hundred meters away keeps its look at the cost of two triangles.
// What a scattered set (Scatter.place's impostor_from:) or a placed object (prop `impostor_from`)
// asks for.

#include <limits>

namespace redgem {

// Pixels across an impostor's atlas: the smallest, the usual and the largest a game may ask for.
// Each is a power of two, and the largest keeps a species to two 2048 x 2048 textures.
inline constexpr int kSmallestImpostorAtlas = 256;
inline constexpr int kDefaultImpostorAtlas = 1024;
inline constexpr int kLargestImpostorAtlas = 2048;

// The nearest an object's impostor may take over (meters): nearer, it would never show its mesh.
inline constexpr float kNearestImpostor = 1.0f;

// Whether a game may ask for an atlas `side` pixels across: a power of two within the limits.
bool impostor_atlas_allowed(int side);

struct ImpostorDesc {
  // Meters from the camera where the impostor takes over (over the copies' fade); never: none.
  float from = std::numeric_limits<float>::infinity();
  int atlas = kDefaultImpostorAtlas;  // pixels across its atlas

  bool on() const { return from < std::numeric_limits<float>::infinity(); }
};

}  // namespace redgem
