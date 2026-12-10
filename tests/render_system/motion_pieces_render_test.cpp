// System test: the motion pass (where things moved from, for temporal anti-aliasing, drawn apart
// from the lit pass as on cards without textures of several samples a pixel) leaves out the pieces
// of a large mesh the camera does not see, as the lit pass does, and draws the same picture.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

#include "render/frame_costs.hpp"
#include "render_system/render_stage.hpp"
#include "scene/mesh_welding.hpp"
#include "scene/props.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr std::size_t kSurfaces = static_cast<std::size_t>(GpuPass::Surfaces);
constexpr std::size_t kMotion = static_cast<std::size_t>(GpuPass::Motion);
constexpr std::uint32_t kSide = 160;  // cards a side of the field: 102400 vertices, more than a piece holds
constexpr std::uint32_t kAxes = 3;    // floats a position takes
constexpr std::uint32_t kTrianglesPerCard = 2;
constexpr float kGlow = 1.0f;
constexpr float kCardSize = 0.8f;             // meters across a card, a meter apart
constexpr float kFarEdge = 1.0f;              // meters along x the field ends at, just past the origin
constexpr float kHalfSide = 80.0f;            // meters: the field runs across the view this far each way
constexpr Vec3 kCameraAt{-4.0f, 4.0f, 0.0f};  // over the field, looking down past its far edge
constexpr int kSettleFrames = 16;             // the frames before have settled by then
// Of the field's triangles, the most the camera's passes draw: it sees the field's far edge only.
constexpr double kSeenShare = 0.5;
constexpr double kChannels = 3.0;
constexpr unsigned char kGreen = 100;  // a pixel this green shows the field
constexpr double kSameLevels = 1.0;    // mean levels a pixel's channels may differ, drawn either way

// A field of small square cards on the ground, x up to kFarEdge and z either side of 0: one mesh, cut into
// pieces by place (as a large imported mesh is), so that a view sees only some of them.
MeshDesc field_of_cards() {
  PrimitiveDesc cards;
  for (std::uint32_t card = 0; card < kSide * kSide; ++card) {
    const float x = kFarEdge - static_cast<float>(card % kSide);
    const float z = static_cast<float>(card / kSide) - kHalfSide;
    const auto first = static_cast<std::uint32_t>(cards.positions.size() / kAxes);
    for (const Vec3 corner :
         {Vec3{0, 0, 0}, Vec3{0, 0, kCardSize}, Vec3{kCardSize, 0, kCardSize}, Vec3{kCardSize, 0, 0}}) {
      cards.positions.insert(cards.positions.end(), {x + corner.x, 0.0f, z + corner.z});
      cards.normals.insert(cards.normals.end(), {0.0f, 1.0f, 0.0f});
    }
    cards.indices.insert(cards.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
  }
  mesh_welding::order_by_place(cards);
  MeshDesc mesh;
  mesh.primitives = {std::move(cards)};
  return mesh;
}

SceneDesc field_scene() {
  SceneDesc desc;
  desc.materials = {test::glowing_material(redgem::Color{0.0f, 1.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {field_of_cards()};
  NodeDesc field;
  field.name = "Field";
  field.mesh = 0;
  NodeDesc environment;
  environment.name = "Environment";
  environment.props["antialias"] = std::string("temporal");
  environment.props["environment"] = true;
  desc.nodes = {test::camera_at(kCameraAt), field, environment};
  return desc;
}

double field_triangles() { return static_cast<double>(kSide * kSide * kTrianglesPerCard); }

// The field settled, the motion drawn by the lit pass or `apart`; the last frame's cost in `cost`.
Picture settled_field(bool apart, FrameCost& cost, const std::string& name) {
  RenderStage stage;
  const SceneDesc desc = field_scene();
  stage.upload(desc);
  stage.draw_motion_apart(apart);
  stage.set_gpu_timing(true);
  const Scene scene = Scene::from_desc(desc);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  Picture picture = stage.draw(scene, name);
  cost = stage.gpu_timings().last;
  return picture;
}

// Whether the picture shows the field anywhere: some pixel is green.
bool shows_field(const Picture& picture) {
  return std::any_of(picture.pixels.begin(), picture.pixels.end(), [](::Color c) { return c.g > kGreen; });
}

// The mean levels a pixel's channels differ by between two pictures.
double mean_difference(const Picture& a, const Picture& b) {
  double total = 0.0;
  for (std::size_t i = 0; i < a.pixels.size(); ++i) {
    total += std::abs(a.pixels[i].r - b.pixels[i].r) + std::abs(a.pixels[i].g - b.pixels[i].g) +
             std::abs(a.pixels[i].b - b.pixels[i].b);
  }
  return total / (static_cast<double>(a.pixels.size()) * kChannels);
}

}  // namespace

TEST_CASE("the motion pass leaves out the pieces of a mesh the camera does not see, and draws the same picture") {
  FrameCost apart;
  const Picture drawn_apart = settled_field(true, apart, "motion_pieces_apart");
  REQUIRE(shows_field(drawn_apart));
  CHECK(apart.triangles[kSurfaces] < field_triangles() * kSeenShare);
  CHECK(apart.triangles[kMotion] > 0.0);
  CHECK(apart.triangles[kMotion] <= apart.triangles[kSurfaces]);  // the lit pass's pieces, no more
  FrameCost in_lit;
  const Picture drawn_in_lit = settled_field(false, in_lit, "motion_pieces_in_lit");
  CHECK(in_lit.triangles[kMotion] == doctest::Approx(0.0));
  REQUIRE(drawn_in_lit.pixels.size() == drawn_apart.pixels.size());
  CHECK(mean_difference(drawn_apart, drawn_in_lit) < kSameLevels);
  MESSAGE("motion pass: " << apart.triangles[kMotion] << " triangles, " << apart.gpu_ms[kMotion] << " ms");
}
