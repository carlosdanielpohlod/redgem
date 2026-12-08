// System test: far from the eye, where the camera's ambient occlusion cannot see what covers a
// surface from above, a surface in the sun's shadow sees only part of the sky: far ground and far
// water under a roof (as under a wood's canopy) are not lit, nor mirror, the whole bright sky.
#include <doctest/doctest.h>
#include <raylib.h>

#include <cstddef>
#include <string>

#include "render_system/render_stage.hpp"
#include "scene/flowing_water.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kGroundMaterial = 0;
constexpr int kRoofMaterial = 1;
constexpr int kWaterMaterial = 2;
constexpr std::size_t kCoordinates = 3;  // floats a position takes
constexpr float kGroundSize = 400.0f;    // meters a side: ground to the horizon
// A broad roof high up (as a wood's canopy), its shadow round the middle of the view: the sun's
// light runs 0.3 m across and 0.4 m back for each meter down.
constexpr Vec3 kRoofAt{-9.0f, 30.0f, 12.0f};
constexpr Vec3 kRoofSize{60.0f, 0.5f, 60.0f};  // meters
constexpr float kEyeSlope = 0.15f;  // meters up for each meter off: under the roof, looking down at the shade
constexpr float kNear = 8.0f;       // meters from the middle of the view
constexpr float kFar = 42.0f;
constexpr double kShadowReach = 150.0;  // meters the sun's shadows reach
constexpr float kWaterLevel = 0.3f;     // meters over the ground
constexpr float kRiverWidth = 18.0f;
constexpr float kRiverReach = 60.0f;       // meters either side of the middle
constexpr double kFarCovered = 0.6;        // far shaded ground is at most this bright as near
constexpr double kFarWaterCovered = 0.35;  // far shaded water is at most this bright as in the open
constexpr float kMiddleFrom = 0.47f;       // the middle of the picture, where its shaded ground is
constexpr float kMiddleTo = 0.53f;
constexpr float kMiddleStep = 0.005f;

NodeDesc environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{"environment", true},
                {"ambient", 1.0},
                {"shadows", 1.0},
                {"ambient_occlusion", 0.0},
                {"bloom", 0.0},
                {"vignette", 0.0},
                {"fog_density", 0.0},
                {"auto_exposure", false},
                {"shadow_distance", kShadowReach},
                {"sky_top", std::string("#6fa0e0")},
                {"sky_horizon", std::string("#ffffff")}};
  return node;
}

NodeDesc sun() {
  NodeDesc node;
  node.name = "Sun";
  node.light = LightDesc{};
  node.light->intensity = 3.0f;
  node.local.rotation = quat_look_rotation(normalize(Vec3{0.3f, -1.0f, -0.4f}), {0.0f, 0.0f, 1.0f});
  return node;
}

MeshDesc ground_mesh() {
  MeshDesc mesh{"Ground", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}};
  mesh.primitives[0].material = kGroundMaterial;
  for (std::size_t i = 0; i < mesh.primitives[0].positions.size(); i += kCoordinates)
    mesh.bounds.include(vec3_from(&mesh.primitives[0].positions[i]));
  return mesh;
}

MaterialDesc matte(const char* name, redgem::Color color) {
  MaterialDesc material;
  material.name = name;
  material.base_color = color;
  material.roughness = 0.9f;
  return material;
}

NodeDesc node_of(const char* name, int mesh, Vec3 position, Vec3 scale) {
  NodeDesc node;
  node.name = name;
  node.mesh = mesh;
  node.local.position = position;
  node.local.scale = scale;
  return node;
}

// Ground to the horizon, the camera `distance` meters off its middle looking down at it, and (`roofed`)
// a roof whose shadow falls on that middle.
SceneDesc covered_ground(float distance, bool roofed) {
  SceneDesc desc;
  desc.materials = {matte("Ground", {0.5f, 0.5f, 0.5f, 1.0f}), matte("Roof", {0.2f, 0.2f, 0.2f, 1.0f}),
                    flowing_material("River", WaterFlow::River, FlowLook{})};
  desc.meshes = {ground_mesh(), test::cube_mesh(kRoofMaterial)};
  desc.nodes = {test::camera_at({0.0f, distance * kEyeSlope, distance}), environment(), sun(),
                node_of("Ground", 0, Vec3::zero(), {kGroundSize, 1.0f, kGroundSize})};
  if (roofed) desc.nodes.push_back(node_of("Roof", 1, kRoofAt, kRoofSize));
  return desc;
}

// The same, with a river across the middle of the view.
SceneDesc covered_river(float distance, bool roofed) {
  SceneDesc desc = covered_ground(distance, roofed);
  const RiverShape river{
      {{{-kRiverReach, kWaterLevel, 0.0f}, kRiverWidth}, {{kRiverReach, kWaterLevel, 0.0f}, kRiverWidth}}, 0.5f, 0.0f};
  desc.meshes.push_back(river_mesh("River", river, kWaterMaterial, {}));
  desc.nodes.push_back(node_of("River", static_cast<int>(desc.meshes.size() - 1), Vec3::zero(), Vec3::one()));
  return desc;
}

// The mean brightness (sum of channels) of the middle of the picture of `desc`.
double middle_brightness(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  const Picture picture = stage.draw(Scene::from_desc(desc), name);
  double sum = 0.0;
  int count = 0;
  for (float down = kMiddleFrom; down < kMiddleTo; down += kMiddleStep) {
    for (float across = kMiddleFrom; across < kMiddleTo; across += kMiddleStep, ++count) {
      const ::Color c = picture.at(across, down);
      sum += c.r + c.g + c.b;
    }
  }
  return sum / count;
}

}  // namespace

TEST_CASE("far ground in the sun's shadow sees only part of the sky, near ground the camera's occlusion sees") {
  RenderStage stage;
  const double near = middle_brightness(stage, covered_ground(kNear, true), "sky_cover_near");
  const double far = middle_brightness(stage, covered_ground(kFar, true), "sky_cover_far");
  CHECK(near > 0.0);
  CHECK(far < near * kFarCovered);
}

TEST_CASE("far water under a roof's shadow mirrors little of the bright sky") {
  RenderStage stage;
  const double open = middle_brightness(stage, covered_river(kFar, false), "sky_cover_water_open");
  const double covered = middle_brightness(stage, covered_river(kFar, true), "sky_cover_water_covered");
  CHECK(open > 0.0);
  CHECK(covered < open * kFarWaterCovered);
}
