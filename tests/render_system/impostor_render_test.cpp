// Impostors: a mesh far away drawn as its baked pictures on a quad. Its outline matches the
// mesh's, it is baked the same every time, it cross-fades with the mesh without a hole, and a
// far field of copies costs a few triangles a copy instead of the mesh's.
#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>

#include "render/frame_costs.hpp"
#include "render/render_config.hpp"
#include "render_system/render_stage.hpp"
#include "scene/props.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCamera{0.0f, 2.0f, 0.0f};
constexpr float kDistance = 24.0f;      // meters from the camera to the copy watched
constexpr float kImpostorFrom = 12.0f;  // meters out where it is drawn as an impostor
constexpr float kNever = std::numeric_limits<float>::infinity();
constexpr float kFade = 2.0f;
constexpr float kTurn = 35.0f;  // degrees each copy is turned about up: not square to the eye
constexpr float kSize = 3.0f;   // meters across the copy
constexpr int kMesh = 0;
constexpr int kMaterial = 0;
constexpr int kAtlas = 1024;
constexpr int kSettleFrames = 8;               // frames the temporal smoothing takes to settle
constexpr int kDifferent = 24;                 // a channel this far off the empty picture's: something drawn
constexpr float kSilhouetteTolerance = 0.15f;  // share of the mesh's pixels the impostor's may miss by
constexpr float kPlaceTolerance = 0.01f;       // of the picture's width its middle may move by
constexpr float kMostly = 0.85f;               // of the mesh's pixels a cross-fade still covers
constexpr int kRows = 10;                      // the far field: copies a row, and rows
constexpr float kSpacing = 6.0f;
constexpr float kFieldStart = 40.0f;  // meters out the field begins
constexpr std::size_t kSurfaces = static_cast<std::size_t>(GpuPass::Surfaces);
constexpr std::size_t kShadows = static_cast<std::size_t>(GpuPass::Shadows);
constexpr std::size_t kCornersPerTriangle = 3;
constexpr float kFewer = 0.1f;  // the field's triangles with impostors, at most this share

SceneDesc stage_scene(PrimitiveShape shape) {
  SceneDesc desc;
  MaterialDesc material;
  material.base_color = {0.8f, 0.3f, 0.1f, 1.0f};
  desc.materials = {material};
  desc.meshes = {test::shape_mesh(shape, kMaterial)};
  NodeDesc camera = test::camera_at(kCamera);
  camera.local.rotation = quat_look_rotation({0.0f, -0.05f, -1.0f}, Vec3::up());
  desc.nodes = {camera};
  return desc;
}

redgem::Transform copy_at(Vec3 place) {
  return {place, quat_from_euler_degrees({0.0f, kTurn, 0.0f}), Vec3::one() * kSize};
}

ScatterSet copies(float impostor_from, std::vector<redgem::Transform> places) {
  ScatterSet set;
  set.mesh = kMesh;
  set.fade = kFade;
  set.impostor.from = impostor_from;
  set.impostor.atlas = kAtlas;
  set.places = std::move(places);
  return set;
}

Picture settle(RenderStage& stage, const Scene& scene, const std::string& name) {
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

// The picture of one copy kDistance out, its impostor from `impostor_from` (none with kNever, and
// no copy at all when `empty`).
Picture draw_one(RenderStage& stage, PrimitiveShape shape, float impostor_from, const std::string& name,
                 bool empty = false) {
  const SceneDesc desc = stage_scene(shape);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  if (!empty) scene.scattered().add(copies(impostor_from, {copy_at({0.0f, 0.0f, -kDistance})}));
  return settle(stage, scene, name);
}

bool differs(::Color a, ::Color b) {
  return std::abs(a.r - b.r) > kDifferent || std::abs(a.g - b.g) > kDifferent || std::abs(a.b - b.b) > kDifferent;
}

// Where a picture shows something the empty one does not: how many pixels, and where they are on average.
struct Drawn {
  std::size_t count = 0;
  float across = 0.0f;
  float down = 0.0f;  // (0 at its top, 1 at its bottom)
};
Drawn drawn_over(const Picture& picture, const Picture& empty) {
  Drawn drawn;
  const auto width = static_cast<std::size_t>(picture.width);
  double across = 0.0;
  double down = 0.0;
  for (std::size_t i = 0; i < picture.pixels.size(); ++i) {
    if (!differs(picture.pixels[i], empty.pixels[i])) continue;
    ++drawn.count;
    across += static_cast<double>(i % width) / picture.width;
    down += static_cast<double>(i / width) / picture.height;
  }
  if (drawn.count == 0) return drawn;
  drawn.across = static_cast<float>(across / static_cast<double>(drawn.count));
  drawn.down = static_cast<float>(down / static_cast<double>(drawn.count));
  return drawn;
}

void check_silhouette(PrimitiveShape shape, const std::string& name) {
  RenderStage stage;
  const Picture empty = draw_one(stage, shape, kNever, name + "_empty", true);
  const Drawn mesh = drawn_over(draw_one(stage, shape, kNever, name + "_mesh"), empty);
  const Drawn impostor = drawn_over(draw_one(stage, shape, kImpostorFrom, name + "_impostor"), empty);
  REQUIRE(mesh.count > 0);
  const auto missed = std::fabs(static_cast<float>(impostor.count) - static_cast<float>(mesh.count));
  CHECK(missed <= static_cast<float>(mesh.count) * kSilhouetteTolerance);
  CHECK(std::fabs(impostor.across - mesh.across) <= kPlaceTolerance);
}

// A field of kRows by kRows copies from kFieldStart meters out.
std::vector<redgem::Transform> field() {
  std::vector<redgem::Transform> places;
  const float half = kSpacing * static_cast<float>(kRows - 1) * 0.5f;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kRows; ++column) {
      places.push_back(copy_at({column * kSpacing - half, 0.0f, -kFieldStart - row * kSpacing}));
    }
  }
  return places;
}

