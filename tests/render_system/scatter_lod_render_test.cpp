// Distance replacements use the same dither in every pass and keep the original copy's position.
// They draw the base level's records over their own distances: a see-through one too, and one
// reaching past the base mesh is not culled with it. A set of one copy shows at every quality.
#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render/quality.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCamera{0.0f, 0.0f, 10.0f};
constexpr float kTakeOver = 8.0f;  // meters where the far mesh begins appearing
constexpr float kTransition = 4.0f;
constexpr float kNearView = 6.0f;  // distances of the copy from the camera
constexpr float kMiddleView = 10.0f;
constexpr float kFarView = 14.0f;
constexpr int kNearMesh = 0;
constexpr int kFarMesh = 1;
constexpr float kGlow = 2.0f;
constexpr float kMostly = 0.9f;  // how much of an unfaded copy a cross-fade must still cover
constexpr float kShare = 0.25f;  // each level supplies at least this share midway through
constexpr float kCenter = 0.5f;
constexpr float kHalfSeen = 0.5f;        // alpha of a see-through far mesh
constexpr float kAside = 30.0f;          // meters: a copy this far left is out of view, its far mesh moved back in
constexpr std::size_t kCoordinates = 3;  // floats a position takes

// A channel well over the other two: the meshes' own colors, not the air's ground under the horizon.
constexpr int kClearly = 32;
bool over(int channel, int other, int another) { return channel > other + kClearly && channel > another + kClearly; }
bool red(::Color c) { return over(c.r, c.g, c.b); }
bool green(::Color c) { return over(c.g, c.r, c.b); }
bool colored(::Color c) { return red(c) || green(c); }

SceneDesc stage_scene(bool same_color) {
  SceneDesc desc;
  const redgem::Color near_color{1.0f, 0.0f, 0.0f, 1.0f};
  const redgem::Color far_color{0.0f, 1.0f, 0.0f, 1.0f};
  desc.materials = {test::glowing_material(near_color, kGlow),
                    test::glowing_material(same_color ? near_color : far_color, kGlow)};
  desc.meshes = {test::cube_mesh(kNearMesh), test::cube_mesh(kFarMesh)};
  desc.nodes = {test::camera_at(kCamera)};
  return desc;
}

Picture draw_copy(RenderStage& stage, float distance, bool lods, bool same_color, const std::string& name) {
  const SceneDesc desc = stage_scene(same_color);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = kNearMesh;
  set.fade = kTransition;
  if (lods) set.lods = {{kFarMesh, kTakeOver}};
  set.places = {redgem::Transform{{0.0f, 0.0f, kCamera.z - distance}, {}, Vec3::one()}};
  scene.scattered().add(set);
  return stage.draw(scene, name);
}

// A cube whose vertices lie `shift` meters along x from its origin.
MeshDesc moved_cube(int material, float shift) {
  MeshDesc mesh = test::cube_mesh(material);
  mesh.bounds = {};
  std::vector<float>& positions = mesh.primitives[0].positions;
  for (std::size_t i = 0; i < positions.size(); i += kCoordinates) {
    positions[i] += shift;
    mesh.bounds.include(vec3_from(&positions[i]));
  }
  return mesh;
}

// One copy at `place`, its far mesh from kTakeOver meters on.
Picture draw_placed(RenderStage& stage, const SceneDesc& desc, Vec3 place, const std::string& name) {
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = kNearMesh;
  set.fade = kTransition;
  set.lods = {{kFarMesh, kTakeOver}};
  set.places = {redgem::Transform{place, {}, Vec3::one()}};
  scene.scattered().add(set);
  return stage.draw(scene, name);
}

}  // namespace

TEST_CASE("scatter LODs draw the near mesh, cross-fade, then draw only the far mesh") {
  RenderStage stage;
  const Picture near = draw_copy(stage, kNearView, true, false, "scatter_lod_near");
  CHECK(red(near.at(kCenter, kCenter)));
  CHECK(near.find(green).count == 0);
  const Picture middle = draw_copy(stage, kMiddleView, true, false, "scatter_lod_transition");
  const auto all = static_cast<float>(middle.find(colored).count);
  REQUIRE(all > 0.0f);
  CHECK(static_cast<float>(middle.find(red).count) > all * kShare);
  CHECK(static_cast<float>(middle.find(green).count) > all * kShare);
  const Picture far = draw_copy(stage, kFarView, true, false, "scatter_lod_far");
  CHECK(green(far.at(kCenter, kCenter)));
  CHECK(far.find(red).count == 0);
}

TEST_CASE("scatter LOD cross-fades keep the same coverage as a single representation") {
  RenderStage stage;
  const Picture original = draw_copy(stage, kMiddleView, false, true, "scatter_lod_original");
  const Picture transition = draw_copy(stage, kMiddleView, true, true, "scatter_lod_coverage");
  const auto whole = static_cast<float>(original.find(red).count);
  REQUIRE(whole > 0.0f);
  CHECK(static_cast<float>(transition.find(red).count) >= whole * kMostly);
  REQUIRE(transition.pixels.size() == original.pixels.size());
  for (std::size_t i = 0; i < original.pixels.size(); ++i) {
    CHECK(transition.pixels[i].r == original.pixels[i].r);
    CHECK(transition.pixels[i].g == original.pixels[i].g);
    CHECK(transition.pixels[i].b == original.pixels[i].b);
  }
}

TEST_CASE("a see-through scatter LOD is drawn over its own distances, not the base level's") {
  SceneDesc desc = stage_scene(false);
  desc.materials[kFarMesh].base_color.a = kHalfSeen;
  desc.materials[kFarMesh].alpha_mode = AlphaMode::Blend;
  RenderStage stage;
  const Picture near = draw_placed(stage, desc, {0.0f, 0.0f, kCamera.z - kNearView}, "scatter_lod_see_through_near");
  CHECK(red(near.at(kCenter, kCenter)));
  CHECK(near.find(green).count == 0);
  const Picture far = draw_placed(stage, desc, {0.0f, 0.0f, kCamera.z - kFarView}, "scatter_lod_see_through_far");
  CHECK(far.find(green).count > 0);
  CHECK(far.find(red).count == 0);
}

TEST_CASE("a scatter LOD reaching past the base mesh is drawn where the base mesh is out of view") {
  SceneDesc desc = stage_scene(false);
  desc.meshes[kFarMesh] = moved_cube(kFarMesh, kAside);
  RenderStage stage;
  const Picture far = draw_placed(stage, desc, {-kAside, 0.0f, kCamera.z - kFarView}, "scatter_lod_reaching");
  CHECK(green(far.at(kCenter, kCenter)));
}

TEST_CASE("a scattered set of one copy shows at every quality, though those below ultra draw only some copies") {
  RenderStage stage;
  for (const QualityPreset preset : {QualityPreset::High, QualityPreset::Medium, QualityPreset::Low}) {
    stage.set_quality(preset_caps(preset));
    const Picture lone = draw_copy(stage, kNearView, false, true, "scatter_lone_copy");
    CAPTURE(static_cast<int>(preset));
    CHECK(red(lone.at(kCenter, kCenter)));
  }
}
