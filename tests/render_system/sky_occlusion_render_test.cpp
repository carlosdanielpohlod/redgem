// System test: a surface takes the sky's light only from the part of the sky it sees. Ground under
// a broad roof, as in a barn or under a wood's canopy, is lit by the little sky past the roof's
// edges, not by the whole sky; ground beside a tall wall by the half of the sky the wall leaves;
// open ground as before. Near the eye, where the camera's ambient occlusion sees nothing of a roof
// high over it nor of a wall a few meters off.
#include <doctest/doctest.h>
#include <raylib.h>

#include <cstddef>
#include <string>

#include "render/sky_occlusion.hpp"
#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kGroundMaterial = 0;
constexpr int kCoverMaterial = 1;
constexpr std::size_t kCoordinates = 3;  // floats a position takes
constexpr float kGroundSize = 300.0f;    // meters a side
// A roof 4 m up, 30 m across, its middle over the middle of the view.
constexpr Vec3 kRoofAt{0.0f, 4.0f, 0.0f};
constexpr Vec3 kRoofSize{30.0f, 0.3f, 30.0f};
// A wall 20 m tall and 80 m long, 3 m behind the middle of the view.
constexpr Vec3 kWallAt{0.0f, 10.0f, -3.0f};
constexpr Vec3 kWallSize{80.0f, 20.0f, 0.5f};
constexpr Vec3 kEye{0.0f, 1.7f, 6.0f};  // under the roof, looking down at the ground 6 m off
// The sky's views wait for the scene to settle; the camera's ambient occlusion reads the frame before.
constexpr int kFrames = render_math::kSkySettleFrames + render_math::kSkyViews + 2;
constexpr double kRoofedMost = 0.4;     // ground under the roof is at most this bright as open ground
constexpr double kWalledLeast = 0.4;    // ground beside the wall sees about half the sky
constexpr double kWalledMost = 0.85;
constexpr double kOpenAlike = 0.04;     // open ground is as bright as with no occlusion, within this share
constexpr float kMiddleFrom = 0.45f;    // the middle of the picture
constexpr float kMiddleTo = 0.55f;
constexpr float kMiddleStep = 0.01f;

enum class Cover { None, Roof, Wall };

NodeDesc environment(double occlusion) {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{"environment", true},
                {"ambient", 1.0},
                {"ambient_occlusion", occlusion},
                {"bloom", 0.0},
                {"vignette", 0.0},
                {"grain", 0.0},
                {"fog_density", 0.0},
                {"auto_exposure", false},
                {"atmosphere", false},
                {"sky_top", std::string("#6fa0e0")},
                {"sky_horizon", std::string("#ffffff")}};
  return node;
}

// No sun: the light is the sky's alone.
NodeDesc no_sun() {
  NodeDesc node;
  node.name = "Sun";
  node.light = LightDesc{};
  node.light->intensity = 0.0f;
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

// Ground lit by the sky alone, with `cover` over or beside the middle of the view.
SceneDesc ground_under(Cover cover, double occlusion) {
  SceneDesc desc;
  desc.materials = {matte("Ground", {0.5f, 0.5f, 0.5f, 1.0f}), matte("Cover", {0.3f, 0.3f, 0.3f, 1.0f})};
  desc.meshes = {ground_mesh(), test::cube_mesh(kCoverMaterial)};
  desc.nodes = {test::camera_at(kEye), environment(occlusion), no_sun(),
                node_of("Ground", 0, Vec3::zero(), {kGroundSize, 1.0f, kGroundSize})};
  if (cover == Cover::Roof) desc.nodes.push_back(node_of("Roof", 1, kRoofAt, kRoofSize));
  if (cover == Cover::Wall) desc.nodes.push_back(node_of("Wall", 1, kWallAt, kWallSize));
  return desc;
}

// The mean brightness (sum of channels) of the middle of the picture of `desc`, drawn a few frames.
double middle_brightness(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  for (int i = 1; i < kFrames; ++i) stage.draw(scene, name);
  const Picture picture = stage.draw(scene, name);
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

TEST_CASE("ground under a broad roof takes the sky's light only from past the roof's edges") {
  RenderStage stage;
  const double open = middle_brightness(stage, ground_under(Cover::None, 1.0), "sky_occlusion_open");
  const double roofed = middle_brightness(stage, ground_under(Cover::Roof, 1.0), "sky_occlusion_roofed");
  CHECK(open > 0.0);
  CHECK(roofed < open * kRoofedMost);
}

TEST_CASE("ground beside a tall wall takes about the half of the sky's light the wall leaves") {
  RenderStage stage;
  const double open = middle_brightness(stage, ground_under(Cover::None, 1.0), "sky_occlusion_open");
  const double walled = middle_brightness(stage, ground_under(Cover::Wall, 1.0), "sky_occlusion_walled");
  CHECK(walled > open * kWalledLeast);
  CHECK(walled < open * kWalledMost);
}

TEST_CASE("open ground takes the whole sky's light, as with no occlusion") {
  RenderStage stage;
  const double plain = middle_brightness(stage, ground_under(Cover::None, 0.0), "sky_occlusion_plain");
  const double open = middle_brightness(stage, ground_under(Cover::None, 1.0), "sky_occlusion_open");
  CHECK(open > plain * (1.0 - kOpenAlike));
  CHECK(open < plain * (1.0 + kOpenAlike));
}
