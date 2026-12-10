#pragma once

// Far copies of a mesh drawn as impostors: a quad turned to the eye that shows pictures of the mesh
// taken from many directions over the upper half of a sphere (render/impostor_atlas.hpp), in place
// of its triangles. A tree a few hundred meters away keeps its look at the cost of two triangles.
// What a scattered set (Scatter.place's impostor_from:) or a placed object (prop `impostor_from`)
// asks for.

#include <limits>

namespace redgem {

// Pixels across an impostor's atlas: the smallest, the usual and the largest a game may ask for.
// Each is a power of two, and the largest keeps a species to two 4096 x 4096 textures.
inline constexpr int kSmallestImpostorAtlas = 256;
inline constexpr int kDefaultImpostorAtlas = 2048;
inline constexpr int kLargestImpostorAtlas = 4096;

// Pictures along each side of an atlas's grid (render/impostor_atlas.hpp): the fewest, the usual
// and the most a game may ask for. More pictures turn more smoothly as the eye goes round a copy;
// each is then smaller. The usual 12 by 12 of the usual atlas are 170 pixels across, a picture
// every 16 degrees or so.
inline constexpr int kFewestImpostorViews = 4;
inline constexpr int kDefaultImpostorViews = 12;
inline constexpr int kMostImpostorViews = 32;
// The fewest pixels across one picture: smaller, a tree is a blur even near where it takes over.
inline constexpr int kSmallestImpostorView = 32;

// The nearest an object's impostor may take over (meters): nearer, it would never show its mesh.
inline constexpr float kNearestImpostor = 1.0f;

// Whether a game may ask for an atlas `side` pixels across: a power of two within the limits.
bool impostor_atlas_allowed(int side);
// Whether a game may ask for `views` pictures along each side of a grid: within the limits, each
// picture of an atlas `side` pixels across at least kSmallestImpostorView across.
bool impostor_views_allowed(int views, int side);
// `views`, or fewer if an atlas `side` pixels across cannot hold that many (the usual grid of a
// small atlas).
int fitted_impostor_views(int views, int side);

struct ImpostorDesc {
  // Meters from the camera where the impostor takes over (over the copies' fade); never: none.
  float from = std::numeric_limits<float>::infinity();
  int atlas = kDefaultImpostorAtlas;  // pixels across its atlas
  int views = kDefaultImpostorViews;  // pictures along each side of its atlas's grid

  bool on() const { return from < std::numeric_limits<float>::infinity(); }
};

}  // namespace redgem
