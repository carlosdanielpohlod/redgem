#include "render/piece_culling.hpp"

#include <doctest/doctest.h>

#include <raymath.h>

#include <cstdint>
#include <vector>

#include "render/culling.hpp"
#include "render/instance_records.hpp"
#include "render/mesh_pieces.hpp"
#include "scene/mesh_welding.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::render_math;
using redgem::test::kTolerance;

namespace {

constexpr int kSide = 120;        // cards a side of the field: 14400 of them, 57600 vertices
constexpr float kSpacing = 1.0f;  // meters between cards
constexpr std::size_t kPieceVertices = 4096;
constexpr float kCardSize = 0.2f;

// A field of small square cards, given in a scrambled order (as a tree's leaves come): each card's
// own four corners, two triangles.
PrimitiveDesc scrambled_cards() {
  PrimitiveDesc cards;
  const std::uint32_t count = kSide * kSide;
  for (std::uint32_t at = 0; at < count; ++at) {
    const std::uint32_t card = (at * 7919u) % count;  // (a prime step visits every card once)
    const float x = static_cast<float>(card % kSide) * kSpacing;
    const float z = static_cast<float>(card / kSide) * kSpacing;
    const auto first = static_cast<std::uint32_t>(cards.positions.size() / 3);
    for (const auto& corner :
         {Vec3{0, 0, 0}, Vec3{kCardSize, 0, 0}, Vec3{kCardSize, 0, kCardSize}, Vec3{0, 0, kCardSize}}) {
      cards.positions.insert(cards.positions.end(), {x + corner.x, 0.0f, z + corner.z});
      cards.normals.insert(cards.normals.end(), {0.0f, 1.0f, 0.0f});
    }
    cards.indices.insert(cards.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
  }
  return cards;
}

float mean_piece_radius(const PrimitiveDesc& primitive) {
  const std::vector<PrimitiveDesc> pieces = split_primitive(primitive, kPieceVertices);
  float sum = 0.0f;
  for (const PrimitiveDesc& piece : pieces) sum += piece_sphere(piece).radius;
  return sum / static_cast<float>(pieces.size());
}

// Frame texels holding one record for each of `places`, a copy moved there and scaled `scale`.
TexelRows records_at(const std::vector<Vec3>& places, float scale = 1.0f) {
  TexelRows texels;
  for (std::size_t record = 0; record < places.size(); ++record) {
    const Matrix model = MatrixMultiply(MatrixScale(scale, scale, scale),
                                        MatrixTranslate(places[record].x, places[record].y, places[record].z));
    write_instance(texels, record, model, InstanceLook{});
  }
  return texels;
}

// Looking down -z from the origin, 90 degrees wide, out to 100 m.
View view_ahead() {
  const Matrix projection = MatrixPerspective(90.0 * DEG2RAD, 1.0, 0.1, 100.0);
  const Matrix look = MatrixLookAt({0, 0, 0}, {0, 0, -1}, {0, 1, 0});
  View view;
  view.frustum = frustum_from_matrix(MatrixToFloatV(MatrixMultiply(look, projection)).v);
  return view;
}

}  // namespace

TEST_CASE("a large primitive ordered by place is cut into compact pieces") {
  PrimitiveDesc cards = scrambled_cards();
  const float scrambled = mean_piece_radius(cards);
  const std::size_t triangles = cards.indices.size();
  mesh_welding::order_by_place(cards);
  CHECK(cards.indices.size() == triangles);
  CHECK(mean_piece_radius(cards) < scrambled * 0.5f);  // (scrambled, every piece spans the field)
}

TEST_CASE("only primitives too large for one draw, and not see-through ones, are ordered by place") {
  SceneDesc scene;
  scene.materials.resize(2);
  scene.materials[1].alpha_mode = AlphaMode::Blend;
  MeshDesc mesh;
  mesh.primitives = {scrambled_cards(), scrambled_cards()};
  mesh.primitives[1].material = 1;
  scene.meshes.push_back(mesh);
  SceneDesc fitting = scene;
  const std::vector<std::uint32_t> before = mesh.primitives[0].indices;
  mesh_welding::order_large_by_place(scene, kPieceVertices);
  CHECK(scene.meshes[0].primitives[0].indices != before);
  CHECK(scene.meshes[0].primitives[1].indices == before);  // blended: drawn in the file's order
  mesh_welding::order_large_by_place(fitting, fitting.meshes[0].primitives[0].positions.size());
  CHECK(fitting.meshes[0].primitives[0].indices == before);  // fits one draw
}

TEST_CASE("a piece's sphere is moved and scaled with each copy's record") {
  const TexelRows texels = records_at({{10.0f, 0.0f, 0.0f}}, 2.0f);
  const auto placed = placed_sphere(texels, 0, BoundingSphere{{1.0f, 0.0f, 0.0f}, 0.5f});
  REQUIRE(placed);
  CHECK(placed->center.x == doctest::Approx(12.0f).epsilon(kTolerance));
  CHECK(placed->radius == doctest::Approx(1.0f).epsilon(kTolerance));
  CHECK_FALSE(placed_sphere(texels, 5000, BoundingSphere{}));  // no such record
}

TEST_CASE("a piece is drawn only for the copies whose piece is in view") {
  const TexelRows texels = records_at({{0, 0, -10}, {0, 0, 10}, {0, 30, -10}, {0, 0, -50}});
  const std::vector<float> slots{0, 1, 2, 3};
  const BoundingSphere crown{{0.0f, 0.0f, 0.0f}, 2.0f};
  std::vector<float> seen;
  View view = view_ahead();
  copies_seeing_piece(texels, {&slots, 0, slots.size()}, crown, view, seen);
  CHECK(seen == std::vector<float>{0, 3});  // behind the eye, and high above the view: left out
  view.sway = 30.0f;                        // the wind may carry it that far
  copies_seeing_piece(texels, {&slots, 2, 1}, crown, view, seen);
  CHECK(seen == std::vector<float>{2});
}

TEST_CASE("a primitive ordered by place and too large for one draw is cut into smaller pieces") {
  PrimitiveDesc cards = scrambled_cards();
  const std::size_t vertices = cards.positions.size() / 3;
  CHECK(piece_vertices(cards, vertices - 1) == vertices - 1);  // not ordered: cut only as a draw needs
  mesh_welding::order_by_place(cards);
  CHECK(piece_vertices(cards, vertices) == vertices);  // it fits: not cut
  CHECK(piece_vertices(cards, vertices - 1) == kCutPieceVertices);
  CHECK(piece_vertices(cards, kPieceVertices) == kPieceVertices);  // (a draw holds less than that)
}

TEST_CASE("a primitive its bones move is not ordered by place: its pieces would not stay where they were") {
  PrimitiveDesc cards = scrambled_cards();
  cards.joints.assign(cards.positions.size() / 3 * 4, 0);
  cards.weights.assign(cards.positions.size() / 3 * 4, 0.25f);
  const std::vector<std::uint32_t> before = cards.indices;
  mesh_welding::order_by_place(cards);
  CHECK(cards.indices == before);
  CHECK_FALSE(cards.ordered_by_place);
}
