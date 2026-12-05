#include "scene/mesh_welding.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "core/math.hpp"
#include "scene/gltf/gltf_loader.hpp"
#include "test_support.hpp"

using namespace redgem;
using mesh_welding::weld;

namespace {

using Corner = std::array<float, 3>;
using Triangle = std::array<Corner, 3>;

constexpr float kClose = 1e-5f;
constexpr Corner kUp{0.0f, 1.0f, 0.0f};
constexpr Corner kDown{0.0f, -1.0f, 0.0f};
constexpr Corner kSide{1.0f, 0.0f, 0.0f};

// A flat square of two triangles, given as six corners (each triangle its own three), all facing `normal`.
PrimitiveDesc square_soup(const Corner& normal = kUp) {
  const std::vector<Corner> corners{{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 0}, {1, 0, 1}, {0, 0, 1}};
  PrimitiveDesc soup;
  for (std::uint32_t corner = 0; corner < corners.size(); ++corner) {
    soup.positions.insert(soup.positions.end(), corners[corner].begin(), corners[corner].end());
    soup.normals.insert(soup.normals.end(), normal.begin(), normal.end());
    soup.texcoords.insert(soup.texcoords.end(), {corners[corner][0], corners[corner][2]});
    soup.indices.push_back(corner);
  }
  return soup;
}

std::size_t vertices_of(const PrimitiveDesc& primitive) { return primitive.positions.size() / 3; }

Corner position(const PrimitiveDesc& primitive, std::uint32_t vertex) {
  return {primitive.positions[vertex * 3], primitive.positions[vertex * 3 + 1], primitive.positions[vertex * 3 + 2]};
}

Corner normal(const PrimitiveDesc& primitive, std::uint32_t vertex) {
  return {primitive.normals[vertex * 3], primitive.normals[vertex * 3 + 1], primitive.normals[vertex * 3 + 2]};
}

// The triangles' corners, in the order they are drawn.
std::vector<Triangle> triangles_of(const PrimitiveDesc& primitive) {
  std::vector<Triangle> triangles;
  for (std::size_t at = 0; at < primitive.indices.size(); at += 3) {
    triangles.push_back({position(primitive, primitive.indices[at]), position(primitive, primitive.indices[at + 1]),
                         position(primitive, primitive.indices[at + 2])});
  }
  return triangles;
}

// The same triangles, with each one's corners turned to start at its least and the list sorted.
std::vector<Triangle> shape_of(const PrimitiveDesc& primitive) {
  std::vector<Triangle> triangles = triangles_of(primitive);
  for (Triangle& triangle : triangles) {
    std::rotate(triangle.begin(), std::min_element(triangle.begin(), triangle.end()), triangle.end());
  }
  std::sort(triangles.begin(), triangles.end());
  return triangles;
}

// Turns the normal of vertex `vertex` by `degrees` about the z axis.
void turn_normal(PrimitiveDesc& primitive, std::uint32_t vertex, float degrees) {
  const float radians = degrees_to_radians(degrees);
  primitive.normals[vertex * 3] = -std::sin(radians);
  primitive.normals[vertex * 3 + 1] = std::cos(radians);
}

}  // namespace

TEST_CASE("a square given a triangle's corners apiece is drawn with its four corners, the same triangles") {
  PrimitiveDesc square = square_soup();
  const std::vector<Triangle> before = shape_of(square);
  const mesh_welding::Welded welded = weld(square, false);
  CHECK(welded.before == 6);
  CHECK(welded.after == 4);
  CHECK(vertices_of(square) == 4);
  CHECK(square.normals.size() == square.positions.size());
  CHECK(square.texcoords.size() == 4 * 2);
  CHECK(shape_of(square) == before);
}

TEST_CASE("a blended surface keeps its triangles in the file's order") {
  PrimitiveDesc square = square_soup();
  const std::vector<Triangle> before = triangles_of(square);
  weld(square, true);
  CHECK(vertices_of(square) == 4);
  CHECK(triangles_of(square) == before);
}

TEST_CASE("corners whose normals turn a little apart become one, with their mean normal") {
  PrimitiveDesc square = square_soup();
  constexpr float kLittle = mesh_welding::kSameNormalDegrees / 2.0f;
  turn_normal(square, 3, kLittle);  // the second triangle's first corner, at the first's
  weld(square, false);
  REQUIRE(vertices_of(square) == 4);
  for (std::uint32_t vertex = 0; vertex < 4; ++vertex) {
    if (position(square, vertex) != Corner{0, 0, 0}) continue;
    const Corner mean = normal(square, vertex);
    CHECK(std::atan2(-mean[0], mean[1]) == doctest::Approx(degrees_to_radians(kLittle / 2.0f)).epsilon(kClose));
  }
}

