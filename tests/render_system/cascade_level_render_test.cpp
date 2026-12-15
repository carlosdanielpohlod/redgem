// A farther cascade of the sun's shadows draws its casters' lighter levels of detail: its texels are
// coarser than the nearest one's, so a caster near the camera that both draw is drawn whole only
// by the nearest, and still casts there.
#include <doctest/doctest.h>

#include <cstddef>

#include "render/frame_costs.hpp"
#include "render/render_config.hpp"
#include "render_system/render_stage.hpp"
#include "scene/props.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kEye{0.0f, 2.0f, 0.0f};
constexpr Vec3 kCopy{0.0f, 0.0f, -5.0f};  // 5 meters ahead: well inside the nearest cascade
constexpr float kTakeOver = 7.0f;         // meters where the light level takes over (from the camera)
constexpr int kCascades = 3;
constexpr float kShadowDistance = 120.0f;
constexpr Vec3 kToSun{0.4f, 0.8f, -0.3f};
constexpr int kHeavyMesh = 0;  // a ball: its triangles are what the shadows count
constexpr int kLightMesh = 1;  // a cube's 12
constexpr int kGroundMesh = 2;
constexpr float kGroundScale = 200.0f;
constexpr int kSettleFrames = 4;
constexpr std::size_t kIndicesPerTriangle = 3;
constexpr double kAtMost = 1.5;  // of the ball's triangles: drawn whole once, not once a cascade
constexpr std::size_t kShadows = static_cast<std::size_t>(GpuPass::Shadows);

NodeDesc sun_node() {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = config::kDefaultSunIntensity / config::kSunStrengthScale;
  sun.local.rotation = quat_look_rotation(-normalize(kToSun), Vec3::up());
  return sun;
}

NodeDesc environment_node() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{props::environment::kShadowCascades, static_cast<double>(kCascades)},
                {props::environment::kShadowDistance, static_cast<double>(kShadowDistance)},
                {props::environment::kShadows, 1.0}};
  node.props[props::kEnvironment] = true;
  return node;
}

NodeDesc ground_node() {
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = kGroundMesh;
  ground.local.scale = Vec3::one() * kGroundScale;
  return ground;
}

SceneDesc stage_scene() {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {test::shape_mesh(PrimitiveShape::Sphere, 0), test::shape_mesh(PrimitiveShape::Cube, 0),
                 test::shape_mesh(PrimitiveShape::Plane, 0)};
  NodeDesc camera = test::camera_at(kEye);
  camera.local.rotation = quat_look_rotation(normalize(kCopy - kEye), Vec3::up());
  desc.nodes = {camera, ground_node(), sun_node(), environment_node()};
  return desc;
}

double triangles_of(const MeshDesc& mesh) {
  std::size_t indices = 0;
  for (const auto& primitive : mesh.primitives) indices += primitive.indices.size();
  const std::size_t triangles = indices / kIndicesPerTriangle;
  return static_cast<double>(triangles);
}

// The triangles the sun's shadows cost a frame, with one copy of the ball standing ahead.
double shadow_triangles(RenderStage& stage, const SceneDesc& desc) {
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = kHeavyMesh;
  set.lods = {{kLightMesh, kTakeOver}};
  set.places = {redgem::Transform{kCopy, {}, Vec3::one()}};
  scene.scattered().add(set);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, "cascade_level");
  stage.set_gpu_timing(true);
  stage.draw(scene, "cascade_level");
  return stage.gpu_timings().last.triangles[kShadows];
}

}  // namespace

TEST_CASE("a caster near the camera is drawn whole by the nearest cascade only, lighter by the farther") {
  RenderStage stage;
  const SceneDesc desc = stage_scene();
  const double ball = triangles_of(desc.meshes[kHeavyMesh]);
  const double drawn = shadow_triangles(stage, desc);
  CHECK(drawn >= ball);           // the nearest cascade casts its whole shape
  CHECK(drawn < ball * kAtMost);  // the next one its lighter level
}
