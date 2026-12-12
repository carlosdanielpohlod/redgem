// System test: the air (Environment::atmosphere) drawn in a real window and read back as pixels.
// Its sky is blue overhead and paler at the horizon, clouds whiten it, the sun low in it lights
// the ground redder than high, and far things take on its color.
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>

#include "render_system/render_stage.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr float kMiddle = 0.5f;
constexpr double kNone = 0.0;
constexpr double kOvercast = 1.0;
constexpr float kSunStrength = 3.0f;
constexpr float kHighSun = 60.0f;  // degrees over the horizon
constexpr float kLowSun = 4.0f;
constexpr Vec3 kEye{0.0f, 2.0f, 0.0f};
constexpr Vec3 kFloorSize{400.0f, 0.1f, 400.0f};
constexpr Vec3 kWallSize{2000.0f, 2000.0f, 1.0f};
constexpr float kFarWall = 900.0f;  // meters ahead
constexpr double kFarReach = 40.0;  // aerial_perspective: 900 m of the world as 36 km of air
constexpr int kNoticeably = 12;     // of 255 a channel
constexpr redgem::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr redgem::Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};

// The air's sky alone, with none of the picture's other effects in the way.
NodeDesc air_of(PropertyMap more) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(more);
  node.props["environment"] = true;
  node.props["atmosphere"] = true;
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "ambient_occlusion"}) node.props[off] = kNone;
  return node;
}

NodeDesc sun_at(float degrees_up) {
  const float up = degrees_to_radians(degrees_up);
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = kSunStrength;
  const Vec3 travel{0.0f, -std::sin(up), -std::cos(up)};  // from behind the eye, toward -Z
  sun.local.rotation = quat_look_rotation(travel, Vec3::up());
  return sun;
}

NodeDesc camera_looking(Vec3 forward, Vec3 up) {
  NodeDesc camera = test::camera_at(kEye);
  camera.local.rotation = quat_look_rotation(forward, up);
  return camera;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

// The sky overhead, nothing else in the view.
SceneDesc sky_overhead(PropertyMap air) {
  SceneDesc desc;
  desc.nodes = {camera_looking(Vec3{0.0f, 1.0f, -0.01f}, Vec3{0.0f, 0.0f, -1.0f}), sun_at(kHighSun),
                air_of(std::move(air))};
  return desc;
}

// A matte white floor under the eye, the sun `degrees_up`.
SceneDesc floor_under(float degrees_up) {
  SceneDesc desc;
  MaterialDesc matte;
  matte.base_color = kWhite;
  desc.materials = {matte};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc floor;
  floor.name = "Floor";
  floor.mesh = 0;
  floor.local.scale = kFloorSize;
  desc.nodes = {camera_looking(Vec3{0.0f, -1.0f, -0.01f}, Vec3{0.0f, 0.0f, -1.0f}), floor, sun_at(degrees_up),
                air_of({{"ambient", kNone}})};
  return desc;
}

// A black wall far ahead, filling the view, seen through the air reaching `reach` times as far.
SceneDesc far_wall(double reach) {
  SceneDesc desc;
  desc.materials = {test::glowing_material(kBlack, 0.0f)};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc wall;
  wall.name = "Wall";
  wall.mesh = 0;
  wall.local.position = Vec3{0.0f, kEye.y, -kFarWall};
  wall.local.scale = kWallSize;
  desc.nodes = {camera_looking(Vec3{0.0f, 0.0f, -1.0f}, Vec3::up()), wall, sun_at(kHighSun),
                air_of({{"aerial_perspective", reach}, {"clouds", kNone}})};
  return desc;
}

int saturation(::Color c) { return static_cast<int>(c.b) - static_cast<int>(c.r); }

// A Radiance picture of an even grey sky, flat (not run-length encoded).
constexpr int kSkyWide = 16;
constexpr int kSkyHigh = 8;
constexpr unsigned char kGrey = 64;          // of each color's 255, at the exponent below
constexpr unsigned char kOneExponent = 128;  // Radiance's exponent for values under 1

std::filesystem::path grey_sky() {
  const std::filesystem::path images = test::temp_root() / "redgem_air_sky";
  std::filesystem::create_directories(images);
  std::ofstream out(images / "grey.hdr", std::ios::binary);
  out << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << kSkyHigh << " +X " << kSkyWide << "\n";
  const unsigned char pixel[] = {kGrey, kGrey, kGrey, kOneExponent};
  for (int texel = 0; texel < kSkyWide * kSkyHigh; ++texel)
    out.write(reinterpret_cast<const char*>(pixel), sizeof(pixel));
  return images;
}

// A matte white floor under the eye, lit by the sun `degrees_up` and the sky around.
SceneDesc floor_in_daylight(float degrees_up) {
  SceneDesc desc = floor_under(degrees_up);
  desc.nodes.back() = air_of({{"clouds", kNone}});
  return desc;
}

constexpr int kSameShade = 3;         // of 255 a channel: the same picture, drawn apart
constexpr int kFramesToFollow = 300;  // the most frames the sky's light may take to follow the sun
constexpr auto kFrameGap = std::chrono::milliseconds(10);

bool same_shade(::Color a, ::Color b) {
  return std::abs(a.r - b.r) <= kSameShade && std::abs(a.g - b.g) <= kSameShade && std::abs(a.b - b.b) <= kSameShade;
}

constexpr int kSteadyFrames = 30;  // frames a shade holds for the sky's light to count as worked out

// The scene's middle once it holds still: its sky's light worked out for it.
::Color settled(RenderStage& stage, const SceneDesc& desc) {
  const Scene scene = Scene::from_desc(desc);
  ::Color last = stage.draw(scene, "air_light_settling").at(kMiddle, kMiddle);
  for (int held = 0, frame = 0; held < kSteadyFrames && frame < kFramesToFollow; ++frame) {
    std::this_thread::sleep_for(kFrameGap);
    const ::Color now = stage.draw(scene, "air_light_settling").at(kMiddle, kMiddle);
    held = same_shade(now, last) ? held + 1 : 0;
    last = now;
  }
  return last;
}

// Draws the scene again and again until its middle is the shade wanted, or the frames run out.
bool comes_to(RenderStage& stage, const SceneDesc& desc, ::Color wanted) {
  const Scene scene = Scene::from_desc(desc);
  for (int frame = 0; frame < kFramesToFollow; ++frame) {
    if (same_shade(stage.draw(scene, "air_light_following").at(kMiddle, kMiddle), wanted)) return true;
    std::this_thread::sleep_for(kFrameGap);
  }
  return false;
}

}  // namespace

