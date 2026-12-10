// System test: a field of scattered copies on flat ground beside a mound, seen from a person's
// height in a 1920 by 1080 picture, as the river showcase is. The camera's ambient occlusion shades
// the crease at the mound's foot as one smooth band. It read each of its pixels between two of the
// depth's texels (its picture is half the depth's size), and rounding took the depth from one or
// the other, column by column: the surfaces it worked out came out tilted in some columns, and the
// sun it lets into a crease cut the band into a comb of square teeth, a black one on a bank, that
// looked like the shadows of the copies around it.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/props.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

// The occlusion is drawn at half of it, not a power of two across. (At 1600 by 900 the rounding
// happened to pick the same texel in every column; the window may be larger than the screen: the
// picture is drawn off screen.)
constexpr int kPictureWidth = 1920;
constexpr int kPictureHeight = 1080;
constexpr Vec3 kEye{0.0f, 1.6f, 6.0f};       // a person's height over the ground
constexpr Vec3 kLookAt{0.0f, 0.3f, -10.0f};  // ahead, over the field
constexpr float kWideGround = 40.0f;         // times the plane's size: ground to the horizon
constexpr Vec3 kToSun{0.0f, 0.8f, 0.6f};     // behind the camera: the copies' shadows fall away from it
constexpr float kSunStrength = 1.0f;
constexpr double kDimAmbient = 1.0;                        // the sky's light, as strong as the sun's
constexpr redgem::Color kGrey{0.25f, 0.25f, 0.25f, 1.0f};  // well under white, so that shade shows
constexpr Vec3 kCopySize{0.15f, 0.6f, 0.15f};              // meters: stems
constexpr int kCopiesAcross = 16;
constexpr int kCopiesDeep = 13;
constexpr float kCopySpacing = 0.8f;  // meters
constexpr float kFieldNearZ = -4.0f;  // where the field begins, 10 m ahead of the eye
// The mound: 1 - r^2 over a square around a disc of radius 1, scaled; it meets the ground in a
// ring, its crease, and its corners reach under the ground.
constexpr int kMoundCells = 24;                 // squares along each side of its grid
constexpr Vec3 kMoundPlace{-4.0f, 0.0f, 3.0f};  // beside the camera, its crease running across the picture
constexpr Vec3 kMoundSize{5.0f, 3.0f, 5.0f};    // meters: its radius, height, radius (steep at its foot: a crease)
constexpr float kBelowCopies = 0.62f;           // the rows from here to the picture's foot show the crease, no copy
// How much the share of a column's brightness the occlusion takes may change from one column to the
// next, as a share of the darkest column's: a smooth band changes it by a small part of that, the
// comb's teeth (over a hundredth) by more than all of it.
constexpr float kMostColumnJump = 0.25f;
constexpr float kSomeCrease = 0.004f;    // the band takes this share of the darkest column at least
constexpr float kEdgeColumns = 0.02f;    // the share of the columns at each side left out: the band ends there
constexpr std::size_t kCoordinates = 3;  // floats a position takes
constexpr int kMaterial = 0;
constexpr int kGroundMesh = 0;
constexpr int kCopyMesh = 1;
constexpr int kMoundMesh = 2;

MeshDesc with_bounds(MeshDesc mesh) {
  for (std::size_t i = 0; i < mesh.primitives[0].positions.size(); i += kCoordinates) {
    mesh.bounds.include(vec3_from(&mesh.primitives[0].positions[i]));
  }
  return mesh;
}

MeshDesc plane_mesh() {
  MeshDesc mesh{"Ground", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}};
  mesh.primitives[0].material = kMaterial;
  return with_bounds(mesh);
}

// -1 to 1 across the mound's grid, at its line `at`.
float mound_across(int at) { return -1.0f + 2.0f * static_cast<float>(at) / static_cast<float>(kMoundCells); }

// The mound's vertex `i`, `j` along its grid's sides: where it is and which way it faces.
void add_mound_vertex(PrimitiveDesc& part, int i, int j) {
  const float x = mound_across(i);
  const float z = mound_across(j);
  const Vec3 facing = normalize(Vec3{2.0f * x, 1.0f, 2.0f * z});
  part.positions.insert(part.positions.end(), {x, 1.0f - x * x - z * z, z});
  part.normals.insert(part.normals.end(), {facing.x, facing.y, facing.z});
}

std::uint32_t mound_vertex(int i, int j) { return static_cast<std::uint32_t>(j * (kMoundCells + 1) + i); }

// Two triangles for each square of the grid, wound to face up.
void add_mound_triangles(PrimitiveDesc& part) {
  for (int j = 0; j < kMoundCells; ++j) {
    for (int i = 0; i < kMoundCells; ++i) {
      part.indices.insert(part.indices.end(), {mound_vertex(i, j), mound_vertex(i, j + 1), mound_vertex(i + 1, j)});
      part.indices.insert(part.indices.end(),
                          {mound_vertex(i + 1, j), mound_vertex(i, j + 1), mound_vertex(i + 1, j + 1)});
    }
  }
}