TEST_CASE("a hard edge stays sharp: corners whose normals turn far apart stay apart") {
  PrimitiveDesc square = square_soup();
  turn_normal(square, 3, mesh_welding::kSameNormalDegrees * 2.0f);
  weld(square, false);
  CHECK(vertices_of(square) == 5);
}

TEST_CASE("the two faces of a two-sided sheet stay apart") {
  PrimitiveDesc front = square_soup(kUp);
  const PrimitiveDesc back = square_soup(kDown);
  front.positions.insert(front.positions.end(), back.positions.begin(), back.positions.end());
  front.normals.insert(front.normals.end(), back.normals.begin(), back.normals.end());
  front.texcoords.insert(front.texcoords.end(), back.texcoords.begin(), back.texcoords.end());
  for (const std::uint32_t corner : back.indices) front.indices.push_back(corner + 6);
  weld(front, false);
  CHECK(vertices_of(front) == 8);
}

TEST_CASE("corners at the same place with other texture coordinates, colors or shape keys stay apart") {
  PrimitiveDesc square = square_soup();
  square.texcoords[3 * 2] = 0.5f;  // a seam: the same corner, elsewhere on the texture
  weld(square, false);
  CHECK(vertices_of(square) == 5);

  PrimitiveDesc painted = square_soup();
  painted.colors.assign(6 * 4, 255);
  painted.colors[3 * 4] = 0;
  weld(painted, false);
  CHECK(vertices_of(painted) == 5);
  CHECK(painted.colors.size() == 5 * 4);
}

TEST_CASE("a shape key's deltas follow the corners they move") {
  PrimitiveDesc square = square_soup();
  MorphTarget lift;
  lift.positions.assign(square.positions.size(), 0.0f);
  for (std::size_t vertex = 0; vertex < 6; ++vertex) lift.positions[vertex * 3 + 1] = square.positions[vertex * 3];
  square.targets.push_back(lift);
  weld(square, false);
  REQUIRE(vertices_of(square) == 4);
  REQUIRE(square.targets.front().positions.size() == square.positions.size());
  for (std::uint32_t vertex = 0; vertex < 4; ++vertex) {
    CHECK(square.targets.front().positions[vertex * 3 + 1] == position(square, vertex)[0]);
  }
}

TEST_CASE("the corners no triangle uses are left out") {
  PrimitiveDesc square = square_soup();
  square.positions.insert(square.positions.end(), {5, 5, 5});
  square.normals.insert(square.normals.end(), kSide.begin(), kSide.end());
  square.texcoords.insert(square.texcoords.end(), {0, 0});
  weld(square, false);
  CHECK(vertices_of(square) == 4);
}

TEST_CASE("a primitive whose attributes do not cover every vertex is left as it is") {
  PrimitiveDesc square = square_soup();
  square.texcoords.resize(4);
  const mesh_welding::Welded welded = weld(square, false);
  CHECK(welded.after == welded.before);
  CHECK(vertices_of(square) == 6);
}

TEST_CASE("normals the same or a little apart are the same; a quarter turn apart are not") {
  const Corner little{-std::sin(degrees_to_radians(1.0f)), std::cos(degrees_to_radians(1.0f)), 0.0f};
  CHECK(mesh_welding::same_normal(kUp.data(), kUp.data()));
  CHECK(mesh_welding::same_normal(kUp.data(), little.data()));
  CHECK_FALSE(mesh_welding::same_normal(kUp.data(), kSide.data()));
  CHECK_FALSE(mesh_welding::same_normal(kUp.data(), kDown.data()));
}

TEST_CASE("a played scene's cube keeps its hard edges and its corners as the file has them") {
  constexpr std::size_t kCubeCorners = 6 * 4;
  LoadResult loaded = load_gltf_scene(redgem::test::fixture("hierarchy.glb"));
  REQUIRE(loaded.ok);
  const NodeDesc& child = loaded.scene.nodes[loaded.scene.find_node("Child")];
  const PrimitiveDesc before = loaded.scene.meshes[child.mesh].primitives.at(0);
  const mesh_welding::Welded welded = mesh_welding::weld_meshes(loaded.scene);
  const PrimitiveDesc& cube = loaded.scene.meshes[child.mesh].primitives.at(0);
  CHECK(welded.after == welded.before);
  CHECK(cube.positions.size() == kCubeCorners * 3);
  CHECK(cube.positions == before.positions);
  CHECK(cube.indices == before.indices);
}

