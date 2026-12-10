#pragma once

// An impostor's atlas (scene/impostor.hpp): pictures of a mesh taken from `frames` by `frames`
// directions (the impostor's views) over the upper half of a sphere around it, laid out as a grid by a
// hemi-octahedral map. The grid's middle looks straight down on the mesh, its edges along the
// horizon. Each picture is an orthographic view of the mesh's bounding sphere: its color and
// cut-out in one texture, and in the other its normals (in the mesh's own space) and how far in
// front of the sphere's middle each texel is. A copy is drawn with the three pictures taken
// nearest to the direction it is seen from, blended by how near each is. The shaders
// (shaders/impostor.hpp) keep the same numbers. Pure: no window needed, so it can be tested.

#include <raylib.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/math.hpp"
#include "scene/impostor.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_math {

// Texels kept clear round each picture, so that no neighbor is filtered in: at least
// kLeastImpostorPadding, and a kImpostorPaddingShare-th of a cell. The pictures are read down to
// the smaller copy whose texels are no wider than that (deepest_atlas_level): past it a texel
// would mix two pictures, the cells of a grid that does not divide the side not lining up with it.
inline constexpr int kLeastImpostorPadding = 2;
inline constexpr int kImpostorPaddingShare = 16;
inline constexpr std::size_t kFramesBlended = 3;
inline constexpr int kImpostorChannels = 4;  // RGBA bytes a texel, in both textures

// Meshes an impostor is drawn with are numbered past any scene's: a level of detail names one
// as it names a mesh, and the renderer finds its parts among the impostors.
inline constexpr int kFirstImpostorMesh = 1 << 24;
inline bool is_impostor_mesh(int mesh) { return mesh >= kFirstImpostorMesh; }
inline int impostor_mesh(std::size_t number) { return kFirstImpostorMesh + static_cast<int>(number); }
inline std::size_t impostor_number(int mesh) { return static_cast<std::size_t>(mesh - kFirstImpostorMesh); }

struct ImpostorAtlas {
  int frames = kDefaultImpostorViews;  // pictures along each side of the grid
  int side = kDefaultImpostorAtlas;    // pixels across
};
// Pixels across one picture's cell, and the share of it kept clear along each side.
int cell_side(const ImpostorAtlas& atlas);
int cell_padding(const ImpostorAtlas& atlas);
float cell_inset(const ImpostorAtlas& atlas);
// The smallest copy of the atlas its pictures are read from (0: the atlas itself).
int deepest_atlas_level(const ImpostorAtlas& atlas);
// The share of the atlas's side one cell takes: a little under 1 / frames when the cells do not fill
// it to its edge (a side that frames do not divide).
float cell_share(const ImpostorAtlas& atlas);
// Pixels across the sphere a picture is taken of: the cell without its padding.
int picture_side(const ImpostorAtlas& atlas);

// Screen pixels one pixel of a picture may cover: nearer, the impostor shows blurred and rounder
// than its mesh, and a cross-fade between them shows the mesh's finer edges as a pale ghost.
inline constexpr float kWidestImpostorTexel = 2.0f;
// Meters from which an impostor of a sphere of `radius` meters is sharp enough to be drawn on a
// picture `view_height` pixels high (`tan_half_fov` the tangent of half the view's height): 0 when
// the view is not known yet.
float sharp_impostor_from(const ImpostorAtlas& atlas, float radius, float view_height, float tan_half_fov);
// The picture's height that distance is reckoned for: in steps of kSharpHeightStep pixels, so
// dragging a window's edge does not lay the scattered copies out again every frame.
inline constexpr int kSharpHeightStep = 120;
inline int sharp_view_height(int height) { return height / kSharpHeightStep * kSharpHeightStep; }
// Where a level ends, and what it fades over, for an impostor to start in (Impl::sharp_impostor).
struct LevelEnd {
  float to = 0.0f;  // meters
  float fade = 0.0f;
  float tan_half_fov = 0.0f;
};

// A point of the grid: 0..1 across it each way.
struct GridPoint {
  float u = 0.0f;
  float v = 0.0f;
};
// Where a direction (from the mesh toward the eye) lies on the grid; one below the horizon is
// taken at the horizon.
GridPoint hemi_octahedral(Vec3 toward);
// The direction a point of the grid stands for, of length 1.
Vec3 hemi_direction(GridPoint point);
// The direction the picture in `column`, `row` was taken from.
Vec3 frame_direction(const ImpostorAtlas& atlas, int column, int row);

// How a picture (or the quad drawn) is turned: its right and up across it, and toward the eye.
struct ViewBasis {
  Vec3 right;
  Vec3 up;
  Vec3 toward;
};
ViewBasis view_basis(Vec3 toward);

// One of the pictures a copy is drawn with, and how much of it.
struct FrameWeight {
  int column = 0;
  int row = 0;
  float weight = 0.0f;
};
// The three pictures nearest a direction on the grid, their weights adding up to 1.
std::array<FrameWeight, kFramesBlended> nearest_frames(const ImpostorAtlas& atlas, Vec3 toward);

// The square of the atlas a picture is drawn into, in pixels from its bottom left corner.
struct CellView {
  int x = 0;
  int y = 0;
  int side = 0;
};
CellView frame_view(const ImpostorAtlas& atlas, int column, int row);

// The sphere the pictures are taken of, in the mesh's own space.
struct ImpostorSphere {
  Vec3 center;
  float radius = 0.0f;
};
// Around `bounds`' middle, as far as its farthest vertex (`positions`, xyz each); the bounds' own
// corner when there are none.
ImpostorSphere impostor_sphere(const Bounds& bounds, const std::vector<const float*>& positions,
                               const std::vector<std::size_t>& vertices);

// The orthographic view a picture is taken with: the sphere seen along `basis` from its toward
// side, filling the picture, depths 0 to 1 from its nearest point to its farthest.
Matrix bake_view(const ImpostorSphere& sphere, const ViewBasis& basis);

// What a bake gives: the two textures' texels, rows bottom first.
struct ImpostorPixels {
  std::vector<std::uint8_t> color;    // sRGB color and cut-out
  std::vector<std::uint8_t> surface;  // normal (xyz from 0..1) and depth in front of the middle
};
// Every texel a picture left empty takes its cell's mean color and the normal toward its eye, so
// that its smaller copies do not darken or bend the edges of what was drawn.
void fill_background(ImpostorPixels& pixels, const ImpostorAtlas& atlas);

// The quad an impostor is drawn with: its corners say where they are by their UVs (0 or 1 each).
PrimitiveDesc impostor_quad();

}  // namespace redgem::render_math