FrameCost field_cost(float impostor_from) {
  RenderStage stage;
  const SceneDesc desc = stage_scene(PrimitiveShape::Sphere);
  stage.upload(desc);
  stage.set_gpu_timing(true);
  Scene scene = Scene::from_desc(desc);
  scene.scattered().add(copies(impostor_from, field()));
  settle(stage, scene, "impostor_field");
  const GpuTimings timings = stage.gpu_timings();
  REQUIRE(timings.measured);
  return timings.last;
}

// --- Shadows ----------------------------------------------------------------------------------

constexpr Vec3 kShadowEye{0.0f, 10.0f, 0.0f};                 // high enough to see the copy's shadow on the ground
constexpr Vec3 kShadowCopy{0.0f, kSize * kHalf, -kDistance};  // the copy stands on the ground
constexpr Vec3 kToSun{0.7f, 0.6f, 0.2f};                      // (not unit length) low to the right
constexpr float kGroundScale = 10.0f;                         // a 100 m ground: it fills the picture
constexpr int kGroundMesh = 1;
constexpr double kShadowCascades = 4.0;
constexpr double kShadowReach = 60.0;      // meters the sun's shadows reach: past the copy
constexpr float kShadowTolerance = 0.25f;  // share of the mesh's shadow the impostor's may miss by

NodeDesc shadow_camera() {
  NodeDesc camera = test::camera_at(kShadowEye);
  camera.local.rotation = quat_look_rotation(normalize(kShadowCopy - kShadowEye), Vec3::up());
  return camera;
}

NodeDesc ground_node() {
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = kGroundMesh;
  ground.local.scale = Vec3::one() * kGroundScale;
  return ground;
}

NodeDesc sun_node() {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = config::kDefaultSunIntensity / config::kSunStrengthScale;
  sun.local.rotation = quat_look_rotation(-normalize(kToSun), Vec3::up());
  return sun;
}

// The sun alone lights the scene: its shadows are black on the ground.
NodeDesc shadow_environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{props::environment::kShadowCascades, kShadowCascades},
                {props::environment::kShadowDistance, kShadowReach},
                {props::environment::kAmbient, 0.0},
                {props::environment::kAmbientOcclusion, 0.0},
                {props::environment::kBloom, 0.0},
                {props::environment::kFogDensity, 0.0},
                {props::environment::kAtmosphere, false}};
  node.props[props::kEnvironment] = true;
  return node;
}

SceneDesc sunlit_scene() {
  SceneDesc desc = stage_scene(PrimitiveShape::Sphere);
  desc.meshes.push_back(test::shape_mesh(PrimitiveShape::Plane, kMaterial));
  desc.nodes = {shadow_camera(), ground_node(), sun_node(), shadow_environment()};
  return desc;
}

// The sunlit ground with one copy on it (none when `empty`), its impostor from `impostor_from`,
// casting its shadow or not.
Picture draw_sunlit(RenderStage& stage, float impostor_from, bool casts, const std::string& name, bool empty = false) {
  const SceneDesc desc = sunlit_scene();
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set = copies(impostor_from, {copy_at(kShadowCopy)});
  set.cast_shadow = casts;
  scene.scattered().add(set);
  return settle(stage, scene, name);
}

double triangles_of(const MeshDesc& mesh) {
  return static_cast<double>(mesh.primitives.front().indices.size() / kCornersPerTriangle);
}

}  // namespace

TEST_CASE("an impostor far away keeps its mesh's outline, a ball's and a turned box's") {
  check_silhouette(PrimitiveShape::Sphere, "impostor_sphere");
  check_silhouette(PrimitiveShape::Cube, "impostor_cube");
}