TEST_CASE("a played scene welds every mesh, keeping the triangle order of blended materials") {
  SceneDesc scene;
  scene.materials.resize(2);
  scene.materials[1].alpha_mode = AlphaMode::Blend;
  MeshDesc mesh;
  mesh.primitives = {square_soup(), square_soup()};
  mesh.primitives[0].material = 0;
  mesh.primitives[1].material = 1;
  const std::vector<Triangle> blended_order = triangles_of(mesh.primitives[1]);
  scene.meshes.push_back(mesh);
  const mesh_welding::Welded welded = mesh_welding::weld_meshes(scene);
  CHECK(welded.before == 12);
  CHECK(welded.after == 8);
  CHECK(triangles_of(scene.meshes[0].primitives[1]) == blended_order);
}

TEST_CASE("normals of any length are compared by the way they face; a zero normal welds with none") {
  const Corner long_up{0.0f, 2.0f, 0.0f};
  const Corner tilted{-std::sin(degrees_to_radians(50.0f)) * 2.0f, std::cos(degrees_to_radians(50.0f)) * 2.0f, 0.0f};
  const Corner nothing{0.0f, 0.0f, 0.0f};
  CHECK(mesh_welding::same_normal(long_up.data(), kUp.data()));
  CHECK_FALSE(mesh_welding::same_normal(long_up.data(), tilted.data()));
  CHECK_FALSE(mesh_welding::same_normal(nothing.data(), nothing.data()));
}

TEST_CASE("a corner joins a welded one when it faces close to its mean, not only to its first corner") {
  constexpr float kNearlyAll = mesh_welding::kSameNormalDegrees * 0.9f;
  PrimitiveDesc spread = square_soup();
  spread.positions.insert(spread.positions.end(), {0, 0, 0});
  spread.normals.insert(spread.normals.end(), kUp.begin(), kUp.end());
  spread.texcoords.insert(spread.texcoords.end(), {0, 0});
  spread.indices.insert(spread.indices.end(), {6, 1, 2});
  turn_normal(spread, 3, kNearlyAll);   // joins the first corner: their mean turns toward it
  turn_normal(spread, 6, -kNearlyAll);  // close to the first, too far from the mean
  weld(spread, false);
  CHECK(vertices_of(spread) == 5);
}

TEST_CASE("the mean cannot drift corner by corner across a harder edge than the angle") {
  constexpr float kAngle = mesh_welding::kSameNormalDegrees;
  PrimitiveDesc fan = square_soup();
  for (std::uint32_t corner = 0; corner < 2; ++corner) {  // two more corners at the first's place
    fan.positions.insert(fan.positions.end(), {0, 0, 0});
    fan.normals.insert(fan.normals.end(), kUp.begin(), kUp.end());
    fan.texcoords.insert(fan.texcoords.end(), {0, 0});
    fan.indices.insert(fan.indices.end(), {6 + corner, 1, 2});
  }
  // Each within the angle of the mean of those before, the last two beyond it of the first.
  turn_normal(fan, 3, kAngle * 0.9f);
  turn_normal(fan, 6, kAngle * 1.4f);
  turn_normal(fan, 7, kAngle * 1.7f);
  weld(fan, false);
  CHECK(vertices_of(fan) == 5);  // the square's four corners, and one more where the fan turns
}

TEST_CASE("water keeps its triangles in the file's order") {
  SceneDesc scene;
  scene.materials.resize(1);
  scene.materials[0].water.enabled = true;
  MeshDesc mesh;
  mesh.primitives = {square_soup()};
  mesh.primitives[0].material = 0;
  const std::vector<Triangle> order = triangles_of(mesh.primitives[0]);
  scene.meshes.push_back(mesh);
  mesh_welding::weld_meshes(scene);
  CHECK(vertices_of(scene.meshes[0].primitives[0]) == 4);
  CHECK(triangles_of(scene.meshes[0].primitives[0]) == order);
}

TEST_CASE("a primitive without triangles keeps its vertices") {
  PrimitiveDesc square = square_soup();
  square.indices.clear();
  weld(square, false);
  CHECK(vertices_of(square) == 6);
}
