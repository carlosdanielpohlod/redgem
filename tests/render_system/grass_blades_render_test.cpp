// Blade meshes: the vertex shader grows each blade from the patch's look and where it stands.
#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/blade_mesh.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCamera{0.0f, 1.2f, 2.5f};
constexpr int kMaterial = 0;
constexpr float kGlow = 2.0f;
constexpr int kBlades = 48;
constexpr int kSegments = 4;
constexpr float kWidth = 0.03f;
constexpr float kAside = 0.37f;   // meters a second patch stands from the first
constexpr float kShare = 0.25f;   // of the blades a lighter level keeps
constexpr int kRows = 3;          // a field of kRows by kRows patches, so a few blades more or less hardly count
constexpr float kRowStep = 0.6f;  // meters
constexpr Vec3 kFieldCamera{0.0f, 2.0f, 3.5f};
constexpr std::size_t kLeastChanged = 50;  // pixels two patches must differ in

constexpr int kClearly = 32;
bool green(::Color c) { return c.g > c.r + kClearly && c.g > c.b + kClearly; }

BladeLook look_of(int blades, float widen) {
  BladeLook look;
  look.blades = blades;
  look.segments = kSegments;
  look.width = kWidth;
  look.widen = widen;
  return look;
}

Picture draw_patches(RenderStage& stage, const BladeLook& look, const std::vector<Vec3>& places, Vec3 camera,
                     const std::string& name) {
  SceneDesc desc;
  desc.materials = {test::glowing_material({0.0f, 1.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {blade_mesh("Blades", look, kMaterial)};
  desc.nodes = {test::camera_at(camera)};
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = 0;
  for (const Vec3& place : places) set.places.push_back(redgem::Transform{place, {}, Vec3::one()});
  scene.scattered().add(set);
  return stage.draw(scene, name);
}

Picture draw_patch(RenderStage& stage, const BladeLook& look, float x, const std::string& name) {
  return draw_patches(stage, look, {{x, 0.0f, 0.0f}}, kCamera, name);
}

Picture draw_field(RenderStage& stage, const BladeLook& look, const std::string& name) {
  std::vector<Vec3> places;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kRows; ++column)
      places.push_back(
          {(static_cast<float>(column) - 1.0f) * kRowStep, 0.0f, (static_cast<float>(row) - 1.0f) * kRowStep});
  }
  return draw_patches(stage, look, places, kFieldCamera, name);
}

std::size_t differing(const Picture& one, const Picture& other) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < one.pixels.size(); ++i) count += green(one.pixels[i]) != green(other.pixels[i]) ? 1 : 0;
  return count;
}

}  // namespace

TEST_CASE("a blade patch draws its blades standing up from where it is placed") {
  RenderStage stage;
  const Picture patch = draw_patch(stage, look_of(kBlades, 1.0f), 0.0f, "grass_blades_patch");
  const Picture::Found found = patch.find(green);
  CHECK(found.count > 0);
  CHECK(found.across == doctest::Approx(0.5f).epsilon(0.2f));
}

TEST_CASE("blade meshes readied ahead of their scene still grow blades") {
  RenderStage stage;
  SceneDesc desc;
  desc.materials = {test::glowing_material({0.0f, 1.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {blade_mesh("Blades", look_of(kBlades, 1.0f), kMaterial)};
  desc.nodes = {test::camera_at(kCamera)};
  constexpr int kScene = 1;
  constexpr std::size_t kAllAtOnce = std::size_t{1} << 30;
  REQUIRE(stage.stage(desc, kScene, kAllAtOnce));
  stage.upload(desc, kScene);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = 0;
  set.places = {redgem::Transform{{0.0f, 0.0f, 0.0f}, {}, Vec3::one()}};
  scene.scattered().add(set);
  const Picture staged = stage.draw(scene, "grass_blades_staged");
  const Picture::Found found = staged.find(green);
  CHECK(found.count > 0);
  CHECK(found.across == doctest::Approx(0.5f).epsilon(0.2f));
}

TEST_CASE("patches standing elsewhere grow other blades") {
  RenderStage stage;
  const Picture here = draw_patch(stage, look_of(kBlades, 1.0f), 0.0f, "grass_blades_here");
  const Picture there = draw_patch(stage, look_of(kBlades, 1.0f), kAside, "grass_blades_there");
  REQUIRE(here.pixels.size() == there.pixels.size());
  CHECK(differing(here, there) > kLeastChanged);
}

TEST_CASE("a lighter level's blades are fewer but wider: they cover more than their share of the ground") {
  RenderStage stage;
  const Picture full = draw_field(stage, look_of(kBlades, 1.0f), "grass_blades_full");
  const Picture light = draw_field(stage, look_of(static_cast<int>(kBlades * kShare), 2.0f), "grass_blades_light");
  const auto whole = static_cast<float>(full.find(green).count);
  REQUIRE(whole > 0.0f);
  const auto lighter = static_cast<float>(light.find(green).count);
  CHECK(lighter > whole * kShare);
  CHECK(lighter < whole);
}
