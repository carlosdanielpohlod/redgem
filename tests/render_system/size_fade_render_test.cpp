// A copy that shrinks toward the smallest size a frame draws fades out over a stretch of sizes,
// gone just before the frame leaves it out, instead of popping: a small plant does not pop in as
// one walks toward it. A narrow lens shows those sizes over many pixels.
#include <doctest/doctest.h>

#include <string>

#include "render/visibility.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr float kDistance = 100.0f;        // meters from the camera to the copy
constexpr float kFovDegrees = 2.0f;        // a lens narrow enough that a copy that small covers many pixels
constexpr float kDegree = 0.017453292f;    // radians
constexpr float kCubeRadius = 0.8660254f;  // half the diagonal of a cube a meter across
constexpr float kGlow = 2.0f;
constexpr Vec3 kCamera{0.0f, 0.0f, 0.0f};

// Sizes, in times the smallest angle the frame draws a copy at.
constexpr float kLarge = 3.0f;        // drawn whole
constexpr float kFading = 1.5f;       // partly faded
constexpr float kAtTheEdge = 1.02f;   // still drawn by the frame, but faded away whole
constexpr float kWholeShare = 0.75f;  // a fading copy covers less than this share of its whole self
constexpr float kSomeShare = 0.2f;    // and more than this

constexpr int kClearly = 32;
bool red(::Color c) { return c.r > c.g + kClearly && c.r > c.b + kClearly; }

SceneDesc stage_scene() {
  SceneDesc desc;
  desc.materials = {test::glowing_material({1.0f, 0.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc camera = test::camera_at(kCamera);
  camera.camera.value().fov_y_radians = kFovDegrees * kDegree;
  desc.nodes = {camera};
  return desc;
}

// The red pixels of a scattered cube `size` times the smallest a copy is drawn at.
float red_pixels(RenderStage& stage, float size, const std::string& name) {
  const SceneDesc desc = stage_scene();
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = 0;
  const float scale = size * render_math::kMinVisibleAngle * kDistance / kCubeRadius;
  set.places = {redgem::Transform{{0.0f, 0.0f, -kDistance}, {}, Vec3::one() * scale}};
  scene.scattered().add(set);
  return static_cast<float>(stage.draw(scene, name).find(red).count);
}

}  // namespace

TEST_CASE("a copy shrinking out of sight fades out before it is left out, instead of popping") {
  RenderStage stage;
  const float large = red_pixels(stage, kLarge, "size_fade_large");
  REQUIRE(large > 0.0f);
  // Unfaded it would cover its area: the large one's, shrunk by the square of the sizes.
  const float fading_area = large * (kFading / kLarge) * (kFading / kLarge);
  const float fading = red_pixels(stage, kFading, "size_fade_fading");
  CHECK(fading < fading_area * kWholeShare);
  CHECK(fading > fading_area * kSomeShare);
  CHECK(red_pixels(stage, kAtTheEdge, "size_fade_edge") == 0.0f);
}
