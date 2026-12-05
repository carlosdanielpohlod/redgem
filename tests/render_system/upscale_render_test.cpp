// System test: temporal upscaling (QualityCaps::scene_resolution), drawn in a real window. The
// scene is drawn at two thirds of the output's sides and rebuilt at full size from the frames
// before: still, it settles near the picture drawn at full size, as sharp; what moves leaves no
// trail, and a thin pole is neither lost nor smeared.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "render/quality.hpp"
#include "render/temporal.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr float kTwoThirds = 0.67f;  // high's share of the output's sides
constexpr Vec3 kCameraAt{0.0f, 0.0f, 10.0f};
constexpr float kGlow = 2.0f;  // how many times its color the cube shines
constexpr const char* kBlack = "#000000";
constexpr int kTrace = 24;  // a pixel this green still shows the cube
// Still frames: every place the view is moved to, several times over.
constexpr int kSettleFrames = 3 * render_math::kMostJitterPhases;
// A cube turned to show three faces, and the wall behind it: edges and flat light to rebuild.
constexpr float kTurn = 0.6f;  // radians about the upright and the across axes
constexpr Vec3 kWallAt{0.0f, 0.0f, -3.0f};
constexpr Vec3 kWallSize{20.0f, 20.0f, 0.1f};
// The rebuilt picture is, on average, this close to the one drawn at full size (of 255, a
// channel), and keeps this share of its edges' contrast (it keeps about all of it).
constexpr float kNearFullSize = 3.0f;
constexpr float kSharpLeast = 0.85f;
// Moving: the cube's frames and how far it goes in each.
constexpr float kLeft = -2.0f;
constexpr float kStride = 0.25f;
constexpr int kMovingFrames = 8;
constexpr int kLooseColumns = 2;  // columns a moving cube may cover beyond its own width
// A pole about a pixel and a half wide (a third less drawn), drifting a third of a pixel a frame.
constexpr Vec3 kPoleSize{0.05f, 4.0f, 0.05f};
constexpr float kSlowStride = 0.01f;
constexpr int kDriftFrames = 4 * render_math::kJitterPhases;
constexpr int kPoleLooseColumns = 2;

constexpr float kGrey = 0.6f;      // the lit cube's and wall's base color
constexpr double kChannels = 3.0;  // red, green and blue

::Color pixel_at(const Picture& picture, int x, int y) {
  const auto at = static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x);
  return picture.pixels[at];
}

int greenness(::Color c) { return std::max(static_cast<int>(c.g) - std::max(c.r, c.b), 0); }
bool green(::Color c) { return greenness(c) > kTrace; }

int green_columns(const Picture& picture) {
  int columns = 0;
  for (int x = 0; x < picture.width; ++x) {
    bool found = false;
    for (int y = 0; y < picture.height && !found; ++y) {
      found = green(pixel_at(picture, x, y));
    }
    columns += found ? 1 : 0;
  }
  return columns;
}

// The mean difference of the two pictures' channels, of 255.
float mean_difference(const Picture& a, const Picture& b) {
  double total = 0.0;
  for (std::size_t i = 0; i < a.pixels.size(); ++i) {
    total += std::abs(a.pixels[i].r - b.pixels[i].r) + std::abs(a.pixels[i].g - b.pixels[i].g) +
             std::abs(a.pixels[i].b - b.pixels[i].b);
  }
  return static_cast<float>(total / (static_cast<double>(a.pixels.size()) * kChannels));
}

// The change from each pixel to the next across and down, summed: how sharp the edges are.
float edge_contrast(const Picture& picture) {
  float total = 0.0f;
  const auto light = [&picture](int x, int y) {
    const ::Color c = pixel_at(picture, x, y);
    return static_cast<float>(c.r + c.g + c.b);
  };
  for (int y = 0; y + 1 < picture.height; ++y) {
    for (int x = 0; x + 1 < picture.width; ++x) {
      total += std::abs(light(x + 1, y) - light(x, y)) + std::abs(light(x, y + 1) - light(x, y));
    }
  }
  return total;
}

QualityCaps drawn_at(float resolution) {
  QualityCaps caps;
  caps.scene_resolution = resolution;
  return caps;
}

// A night with nothing in it but the cube: no sky, fog, bloom or grade.
NodeDesc dark_environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props["antialias"] = std::string("temporal");
  for (const char* color : {"sky_top", "sky_horizon", "ground_color", "fog_color"})
    node.props[color] = std::string(kBlack);
  for (const char* off : {"fog_density", "bloom", "vignette", "sun_glow", "grain", "ambient_occlusion"}) {
    node.props[off] = 0.0;
  }
  node.props["atmosphere"] = false;
  node.props["environment"] = true;
  return node;
}