TEST_CASE("the air's sky is blue overhead") {
  RenderStage stage;
  const ::Color overhead = middle_of(stage, sky_overhead({{"clouds", kNone}}), "air_sky_overhead");
  CHECK(saturation(overhead) > kNoticeably);
}

TEST_CASE("clouds that cover the sky whiten it") {
  RenderStage stage;
  const ::Color clear = middle_of(stage, sky_overhead({{"clouds", kNone}}), "air_sky_clear");
  const ::Color overcast = middle_of(stage, sky_overhead({{"clouds", kOvercast}}), "air_sky_overcast");
  CHECK(saturation(overcast) + kNoticeably < saturation(clear));
}

TEST_CASE("a low sun lights the ground redder than a high one") {
  RenderStage stage;
  const ::Color high = middle_of(stage, floor_under(kHighSun), "air_ground_high_sun");
  const ::Color low = middle_of(stage, floor_under(kLowSun), "air_ground_low_sun");
  const float high_warmth = static_cast<float>(high.r) / std::max(1.0f, static_cast<float>(high.b));
  const float low_warmth = static_cast<float>(low.r) / std::max(1.0f, static_cast<float>(low.b));
  CHECK(low_warmth > high_warmth);
}

TEST_CASE("far things take on the air's light") {
  RenderStage stage;
  const ::Color near = middle_of(stage, far_wall(kNone), "air_far_wall_no_reach");
  const ::Color far = middle_of(stage, far_wall(kFarReach), "air_far_wall_hazed");
  CHECK(far.b > near.b + kNoticeably);
  CHECK(far.b >= far.r);  // the air's own light is blue
}

TEST_CASE("the sky's light follows the sun a few frames after it moves, worked out without waiting") {
  RenderStage stage;
  const SceneDesc low = floor_in_daylight(kLowSun);
  const ::Color at_once = middle_of(stage, low, "air_light_low_at_once");  // the first light: made at once
  const SceneDesc high = floor_in_daylight(kHighSun);
  stage.upload(high);
  REQUIRE_FALSE(same_shade(settled(stage, high), at_once));
  stage.upload(low);
  CHECK(comes_to(stage, low, at_once));
}

TEST_CASE("without a lit sun the air leaves the sky's colors, and far things do not fade to black") {
  RenderStage stage;
  SceneDesc dark = far_wall(kFarReach);
  dark.nodes[2].light->intensity = 0.0f;
  const ::Color with_air = middle_of(stage, dark, "air_far_wall_no_sun");
  dark.nodes[3].props["atmosphere"] = false;
  const ::Color without = middle_of(stage, dark, "air_far_wall_no_sun_no_air");
  CHECK(same_shade(with_air, without));
}

TEST_CASE("with a sky picture, the picture draws the sky and the air still hazes far things") {
  RenderStage stage;
  stage.set_images_dir(grey_sky());
  SceneDesc wall = far_wall(kNone);
  wall.nodes[3].props["sky_image"] = std::string("grey");
  const ::Color near = middle_of(stage, wall, "air_picture_wall_no_reach");
  wall.nodes[3].props["aerial_perspective"] = kFarReach;
  const ::Color far = middle_of(stage, wall, "air_picture_wall_hazed");
  CHECK(far.b > near.b + kNoticeably);
}

TEST_CASE("far things past where the air starts are as clear as without the atmosphere's reach") {
  constexpr double kStartPastTheWall = 1000.0;  // meters: the wall is 900 m away
  constexpr int kSameChannel = 2;               // of 255: as near as two draws of the same air come
  RenderStage stage;
  const ::Color clear = middle_of(stage, far_wall(kNone), "air_start_no_reach");
  SceneDesc started = far_wall(kFarReach);
  started.nodes[3].props["fog_start"] = kStartPastTheWall;
  const ::Color past = middle_of(stage, started, "air_start_past_the_wall");
  CHECK(std::abs(past.b - clear.b) <= kSameChannel);
  CHECK(std::abs(past.r - clear.r) <= kSameChannel);
}
