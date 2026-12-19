// How far the view reaches: to the scene's camera's own far limit, or a kilometer when it has none.
#include <doctest/doctest.h>

#include <cstdlib>
#include <string>

#include "render_system/render_stage.hpp"
#include "scene/scene_config.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr float kAway = 1500.0f;  // meters from the camera to the cube: past the kilometer drawn by default
constexpr float kSide = 400.0f;
constexpr float kPastIt = 3000.0f;
constexpr float kShortOfIt = 1200.0f;
constexpr float kGlow = 2.0f;
constexpr float kMiddle = 0.5f;
constexpr int kClearly = 32;
constexpr float kInsideTheDome = 20.0f;  // meters: nearer than the sky's dome is drawn at
constexpr int kSameColor = 2;            // what a channel may differ by, out of 255

bool red(::Color c) { return c.r > c.g + kClearly && c.r > c.b + kClearly; }

SceneDesc far_cube(float far_plane) {
  SceneDesc desc;
  desc.materials = {test::glowing_material(redgem::Color{1.0f, 0.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc camera = test::camera_at(Vec3{0.0f, 0.0f, kAway});
  camera.camera->far_plane = far_plane;
  NodeDesc cube;
  cube.name = "Cube";
  cube.mesh = 0;
  cube.local.scale = Vec3::one() * kSide;
  // Its own color whatever the air between: what is tested is whether it is drawn.
  NodeDesc air;
  air.name = "Environment";
  air.props = {{"environment", true}, {"atmosphere", false}, {"fog_density", 0.0}};
  desc.nodes = {camera, cube, air};
  return desc;
}

bool seen(RenderStage& stage, float far_plane, const std::string& name) {
  const SceneDesc desc = far_cube(far_plane);
  stage.upload(desc);
  return red(stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle));
}

}  // namespace

TEST_CASE("the view reaches as far as the scene's camera asks, and a kilometer when it does not") {
  RenderStage stage;
  CHECK(seen(stage, kPastIt, "camera_far_past"));
  CHECK_FALSE(seen(stage, kShortOfIt, "camera_far_short"));
  CHECK_FALSE(seen(stage, 0.0f, "camera_far_unset"));  // (nor does the last scene's limit stay)
}

TEST_CASE("a far limit nearer than the sky's dome leaves the sky whole") {
  RenderStage stage;
  SceneDesc desc = far_cube(0.0f);
  desc.nodes.erase(desc.nodes.begin() + 1);  // the sky alone
  stage.upload(desc);
  const ::Color usual = stage.draw(Scene::from_desc(desc), "camera_far_sky").at(kMiddle, kMiddle);
  REQUIRE(usual.r + usual.g + usual.b > kClearly);
  desc.nodes[0].camera->far_plane = kInsideTheDome;
  stage.upload(desc);
  const ::Color cut = stage.draw(Scene::from_desc(desc), "camera_far_sky_near").at(kMiddle, kMiddle);
  CHECK(std::abs(cut.r - usual.r) <= kSameColor);
  CHECK(std::abs(cut.g - usual.g) <= kSameColor);
  CHECK(std::abs(cut.b - usual.b) <= kSameColor);
}
