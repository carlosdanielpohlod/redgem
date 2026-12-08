#pragma once

// An impostor's atlas (scene/impostor.hpp): pictures of a mesh taken from kImpostorFrames by
// kImpostorFrames directions over the upper half of a sphere around it, laid out as a grid by a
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

inline constexpr int kImpostorFrames = 8;   // pictures along each side of the grid
inline constexpr int kImpostorPadding = 2;  // texels kept clear round each picture: no neighbor filters in
inline constexpr std::size_t kFramesBlended = 3;
inline constexpr int kImpostorChannels = 4;  // RGBA bytes a texel, in both textures

// Meshes an impostor is drawn with are numbered past any scene's: a level of detail names one
// as it names a mesh, and the renderer finds its parts among the impostors.
inline constexpr int kFirstImpostorMesh = 1 << 24;
inline bool is_impostor_mesh(int mesh) { return mesh >= kFirstImpostorMesh; }
inline int impostor_mesh(std::size_t number) { return kFirstImpostorMesh + static_cast<int>(number); }
inline std::size_t impostor_number(int mesh) { return static_cast<std::size_t>(mesh - kFirstImpostorMesh); }

struct ImpostorAtlas {
  int frames = kImpostorFrames;
  int side = kDefaultImpostorAtlas;  // pixels across
};
// Pixels across one picture's cell, and the share of it kept clear along each side.
int cell_side(const ImpostorAtlas& atlas);
float cell_inset(const ImpostorAtlas& atlas);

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

// The share of a picture's texels (`count` of them, RGBA) at least `cutoff` opaque, alpha scaled by `scale`.
float coverage(const std::uint8_t* texels, std::size_t count, float cutoff, float scale = 1.0f);
// Keeps what a chain of smaller copies (render_detail::srgb_mip_chain's layout, square, `side`
// across first) shows cut out at `cutoff` as much as the picture: each copy's alpha is scaled
// until as large a share of it is drawn. Averaged as they are, thin leaves and needles would fade
// below the cutoff and vanish from afar.
void keep_coverage(std::vector<std::uint8_t>& chain, int side, int levels, float cutoff);

// The quad an impostor is drawn with: its corners say where they are by their UVs (0 or 1 each).
PrimitiveDesc impostor_quad();

}  // namespace redgem::render_math