MeshDesc mound_mesh() {
  PrimitiveDesc part;
  part.material = kMaterial;
  for (int j = 0; j <= kMoundCells; ++j) {
    for (int i = 0; i <= kMoundCells; ++i) add_mound_vertex(part, i, j);
  }
  add_mound_triangles(part);
  return with_bounds(MeshDesc{"Mound", {part}, {}, {}, {}});
}

NodeDesc camera_node() {
  NodeDesc camera = test::camera_at(kEye);
  camera.local.rotation = quat_look_rotation(kLookAt - kEye, Vec3::up());
  return camera;
}

NodeDesc shape_node(const char* name, int mesh, Vec3 position, Vec3 scale) {
  NodeDesc node;
  node.name = name;
  node.mesh = mesh;
  node.local.position = position;
  node.local.scale = scale;
  return node;
}

NodeDesc sun_node() {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = kSunStrength;
  sun.local.rotation = quat_look_rotation(-normalize(kToSun), Vec3::up());
  return sun;
}

// The sun's shadows, the sky's dim light, and the camera's occlusion at `occlusion`; a fixed
// exposure, so that two pictures compare pixel by pixel.
NodeDesc environment_node(double occlusion) {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{props::environment::kAmbient, kDimAmbient}, {props::environment::kAmbientOcclusion, occlusion}};
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "sun_glow"}) node.props[off] = 0.0;
  node.props["atmosphere"] = false;
  node.props[props::environment::kAutoExposure] = false;
  node.props[props::kEnvironment] = true;
  return node;
}

SceneDesc field_scene(double occlusion) {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.materials[kMaterial].base_color = kGrey;
  desc.meshes = {plane_mesh(), test::cube_mesh(kMaterial), mound_mesh()};
  desc.nodes = {camera_node(), shape_node("Ground", kGroundMesh, Vec3::zero(), {kWideGround, 1.0f, kWideGround}),
                shape_node("Mound", kMoundMesh, kMoundPlace, kMoundSize), sun_node(), environment_node(occlusion)};
  return desc;
}

// The stems, row after row away from the camera.
ScatterSet field() {
  ScatterSet set;
  set.mesh = kCopyMesh;
  const float first_x = -kCopySpacing * static_cast<float>(kCopiesAcross - 1) * kHalf;
  for (int row = 0; row < kCopiesDeep; ++row) {
    for (int column = 0; column < kCopiesAcross; ++column) {
      const Vec3 at{first_x + static_cast<float>(column) * kCopySpacing, kCopySize.y * kHalf,
                    kFieldNearZ - static_cast<float>(row) * kCopySpacing};
      set.places.push_back(redgem::Transform{at, {}, kCopySize});
    }
  }
  return set;
}

// The second picture of the field: the first draws the occlusion the second reads.
Picture field_seen(double occlusion, const std::string& name) {
  RenderStage stage(kPictureWidth, kPictureHeight);
  const SceneDesc desc = field_scene(occlusion);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  scene.scattered().add(field());
  stage.draw(scene, name);
  return stage.draw(scene, name);
}

int luma(::Color c) { return c.r + c.g + c.b; }

// The sum of one column's brightness, over the rows below the copies.
double column_luma(const Picture& picture, int x) {
  const auto first_row = static_cast<int>(static_cast<float>(picture.height) * kBelowCopies);
  double total = 0.0;
  for (int y = first_row; y < picture.height; ++y) {
    total += luma(picture.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) +
                                 static_cast<std::size_t>(x)]);
  }
  return total;
}

// For each column, the share of its brightness below the copies that `shut` lacks next to `open`.
std::vector<float> column_dimming(const Picture& open, const Picture& shut) {
  std::vector<float> dimming;
  for (int x = 0; x < open.width; ++x) {
    const double lit = column_luma(open, x);
    dimming.push_back(lit > 0.0 ? static_cast<float>((lit - column_luma(shut, x)) / lit) : 0.0f);
  }
  return dimming;
}

// The most the dimming changes from one column to the next, away from the picture's sides.
float largest_jump(const std::vector<float>& dimming) {
  const auto edge = static_cast<std::size_t>(static_cast<float>(dimming.size()) * kEdgeColumns);
  float largest = 0.0f;
  for (std::size_t x = edge + 1; x + edge < dimming.size(); ++x) {
    largest = std::max(largest, std::abs(dimming[x] - dimming[x - 1]));
  }
  return largest;
}

}  // namespace

TEST_CASE("the camera's occlusion shades a crease beside a scattered field as a smooth band, not a comb") {
  const Picture open = field_seen(0.0, "scatter_shade_off");
  const Picture shut = field_seen(1.0, "scatter_shade_on");
  REQUIRE(open.pixels.size() == shut.pixels.size());
  const std::vector<float> dimming = column_dimming(open, shut);
  const float darkest = *std::max_element(dimming.begin(), dimming.end());
  REQUIRE(darkest > kSomeCrease);
  CHECK(largest_jump(dimming) < darkest * kMostColumnJump);
}