SceneDesc glowing_cube() {
  SceneDesc desc;
  desc.materials = {test::glowing_material(redgem::Color{0.0f, 1.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc cube;
  cube.name = "Cube";
  cube.mesh = 0;
  desc.nodes = {test::camera_at(kCameraAt), cube, dark_environment()};
  return desc;
}

NodeDesc cube_node(const char* name, const redgem::Transform& place) {
  NodeDesc node;
  node.name = name;
  node.mesh = 0;
  node.local = place;
  return node;
}

// A lit cube turned to show three faces, before a lit wall.
SceneDesc cube_before_a_wall() {
  SceneDesc desc;
  MaterialDesc grey;
  grey.base_color = redgem::Color{kGrey, kGrey, kGrey, 1.0f};
  desc.materials = {grey};
  desc.meshes = {test::cube_mesh(0)};
  const Quat turned =
      quat_from_axis_angle(Vec3{0.0f, 1.0f, 0.0f}, kTurn) * quat_from_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, kTurn);
  const NodeDesc cube = cube_node("Cube", redgem::Transform{Vec3::zero(), turned, Vec3::one()});
  const NodeDesc wall = cube_node("Wall", redgem::Transform{kWallAt, {}, kWallSize});
  NodeDesc environment = dark_environment();
  environment.props["ambient"] = 1.0;
  desc.nodes = {test::camera_at(kCameraAt), cube, wall, environment};
  return desc;
}

Picture settled(const SceneDesc& desc, float resolution, const std::string& name) {
  RenderStage stage;
  stage.set_clock(0.0);
  stage.set_quality(drawn_at(resolution));
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  Picture picture;
  for (int frame = 0; frame < kSettleFrames; ++frame) picture = stage.draw(scene, name);
  return picture;
}

// The cube's green columns after it moved right kMovingFrames frames from kLeft.
int moving_columns(float resolution, const std::string& name) {
  RenderStage stage;
  stage.set_quality(drawn_at(resolution));
  const SceneDesc desc = glowing_cube();
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  const ObjectId cube = scene.find("Cube");
  scene.set_world_position(cube, {kLeft, 0.0f, 0.0f});
  Picture picture;
  for (int frame = 0; frame < kSettleFrames; ++frame) picture = stage.draw(scene, name);
  for (int frame = 1; frame <= kMovingFrames; ++frame) {
    scene.set_world_position(cube, {kLeft + kStride * static_cast<float>(frame), 0.0f, 0.0f});
    picture = stage.draw(scene, name);
  }
  return green_columns(picture);
}

// The pole's green columns after `frames` frames drifting right by `stride` meters a frame.
int drifted_pole(float resolution, float stride, const std::string& name) {
  RenderStage stage;
  stage.set_clock(0.0);
  stage.set_quality(drawn_at(resolution));
  SceneDesc desc = glowing_cube();
  desc.nodes[1].local.scale = kPoleSize;
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  const ObjectId pole = scene.find("Cube");
  Picture picture;
  for (int frame = 0; frame < kDriftFrames; ++frame) {
    scene.set_world_position(pole, Vec3{stride * static_cast<float>(frame), 0.0f, 0.0f});
    picture = stage.draw(scene, name);
  }
  return green_columns(picture);
}

}  // namespace

TEST_CASE("drawn at two thirds of the output and rebuilt, a still scene settles near the full size picture, as sharp") {
  const Picture full = settled(cube_before_a_wall(), render_math::kFullSceneResolution, "upscale_full");
  const Picture rebuilt = settled(cube_before_a_wall(), kTwoThirds, "upscale_two_thirds");
  REQUIRE(rebuilt.width == full.width);  // (the output's size, whatever the scene was drawn at)
  REQUIRE(edge_contrast(full) > 0.0f);
  const float difference = mean_difference(full, rebuilt);
  const float sharpness = edge_contrast(rebuilt) / edge_contrast(full);
  MESSAGE("mean difference " << difference << ", edge contrast kept " << sharpness);
  CHECK(difference < kNearFullSize);
  CHECK(sharpness > kSharpLeast);
}

TEST_CASE("drawn at two thirds of the output and rebuilt, a cube that moves leaves no trail") {
  const int full = moving_columns(render_math::kFullSceneResolution, "upscale_cube_full");
  const int rebuilt = moving_columns(kTwoThirds, "upscale_cube_two_thirds");
  REQUIRE(full > 0);
  MESSAGE("moving cube columns: full size " << full << ", rebuilt " << rebuilt);
  CHECK(rebuilt <= full + kLooseColumns);
}

TEST_CASE("drawn at two thirds of the output and rebuilt, a thin pole drifting slowly is neither lost nor smeared") {
  const int still = drifted_pole(kTwoThirds, 0.0f, "upscale_pole_still");
  const int drifting = drifted_pole(kTwoThirds, kSlowStride, "upscale_pole_drifting");
  MESSAGE("pole columns: still " << still << ", drifting " << drifting);
  REQUIRE(still > 0);
  CHECK(drifting > 0);
  CHECK(drifting <= still + kPoleLooseColumns);
}