TEST_CASE("an impostor is baked the same every time") {
  Picture first;
  {
    RenderStage stage;
    first = draw_one(stage, PrimitiveShape::Cube, kImpostorFrom, "impostor_bake_first");
  }
  RenderStage stage;
  const Picture second = draw_one(stage, PrimitiveShape::Cube, kImpostorFrom, "impostor_bake_second");
  REQUIRE(first.pixels.size() == second.pixels.size());
  std::size_t different = 0;
  for (std::size_t i = 0; i < first.pixels.size(); ++i) different += differs(first.pixels[i], second.pixels[i]) ? 1 : 0;
  CHECK(different == 0);
}

TEST_CASE("a copy cross-fading to its impostor leaves no hole") {
  RenderStage stage;
  const Picture empty = draw_one(stage, PrimitiveShape::Cube, kNever, "impostor_fade_empty", true);
  const Drawn mesh = drawn_over(draw_one(stage, PrimitiveShape::Cube, kNever, "impostor_fade_mesh"), empty);
  // Half way through the cross-fade: the impostor takes over over kFade meters from kDistance - kFade / 2.
  const float midway = kDistance - kFade * 0.5f;
  const Drawn fading = drawn_over(draw_one(stage, PrimitiveShape::Cube, midway, "impostor_fade_midway"), empty);
  REQUIRE(mesh.count > 0);
  CHECK(static_cast<float>(fading.count) >= static_cast<float>(mesh.count) * kMostly);
}

TEST_CASE("a far field drawn as impostors costs a few triangles a copy, its shadows too") {
  const FrameCost meshes = field_cost(kNever);
  const FrameCost impostors = field_cost(kImpostorFrom);
  REQUIRE(meshes.triangles[kSurfaces] > 0);
  CHECK(impostors.triangles[kSurfaces] > 0);
  CHECK(impostors.triangles[kSurfaces] <= meshes.triangles[kSurfaces] * kFewer);
  CHECK(impostors.triangles[kShadows] <= meshes.triangles[kShadows] * kFewer + 1.0);
  MESSAGE("surface triangles: " << meshes.triangles[kSurfaces] << " as meshes, " << impostors.triangles[kSurfaces]
                                << " as impostors");
}

// The shadow map reads only an impostor's cut-out, blended from its pictures nearest the sun: the
// shadow it casts is still the mesh's, as big and where the mesh's falls.
TEST_CASE("an impostor casts its mesh's shadow") {
  RenderStage stage;
  const Picture mesh_unshadowed = draw_sunlit(stage, kNever, false, "impostor_shadow_mesh_none");
  const Drawn mesh = drawn_over(draw_sunlit(stage, kNever, true, "impostor_shadow_mesh"), mesh_unshadowed);
  const Picture unshadowed = draw_sunlit(stage, kImpostorFrom, false, "impostor_shadow_none");
  const Drawn impostor = drawn_over(draw_sunlit(stage, kImpostorFrom, true, "impostor_shadow"), unshadowed);
  REQUIRE(mesh.count > 0);
  const auto missed = std::fabs(static_cast<float>(impostor.count) - static_cast<float>(mesh.count));
  CHECK(missed <= static_cast<float>(mesh.count) * kShadowTolerance);
  CHECK(std::fabs(impostor.across - mesh.across) <= kPlaceTolerance);
  CHECK(std::fabs(impostor.down - mesh.down) <= kPlaceTolerance);
  MESSAGE("shadow pixels: the mesh's " << mesh.count << ", the impostor's " << impostor.count);
}

TEST_CASE("an object asking for an impostor is drawn as one far away") {
  RenderStage stage;
  SceneDesc desc = stage_scene(PrimitiveShape::Sphere);
  const Picture empty = draw_one(stage, PrimitiveShape::Sphere, kNever, "impostor_object_empty", true);
  NodeDesc ball;
  ball.name = "Ball";
  ball.mesh = kMesh;
  ball.local = copy_at({0.0f, 0.0f, -kDistance});
  desc.nodes.push_back(ball);
  stage.upload(desc);
  const Drawn mesh = drawn_over(settle(stage, Scene::from_desc(desc), "impostor_object_mesh"), empty);
  desc.nodes.back().props[props::kImpostorFrom] = static_cast<double>(kImpostorFrom);
  stage.upload(desc);
  stage.set_gpu_timing(true);
  const Drawn impostor = drawn_over(settle(stage, Scene::from_desc(desc), "impostor_object"), empty);
  REQUIRE(mesh.count > 0);
  const auto missed = std::fabs(static_cast<float>(impostor.count) - static_cast<float>(mesh.count));
  CHECK(missed <= static_cast<float>(mesh.count) * kSilhouetteTolerance);
  CHECK(stage.gpu_timings().last.triangles[kSurfaces] <
        triangles_of(test::shape_mesh(PrimitiveShape::Sphere, kMaterial)));
}
