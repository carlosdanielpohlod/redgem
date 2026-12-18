// System test: fog in the shade of something the sun shines past is not lit by the sun, drawn in a
// real window: a roof over half of the fog between the eye and a dark wall leaves that half dark.
#include <doctest/doctest.h>

#include <string>

#include "render_system/render_stage.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, 30.0f};  // level with the wall's top, 30 m away
// The wall: dark, filling the lower half of the view, its top level with the eye.
constexpr Vec3 kWallAt{0.0f, -30.0f, 0.0f};
constexpr Vec3 kWallSize{120.0f, 60.0f, 0.1f};
// The roof: over the left half of the fog between the eye and the wall, above the eye.
constexpr Vec3 kRoofAt{-30.0f, 4.0f, 15.0f};
constexpr Vec3 kRoofSize{60.0f, 0.2f, 40.0f};
constexpr redgem::Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr float kSunStrength = 3.0f;
constexpr Vec3 kSunFromAbove{-80.0f, 180.0f, 0.0f};  // degrees: high, tipped a little toward the eye
constexpr double kNone = 0.0;
constexpr double kFog = 0.05;  // per meter, as thick at every height
constexpr double kSunScatter = 1.0;
// Where the fog is looked at: below the eye, to the left (under the roof) and to the right.
constexpr float kLow = 0.75f;
constexpr float kLeft = 0.25f;
constexpr float kRight = 0.75f;
constexpr int kNoticeably = 20;  // brighter by more than this, of 765 for white
constexpr double kFullShadows = 1.0;
constexpr double kHalfShadows = 0.5;
// Under half-strength shadows the shaded fog keeps about half the open fog's light, which the
// picture's sRGB values show as about three quarters: neither dark nor as bright as the open fog.
constexpr float kLeastHalf = 0.5f;
constexpr float kMostHalf = 0.9f;
// Thick haze with a trace of fog in it: nearly all of the light in the air is the haze's.
constexpr double kThickHaze = 0.03;
constexpr double kTraceOfFog = 0.002;
constexpr float kMostHazeLost = 0.1f;  // of the open haze's picture, under the roof: the fog's small share

int luma(::Color c) { return c.r + c.g + c.b; }

NodeDesc environment(double shadows) {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{"environment", true}, {"fog_density", kFog}, {"fog_sun_scatter", kSunScatter}, {"shadows", shadows}};
  for (const char* off : {"ambient", "bloom", "vignette", "sun_glow", "grain", "ambient_occlusion"})
    node.props[off] = kNone;
  return node;
}

NodeDesc box(const char* name, Vec3 at, Vec3 size) {
  NodeDesc node;
  node.name = name;
  node.mesh = 0;
  node.local.position = at;
  node.local.scale = size;
  return node;
}

// A dark wall seen through fog, a roof over the left half of the fog, and the sun high above, its
// shadows `shadows` strong.
SceneDesc roofed_fog(double shadows = kFullShadows) {
  SceneDesc desc;
  MaterialDesc dark;
  dark.base_color = kBlack;
  desc.materials = {dark};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = kSunStrength;
  sun.local.rotation = quat_from_euler_degrees(kSunFromAbove);
  desc.nodes = {test::camera_at(kCameraAt), box("Wall", kWallAt, kWallSize), box("Roof", kRoofAt, kRoofSize), sun,
                environment(shadows)};
  return desc;
}

}  // namespace

TEST_CASE("fog in the shade of a roof is not lit by the sun, while the fog beside it is") {
  RenderStage stage;
  const SceneDesc desc = roofed_fog();
  stage.upload(desc);
  const test::Picture picture = stage.draw(Scene::from_desc(desc), "fog_shafts_roof");
  const int shaded = luma(picture.at(kLeft, kLow));
  const int open = luma(picture.at(kRight, kLow));
  MESSAGE("fog under the roof " << shaded << ", beside it " << open);
  CHECK(open > shaded + kNoticeably);
}

TEST_CASE("fog in the shade of a roof keeps as much sunlight as the scene's shadows leave a surface") {
  RenderStage stage;
  const SceneDesc desc = roofed_fog(kHalfShadows);
  stage.upload(desc);
  const test::Picture picture = stage.draw(Scene::from_desc(desc), "fog_shafts_half");
  const auto shaded = static_cast<float>(luma(picture.at(kLeft, kLow)));
  const auto open = static_cast<float>(luma(picture.at(kRight, kLow)));
  MESSAGE("fog under the roof " << shaded << ", beside it " << open);
  CHECK(shaded > open * kLeastHalf);
  CHECK(shaded < open * kMostHalf);
}

TEST_CASE("haze with a trace of fog in it keeps its own light under a roof") {
  RenderStage stage;
  SceneDesc desc = roofed_fog();
  PropertyMap& air = desc.nodes.back().props;
  air["fog_density"] = kTraceOfFog;
  air["fog_sun_scatter"] = kNone;
  air["haze"] = kThickHaze;
  stage.upload(desc);
  const test::Picture picture = stage.draw(Scene::from_desc(desc), "fog_shafts_haze");
  const auto shaded = static_cast<float>(luma(picture.at(kLeft, kLow)));
  const auto open = static_cast<float>(luma(picture.at(kRight, kLow)));
  MESSAGE("haze under the roof " << shaded << ", beside it " << open);
  REQUIRE(open > static_cast<float>(kNoticeably));
  CHECK(shaded >= open * (1.0f - kMostHazeLost));
}
